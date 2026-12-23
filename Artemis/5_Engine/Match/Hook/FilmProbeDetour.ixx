export module Engine.Match.Hook:FilmProbe;

import Common.Log.System;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.System;
import std;

export namespace Engine::Match::Hook
{
    // Logs how MCC opens a film of Reach from the Theater screen, how the film ends and where MCC goes after it, while the user does it by
    // hand, to learn how to do it for them (DA0548). Development tool, off unless the switch file of FilmProbeService exists: then it hooks
    // six functions of MCC (the Theater button, the START of a film, the leave, the move of the new films, and the two calls Reach makes to
    // tell an event and its end), and LifecycleUpdateDetour calls Observe.
    // note: It only reads and logs. The hooks pass their arguments to MCC untouched, and nothing else of MCC or Reach is called.
    class FilmProbeDetour
    {
    private:
        using milliseconds = std::chrono::milliseconds;
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;

        using EngineEndFunction = Engine::Match::Type::FilmProbe::EngineEndFunction;
        using EngineEventFunction = Engine::Match::Type::FilmProbe::EngineEventFunction;
        using FilmProbeSnapshot = Engine::Match::Type::FilmProbe::FilmProbeSnapshot;
        using FilmReturn = Engine::Match::Type::FilmProbe::FilmReturn;
        using LeaveGameFunction = Engine::Match::Type::FilmProbe::LeaveGameFunction;
        using MoveFilmsFunction = Engine::Match::Type::FilmProbe::MoveFilmsFunction;
        using OpenTheatreFunction = Engine::Match::Type::FilmProbe::OpenTheatreFunction;
        using StartFilmFunction = Engine::Match::Type::FilmProbe::StartFilmFunction;
        using FilmProbeService = Engine::Match::System::FilmProbeService;
        using LobbyProbeService = Engine::Match::System::LobbyProbeService;

    public:
        FilmProbeDetour(Log& log, AOBService& aobService, LobbyProbeService& lobbyProbeService, FilmProbeService& filmProbeService) :
            m_Log(log), m_AOBService(aobService), m_LobbyProbeService(lobbyProbeService), m_FilmProbeService(filmProbeService) {}
        ~FilmProbeDetour() = default;

        FilmProbeDetour(const FilmProbeDetour&) = delete;
        auto operator=(const FilmProbeDetour&) -> FilmProbeDetour& = delete;

        // Installs the hooks if the probe is on. Every address is checked first (the build of MCC, the rva and the prologue).
        // return: Whether the probe is installed. When it is off it returns false and does nothing, not even a log line. If a check or a hook
        // fails the log says it and nothing stays installed.
        auto Install() -> bool;

        // Disables the hooks, waits for the calls in flight, then removes them. Does nothing if not installed.
        // note: LifecycleUpdateDetour is uninstalled first, so nobody is inside Observe.
        auto Uninstall() -> void;

        auto IsInstalled() const -> bool;

        // Compares what MCC and the film hold with the last call and logs what changed.
        // note: MCC thread, inside the lifecycle update hook, before the update of MCC. Only while installed.
        auto Observe() -> void;

    private:
        // The hooks, in the order Install puts them.
        static constexpr std::size_t k_HookCount{ 6 };

        Log& m_Log;
        AOBService& m_AOBService;
        LobbyProbeService& m_LobbyProbeService;
        FilmProbeService& m_FilmProbeService;

        static inline std::atomic<FilmProbeDetour*> s_Instance{ nullptr };
        static inline OpenTheatreFunction s_OriginalOpenTheatre{ nullptr };
        static inline StartFilmFunction s_OriginalStartFilm{ nullptr };
        static inline LeaveGameFunction s_OriginalLeaveGame{ nullptr };
        static inline MoveFilmsFunction s_OriginalMoveFilms{ nullptr };
        static inline EngineEventFunction s_OriginalEngineEvent{ nullptr };
        static inline EngineEndFunction s_OriginalEngineEnd{ nullptr };

        // Calls currently inside the hooks. Uninstall waits for it to reach zero.
        static inline std::atomic<int> s_InFlight{ 0 };

        std::atomic<bool> m_IsInstalled{ false };

        // Functions with a hook, null where there is none. Main thread only.
        std::array<void*, k_HookCount> m_HookAddresses{};

        // Written by Install before the hooks go in, then only read.
        std::uintptr_t m_ModuleBase{ 0 };
        steady_clock::time_point m_StartTime{};

        // Thread of the last Observe, to tell whether the START runs in it. 0 before the first one.
        std::atomic<std::uint32_t> m_ObserveThread{ 0 };

        // Lines the hook of a leave and the one of an event wrote, which are the ones MCC or Reach could repeat. Any thread.
        std::atomic<std::uint32_t> m_LeaveCount{ 0 };
        std::atomic<std::uint32_t> m_EventCount{ 0 };

        // What the last logged look saw, empty before the first one, and the lines Observe wrote. MCC thread only, like the rest.
        std::optional<FilmProbeSnapshot> m_Snapshot{};
        std::optional<std::vector<std::string>> m_Screens{};
        std::uint32_t m_ChangeCount{ 0 };

        // The image of Reach that was checked last, and whether its rvas are known.
        std::uintptr_t m_ReachBase{ 0 };
        bool m_IsReachKnown{ false };

        milliseconds m_ProgressTime{ 0 };
        FilmReturn m_Return{};

        static auto __fastcall HookedOpenTheatre(void* controller) -> void;
        static auto __fastcall HookedStartFilm(void* screen) -> void;
        static auto __fastcall HookedLeaveGame() -> void;
        static auto __fastcall HookedMoveFilms() -> bool;
        static auto __fastcall HookedEngineEvent(void* systemInterface, std::int32_t event, std::uint64_t third, std::uint64_t fourth) -> void;
        static auto __fastcall HookedEngineEnd(void* systemInterface, std::int32_t code, const char* reason) -> void;

        // Runs what a hook logs, only while there is an instance. An exception never reaches MCC: it only loses the line.
        template<typename Action>
        static auto Report(Action action) -> void;

        // Logs what changed since the last call, the list of films when it is ready, where the film is and the return to MCC.
        auto LogChanges() -> void;

        // return: The base of haloreach.dll while MCC has a game loaded and the image is the build the probe knows, otherwise 0.
        auto FindReach() -> std::uintptr_t;

        // Writes a line of Observe, up to a limit of them.
        auto WriteChange(std::string_view text) -> void;

        // Writes a line of a leave or of an event, up to a limit of them.
        // param count: Lines of its kind so far.
        // note: Any thread.
        auto WriteEvent(std::atomic<std::uint32_t>& count, std::string_view text) -> void;

        // Writes a line with the time since the install and the thread.
        // note: Any thread.
        auto WriteLine(std::string_view text) -> void;

        auto Elapsed() const -> milliseconds;

        // Disables every hook, waits for the calls inside them and removes them.
        auto RemoveHooks() -> void;
    };
}