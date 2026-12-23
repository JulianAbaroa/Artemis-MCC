module Engine.Base.Memory.State;
import :RequestLife;

import std;

namespace
{
    using Engine::Base::Memory::Type::Store::DecideRequestLife;
    using Engine::Base::Memory::Type::Store::RequestLateness;
    using Engine::Base::Memory::Type::Store::RequestLife;
    using Engine::Base::Memory::Type::Store::RequestStamp;

    using Engine::Base::Memory::Type::Store::k_RequestMaxAge;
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
        const std::int64_t stalled{ m_ReaderStall.Reset() };
        m_IsEnded.store(false, std::memory_order_relaxed);

        if (!m_IsLate.load(std::memory_order_relaxed)) return;

        const std::int64_t elapsed{ (std::max)(stamp.Nanoseconds - previous - stalled, std::int64_t{ 0 }) };
        m_LastNanoseconds.store(elapsed, std::memory_order_relaxed);
        m_LastStalledNanoseconds.store(stalled, std::memory_order_relaxed);
        m_LastFrames.store(stamp.Frame - previousFrame, std::memory_order_relaxed);
        m_LastReads.store(reads, std::memory_order_relaxed);
        this->KeepLongest(elapsed);

        // The numbers are complete before a reader sees the request closed.
        m_IsLate.store(false, std::memory_order_release);
    }

    auto RequestLifeStore::KeepLongest(std::int64_t nanoseconds) -> void
    {
        if (nanoseconds > m_LongestNanoseconds.load(std::memory_order_relaxed)) m_LongestNanoseconds.store(nanoseconds, std::memory_order_relaxed);
    }

    auto RequestLifeStore::Close() -> void
    {
        m_IsLate.store(false, std::memory_order_relaxed);
        m_IsEnded.store(false, std::memory_order_relaxed);
    }

    auto RequestLifeStore::BeginRead(std::int64_t nowNanoseconds) -> std::int64_t
    {
        return m_ReaderStall.Read(nowNanoseconds);
    }

    auto RequestLifeStore::IsAlive(bool isActive, const RequestStamp& stamp, std::int64_t nowNanoseconds, std::int64_t stalledNanoseconds) -> bool
    {
        if (!isActive) return false;

        m_Reads.fetch_add(1, std::memory_order_relaxed);

        // This thread can still see an older frame than the one of the stamp: that is no silence.
        const std::uint64_t frame{ m_PresentBeatStore.GetFrame() };
        const std::uint64_t silentFrames{ frame > stamp.Frame ? frame - stamp.Frame : 0 };
        const std::chrono::nanoseconds age{ nowNanoseconds - stamp.Nanoseconds - stalledNanoseconds };

        if (age > k_RequestMaxAge)
        {
            if (!m_IsLate.exchange(true, std::memory_order_relaxed)) m_LateCount.fetch_add(1, std::memory_order_relaxed);
            this->KeepLongest(age.count());
        }

        const RequestLife life{ DecideRequestLife(isActive, silentFrames, age) };
        if (life == RequestLife::Alive) return true;

        if (!m_IsEnded.exchange(true, std::memory_order_relaxed))
        {
            std::atomic<std::uint32_t>& count{ life == RequestLife::Silent ? m_SilentCount : m_AbandonedCount };
            count.fetch_add(1, std::memory_order_relaxed);
        }

        return false;
    }

    auto RequestLifeStore::Read() const -> RequestLateness
    {
        const bool isLate{ m_IsLate.load(std::memory_order_acquire) };

        return RequestLateness{ .LateCount = m_LateCount.load(std::memory_order_relaxed), .IsLate = isLate,
            .LastNanoseconds = m_LastNanoseconds.load(std::memory_order_relaxed),
            .LastStalledNanoseconds = m_LastStalledNanoseconds.load(std::memory_order_relaxed), .LastFrames = m_LastFrames.load(std::memory_order_relaxed),
            .LastReads = m_LastReads.load(std::memory_order_relaxed), .SilentCount = m_SilentCount.load(std::memory_order_relaxed),
            .AbandonedCount = m_AbandonedCount.load(std::memory_order_relaxed) };
    }

    auto RequestLifeStore::TakeLongest() -> std::int64_t
    {
        return m_LongestNanoseconds.exchange(0, std::memory_order_relaxed);
    }
}