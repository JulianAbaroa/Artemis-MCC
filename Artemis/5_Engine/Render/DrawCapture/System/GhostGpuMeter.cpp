module;

#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :GhostGpuMeter;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostGpuSlot;
    using Engine::Render::DrawCapture::Type::GhostGpuSpan;
    using Engine::Render::DrawCapture::Type::GhostGpuTimings;
    using Engine::Render::DrawCapture::Type::GhostSampleKind;
    using Engine::Render::DrawCapture::Type::LodSampleBin;
    using Engine::Render::DrawCapture::Type::LodSampleSlot;
    using Engine::Render::DrawCapture::Type::LodSampleState;
    using Engine::Render::DrawCapture::Type::GhostPassGpu;
    using Engine::Render::DrawCapture::Type::InjectionPass;

    using Engine::Render::DrawCapture::Type::k_GhostGpuPasses;
    using Engine::Render::DrawCapture::Type::k_GhostGpuRingFrames;
    using Engine::Render::DrawCapture::Type::k_LodSampleBins;

    // The triangles of a sampled object whose query failed.
    constexpr std::uint64_t k_NotRead{ (std::numeric_limits<std::uint64_t>::max)() };

    enum class ReadResult : std::uint8_t

    {
        Ready,
        NotReady,
        Failed
    };

    // Reads the answer of a query without flushing and without waiting.
    template <typename T>
    auto ReadQuery(ID3D11DeviceContext* context, ID3D11Query* query, T& data) -> ReadResult
    {
        const HRESULT result{ context->GetData(query, &data, sizeof(T), D3D11_ASYNC_GETDATA_DONOTFLUSH) };
        if (result == S_OK) return ReadResult::Ready;
        if (result == S_FALSE) return ReadResult::NotReady;
        return ReadResult::Failed;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto GhostGpuMeter::OnFrame(ID3D11Device* device, ID3D11DeviceContext* context, bool isWanted) -> void
    {
        const bool isPending{ std::ranges::any_of(m_Slots, &GhostGpuSlot::IsPending) };
        if (!isWanted && m_Open == k_NoSlot && !isPending) return;
        if (device == nullptr || context == nullptr) return;
        if (m_Device != nullptr && device != m_Device) this->Release();

        if (m_Open != k_NoSlot)
        {
            GhostGpuSlot& slot{ m_Slots[m_Open] };
            if (m_IsInObject) this->EndObject(context, GhostSampleKind::Other, 0.0f);
            if (m_IsInPass) this->EndPass(context);
            context->End(slot.End.Get());
            context->End(slot.Disjoint.Get());
            slot.IsPending = true;
            m_Open = k_NoSlot;
            if (m_Sample.State == LodSampleState::Recording) m_Sample.State = m_Sample.Count > 0 ? LodSampleState::Pending : LodSampleState::Idle;
        }

        this->Collect(context);
        this->CollectSample(context);

        if (!isWanted || !this->Create(device)) return;

        // A slot still waiting for its answer is given up for the new frame.
        GhostGpuSlot& slot{ m_Slots[m_Next] };
        if (slot.IsPending) ++m_Sum.Discarded;
        slot.IsPending = false;
        slot.SpanCount = 0;
        context->Begin(slot.Disjoint.Get());
        context->End(slot.Begin.Get());
        if (m_Sample.State == LodSampleState::Wanted)
        {
            m_Sample.State = LodSampleState::Recording;
            m_Sample.Count = 0;
        }

        m_Open = m_Next;
        m_Next = (m_Next + 1) % k_GhostGpuRingFrames;
    }

    auto GhostGpuMeter::BeginPass(ID3D11DeviceContext* context, InjectionPass pass) -> void
    {
        if (m_Open == k_NoSlot || m_IsInPass || context == nullptr) return;

        GhostGpuSlot& slot{ m_Slots[m_Open] };
        if (slot.SpanCount >= slot.Spans.size()) return;

        GhostGpuSpan& span{ slot.Spans[slot.SpanCount] };
        span.Pass = GhostGpuMeter::ToPassIndex(pass);
        context->End(span.Begin.Get());
        context->Begin(span.Statistics.Get());
        m_IsInPass = true;
    }

    auto GhostGpuMeter::EndPass(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || !m_IsInPass || context == nullptr) return;

        GhostGpuSlot& slot{ m_Slots[m_Open] };
        GhostGpuSpan& span{ slot.Spans[slot.SpanCount] };
        context->End(span.Statistics.Get());
        context->End(span.End.Get());
        ++slot.SpanCount;
        m_IsInPass = false;
    }

    auto GhostGpuMeter::TakeTimings() -> GhostGpuTimings
    {
        return GhostGpuMeter::AverageTimings(std::exchange(m_Sum, GhostGpuTimings{}));
    }

    auto GhostGpuMeter::RequestObjectSample() -> void
    {
        if (m_Sample.State == LodSampleState::Idle) m_Sample.State = LodSampleState::Wanted;
    }

    auto GhostGpuMeter::IsSamplingObjects() const -> bool
    {
        return m_Sample.State == LodSampleState::Recording;
    }

    auto GhostGpuMeter::BeginObject(ID3D11DeviceContext* context) -> void
    {
        if (m_Sample.State != LodSampleState::Recording || m_IsInObject || context == nullptr) return;
        if (m_Sample.Count >= m_Sample.Queries.size()) return;

        context->Begin(m_Sample.Queries[m_Sample.Count].Get());
        m_IsInObject = true;
    }

    auto GhostGpuMeter::EndObject(ID3D11DeviceContext* context, GhostSampleKind kind, float distance) -> void
    {
        if (!m_IsInObject || context == nullptr) return;

        context->End(m_Sample.Queries[m_Sample.Count].Get());
        m_Sample.Kinds[m_Sample.Count] = kind;
        m_Sample.Distances[m_Sample.Count] = distance;
        ++m_Sample.Count;
        m_IsInObject = false;
    }

    auto GhostGpuMeter::TakeObjectSamples() -> std::vector<LodSampleBin>
    {
        std::vector<LodSampleBin> bins{ std::exchange(m_SampleBins, std::vector<LodSampleBin>{}) };
        const auto order{ [](const LodSampleBin& left, const LodSampleBin& right)
        {
            if (left.Kind != right.Kind) return left.Kind < right.Kind;
            return left.Triangles > right.Triangles;
        } };
        std::ranges::sort(bins, order);
        return bins;
    }

    auto GhostGpuMeter::AddLodSample(std::vector<LodSampleBin>& bins, GhostSampleKind kind, std::uint64_t triangles, float distance) -> bool
    {
        const auto same{ [kind, triangles](const LodSampleBin& bin)
        {
            return bin.Kind == kind && bin.Triangles == triangles;
        } };
        const auto found{ std::ranges::find_if(bins, same) };
        if (found != bins.end())
        {
            ++found->Count;
            found->Nearest = (std::min)(found->Nearest, distance);
            found->Farthest = (std::max)(found->Farthest, distance);
            return true;
        }

        if (bins.size() >= k_LodSampleBins) return false;
        bins.push_back(LodSampleBin{ .Kind = kind, .Triangles = triangles, .Count = 1, .Nearest = distance, .Farthest = distance });
        return true;
    }

    auto GhostGpuMeter::CollectSample(ID3D11DeviceContext* context) -> void
    {
        if (m_Sample.State != LodSampleState::Pending) return;

        // A failed query is left out (its count stays at k_NotRead), and the whole sample waits while any answer is missing.
        std::vector<std::uint64_t> triangles(m_Sample.Count, k_NotRead);
        for (std::uint32_t i{ 0 }; i < m_Sample.Count; ++i)
        {
            D3D11_QUERY_DATA_PIPELINE_STATISTICS statistics{};
            const ReadResult read{ ReadQuery(context, m_Sample.Queries[i].Get(), statistics) };
            if (read == ReadResult::NotReady) return;
            if (read == ReadResult::Ready) triangles[i] = statistics.IAPrimitives;
        }

        for (std::uint32_t i{ 0 }; i < m_Sample.Count; ++i)
        {
            if (triangles[i] != k_NotRead) GhostGpuMeter::AddLodSample(m_SampleBins, m_Sample.Kinds[i], triangles[i], m_Sample.Distances[i]);

        }

        m_Sample.Count = 0;
        m_Sample.State = LodSampleState::Idle;
    }

    auto GhostGpuMeter::Release() -> void
    {
        for (GhostGpuSlot& slot : m_Slots) slot = GhostGpuSlot{};
        m_Sample = LodSampleSlot{};
        m_IsInObject = false;
        m_SampleBins.clear();

        m_Device = nullptr;
        m_IsCreated = false;
        m_IsUnavailable = false;
        m_Open = k_NoSlot;
        m_Next = 0;
        m_IsInPass = false;
        m_Sum = GhostGpuTimings{};
    }

    auto GhostGpuMeter::ToPassIndex(InjectionPass pass) -> std::size_t
    {
        const auto index{ static_cast<std::size_t>(std::countr_zero(static_cast<unsigned int>(pass))) };
        return (std::min)(index, k_GhostGpuPasses - 1);
    }

    auto GhostGpuMeter::ToMilliseconds(std::uint64_t begin, std::uint64_t end, std::uint64_t frequency) -> float
    {
        if (frequency == 0 || end < begin) return 0.0f;
        return static_cast<float>(static_cast<double>(end - begin) * 1000.0 / static_cast<double>(frequency));
    }

    auto GhostGpuMeter::AverageTimings(const GhostGpuTimings& sum) -> GhostGpuTimings
    {
        GhostGpuTimings average{ .Frames = sum.Frames, .Discarded = sum.Discarded };
        if (sum.Frames == 0) return average;

        const auto frames{ static_cast<double>(sum.Frames) };
        average.FrameMilliseconds = static_cast<float>(sum.FrameMilliseconds / frames);
        for (std::size_t i{ 0 }; i < k_GhostGpuPasses; ++i)
        {
            const GhostPassGpu& pass{ sum.Passes[i] };
            average.Passes[i] = GhostPassGpu{ .Milliseconds = static_cast<float>(pass.Milliseconds / frames), .Vertices = pass.Vertices / frames,
                .Primitives = pass.Primitives / frames, .VertexShaderRuns = pass.VertexShaderRuns / frames, .PixelShaderRuns = pass.PixelShaderRuns / frames };
        }

        return average;
    }

    auto GhostGpuMeter::Create(ID3D11Device* device) -> bool
    {
        if (m_IsCreated) return true;
        if (m_IsUnavailable) return false;

        const D3D11_QUERY_DESC disjointDesc{ .Query = D3D11_QUERY_TIMESTAMP_DISJOINT };
        const D3D11_QUERY_DESC stampDesc{ .Query = D3D11_QUERY_TIMESTAMP };
        const D3D11_QUERY_DESC statisticsDesc{ .Query = D3D11_QUERY_PIPELINE_STATISTICS };

        bool isCreated{ true };
        for (GhostGpuSlot& slot : m_Slots)
        {
            isCreated = isCreated && SUCCEEDED(device->CreateQuery(&disjointDesc, slot.Disjoint.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.Begin.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.End.ReleaseAndGetAddressOf()));
            for (GhostGpuSpan& span : slot.Spans)
            {
                isCreated = isCreated && SUCCEEDED(device->CreateQuery(&stampDesc, span.Begin.ReleaseAndGetAddressOf()))
                    && SUCCEEDED(device->CreateQuery(&stampDesc, span.End.ReleaseAndGetAddressOf()))
                    && SUCCEEDED(device->CreateQuery(&statisticsDesc, span.Statistics.ReleaseAndGetAddressOf()));
            }
        }

        for (auto& query : m_Sample.Queries)
        {
            isCreated = isCreated && SUCCEEDED(device->CreateQuery(&statisticsDesc, query.ReleaseAndGetAddressOf()));
        }


        if (!isCreated)
        {
            this->Release();
            m_IsUnavailable = true;
            return false;
        }

        m_Device = device;
        m_IsCreated = true;
        return true;
    }

    auto GhostGpuMeter::Collect(ID3D11DeviceContext* context) -> void
    {
        // m_Next is the slot opened longest ago, so the ring is walked from it.
        for (std::size_t i{ 0 }; i < k_GhostGpuRingFrames; ++i)
        {
            GhostGpuSlot& slot{ m_Slots[(m_Next + i) % k_GhostGpuRingFrames] };
            if (!slot.IsPending) continue;

            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
            const ReadResult clock{ ReadQuery(context, slot.Disjoint.Get(), disjoint) };
            if (clock == ReadResult::NotReady) return;

            bool isUsed{ clock == ReadResult::Ready && disjoint.Disjoint == FALSE && disjoint.Frequency != 0 };
            std::uint64_t begin{ 0 };
            std::uint64_t end{ 0 };
            std::array<GhostPassGpu, k_GhostGpuPasses> passes{};
            if (isUsed)
            {
                const ReadResult first{ ReadQuery(context, slot.Begin.Get(), begin) };
                const ReadResult last{ ReadQuery(context, slot.End.Get(), end) };
                if (first == ReadResult::NotReady || last == ReadResult::NotReady) return;
                isUsed = first == ReadResult::Ready && last == ReadResult::Ready;

                for (std::uint32_t s{ 0 }; s < slot.SpanCount && isUsed; ++s)
                {
                    const GhostGpuSpan& span{ slot.Spans[s] };
                    std::uint64_t spanBegin{ 0 };
                    std::uint64_t spanEnd{ 0 };
                    D3D11_QUERY_DATA_PIPELINE_STATISTICS statistics{};
                    const std::array<ReadResult, 3> reads{ ReadQuery(context, span.Begin.Get(), spanBegin), ReadQuery(context, span.End.Get(), spanEnd),
                        ReadQuery(context, span.Statistics.Get(), statistics) };
                    if (std::ranges::find(reads, ReadResult::NotReady) != reads.end()) return;
                    isUsed = std::ranges::all_of(reads, [](ReadResult read) { return read == ReadResult::Ready; });

                    GhostPassGpu& pass{ passes[span.Pass] };
                    pass.Milliseconds += GhostGpuMeter::ToMilliseconds(spanBegin, spanEnd, disjoint.Frequency);
                    pass.Vertices += static_cast<double>(statistics.IAVertices);
                    pass.Primitives += static_cast<double>(statistics.IAPrimitives);
                    pass.VertexShaderRuns += static_cast<double>(statistics.VSInvocations);
                    pass.PixelShaderRuns += static_cast<double>(statistics.PSInvocations);
                }
            }

            slot.IsPending = false;
            if (!isUsed)
            {
                ++m_Sum.Discarded;
                continue;
            }

            ++m_Sum.Frames;
            m_Sum.FrameMilliseconds += GhostGpuMeter::ToMilliseconds(begin, end, disjoint.Frequency);
            for (std::size_t p{ 0 }; p < k_GhostGpuPasses; ++p)
            {
                m_Sum.Passes[p].Milliseconds += passes[p].Milliseconds;
                m_Sum.Passes[p].Vertices += passes[p].Vertices;
                m_Sum.Passes[p].Primitives += passes[p].Primitives;
                m_Sum.Passes[p].VertexShaderRuns += passes[p].VertexShaderRuns;
                m_Sum.Passes[p].PixelShaderRuns += passes[p].PixelShaderRuns;
            }
        }
    }
}