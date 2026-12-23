export module Engine.Base.Memory.Type:Store;

import std;

export namespace Engine::Base::Memory::Type::Store
{
    // Times a reader of a double buffered store (CameraOverrideStore, PovRequestStore) retries when the writer laps it, before it gives up.
    inline constexpr int k_SlotReadAttempts{ 4 };

    // A gap between two reads of a store longer than this is a stall of its readers (the game thread stood still, as while Lockstep waits
    // for the PPO update of the client), not a frame (DA0379).
    inline constexpr std::int64_t k_ReaderStallNanoseconds{ 50'000'000 };

    // Shortest time between two lines of the log about the same request of the Viewer (DA0379), so a bad stretch does not flood it.
    inline constexpr std::chrono::seconds k_RequestLogPeriod{ 5 };

    // A request of the Viewer that is repeated within this time holds, whatever Present does. A longer one is late. The stalls of the game thread do not
    // count (DA0379).
    inline constexpr std::chrono::milliseconds k_RequestMaxAge{ 100 };

    // Present frames that begin without the request being repeated and make a late one end: the frames go on and the Viewer does not ask any more. A slow
    // handler is one frame at most.
    inline constexpr std::uint64_t k_RequestMaxSilentFrames{ 3 };

    // A request this old ends whatever Present does, so the game never keeps for good what nobody can withdraw.
    inline constexpr std::chrono::seconds k_RequestAbandonAge{ 30 };

    // What is left of a request of the Viewer.
    enum class RequestLife : std::uint8_t
    {
        // It holds.
        Alive,

        // It asks for nothing.
        Withdrawn,

        // The frames of Present go on without it.
        Silent,

        // It was not repeated for k_RequestAbandonAge, without frames enough to call it silent.
        Abandoned,
    };

    // Tells a slow Viewer from one that is gone (DA0379): the time alone cannot, a frame of many ghosts takes longer than any age that is useful.
    // param silentFrames: Present frames that began after the one that published the request.
    // param age: Time since it was published, the stalls of its readers apart.
    constexpr auto DecideRequestLife(bool isActive, std::uint64_t silentFrames, std::chrono::nanoseconds age) -> RequestLife
    {
        if (!isActive) return RequestLife::Withdrawn;
        if (age <= k_RequestMaxAge) return RequestLife::Alive;
        if (silentFrames >= k_RequestMaxSilentFrames) return RequestLife::Silent;
        if (age > k_RequestAbandonAge) return RequestLife::Abandoned;
        return RequestLife::Alive;
    }

    // When a request of the Viewer was published: the steady clock and the Present frame it belongs to (PresentBeatStore).
    struct RequestStamp
    {
        std::int64_t Nanoseconds{};
        std::uint64_t Frame{};
    };

    // How late the requests of a store have been, for the log. A request is late when it is not repeated within k_RequestMaxAge, the stalls of its readers
    // apart (DA0379). A late one still holds unless DecideRequestLife ends it.
    // note: The fields are read one by one, so a read can mix two updates.
    struct RequestLateness
    {
        // Requests that were late since the store was made.
        std::uint32_t LateCount{};

        // Whether the current request is late: the numbers of the last one are not of this one yet.
        bool IsLate{};

        // The last late request that was published again: the time between the two without the stalls of its readers, those stalls, the Present frames that
        // began in it and the times it was read.
        std::int64_t LastNanoseconds{};
        std::int64_t LastStalledNanoseconds{};
        std::uint64_t LastFrames{};
        std::uint32_t LastReads{};

        // Requests that ended without being withdrawn, by cause.
        std::uint32_t SilentCount{};
        std::uint32_t AbandonedCount{};
    };

    // What the log already said about a request (RequestWatchService). Game thread only.
    struct RequestLogState
    {
        // Late requests before this match, and at the last line of the log.
        std::uint32_t BaseCount{};
        std::uint32_t LoggedCount{};

        // The same of the requests that ended, by cause and all of them.
        std::uint32_t BaseSilent{};
        std::uint32_t BaseAbandoned{};
        std::uint32_t LoggedEnded{};

        // The longest time without a request being repeated in the match, only of late ones and without the stalls.
        std::int64_t LongestNanoseconds{};

        std::chrono::steady_clock::time_point NextLine{};
        std::chrono::steady_clock::time_point NextEndedLine{};
    };

    // The time the readers of a double buffered store stood still since its last write (DA0379). The age of a value is measured without it:
    // the writer (the Viewer at Present) cannot publish while the game thread is stopped, so after a stall the last value is still the
    // current one. Only a writer that stops while the readers keep running lets its value get old.
    // note: Lock free and without allocations. Reset by the writer, advanced by the readers (any thread).
    class ReaderStallClock
    {
    public:
        // Forgets the stalls, because a new value was just written.
        // return: The stalled time until now.
        auto Reset() -> std::int64_t
        {
            return m_StalledNanoseconds.exchange(0, std::memory_order_relaxed);
        }

        // Notes a read made at nowNanoseconds (steady clock).
        // return: The stalled time since the last Reset, this read included.
        auto Read(std::int64_t nowNanoseconds) -> std::int64_t
        {
            const std::int64_t previous{ m_LastReadNanoseconds.exchange(nowNanoseconds, std::memory_order_relaxed) };
            const std::int64_t gap{ previous == 0 ? 0 : nowNanoseconds - previous };
            if (gap <= k_ReaderStallNanoseconds) return m_StalledNanoseconds.load(std::memory_order_relaxed);
            return m_StalledNanoseconds.fetch_add(gap, std::memory_order_relaxed) + gap;
        }

    private:
        std::atomic<std::int64_t> m_LastReadNanoseconds{ 0 };
        std::atomic<std::int64_t> m_StalledNanoseconds{ 0 };
    };
}