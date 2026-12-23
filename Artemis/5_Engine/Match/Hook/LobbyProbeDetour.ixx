export module Engine.Match.Hook:LobbyProbe;

import Common.Log.System;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.System;
import std;

export namespace Engine::Match::Hook
{
    // Logs how MCC goes from the main menu to the custom games lobby while the user walks it by hand, to learn what to press for them.
    // Development tool, off unless the switch file of LobbyProbeService exists: then it hooks the click of a game of Custom Games and the
    // sign in of "press start", and LifecycleUpdateDetour calls Observe.
    // note: It only reads and logs. Both hooks pass their arguments to MCC untouched.
    class LobbyProbeDetour
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;

        using GetSessionMapFunction = Engine::Match::Type::LobbyProbe::GetSessionMapFunction;
        using OpenCustomGamesFunction = Engine::Match::Type::LobbyProbe::OpenCustomGamesFunction;
        using ProbeSnapshot = Engine::Match::Type::LobbyProbe::ProbeSnapshot;
        using StartSignInFunction = Engine::Match::Type::LobbyProbe::StartSignInFunction;
        using LobbyProbeService = Engine::Match::System::LobbyProbeService;

    public:
        LobbyProbeDetour(Log& log, AOBService& aobService, LobbyProbeService& lobbyProbeService) :
            m_Log(log), m_AOBService(aobService), m_LobbyProbeService(lobbyProbeService) {}
        ~LobbyProbeDetour() = default;

        LobbyProbeDetour(const LobbyProbeDetour&) = delete;
        auto operator=(const LobbyProbeDetour&) -> LobbyProbeDetour& = delete;

        // Installs the two hooks if the probe is on. Every address is checked first (the build of MCC, the rva and the prologue).
        // return: Whether the probe is installed. When it is off it returns false and does nothing, not even a log line. If a check or a hook
        // fails the log says it and nothing stays installed.
        auto Install() -> bool;

        // Disables the hooks, waits for the calls in flight, then removes them. Does nothing if not installed.
        // note: LifecycleUpdateDetour is uninstalled first, so nobody is inside Observe.
        auto Uninstall() -> void;

        auto IsInstalled() const -> bool;

        // Compares what MCC holds with the last call and logs what changed.
        // note: MCC thread, inside the lifecycle update hook, before the update of MCC. Only while installed.
        auto Observe() -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        LobbyProbeService& m_LobbyProbeService;

        static inline std::atomic<LobbyProbeDetour*> s_Instance{ nullptr };
        static inline OpenCustomGamesFunction s_OriginalOpenCustomGames{ nullptr };
        static inline StartSignInFunction s_OriginalStartSignIn{ nullptr };

        // Calls currently inside the two hooks. Uninstall waits for it to reach zero.
        static inline std::atomic<int> s_InFlight{ 0 };

        std::atomic<void*> m_OpenCustomGamesAddress{ nullptr };
        std::atomic<void*> m_StartSignInAddress{ nullptr };
        std::atomic<bool> m_IsInstalled{ false };

        // Written by Install before the hooks go in, then only read.
        std::uintptr_t m_ModuleBase{ 0 };
        GetSessionMapFunction m_GetSessionMap{ nullptr };
        steady_clock::time_point m_StartTime{};

        // What the last logged look saw, empty before the first one, and the lines Observe wrote. MCC thread only.
        std::optional<ProbeSnapshot> m_Snapshot{};
        std::optional<std::vector<std::string>> m_Screens{};
        std::uint32_t m_ChangeCount{ 0 };

        static auto __fastcall HookedOpenCustomGames(void* controller, std::uint8_t isCreate, std::uint8_t isMods) -> void;
        static auto __fastcall HookedStartSignIn(void* signIn, std::int32_t user) -> void;

        // Logs the state of the menus and the open screens when they changed since the last call.
        auto LogChanges() -> void;

        // Writes a line of Observe, up to a limit of them. The lines of the two hooks have none, so a click is never lost to it.
        auto WriteChange(std::string_view text) -> void;

        // Writes a line with the time since the install and the thread.
        // note: Any thread.
        auto WriteLine(std::string_view text) -> void;

        // Waits for the calls inside the two hooks before they are removed, and logs it if some are still there.
        auto Drain() -> void;
    };
}