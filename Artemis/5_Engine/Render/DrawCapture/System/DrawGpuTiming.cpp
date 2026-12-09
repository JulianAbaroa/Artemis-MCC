module;

#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :GpuTiming;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GpuFrameKind;
    using Engine::Render::DrawCapture::Type::GpuFrameOutcome;
    using Engine::Render::DrawCapture::Type::GpuFrameStamps;
    using Engine::Render::DrawCapture::Type::GpuFrameTime;
    using Engine::Render::DrawCapture::Type::GpuSlotState;
    using Engine::Render::DrawCapture::Type::GpuTimingCounts;
    using Engine::Render::DrawCapture::Type::GpuTimingStatus;

    using Engine::Render::DrawCapture::Type::k_CloneWindowFrames;
    using Engine::Render::DrawCapture::Type::k_GpuMaxEmissions;
    using Engine::Render::DrawCapture::Type::k_GpuRingFrames;

    // Frames that may pass with nothing wanted and answers still missing before the queries are let go.
    constexpr std::uint32_t k_MaxIdleFrames{ static_cast<std::uint32_t>(k_GpuRingFrames) };

    enum class ReadResult : std::uint8_t
    {
        Ready,
        NotReady,
        Failed
    };

    // Reads the answer of a query without flushing and without waiting.
    template <typename T>
    auto ReadQuery(ID3D11DeviceContext* context, ID3D11Asynchronous* query, T& value) -> ReadResult
    {
        const HRESULT result{ context->GetData(query, &value, static_cast<UINT>(sizeof(T)), D3D11_ASYNC_GETDATA_DONOTFLUSH) };
        if (result == S_OK) return ReadResult::Ready;
        return result == S_FALSE ? ReadResult::NotReady : ReadResult::Failed;
    }

    auto ToMilliseconds(std::uint64_t ticks, std::uint64_t frequency) -> float
    {
        return static_cast<float>(static_cast<double>(ticks) * 1000.0 / static_cast<double>(frequency));
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto ResolveGpuFrame(const std::optional<GpuFrameStamps>& stamps) -> GpuFrameOutcome
    {
        if (!stamps.has_value()) return GpuFrameOutcome{ .Kind = GpuFrameKind::NoAnswer };
        if (stamps->IsDisjoint || stamps->Frequency == 0 || stamps->FrameEnd < stamps->FrameBegin) return GpuFrameOutcome{ .Kind = GpuFrameKind::Disjoint };

        std::uint64_t recipeTicks{ 0 };
        for (const auto& [begin, end] : stamps->Emissions)
        {
            if (end >= begin) recipeTicks += end - begin;
        }

        return GpuFrameOutcome{ .Kind = GpuFrameKind::Used, .Time = GpuFrameTime{ .FrameMs = ToMilliseconds(stamps->FrameEnd - stamps->FrameBegin, stamps->Frequency),
            .RecipeMs = ToMilliseconds(recipeTicks, stamps->Frequency) } };
    }

    auto GpuTimingWindow::Add(const GpuFrameOutcome& outcome) -> void
    {
        if (outcome.Kind == GpuFrameKind::Disjoint)
        {
            ++m_Counts.Disjoint;
            return;
        }

        if (outcome.Kind == GpuFrameKind::NoAnswer)
        {
            ++m_Counts.NoAnswer;
            return;
        }

        ++m_Counts.Used;
        if (m_Frames.size() < k_CloneWindowFrames)
        {
            m_Frames.push_back(outcome.Time);
            return;
        }

        m_Frames[m_Next] = outcome.Time;
        m_Next = (m_Next + 1) % k_CloneWindowFrames;
    }

    auto GpuTimingWindow::AddNoAnswer(std::uint32_t frames) -> void
    {
        m_Counts.NoAnswer += frames;
    }

    auto GpuTimingWindow::Summarize(float ghosts) const -> GpuTimingStatus
    {
        GpuTimingStatus status{ .Samples = static_cast<std::uint32_t>(m_Frames.size()), .Counts = m_Counts };
        if (m_Frames.empty()) return status;

        double recipe{ 0.0 };
        double frame{ 0.0 };
        for (const GpuFrameTime& time : m_Frames)
        {
            recipe += time.RecipeMs;
            frame += time.FrameMs;
            status.RecipeMsMax = (std::max)(status.RecipeMsMax, time.RecipeMs);
            status.FrameMsMax = (std::max)(status.FrameMsMax, time.FrameMs);
        }

        const double count{ static_cast<double>(m_Frames.size()) };
        status.RecipeMs = static_cast<float>(recipe / count);
        status.FrameMs = static_cast<float>(frame / count);
        status.RecipeMsPerGhost = ghosts > 0.0f ? status.RecipeMs / ghosts : 0.0f;
        return status;
    }

    auto GpuTimingWindow::Clear() -> void
    {
        m_Frames.clear();
        m_Next = 0;
        m_Counts = GpuTimingCounts{};
    }

    auto GpuRing::Open() -> std::size_t
    {
        const std::size_t slot{ m_Next };
        m_Next = (m_Next + 1) % k_GpuRingFrames;

        if (m_States[slot] == GpuSlotState::Pending) ++m_Dropped;
        m_States[slot] = GpuSlotState::Open;
        m_Serials[slot] = ++m_Serial;
        return slot;
    }

    auto GpuRing::Close(std::size_t slot) -> void
    {
        if (slot < k_GpuRingFrames && m_States[slot] == GpuSlotState::Open) m_States[slot] = GpuSlotState::Pending;
    }

    auto GpuRing::Release(std::size_t slot) -> void
    {
        if (slot < k_GpuRingFrames) m_States[slot] = GpuSlotState::Free;
    }

    auto GpuRing::GetPending() const -> std::vector<std::size_t>
    {
        std::vector<std::size_t> pending{};
        for (std::size_t i{ 0 }; i < k_GpuRingFrames; ++i)
        {
            if (m_States[i] == GpuSlotState::Pending) pending.push_back(i);
        }

        std::ranges::sort(pending, [this](std::size_t left, std::size_t right) { return m_Serials[left] < m_Serials[right]; });
        return pending;
    }

    auto GpuRing::TakeDropped() -> std::uint32_t
    {
        return std::exchange(m_Dropped, 0u);
    }

    auto GpuRing::Clear() -> void
    {
        *this = GpuRing{};
    }

    auto GpuTimer::Create(ID3D11Device* device) -> bool
    {
        if (m_IsCreated) return true;
        if (m_IsUnavailable || device == nullptr) return false;

        const D3D11_QUERY_DESC disjointDesc{ .Query = D3D11_QUERY_TIMESTAMP_DISJOINT };
        const D3D11_QUERY_DESC stampDesc{ .Query = D3D11_QUERY_TIMESTAMP };

        bool isCreated{ true };
        for (Slot& slot : m_Slots)
        {
            isCreated = isCreated && SUCCEEDED(device->CreateQuery(&disjointDesc, slot.Disjoint.ReleaseAndGetAddressOf())) &&
                SUCCEEDED(device->CreateQuery(&stampDesc, slot.Begin.ReleaseAndGetAddressOf())) &&
                SUCCEEDED(device->CreateQuery(&stampDesc, slot.End.ReleaseAndGetAddressOf()));
            for (auto& query : slot.Emissions) isCreated = isCreated && SUCCEEDED(device->CreateQuery(&stampDesc, query.ReleaseAndGetAddressOf()));
        }

        if (!isCreated)
        {
            this->Release();
            m_IsUnavailable = true;
            return false;
        }

        m_IsCreated = true;
        return true;
    }

    auto GpuTimer::Collect(ID3D11DeviceContext* context) -> void
    {
        for (const std::size_t index : m_Ring.GetPending())
        {
            Slot& slot{ m_Slots[index] };

            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
            const ReadResult clock{ ReadQuery(context, slot.Disjoint.Get(), disjoint) };
            if (clock == ReadResult::NotReady) continue;

            std::optional<GpuFrameStamps> stamps{};
            bool isReady{ true };
            if (clock == ReadResult::Ready)
            {
                GpuFrameStamps read{ .Frequency = disjoint.Frequency, .IsDisjoint = disjoint.Disjoint != FALSE };

                // A disjoint frame is discarded whatever its stamps say, so they are not read.
                if (!read.IsDisjoint)
                {
                    const ReadResult begin{ ReadQuery(context, slot.Begin.Get(), read.FrameBegin) };
                    const ReadResult end{ ReadQuery(context, slot.End.Get(), read.FrameEnd) };
                    bool isFailed{ begin == ReadResult::Failed || end == ReadResult::Failed };
                    isReady = begin == ReadResult::Ready && end == ReadResult::Ready;

                    for (std::uint32_t i{ 0 }; i < slot.EmissionCount && !isFailed && isReady; ++i)
                    {
                        std::pair<std::uint64_t, std::uint64_t> pair{};
                        const ReadResult first{ ReadQuery(context, slot.Emissions[2 * i].Get(), pair.first) };
                        const ReadResult second{ ReadQuery(context, slot.Emissions[2 * i + 1].Get(), pair.second) };
                        isFailed = first == ReadResult::Failed || second == ReadResult::Failed;
                        isReady = first == ReadResult::Ready && second == ReadResult::Ready;
                        if (isReady) read.Emissions.push_back(pair);
                    }

                    if (isFailed) isReady = true;
                    else if (isReady) stamps = std::move(read);
                }
                else
                {
                    stamps = std::move(read);
                }
            }

            if (!isReady) continue;

            m_Window.Add(ResolveGpuFrame(stamps));
            m_Ring.Release(index);
        }
    }

    auto GpuTimer::OnFrameBoundary(ID3D11Device* device, ID3D11DeviceContext* context, bool isWanted) -> void
    {
        if (!isWanted && m_Open == k_NoSlot && m_Ring.GetPending().empty()) return;
        if (context == nullptr) return;

        if (m_Open != k_NoSlot)
        {
            Slot& slot{ m_Slots[m_Open] };
            context->End(slot.End.Get());
            context->End(slot.Disjoint.Get());
            m_Ring.Close(m_Open);
            m_Open = k_NoSlot;
            m_IsInEmission = false;
        }

        this->Collect(context);

        if (!isWanted)
        {
            // The answers that never come are not waited for ever: the queries go when the emission has been off for a ring of frames.
            if (++m_IdleFrames > k_MaxIdleFrames && !m_Ring.GetPending().empty()) this->Release();
            return;
        }

        m_IdleFrames = 0;
        if (!this->Create(device)) return;

        const std::size_t index{ m_Ring.Open() };
        m_Window.AddNoAnswer(m_Ring.TakeDropped());

        Slot& slot{ m_Slots[index] };
        slot.EmissionCount = 0;
        context->Begin(slot.Disjoint.Get());
        context->End(slot.Begin.Get());
        m_Open = index;
    }

    auto GpuTimer::BeginEmission(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || m_IsInEmission || context == nullptr) return;

        Slot& slot{ m_Slots[m_Open] };
        if (slot.EmissionCount >= k_GpuMaxEmissions) return;

        context->End(slot.Emissions[2 * slot.EmissionCount].Get());
        m_IsInEmission = true;
    }

    auto GpuTimer::EndEmission(ID3D11DeviceContext* context) -> void
    {
        if (m_Open == k_NoSlot || !m_IsInEmission || context == nullptr) return;

        Slot& slot{ m_Slots[m_Open] };
        context->End(slot.Emissions[2 * slot.EmissionCount + 1].Get());
        ++slot.EmissionCount;
        m_IsInEmission = false;
    }

    auto GpuTimer::Release() -> void
    {
        for (Slot& slot : m_Slots) slot = Slot{};

        m_Ring.Clear();
        m_Window.Clear();
        m_IsCreated = false;
        m_IsUnavailable = false;
        m_Open = k_NoSlot;
        m_IsInEmission = false;
        m_IdleFrames = 0;
    }

    auto GpuTimer::GetStatus(float ghosts) const -> GpuTimingStatus
    {
        GpuTimingStatus status{ m_Window.Summarize(ghosts) };
        status.IsAvailable = !m_IsUnavailable;
        return status;
    }
}