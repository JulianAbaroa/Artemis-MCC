export module Engine.Base.Memory.State:RequestLife;

import :PresentBeat;

import Engine.Base.Memory.Type;
import std;

export namespace Engine::Base::Memory::State
{
    // The life of the request of a store of the Viewer (own camera, POV, camera override): it stamps each request, says whether the last one still holds and
    // counts the ones that were late, for the log.
    // note: One writer thread (Present) and any number of readers. Lock free and without allocations. The time is a parameter, so the tests need no clock.
    class RequestLifeStore
    {
    private:
        using ReaderStallClock = Engine::Base::Memory::Type::Store::ReaderStallClock;
        using RequestLateness = Engine::Base::Memory::Type::Store::RequestLateness;
        using RequestStamp = Engine::Base::Memory::Type::Store::RequestStamp;

    public:
        explicit RequestLifeStore(const PresentBeatStore& presentBeatStore) : m_PresentBeatStore(presentBeatStore) {}
        ~RequestLifeStore() = default;

        RequestLifeStore(const RequestLifeStore&) = delete;
        auto operator=(const RequestLifeStore&) -> RequestLifeStore& = delete;

        // return: The stamp of a request made now, in the frame in progress.
        auto MakeStamp(std::int64_t nowNanoseconds) const -> RequestStamp;

        // Closes the request before this one, and its numbers when it was late, and starts the stalls and the reads over.
        // note: Writer thread, after the request with this stamp is the current one.
        auto Renew(const RequestStamp& stamp) -> void;

        // Notes a read, whatever the request is.
        // return: The time the readers stood still since the last request, for IsAlive.
        // note: Before the stamp is read: a request published in between would forget the stalls of the older stamp.
        auto BeginRead(std::int64_t nowNanoseconds) -> std::int64_t;

        // param isActive: Whether the request asks for something. One that does not is never late.
        // param stalledNanoseconds: What BeginRead gave in this read.
        // return: Whether the request holds (DecideRequestLife).
        auto IsAlive(bool isActive, const RequestStamp& stamp, std::int64_t nowNanoseconds, std::int64_t stalledNanoseconds) -> bool;

        // Forgets that the current request is late, so the time until the next match is not taken as its own.
        // note: With no reader running.
        auto Close() -> void;

        auto Read() const -> RequestLateness;

        // return: The longest time a request was not repeated since the last call, only of late ones, one that is still late too. Without the stalls.
        auto TakeLongest() -> std::int64_t;

    private:
        const PresentBeatStore& m_PresentBeatStore;

        ReaderStallClock m_ReaderStall{};

        // The current request.
        std::atomic<std::int64_t> m_StampNanoseconds{ 0 };
        std::atomic<std::uint64_t> m_StampFrame{ 0 };
        std::atomic<std::uint32_t> m_Reads{ 0 };
        std::atomic<bool> m_IsLate{ false };
        std::atomic<bool> m_IsEnded{ false };

        std::atomic<std::uint32_t> m_LateCount{ 0 };
        std::atomic<std::uint32_t> m_SilentCount{ 0 };
        std::atomic<std::uint32_t> m_AbandonedCount{ 0 };
        std::atomic<std::int64_t> m_LastNanoseconds{ 0 };
        std::atomic<std::int64_t> m_LastStalledNanoseconds{ 0 };
        std::atomic<std::uint64_t> m_LastFrames{ 0 };
        std::atomic<std::uint32_t> m_LastReads{ 0 };
        std::atomic<std::int64_t> m_LongestNanoseconds{ 0 };

        // note: Two threads can cross here and lose one of the two values. It is only for the log.
        auto KeepLongest(std::int64_t nanoseconds) -> void;
    };
}