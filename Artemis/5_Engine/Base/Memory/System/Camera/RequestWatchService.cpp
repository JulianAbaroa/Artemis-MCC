module Engine.Base.Memory.System;
import :RequestWatch;

import std;

namespace
{
    using std::chrono::steady_clock;

    using Engine::Base::Memory::Type::Store::RequestLateness;
    using Engine::Base::Memory::Type::Store::RequestLogState;

    using Engine::Base::Memory::Type::Store::k_RequestAbandonAge;
    using Engine::Base::Memory::Type::Store::k_RequestLogPeriod;

    // In the order of the constructor.
    constexpr std::array<std::string_view, 3> k_RequestNames{ "own camera", "POV", "camera override" };

    auto ToMilliseconds(std::int64_t nanoseconds) -> std::int64_t
    {
        return nanoseconds / 1'000'000;
    }
}

namespace Engine::Base::Memory::System
{
    auto RequestWatchService::Update(std::uint32_t gameThread, steady_clock::time_point now) -> void
    {
        m_PresentBeatStore.BeatGame(gameThread);

        if (!m_IsStarted)
        {
            m_IsStarted = true;
            m_FirstFrame = m_PresentBeatStore.GetFrame();
        }

        this->CheckThreads(gameThread, now);
        for (std::size_t request{ 0 }; request < k_RequestCount; ++request)
        {
            this->CheckRequest(request, now);
            this->CheckEnded(request, now);
        }
    }

    auto RequestWatchService::CheckThreads(std::uint32_t gameThread, steady_clock::time_point now) -> void
    {
        const std::uint32_t presentThread{ m_PresentBeatStore.GetThread() };
        if (presentThread == 0 || now < m_NextThreadLine) return;
        if (presentThread == m_PresentThread && gameThread == m_GameThread) return;

        m_PresentThread = presentThread;
        m_GameThread = gameThread;
        m_NextThreadLine = now + k_RequestLogPeriod;
        m_Log.Message("[RequestWatchService] INFO: Present runs on thread {} and the game on thread {} ({}).", presentThread, gameThread,
            presentThread == gameThread ? "the same" : "two threads");
    }

    auto RequestWatchService::CheckRequest(std::size_t request, steady_clock::time_point now) -> void
    {
        RequestLogState& state{ m_States[request] };
        const RequestLateness lateness{ m_Lives[request]->Read() };

        // A request that is still late has no numbers yet: its line comes when it is published again.
        if (lateness.IsLate || lateness.LateCount == state.LoggedCount || now < state.NextLine) return;

        state.LongestNanoseconds = (std::max)(state.LongestNanoseconds, m_Lives[request]->TakeLongest());
        m_Log.Message("[RequestWatchService] INFO: The request of the {} was late {} times ({} in the match). The last one: {} ms (the game stood still {} ms more), {} frames of Present, {} reads. Longest {} ms.",
            k_RequestNames[request], lateness.LateCount - state.LoggedCount, lateness.LateCount - state.BaseCount, ToMilliseconds(lateness.LastNanoseconds),
            ToMilliseconds(lateness.LastStalledNanoseconds), lateness.LastFrames, lateness.LastReads, ToMilliseconds(state.LongestNanoseconds));

        state.LoggedCount = lateness.LateCount;
        state.NextLine = now + k_RequestLogPeriod;
    }

    auto RequestWatchService::CheckEnded(std::size_t request, steady_clock::time_point now) -> void
    {
        RequestLogState& state{ m_States[request] };
        const RequestLateness lateness{ m_Lives[request]->Read() };

        const std::uint32_t ended{ lateness.SilentCount + lateness.AbandonedCount };
        if (ended == state.LoggedEnded || now < state.NextEndedLine) return;

        m_Log.Message("[RequestWatchService] WARNING: The request of the {} ended {} times without being withdrawn. In the match: {} with a silent Viewer, {} not repeated in {} s.",
            k_RequestNames[request], ended - state.LoggedEnded, lateness.SilentCount - state.BaseSilent, lateness.AbandonedCount - state.BaseAbandoned,
            k_RequestAbandonAge.count());

        state.LoggedEnded = ended;
        state.NextEndedLine = now + k_RequestLogPeriod;
    }

    auto RequestWatchService::Finish() -> void
    {
        if (!m_IsStarted) return;

        std::array<std::uint32_t, k_RequestCount> late{};
        std::array<std::uint32_t, k_RequestCount> ended{};
        std::array<std::int64_t, k_RequestCount> longest{};

        for (std::size_t request{ 0 }; request < k_RequestCount; ++request)
        {
            RequestLogState& state{ m_States[request] };
            const RequestLateness lateness{ m_Lives[request]->Read() };

            late[request] = lateness.LateCount - state.BaseCount;
            ended[request] = (lateness.SilentCount - state.BaseSilent) + (lateness.AbandonedCount - state.BaseAbandoned);
            longest[request] = ToMilliseconds((std::max)(state.LongestNanoseconds, m_Lives[request]->TakeLongest()));
            m_Lives[request]->Close();
            state = RequestLogState{ .BaseCount = lateness.LateCount, .LoggedCount = lateness.LateCount, .BaseSilent = lateness.SilentCount,
                .BaseAbandoned = lateness.AbandonedCount, .LoggedEnded = lateness.SilentCount + lateness.AbandonedCount };
        }

        m_Log.Message("[RequestWatchService] INFO: Match over after {} frames of Present. Late requests: {} {} (longest {} ms, {} ended), {} {} (longest {} ms, {} ended), {} {} (longest {} ms, {} ended).",
            m_PresentBeatStore.GetFrame() - m_FirstFrame, k_RequestNames[0], late[0], longest[0], ended[0], k_RequestNames[1], late[1], longest[1], ended[1],
            k_RequestNames[2], late[2], longest[2], ended[2]);

        m_IsStarted = false;
        m_PresentThread = 0;
        m_GameThread = 0;
        m_NextThreadLine = steady_clock::time_point{};
    }
}