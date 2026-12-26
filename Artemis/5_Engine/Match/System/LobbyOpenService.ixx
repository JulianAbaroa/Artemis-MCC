export module Engine.Match.System:LobbyOpen;

import :LobbyProbe;

import Common.Log.System;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.State;
import std;

export namespace Engine::Match::System
{
    // Takes MCC from its first screen to the custom games lobby of Reach when a tool asks for it (RE.LOBBY). It makes the two calls a hand
    // makes: the sign in of "press start", and the click on Reach in Custom Games. MCC does the rest by its normal path.
    // Each call waits until MCC has been quiet for a moment in the screen it belongs to. The sign in has a second try, the click is made once
    // per request, and the whole request has a time limit. When it gives up MCC stays as it is, and the user goes in by hand.
    // note: Without a request it calls nothing of MCC and reads none of its memory after the install.
    class LobbyOpenService
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;

        using LobbyOpenFacts = Engine::Match::Type::LobbyOpen::LobbyOpenFacts;
        using LobbyOpenFunctions = Engine::Match::Type::LobbyOpen::LobbyOpenFunctions;
        using LobbyOpenPlace = Engine::Match::Type::LobbyOpen::LobbyOpenPlace;
        using LobbyOpenProgress = Engine::Match::Type::LobbyOpen::LobbyOpenProgress;
        using LobbyOpenStep = Engine::Match::Type::LobbyOpen::LobbyOpenStep;
        using LobbyOpenTarget = Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
        using ProbeSnapshot = Engine::Match::Type::LobbyProbe::ProbeSnapshot;
        using LobbyOpenStore = Engine::Match::State::LobbyOpenStore;
        using MatchCycleStore = Engine::Match::State::MatchCycleStore;

    public:
        LobbyOpenService(Log& log, AOBService& aobService, MemoryReaderService& memoryReaderService, LobbyProbeService& lobbyProbeService,
            LobbyOpenStore& lobbyOpenStore, MatchCycleStore& matchCycleStore) :
            m_Log(log), m_AOBService(aobService), m_MemoryReaderService(memoryReaderService), m_LobbyProbeService(lobbyProbeService),
            m_LobbyOpenStore(lobbyOpenStore), m_MatchCycleStore(matchCycleStore) {}
        ~LobbyOpenService() = default;

        LobbyOpenService(const LobbyOpenService&) = delete;
        auto operator=(const LobbyOpenService&) -> LobbyOpenService& = delete;

        // Finds the functions of MCC at their rvas and checks that the image is the build they were read from. If anything does not match
        // it logs an ERROR and every request fails.
        // return: Whether the lobby can be opened.
        // note: It only reads. Call it before the hooks of the lobby probe go in, because they change the prologues it checks.
        auto Resolve() -> bool;

        // Takes the functions of MCC and starts to serve the requests. Only the first call counts.
        // note: Resolve calls it. The tests give it functions of their own.
        auto SetFunctions(const LobbyOpenFunctions& functions) -> void;

        // Advances the request being served, if there is one.
        // note: MCC thread, inside the lifecycle hook and before the original update, where the click runs too.
        auto Update() -> void;

        // Decides what to do on a frame, and notes in the progress where MCC is and since when.
        // note: Pure but for the progress. The caller notes the calls it makes.
        static auto Decide(const LobbyOpenFacts& facts, steady_clock::time_point requestTime, steady_clock::time_point now,
            LobbyOpenProgress& progress) -> LobbyOpenStep;

        // return: Whether MCC is in that state of the UI, active and with no other one waiting.
        static auto IsQuietIn(const ProbeSnapshot& snapshot, std::int32_t state) -> bool;

        // return: Whether MCC is in its menus with the squad as host, alone or not. The writes of the menus count on it.
        static auto IsHostInMenus(const ProbeSnapshot& snapshot) -> bool;

        // return: Whether a dialog of MCC is among the open screens.
        static auto IsDialogOpen(std::span<const std::string> screens) -> bool;

        // return: The fields that explain why a request does not advance.
        static auto DescribePlace(const ProbeSnapshot& snapshot) -> std::string;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        MemoryReaderService& m_MemoryReaderService;
        LobbyProbeService& m_LobbyProbeService;
        LobbyOpenStore& m_LobbyOpenStore;
        MatchCycleStore& m_MatchCycleStore;

        // Written once, before m_IsResolved is set.
        LobbyOpenFunctions m_Functions{};
        std::atomic<bool> m_IsResolved{ false };

        // Progress of the request being served, and whether a function of MCC is being called for it. MCC thread only.
        LobbyOpenProgress m_Progress{};
        bool m_IsCalling{ false };

        // return: The screen MCC is quiet in, None if one of the two calls cannot be made now.
        static auto FindPlace(const LobbyOpenFacts& facts) -> LobbyOpenPlace;

        auto Serve() -> void;
        auto ReadFacts(LobbyOpenTarget target) const -> LobbyOpenFacts;

        // Asks MCC what the click takes for granted: that Reach is installed, or it shows a dialog, and that its maps are loaded, or it crashes.
        // return: What is missing, empty if the click can be made.
        auto FindMissing() const -> std::string;

        // The two calls. Each one notes itself in the progress before it is made.
        auto SignIn() -> void;
        auto OpenLobby(LobbyOpenTarget target) -> void;
    };
}