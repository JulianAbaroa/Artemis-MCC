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
        // The match runs but no bot is alive to capture the recipe from.
        WaitingForBot,
        CapturingRecipe,
        AddingFlag,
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
        CaptureRecipe,
        AddFlag,
        // No flag can be captured now: the ghosts go without its pole.
        SkipFlag,
        // Emit, Hide target and Instanced of the recipe on.
        StartEmission
    };

    // Why the Theater tab stopped.
    enum class TheaterFailure : std::uint8_t
    {
        None,
        Launch,
        Runs,
        Recipe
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
        bool HasRecipe{ false };
        bool IsCaptureRunning{ false };
        // The capture asked for before has been judged, so another may start.
        bool IsCaptureDue{ true };
        std::uint32_t CaptureFailures{ 0 };
        // A bot is alive to capture the recipe from.
        bool HasTarget{ false };
        bool IsFlagTried{ false };
        // A flag is on its stand or dropped.
        bool HasFlag{ false };
        bool IsEmitting{ false };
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
        bool IsCaptureAsked{ false };
        std::chrono::steady_clock::time_point CaptureAskedAt{};
        std::uint32_t CaptureFailures{ 0 };
        bool IsFlagTried{ false };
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

    // Captures of the recipe that may fail before the tab gives up (the bot may be off screen at the first).
    inline constexpr std::uint32_t k_MaxCaptureTries{ 3 };

    // How long after asking for a capture its result is judged: the capture takes a few frames and the store shows the old state until it starts.
    inline constexpr std::chrono::milliseconds k_CaptureJudgeDelay{ 1500 };
}