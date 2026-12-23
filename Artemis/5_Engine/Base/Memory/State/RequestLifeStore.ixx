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

        // param isActive: Whether the request asks for something. One that does not is never late.
        // param maxAge: A request published longer ago than this is late. The stalls of the readers do not count (DA0379).
        // return: Whether the request holds.
        auto IsAlive(bool isActive, const RequestStamp& stamp, std::int64_t nowNanoseconds, std::chrono::nanoseconds maxAge) -> bool;

        auto Read() const -> RequestLateness;

        // return: The longest time between two requests, of the late ones since the last call.
        auto TakeLongest() -> std::int64_t;

    private:
        const PresentBeatStore& m_PresentBeatStore;

        ReaderStallClock m_ReaderStall{};

        // The current request.
        std::atomic<std::int64_t> m_StampNanoseconds{ 0 };
        std::atomic<std::uint64_t> m_StampFrame{ 0 };
        std::atomic<std::uint32_t> m_Reads{ 0 };
        std::atomic<bool> m_IsLate{ false };

        std::atomic<std::uint32_t> m_LateCount{ 0 };
        std::atomic<std::int64_t> m_LastNanoseconds{ 0 };
        std::atomic<std::uint64_t> m_LastFrames{ 0 };
        std::atomic<std::uint32_t> m_LastReads{ 0 };
        std::atomic<std::int64_t> m_LongestNanoseconds{ 0 };
    };
}