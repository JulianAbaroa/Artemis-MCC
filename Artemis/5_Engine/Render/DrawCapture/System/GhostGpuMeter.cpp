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
    using Engine::Render::DrawCapture::Type::GhostPassGpu;
    using Engine::Render::DrawCapture::Type::InjectionPass;

    using Engine::Render::DrawCapture::Type::k_GhostGpuPasses;
    using Engine::Render::DrawCapture::Type::k_GhostGpuRingFrames;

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
            if (m_IsInPass) this->EndPass(context);
            context->End(slot.End.Get());
            context->End(slot.Disjoint.Get());
            slot.IsPending = true;
            m_Open = k_NoSlot;
        }

        this->Collect(context);

        if (!isWanted || !this->Create(device)) return;

        // A slot still waiting for its answer is given up for the new frame.
        GhostGpuSlot& slot{ m_Slots[m_Next] };
        if (slot.IsPending) ++m_Sum.Discarded;
        slot.IsPending = false;
        slot.SpanCount = 0;
        slot.HasCull = false;
        slot.HasCullTested = false;
        slot.HasPrepareBegin = false;
        slot.HasPaletteCopied = false;
        slot.HasRows = false;
        slot.HasSkinned = false;
        context->Begin(slot.Disjoint.Get());
        context->End(slot.Begin.Get());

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

    auto GhostGpuMeter::BeginCull(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || m_IsInCull || context == nullptr || m_Slots[m_Open].HasCull) return;

        context->End(m_Slots[m_Open].CullBegin.Get());
        m_IsInCull = true;
    }

    auto GhostGpuMeter::EndCull(ID3D11DeviceContext* context, bool isTested) -> void
    {
        if (m_Open == k_NoSlot || !m_IsInCull || context == nullptr) return;

        context->End(m_Slots[m_Open].CullEnd.Get());
        m_Slots[m_Open].HasCull = true;
        m_Slots[m_Open].HasCullTested = isTested;
        m_IsInCull = false;
    }

    auto GhostGpuMeter::GetCullTestedStamp() const -> ID3D11Query*
    {
        if (m_Open == k_NoSlot || !m_IsInCull) return nullptr;
        return m_Slots[m_Open].CullTested.Get();
    }

    auto GhostGpuMeter::MarkPrepareBegin(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || context == nullptr || m_Slots[m_Open].HasPrepareBegin) return;

        context->End(m_Slots[m_Open].PrepareBegin.Get());
        m_Slots[m_Open].HasPrepareBegin = true;
    }

    auto GhostGpuMeter::MarkPaletteCopied(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || context == nullptr || !m_Slots[m_Open].HasPrepareBegin || m_Slots[m_Open].HasPaletteCopied) return;

        context->End(m_Slots[m_Open].PaletteCopied.Get());
        m_Slots[m_Open].HasPaletteCopied = true;
    }

    auto GhostGpuMeter::MarkSkinned(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || context == nullptr || !m_Slots[m_Open].HasPaletteCopied || m_Slots[m_Open].HasSkinned || m_Slots[m_Open].HasRows) return;

        context->End(m_Slots[m_Open].Skinned.Get());
        m_Slots[m_Open].HasSkinned = true;
    }

    auto GhostGpuMeter::MarkRowsBuilt(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || m_IsInCull || context == nullptr || !m_Slots[m_Open].HasPaletteCopied || m_Slots[m_Open].HasRows) return;

        context->End(m_Slots[m_Open].RowsBuilt.Get());
        m_Slots[m_Open].HasRows = true;
    }

    auto GhostGpuMeter::TakeTimings() -> GhostGpuTimings
    {
        return GhostGpuMeter::AverageTimings(std::exchange(m_Sum, GhostGpuTimings{}));
    }

    auto GhostGpuMeter::Release() -> void
    {
        for (GhostGpuSlot& slot : m_Slots) slot = GhostGpuSlot{};
        m_Device = nullptr;
        m_IsCreated = false;
        m_IsUnavailable = false;
        m_Open = k_NoSlot;
        m_Next = 0;
        m_IsInPass = false;
        m_IsInCull = false;
        m_Sum = GhostGpuTimings{};
    }

    auto GhostGpuMeter::ToPassIndex(InjectionPass pass) -> std::size_t
    {
        return static_cast<std::size_t>(pass);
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
        average.CullMilliseconds = static_cast<float>(sum.CullMilliseconds / frames);
        average.CullFrames = sum.CullFrames;
        average.CullTestMilliseconds = static_cast<float>(sum.CullTestMilliseconds / frames);
        average.CullCompactMilliseconds = static_cast<float>(sum.CullCompactMilliseconds / frames);
        // The preparation over the frames that measured it (a frame with no instanced ghosts builds no rows).
        const double prepareFrames{ (std::max)(static_cast<double>(sum.PrepareFrames), 1.0) };
        average.PaletteCopyMilliseconds = static_cast<float>(sum.PaletteCopyMilliseconds / prepareFrames);
        average.RowsMilliseconds = static_cast<float>(sum.RowsMilliseconds / prepareFrames);
        average.PrepareFrames = sum.PrepareFrames;
        average.SkinMilliseconds = static_cast<float>(sum.SkinMilliseconds / prepareFrames);
        average.SkinFrames = sum.SkinFrames;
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
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.End.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.CullBegin.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.CullEnd.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.CullTested.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.PrepareBegin.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.PaletteCopied.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.RowsBuilt.ReleaseAndGetAddressOf()))
                && SUCCEEDED(device->CreateQuery(&stampDesc, slot.Skinned.ReleaseAndGetAddressOf()));
            for (GhostGpuSpan& span : slot.Spans)
            {
                isCreated = isCreated && SUCCEEDED(device->CreateQuery(&stampDesc, span.Begin.ReleaseAndGetAddressOf()))
                    && SUCCEEDED(device->CreateQuery(&stampDesc, span.End.ReleaseAndGetAddressOf()))
                    && SUCCEEDED(device->CreateQuery(&statisticsDesc, span.Statistics.ReleaseAndGetAddressOf()));
            }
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
            float cullMilliseconds{ 0.0f };
            float testMilliseconds{ 0.0f };
            float compactMilliseconds{ 0.0f };
            float copyMilliseconds{ 0.0f };
            float rowsMilliseconds{ 0.0f };
            float skinMilliseconds{ 0.0f };
            bool isSkinUsed{ false };
            bool isCullUsed{ false };
            bool isPrepareUsed{ false };
            if (isUsed)
            {
                const ReadResult first{ ReadQuery(context, slot.Begin.Get(), begin) };
                const ReadResult last{ ReadQuery(context, slot.End.Get(), end) };
                if (first == ReadResult::NotReady || last == ReadResult::NotReady) return;
                isUsed = first == ReadResult::Ready && last == ReadResult::Ready;

                if (isUsed && slot.HasCull)
                {
                    std::uint64_t cullBegin{ 0 };
                    std::uint64_t cullEnd{ 0 };
                    const ReadResult cullFirst{ ReadQuery(context, slot.CullBegin.Get(), cullBegin) };
                    const ReadResult cullLast{ ReadQuery(context, slot.CullEnd.Get(), cullEnd) };
                    if (cullFirst == ReadResult::NotReady || cullLast == ReadResult::NotReady) return;

                    isCullUsed = cullFirst == ReadResult::Ready && cullLast == ReadResult::Ready;
                    cullMilliseconds = GhostGpuMeter::ToMilliseconds(cullBegin, cullEnd, disjoint.Frequency);

                    // The split of the culling, only when its timestamp was ended.
                    std::uint64_t tested{ 0 };
                    const ReadResult testedRead{ slot.HasCullTested ? ReadQuery(context, slot.CullTested.Get(), tested) : ReadResult::Failed };
                    if (testedRead == ReadResult::NotReady) return;

                    if (testedRead == ReadResult::Ready)
                    {
                        testMilliseconds = GhostGpuMeter::ToMilliseconds(cullBegin, tested, disjoint.Frequency);
                        compactMilliseconds = GhostGpuMeter::ToMilliseconds(tested, cullEnd, disjoint.Frequency);
                    }
                }

                // The preparation: the copy of the palettes and the rows, from the end of the culling when it was used, else from the end of the copy.
                if (isUsed && slot.HasRows)
                {
                    std::uint64_t prepareBegin{ 0 };
                    std::uint64_t copied{ 0 };
                    std::uint64_t built{ 0 };
                    const std::array<ReadResult, 3> reads{ ReadQuery(context, slot.PrepareBegin.Get(), prepareBegin), ReadQuery(context, slot.PaletteCopied.Get(), copied),
                        ReadQuery(context, slot.RowsBuilt.Get(), built) };
                    if (std::ranges::find(reads, ReadResult::NotReady) != reads.end()) return;

                    // GR9b G: the build of the palettes, only when its timestamp was ended. The rows start at its end then.
                    std::uint64_t skinned{ 0 };
                    const ReadResult skinRead{ slot.HasSkinned ? ReadQuery(context, slot.Skinned.Get(), skinned) : ReadResult::Failed };
                    if (skinRead == ReadResult::NotReady) return;

                    isPrepareUsed = std::ranges::all_of(reads, [](ReadResult read) { return read == ReadResult::Ready; });
                    if (isPrepareUsed)
                    {
                        isSkinUsed = skinRead == ReadResult::Ready && skinned >= copied;
                        if (isSkinUsed) skinMilliseconds = GhostGpuMeter::ToMilliseconds(copied, skinned, disjoint.Frequency);
                        std::uint64_t rowsBegin{ isSkinUsed ? skinned : copied };
                        if (isCullUsed)
                        {
                            std::uint64_t cullEnd{ 0 };
                            if (ReadQuery(context, slot.CullEnd.Get(), cullEnd) == ReadResult::Ready && cullEnd >= rowsBegin) rowsBegin = cullEnd;
                        }
                        copyMilliseconds = GhostGpuMeter::ToMilliseconds(prepareBegin, copied, disjoint.Frequency);
                        rowsMilliseconds = GhostGpuMeter::ToMilliseconds(rowsBegin, built, disjoint.Frequency);
                    }
                }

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
            if (isCullUsed)
            {
                m_Sum.CullMilliseconds += cullMilliseconds;
                m_Sum.CullTestMilliseconds += testMilliseconds;
                m_Sum.CullCompactMilliseconds += compactMilliseconds;
                ++m_Sum.CullFrames;
            }
            if (isPrepareUsed)
            {
                m_Sum.PaletteCopyMilliseconds += copyMilliseconds;
                m_Sum.RowsMilliseconds += rowsMilliseconds;
                ++m_Sum.PrepareFrames;
                m_Sum.SkinMilliseconds += skinMilliseconds;
                if (isSkinUsed) ++m_Sum.SkinFrames;
            }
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