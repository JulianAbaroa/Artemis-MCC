export module DevTools.Workbench.Theater.Type;

import Common.Engine.Type;
import Engine.Base.MapVariant.Type;
import Engine.Base.Preset.Type;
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
        // Change of map in the match that runs (DA0544): the runs of the old map are let go, the map is asked of the engine, the round ends, and the round
        // of the new map is waited for.
        ReleasingRuns,
        RequestingMap,
        EndingRound,
        WaitingForMap,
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
        Stop,
        // Change of map (DA0544): let the runs go, take back a request of the theater that is still waiting, ask for the map, end the round once, and go on
        // with the runs of the map.
        ReleaseRuns,
        WithdrawMap,
        RequestMap,
        EndRound,
        FinishMap
    };

    // Why the Theater tab stopped.
    enum class TheaterFailure : std::uint8_t
    {
        None,
        Launch,
        Runs,
        // Change of map (DA0544): ending the round would end the match, a client or the bench rules the match, the setup of another one waits, the engine refused
        // the map, another setup took the place of the request, or the round of the map did not come in time.
        MapRound,
        MapRuled,
        MapBusy,
        MapRejected,
        MapReplaced,
        MapTimeout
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
        // The round that runs is of the active map (IsRoundOfMap). False from the frame the theater changed the map to the round built with it.
        bool IsMapReady{ true };
    };

    struct TheaterDecision
    {
        TheaterAction Action{ TheaterAction::None };
        TheaterStep Step{ TheaterStep::Idle };
        TheaterFailure Failure{ TheaterFailure::None };

        friend auto operator==(const TheaterDecision&, const TheaterDecision&) -> bool = default;
    };

    // The round of the running match, as the last tick gives it (DA0544).
    struct TheaterRound
    {
        std::int16_t Index{ 0 };
        bool IsInPlay{ false };
        bool IsMatchInGame{ false };
        // As stored in the game variant, 0 for none.
        std::uint8_t RoundLimit{ 0 };
        std::uint8_t RoundsToWin{ 0 };
    };

    // What became of the last map the theater asked of the engine. Replaced: the engine only has the result of a newer request, or none.
    enum class TheaterMapRequest : std::uint8_t
    {
        None,
        Pending,
        Applied,
        Rejected,
        Replaced
    };

    // What decides the next step of a change of map (DA0544).
    struct TheaterMapFacts
    {
        // Why the change stopped before. It stays stopped until the user asks again.
        TheaterFailure Failure{ TheaterFailure::None };
        // The runs were asked to be let go since the change began, and how the load is.
        bool IsReleaseAsked{ false };
        DevTools::Viewer::Theater::Type::TheaterLoadState Runs{ DevTools::Viewer::Theater::Type::TheaterLoadState::Empty };
        // The last request of the theater, and whether it was for the map wanted now (the user may choose another one meanwhile).
        TheaterMapRequest Request{ TheaterMapRequest::None };
        bool IsRequestOfMap{ false };
        // The active map of the engine is the wanted one.
        bool IsMapActive{ false };
        // The round the theater last changed the map in (MatchSetupResult::Round). Empty when it changed none in this match.
        std::optional<std::int16_t> MapRound{};
        // MapRound already counts the active map. False for the frame between the engine applying it and the theater noting it.
        bool IsMapNoted{ true };
        // Empty while no tick has a match.
        std::optional<TheaterRound> Round{};
        // The round the theater asked to end, so each one is asked once.
        std::optional<std::int16_t> EndedRound{};
        // A client owns the instance or a bench scenario runs: the theater asks nothing of the match.
        bool IsRuled{ false };
        // A setup another one asked for waits for the end of the round.
        bool IsOthersPending{ false };
        // The time of the game since the last step of the change that counts (the ticks that advanced, so a pause does not count).
        double WaitSeconds{ 0.0 };
    };

    // A change of map under way (DA0544).
    struct TheaterMapChange
    {
        // The map wanted now, and the one of the last request with its number (0 for none).
        std::string Map{};
        std::string AskedMap{};
        std::uint64_t Sequence{ 0 };
        bool IsReleaseAsked{ false };
        std::optional<std::int16_t> EndedRound{};
        // The last game tick seen, when it advanced, and the time of the game waited.
        std::optional<std::uint32_t> LastTick{};
        std::chrono::steady_clock::time_point LastAdvance{};
        double WaitSeconds{ 0.0 };
        TheaterFailure Failure{ TheaterFailure::None };
        // The reason of the engine for a map it refused.
        std::string Reason{};
    };

    // The maps the theater put in the engine in a match (DA0544). It outlives the Play, which Stop forgets.
    struct TheaterMapNote
    {
        // The engine start of the match, 0 for no note. It is destroyed once the destroys reach it.
        std::uint64_t MatchStart{ 0 };
        // The last map asked for, with the number of its request, and the one before while it is still the active one.
        std::shared_ptr<const Engine::Base::MapVariant::Type::ActiveMapVariant> Last{};
        std::shared_ptr<const Engine::Base::MapVariant::Type::ActiveMapVariant> Previous{};
        std::uint64_t Sequence{ 0 };
        // The round the active map was put in, and whether the last request already gave it.
        std::optional<std::int16_t> Round{};
        bool IsLastApplied{ false };
    };

    // What decides the clean-up of the map the theater put in the engine (DA0544), which every later start would write again.
    struct TheaterMapNoteFacts
    {
        // The theater asked for a map in a match, and that match was destroyed.
        bool HasNote{ false };
        bool IsMatchEnded{ false };
        // The active map is the very one the theater asked for, and its request still waits.
        bool IsOwnActive{ false };
        bool IsOwnPending{ false };
        // A change of the theater still wants the request.
        bool IsChanging{ false };
    };

    struct TheaterMapCleanup
    {
        bool IsWithdraw{ false };
        bool IsRelease{ false };
        bool IsForget{ false };

        friend auto operator==(const TheaterMapCleanup&, const TheaterMapCleanup&) -> bool = default;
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
        // Since when the film waits for the number of the map of the match, which comes with its first ticks. Empty while it is known or no match runs.
        std::optional<std::chrono::steady_clock::time_point> MapNumberWait{};
        // The engine start the runs were asked on (MatchCycleStore::GetEngineStarts), 0 before. The Play ends when that match is destroyed.
        std::uint64_t MatchStart{ 0 };
        // The Play launched its match with the bot the templates are taken from (DA0436): only that bot is hidden.
        bool IsBotLaunched{ false };
        // Its last launch was one with Elites (ShouldLaunchElites).
        bool IsElites{ false };
        // The recorded configuration the match is launched with, chosen at Play (ChooseMapConfig). Empty: the match the user started.
        std::string Config{};
        // The map the runs are loaded for after a change of map. Empty: the one of the game.
        std::string Map{};
        // The change of map under way, or the one that failed.
        std::optional<TheaterMapChange> Change{};
        // The match left to launch the one of another map (the engine starts then): it is never taken for the new one.
        std::uint64_t LeftStart{ 0 };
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

    // The match a Play launched, from the launch until it starts, also after Stop (BOT7 4).
    struct TheaterLaunchWait
    {
        // The engine starts there were at the launch.
        std::uint64_t EngineStarts{ 0 };
        // The last time the launch was seen waiting for MCC to take it.
        std::chrono::steady_clock::time_point LastPending{};
    };

    // What became of the match of a launch.
    enum class TheaterLaunchState : std::uint8_t
    {
        Waiting,
        Started,
        // It did not start in k_StartWaitSeconds, so the next match is not taken for it.
        Expired
    };

    // What decides whether the local player is kept out of a match of the theater (BOT7 4).
    struct TheaterLocalFacts
    {
        // The option Keep my player out.
        bool IsOptionOn{ false };
        // A Play launched a match that did not start yet: he must be out from its first spawn.
        bool IsLaunchAwaited{ false };
        // The engine start of the last match a Play launched, 0 for none.
        std::uint64_t LaunchedStart{ 0 };
        // The engine start of the running match, 0 when none runs.
        std::uint64_t RunningStart{ 0 };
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
        // On a film, whether the model of the bot itself has a template, which is all a bot can give: the film may have bipeds of another model. Empty for a training.
        std::optional<bool> IsBotTemplateReady{};
        // The biped of the bot, alive or a corpse, or k_NoHandle.
        std::uint32_t BotBiped{ k_NoHandle };
        // A draw capture is between its frames A and C: the hide of the engine is its own until it ends.
        bool IsCaptureBusy{ false };
        // The hide asked of the engine now (PuppetRequestStore::GetHideRequest), and the last one the theater asked.
        Engine::Base::Puppet::Type::ObjectHide Request{};
        Engine::Base::Puppet::Type::ObjectHide Own{};
    };

    // What decides whether a film is launched with every player an Elite (BOT7 2): the bot gives the template of its own model, and the models of the players of a film
    // are Spartans and Elites.
    struct TheaterEliteFacts
    {
        bool IsFilm{ false };
        // The game variant of the configuration can be given a species.
        bool IsMegalo{ false };
        // This configuration was launched with Elites since the game was opened: once is enough, whatever came of it.
        bool IsTried{ false };
        // A Play on this configuration had a biped nothing could be drawn of, with the template of its bot taken.
        bool IsBipedMissing{ false };
        // The datums saved on disk have one of a Spartan and one of an Elite, of any map.
        bool HasSpartan{ false };
        bool HasElite{ false };
    };

    // The launch with Elites whose preset is not taken back yet: the number of its request, its configuration, and the preset the engine held before.
    struct TheaterEliteNote
    {
        std::uint64_t Sequence{ 0 };
        std::string Config{};
        Engine::Base::Preset::Type::PresetPick Previous{};
    };

    // The name of the preset of a launch with Elites. The compiler of presets writes no capital letters, so no preset of the user has it.
    inline constexpr std::string_view k_ElitesPreset{ "Theater Elites" };

    // The map saved for a training that launches nothing: the match the user started. A configuration is a file name, which cannot hold < or >, so no
    // configuration has this name.
    inline constexpr std::string_view k_RunningMatchConfig{ "<running>" };

    // Launches of the match that may fail before the tab gives up.
    inline constexpr std::uint32_t k_MaxLaunchTries{ 2 };

    // How long a launch has to start its match once START is pressed before it counts as refused (START may refuse with a dialog of its own). The lobby
    // stays open while it counts down, and the match started 9 s after START in the logs.
    inline constexpr double k_StartWaitSeconds{ 20.0 };

    // How long the game may run in a step of a change of map before it counts as failed (DA0544). A round starts about 16 s after the last one ended.
    inline constexpr double k_MapWaitSeconds{ 40.0 };

    // How long the game runs before a round still in play since the map changed is taken for a round of its own, not for a tick of before the break.
    inline constexpr double k_MapSettleSeconds{ 5.0 };
}