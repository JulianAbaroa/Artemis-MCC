export module DevTools.Workbench.Theater.Type;

import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Workbench::Theater::Type
{
    // A training of the runs folder: a folder with a .gidx (the one named as the folder, else the first one by name).
    struct TheaterTraining
    {
        std::string Name{};
        std::filesystem::path IndexPath{};

        friend auto operator==(const TheaterTraining&, const TheaterTraining&) -> bool = default;
    };

    // Where the Theater tab is on the way from Play to the ghosts.
    enum class TheaterStep : std::uint8_t
    {
        Idle,
        // Another match runs: it is left so the one of the training can start.
        Leaving,
        // Waiting for the custom games lobby of MCC, where a match is launched.
        WaitingForLobby,
        Launching,
        // No configuration is chosen and no match runs: the user starts one.
        WaitingForMatch,
        LoadingRuns,
        Playing,
        Failed
    };

    // What the Theater tab does in this frame.
    enum class TheaterAction : std::uint8_t
    {
        None,
        Leave,
        Launch,
        LoadRuns,
        // Draw the ghosts of the theater as objects of the engine (EntryInjectionStore::SetDrawingGhosts).
        DrawGhosts
    };

    // Why the Theater tab stopped.
    enum class TheaterFailure : std::uint8_t
    {
        None,
        Launch,
        Runs
    };

    // What the Theater tab knows in a frame, read from the stores of the engine, the Viewer and its own.
    struct TheaterFacts
    {
        bool IsPlayRequested{ false };
        // A recorded configuration is chosen for the training. Without one the match the user started is used.
        bool HasMapConfig{ false };
        bool IsMatchRunning{ false };
        // The running match started with the chosen configuration (any running match when none is chosen).
        bool IsMatchOnMap{ false };
        bool IsLobbyOpen{ false };
        // A launch was asked for and MCC has not taken it yet.
        bool IsLaunchPending{ false };
        bool IsLeaveAsked{ false };
        std::uint32_t LaunchTries{ 0 };
        DevTools::Viewer::Theater::Type::TheaterLoadState Runs{ DevTools::Viewer::Theater::Type::TheaterLoadState::Empty };
        // The runs of this Play were asked for.
        bool IsRunsAsked{ false };
        // The ghosts are drawn as objects of the engine.
        bool IsDrawingGhosts{ false };
    };

    struct TheaterDecision
    {
        TheaterAction Action{ TheaterAction::None };
        TheaterStep Step{ TheaterStep::Idle };
        TheaterFailure Failure{ TheaterFailure::None };

        friend auto operator==(const TheaterDecision&, const TheaterDecision&) -> bool = default;
    };

    // What the Theater tab remembers between frames while it plays. Never saved.
    struct TheaterPlay
    {
        bool IsRequested{ false };
        bool IsLeaveAsked{ false };
        std::uint32_t LaunchTries{ 0 };
        bool IsRunsAsked{ false };
        // The recorded configuration the match is launched with, chosen at Play (ChooseMapConfig). Empty: the match the user started.
        std::string Config{};
        // The decision of the last frame, for the panel.
        TheaterDecision Decision{};
    };

    // The map saved for a training that launches nothing: the match the user started. A configuration is a file name, which cannot hold < or >, so no
    // configuration has this name.
    inline constexpr std::string_view k_RunningMatchConfig{ "<running>" };

    // Launches of the match that may fail before the tab gives up.
    inline constexpr std::uint32_t k_MaxLaunchTries{ 2 };
}