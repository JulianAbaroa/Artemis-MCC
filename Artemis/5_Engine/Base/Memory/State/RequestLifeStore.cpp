module Engine.Base.Memory.State;
import :RequestLife;

import std;

namespace
{
    using Engine::Base::Memory::Type::Store::RequestLateness;
    using Engine::Base::Memory::Type::Store::RequestStamp;
}

namespace Engine::Base::Memory::State
{
    auto RequestLifeStore::MakeStamp(std::int64_t nowNanoseconds) const -> RequestStamp
    {
        return RequestStamp{ .Nanoseconds = nowNanoseconds, .Frame = m_PresentBeatStore.GetFrame() };
    }

    auto RequestLifeStore::Renew(const RequestStamp& stamp) -> void
    {
        const std::int64_t previous{ m_StampNanoseconds.exchange(stamp.Nanoseconds, std::memory_order_relaxed) };
        const std::uint64_t previousFrame{ m_StampFrame.exchange(stamp.Frame, std::memory_order_relaxed) };
        const std::uint32_t reads{ m_Reads.exchange(0, std::memory_order_relaxed) };
        m_ReaderStall.Reset();

        if (!m_IsLate.load(std::memory_order_relaxed)) return;

        const std::int64_t elapsed{ stamp.Nanoseconds - previous };
        m_LastNanoseconds.store(elapsed, std::memory_order_relaxed);
        m_LastFrames.store(stamp.Frame - previousFrame, std::memory_order_relaxed);
        m_LastReads.store(reads, std::memory_order_relaxed);
        if (elapsed > m_LongestNanoseconds.load(std::memory_order_relaxed)) m_LongestNanoseconds.store(elapsed, std::memory_order_relaxed);

        // The numbers are complete before a reader sees the request closed.
        m_IsLate.store(false, std::memory_order_release);
    }

    auto RequestLifeStore::IsAlive(bool isActive, const RequestStamp& stamp, std::int64_t nowNanoseconds, std::chrono::nanoseconds maxAge) -> bool
    {
        // The stall clock sees every read, of an inactive request too.
        const std::int64_t stalled{ m_ReaderStall.Read(nowNanoseconds) };
        if (!isActive) return false;

        m_Reads.fetch_add(1, std::memory_order_relaxed);
        if (nowNanoseconds - stamp.Nanoseconds - stalled <= maxAge.count()) return true;

        if (!m_IsLate.exchange(true, std::memory_order_relaxed)) m_LateCount.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    auto RequestLifeStore::Read() const -> RequestLateness
    {
        const bool isLate{ m_IsLate.load(std::memory_order_acquire) };

        return RequestLateness{ .LateCount = m_LateCount.load(std::memory_order_relaxed), .IsLate = isLate,
            .LastNanoseconds = m_LastNanoseconds.load(std::memory_order_relaxed), .LastFrames = m_LastFrames.load(std::memory_order_relaxed),
            .LastReads = m_LastReads.load(std::memory_order_relaxed) };
    }

    auto RequestLifeStore::TakeLongest() -> std::int64_t
    {
        return m_LongestNanoseconds.exchange(0, std::memory_order_relaxed);
    }
}