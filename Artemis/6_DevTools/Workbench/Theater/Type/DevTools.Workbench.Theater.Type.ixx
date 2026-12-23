export module DevTools.Workbench.Theater.Type;

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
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

    // The length of the text fields of the measurement of the test of performance.
    inline constexpr std::size_t k_MeasureTextSize{ 64 };

    // What the panel asks of a measurement of the test of performance (GR0 R0), as typed: the ghost counts (ParseGhostCounts), the word written with its marks,
    // and the seconds each step settles and is measured. Not saved.
    struct TheaterMeasureInput
    {
        std::array<char, k_MeasureTextSize> Ghosts{ "512 1024 2048 4096" };
        std::array<char, k_MeasureTextSize> Label{};
        float SettleSeconds{ 3.0f };
        float HoldSeconds{ 8.0f };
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
        DrawGhosts,
        // End the Play: the match its runs were loaded on ended (DA0435).
        Stop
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
        // The seconds since MCC took the last launch of this Play (it pressed START), with no match started since. Empty when it launched nothing.
        std::optional<double> SecondsSinceStart{};
        DevTools::Viewer::Theater::Type::TheaterLoadState Runs{ DevTools::Viewer::Theater::Type::TheaterLoadState::Empty };
        // The runs of this Play were asked for.
        bool IsRunsAsked{ false };
        // The ghosts are drawn as objects of the engine.
        bool IsDrawingGhosts{ false };
        // The match the runs of this Play were asked on was destroyed: the game left it for the menus of MCC.
        bool IsMatchEnded{ false };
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
        // The last launch this Play asked for (MatchConfigService::RequestLaunch), so it withdraws only its own. Empty before the first one.
        std::optional<std::chrono::steady_clock::time_point> LaunchRequest{};
        // The last frame that launch was still waiting for MCC to take it: START was pressed right after.
        std::chrono::steady_clock::time_point LastLaunchPending{};
        bool IsRunsAsked{ false };
        // The engine start the runs were asked on (MatchCycleStore::GetEngineStarts), 0 before. The Play ends when that match is destroyed.
        std::uint64_t MatchStart{ 0 };
        // The Play launched its match with the bot the templates are taken from (DA0436): only that bot is hidden.
        bool IsBotLaunched{ false };
        // The recorded configuration the match is launched with, chosen at Play (ChooseMapConfig). Empty: the match the user started.
        std::string Config{};
        // The decision of the last frame, for the panel.
        TheaterDecision Decision{};
    };

    // What decides whether a Play starts by itself when a match starts (Start when game engine starts, DA0435).
    struct TheaterAutoStartFacts
    {
        // The option Start when game engine starts is on.
        bool IsOptionOn{ false };
        // A training of the runs folder is chosen.
        bool HasTraining{ false };
        bool IsPlayRequested{ false };
        bool IsMatchRunning{ false };
        // The engine start of the running match, and the last one a Play ended or was stopped on (0 for none): a Play the user stopped does not start again
        // in the same match.
        std::uint64_t EngineStarts{ 0 };
        std::uint64_t HandledStart{ 0 };
        // The map variant of the running match is the one of this engine start (the Viewer took it at a Present after the start).
        bool IsGameMapKnown{ false };
        // The map variant the runs were recorded on (empty for runs recorded without the name) and the one of the running match.
        std::string RunsMapVariant{};
        std::string GameMapVariant{};
    };

    // What decides the hide of the bot of a launch (DA0436): it gives the engine the template of the spartan, then the ghosts are seen without it.
    struct TheaterBotFacts
    {
        // The Play launched its match with the bot, and the ghosts are drawn as objects of the engine.
        bool IsBotLaunched{ false };
        bool IsDrawingGhosts{ false };
        // The ghost objects of the last frame and the bipeds among them without a template in this match (EntryInjectionStatus).
        std::uint32_t GhostObjects{ 0 };
        std::uint32_t BipedsWithoutTemplate{ 0 };
        // The biped of the bot, alive or a corpse, or k_NoHandle.
        std::uint32_t BotBiped{ k_NoHandle };
        // A draw capture is between its frames A and C: the hide of the engine is its own until it ends.
        bool IsCaptureBusy{ false };
        // The hide asked of the engine now (PuppetRequestStore::GetHideRequest), and the last one the theater asked.
        Engine::Base::Puppet::Type::ObjectHide Request{};
        Engine::Base::Puppet::Type::ObjectHide Own{};
    };

    // The map saved for a training that launches nothing: the match the user started. A configuration is a file name, which cannot hold < or >, so no
    // configuration has this name.
    inline constexpr std::string_view k_RunningMatchConfig{ "<running>" };

    // Launches of the match that may fail before the tab gives up.
    inline constexpr std::uint32_t k_MaxLaunchTries{ 2 };

    // How long a launch has to start its match once START is pressed before it counts as refused (START may refuse with a dialog of its own). The lobby
    // stays open while it counts down, and the match started 9 s after START in the logs.
    inline constexpr double k_StartWaitSeconds{ 20.0 };
}