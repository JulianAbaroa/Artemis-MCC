export module DevTools.Workbench.Theater.Type;

import Common.Math.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
}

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
        // Playing, while a class of object of the runs that the recipe does not draw yet is captured from a live object in view.
        AddingClass,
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
        StartEmission,
        // Capture a class of object the runs need from a live object in view and add it to the recipe.
        AddClass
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
        // A class of object of the runs that the recipe lacks has a live object in view (ChooseClassObject).
        bool HasClassObject{ false };
        // No class capture waits to be judged and the last one is k_ClassRetryDelay old.
        bool IsClassDue{ false };
    };

    struct TheaterDecision
    {
        TheaterAction Action{ TheaterAction::None };
        TheaterStep Step{ TheaterStep::Idle };
        TheaterFailure Failure{ TheaterFailure::None };

        friend auto operator==(const TheaterDecision&, const TheaterDecision&) -> bool = default;
    };

    // A live object of the match a class of object can be captured from: its handle, its class (the definition tag) and where it is.
    struct TheaterClassObject
    {
        std::uint32_t Handle{ 0 };
        std::uint32_t DefinitionTag{ 0 };
        Vec3 Position{};
    };

    // A class of object of the runs the Theater tried to capture, and how many of those captures added nothing.
    struct TheaterClassTry
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint32_t Failures{ 0 };
    };

    // The name of a class of object, read from the tag table of the map (empty when the map had no tag of that handle).
    struct TheaterClassName
    {
        std::uint32_t DefinitionTag{ 0 };
        std::string Name{};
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
        // The bot the recipe would be captured from and when it was first seen: it is captured only once its spawn effect is over (k_SpawnSettleDelay).
        std::uint32_t TargetSeen{ 0xFFFFFFFF };
        std::chrono::steady_clock::time_point TargetSeenAt{};
        bool IsFlagTried{ false };
        // The classes of object tried this Play, the class whose capture waits to be judged (0 for none), when it was asked for, and when the live objects were
        // last looked over for a class.
        std::vector<TheaterClassTry> ClassTries{};
        std::uint32_t ClassAsked{ 0 };
        std::chrono::steady_clock::time_point ClassAskedAt{};
        std::chrono::steady_clock::time_point ClassScanAt{};
        // The names of the classes of the runs, each read once per Play on the map of the training.
        std::vector<TheaterClassName> ClassNames{};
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

    // Captures of a class of object that may add nothing before the tab stops trying that class (the object may be hidden behind a wall).
    inline constexpr std::uint32_t k_MaxClassTries{ 3 };

    // The least time between two captures of a class while the ghosts play: each capture pauses the ghosts for a few frames.
    inline constexpr std::chrono::milliseconds k_ClassRetryDelay{ 5000 };

    // How often the live objects are looked over for a class the recipe lacks: each look reads the tag of every weapon, vehicle and biped of the match.
    inline constexpr std::chrono::milliseconds k_ClassScanDelay{ 500 };

    // An object is in view for a class capture when it is this near the camera (world units) and inside this cosine of the camera forward (about 30 degrees).
    inline constexpr float k_ClassViewDistance{ 25.0f };
    inline constexpr float k_ClassViewCos{ 0.866f };

    // Nearer than this to the camera (world units) an object is not captured as a class: it is the one the camera follows or what it holds.
    inline constexpr float k_ClassMinDistance{ 1.5f };

    // How long the bot must have been there before the recipe is captured from it: while it spawns the game draws the spawn effect on it, and a recipe captured
    // then keeps that effect (the light blue trail on the ghosts, 2026-12-13).
    inline constexpr std::chrono::milliseconds k_SpawnSettleDelay{ 4000 };

    // How long after asking for a capture its result is judged: the capture takes a few frames and the store shows the old state until it starts.
    inline constexpr std::chrono::milliseconds k_CaptureJudgeDelay{ 1500 };
}