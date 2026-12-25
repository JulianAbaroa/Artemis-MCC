module;

#include <cassert>

module Engine.Base.Memory.State;
import :CameraOverride;

import std;

namespace
{
    using Engine::Base::Memory::Type::Store::RequestStamp;

    using Engine::Base::Memory::Type::ObserverCamera::k_OverrideValues;
    using Engine::Base::Memory::Type::Store::k_SlotReadAttempts;

    auto NowNanoseconds() -> std::int64_t
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}

namespace Engine::Base::Memory::State
{
    auto CameraOverrideStore::Write(bool isActive, const CameraOverride& pose) -> void
    {
#ifndef NDEBUG
        // The first thread that writes is the writer: any other one breaks the single writer rule.
        std::thread::id expected{};
        m_Writer.compare_exchange_strong(expected, std::this_thread::get_id());
        assert(m_Writer.load() == std::this_thread::get_id());
#endif

        const RequestStamp stamp{ m_Life.MakeStamp(NowNanoseconds()) };
        const std::uint32_t next{ m_Current.load(std::memory_order_relaxed) ^ 1u };
        CameraOverrideSlot& slot{ m_Slots[next] };

        const std::uint32_t sequence{ slot.Sequence.load(std::memory_order_relaxed) };

        // An odd sequence tells a reader of this buffer that a write is in progress.
        slot.Sequence.store(sequence + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);

        const std::array<float, k_OverrideValues> values{
            pose.Eye.X, pose.Eye.Y, pose.Eye.Z,
            pose.Forward.X, pose.Forward.Y, pose.Forward.Z,
            pose.Up.X, pose.Up.Y, pose.Up.Z,
            pose.Fov.value_or(0.0f) };

        for (std::size_t i{ 0 }; i < values.size(); ++i) slot.Values[i].store(values[i], std::memory_order_relaxed);

        slot.IsActive.store(isActive, std::memory_order_relaxed);
        slot.StampNanoseconds.store(stamp.Nanoseconds, std::memory_order_relaxed);
        slot.StampFrame.store(stamp.Frame, std::memory_order_relaxed);
        slot.Sequence.store(sequence + 2, std::memory_order_release);

        m_Current.store(next, std::memory_order_release);
        m_Life.Renew(stamp);
    }

    auto CameraOverrideStore::Publish(const CameraOverride& pose) -> void
    {
        this->Write(true, pose);
    }

    auto CameraOverrideStore::Clear() -> void
    {
        this->Write(false, CameraOverride{});
    }

    auto CameraOverrideStore::Read() const -> std::optional<CameraOverride>
    {
        const std::int64_t now{ NowNanoseconds() };
        const std::int64_t stalled{ m_Life.BeginRead(now) };

        for (int attempt{ 0 }; attempt < k_SlotReadAttempts; ++attempt)
        {
            const CameraOverrideSlot& slot{ m_Slots[m_Current.load(std::memory_order_acquire) & 1u] };

            const std::uint32_t before{ slot.Sequence.load(std::memory_order_acquire) };
            if ((before & 1u) != 0) continue;

            std::array<float, k_OverrideValues> values{};
            for (std::size_t i{ 0 }; i < values.size(); ++i) values[i] = slot.Values[i].load(std::memory_order_relaxed);
            const bool isActive{ slot.IsActive.load(std::memory_order_relaxed) };
            const RequestStamp stamp{ .Nanoseconds = slot.StampNanoseconds.load(std::memory_order_relaxed),
                .Frame = slot.StampFrame.load(std::memory_order_relaxed) };

            std::atomic_thread_fence(std::memory_order_acquire);
            if (slot.Sequence.load(std::memory_order_relaxed) != before) continue;

            if (!m_Life.IsAlive(isActive, stamp, now, stalled)) return std::nullopt;

            CameraOverride pose{};
            pose.Eye = { values[0], values[1], values[2] };
            pose.Forward = { values[3], values[4], values[5] };
            pose.Up = { values[6], values[7], values[8] };
            if (values[9] > 0.0f) pose.Fov = values[9];
            return pose;
        }

        return std::nullopt;
    }

    auto CameraOverrideStore::GetLife() -> RequestLifeStore&
    {
        return m_Life;
    }

    auto CameraOverrideStore::IsActive() const -> bool
    {
        return m_Slots[m_Current.load(std::memory_order_acquire) & 1u].IsActive.load(std::memory_order_acquire);
    }

    auto CameraOverrideStore::CountFault() -> void
    {
        m_FaultCount.fetch_add(1, std::memory_order_relaxed);
    }

    auto CameraOverrideStore::GetFaultCount() const -> std::uint32_t
    {
        return m_FaultCount.load(std::memory_order_relaxed);
    }

    auto CameraOverrideStore::SetFovState(FovState state) -> void
    {
        m_FovState.store(state, std::memory_order_relaxed);
    }

    auto CameraOverrideStore::GetFovState() const -> FovState
    {
        return m_FovState.load(std::memory_order_relaxed);
    }
}