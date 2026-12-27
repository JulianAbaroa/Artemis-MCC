export module Engine.Match.Hook:LifecycleUpdate;

import :LobbyProbe;
import :FilmProbe;

import Common.Log.System;
import Engine.Base.Memory.System;
import Engine.Base.MapVariant.System;
import Engine.Match.Type;
import Engine.Match.State;
import Engine.Match.System;
import std;

export namespace Engine::Match::Hook
{
    // Launches the match of the custom games lobby when Artemis requests it (DA0124): before the lifecycle update of MCC runs, calls
    // the START of the lobby screen, as pressing it does. MCC then counts down and launches the match by its normal path (A15 sec.
    // 2.14 and 2.16). Also publishes whether the lobby is open and sends the Leave a tool asks for (DA0129, DA0131).
    // After a match the lobby keeps the game variant of the match with its own map, and START refuses the pair as incompatible. The
    // engine start replaces both anyway (DA0123), so while Artemis presses START a second hook reports the variants as compatible.
    // A tool may also ask for the lobby itself: LobbyOpenService does it from this hook (RE.LOBBY), and FilmOpenService a film of the Theater (BOT4).
    // note: Hooks an MCC function that runs once per frame on the MCC thread and stays loaded for the whole process. Without a request
    // the hook only looks for the lobby screen every few frames and calls the original.
    class LifecycleUpdateDetour
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using MapVariantDecodeService = Engine::Base::MapVariant::System::MapVariantDecodeService;

        using LifecycleUpdateFunction = Engine::Match::Type::LifecycleUpdateFunction;
        using FindScreenFunction = Engine::Match::Type::FindScreenFunction;
        using LobbyStartFunction = Engine::Match::Type::LobbyStartFunction;
        using GetSessionFunction = Engine::Match::Type::GetSessionFunction;
        using IsCountdownActiveFunction = Engine::Match::Type::IsCountdownActiveFunction;
        using EngineUpdateStateFunction = Engine::Match::Type::EngineUpdateStateFunction;
        using VariantsCompatibleFunction = Engine::Match::Type::VariantsCompatibleFunction;
        using MapVariantDecodeStore = Engine::Match::State::MapVariantDecodeStore;
        using MatchConfigStore = Engine::Match::State::MatchConfigStore;
        using MatchCycleStore = Engine::Match::State::MatchCycleStore;
        using FilmOpenService = Engine::Match::System::FilmOpenService;
        using LobbyOpenService = Engine::Match::System::LobbyOpenService;

    public:
        LifecycleUpdateDetour(Log& log, AOBService& aobService, MapVariantDecodeService& mapVariantDecodeService,
            MapVariantDecodeStore& mapVariantDecodeStore, MatchConfigStore& matchConfigStore, MatchCycleStore& matchCycleStore,
            LobbyOpenService& lobbyOpenService, FilmOpenService& filmOpenService, LobbyProbeDetour& lobbyProbeDetour, FilmProbeDetour& filmProbeDetour) :
            m_Log(log), m_AOBService(aobService), m_MapVariantDecodeService(mapVariantDecodeService),
            m_MapVariantDecodeStore(mapVariantDecodeStore), m_MatchConfigStore(matchConfigStore),
            m_MatchCycleStore(matchCycleStore), m_LobbyOpenService(lobbyOpenService), m_FilmOpenService(filmOpenService), m_LobbyProbeDetour(lobbyProbeDetour),
            m_FilmProbeDetour(filmProbeDetour) {}
        ~LifecycleUpdateDetour() = default;

        LifecycleUpdateDetour(const LifecycleUpdateDetour&) = delete;
        auto operator=(const LifecycleUpdateDetour&) -> LifecycleUpdateDetour& = delete;

        // Finds the lifecycle update, the lobby screen lookup and the countdown check of MCC by signature and installs the hook. Does nothing if already
        // installed.
        // return: False if a function is not found or the hook fails.
        auto Install() -> bool;

        // Disables the hook, waits for the calls in flight, then removes it.
        // note: Does nothing if not installed.
        auto Uninstall() -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        MapVariantDecodeService& m_MapVariantDecodeService;
        MapVariantDecodeStore& m_MapVariantDecodeStore;
        MatchConfigStore& m_MatchConfigStore;
        MatchCycleStore& m_MatchCycleStore;
        LobbyOpenService& m_LobbyOpenService;
        FilmOpenService& m_FilmOpenService;
        LobbyProbeDetour& m_LobbyProbeDetour;
        FilmProbeDetour& m_FilmProbeDetour;

        static inline LifecycleUpdateDetour* s_Instance{ nullptr };
        static inline LifecycleUpdateFunction s_OriginalFunction{ nullptr };
        static inline VariantsCompatibleFunction s_OriginalVariantsCompatible{ nullptr };

        // Calls currently inside the hook. Uninstall waits for it to reach zero.
        static inline std::atomic<int> s_InFlight{ 0 };

        // UI manager global of MCC, name of the custom games lobby screen and the function that finds a screen, read at install.
        void** m_UiManagerGlobal{ nullptr };
        const char* m_LobbyScreenName{ nullptr };
        FindScreenFunction m_FindScreen{ nullptr };

        // Session getter and countdown check of MCC, read at install. The START of the lobby cancels nothing, so a running countdown
        // is checked first.
        GetSessionFunction m_GetSession{ nullptr };
        IsCountdownActiveFunction m_IsCountdownActive{ nullptr };

        std::atomic<void*> m_FunctionAddress{ nullptr };
        std::atomic<void*> m_VariantsAddress{ nullptr };
        std::atomic<bool> m_IsHookInstalled{ false };

        // True only while Launch calls the START of the lobby. MCC thread only.
        bool m_IsPressingStart{ false };

        // Frames since the lobby screen was last looked for, when it was last seen opening, and whether the pending launch already said
        // it waits. MCC thread only.
        std::uint32_t m_LobbyPollFrame{ 0 };
        steady_clock::time_point m_LobbyOpenSince{};
        bool m_IsLaunchWaiting{ false };

        static auto __fastcall HookedLifecycleUpdate(void* manager) -> void;

        // return: True while Artemis presses START, the answer of MCC otherwise.
        static auto __fastcall HookedVariantsCompatible(std::uint64_t first, std::uint64_t second, std::uint64_t third,
            std::uint64_t fourth) -> bool;

        // return: The custom games lobby screen if MCC is in PreGame and the screen is open, null otherwise.
        // note: The main menu is PreGame too: only the open screen tells that MCC is in the custom games lobby.
        auto FindLobby(const void* manager) const -> void*;

        // Looks for the lobby screen, publishes whether it is open and notes when it opened.
        // return: The screen, null if it is not open.
        auto UpdateLobby(const void* manager) -> void*;

        // Presses the START of the custom games lobby screen once it has been open for a moment and no countdown runs. Otherwise the
        // request waits for the lobby (MCC shows it again after every match) until it times out.
        // note: MCC thread, inside the hook, before the original update.
        auto Launch(const void* manager) -> void;

        // Decodes the .mvar of the waiting request with the engine decode and publishes the result (Q106). The file was read by the one
        // that asked, so nothing here touches the disk.
        // note: MCC thread, inside the hook, in the lobby and in a match alike: the decode needs neither a map nor the game thread.
        auto ServeMapVariantDecode() -> void;

        // Sends the Leave state command to the live engine, as the pause menu does.
        // note: MCC thread, inside the hook, the thread that calls the engine interface.
        auto Leave() -> void;
    };
}