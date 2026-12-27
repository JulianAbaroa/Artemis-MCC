export module DevTools.Workbench.Bench.Type;

import Common.Engine.Type;
import Common.Math.Type;
import Control.Action.Type;
import Control.Client.Type;
import Services.Telemetry.Type;
import Engine.Base.MatchSetup.Type;
import Bridge.Transport.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Workbench.Simulation.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Control::Action::Type::ClientRequests;
    using Control::Client::Type::AgentInput;
    using Services::Telemetry::Type::PerfSnapshot;
    using Bridge::Transport::Type::BridgeCounters;
    using Bridge::Codec::Tick::Type::Tick;
    using DevTools::Workbench::Simulation::Type::LocalPlayerAction;
    using Engine::Base::MatchSetup::Type::MatchSetupOutcome;
    using Engine::Base::MatchSetup::Type::Roster;

    using Common::Engine::Type::k_MaxTeams;
    using Common::Engine::Type::k_NoHandle;
}

export namespace DevTools::Workbench::Bench::Type
{
    // File next to the DLL that turns the bench on. Its text is the exchange folder of the game watcher (DA0129).
    inline constexpr std::string_view k_BenchFileName{ "artemis_bench.txt" };

    // Check of a match, from the closed catalog of the bench (DA0130): a name and its arguments.
    struct BenchCheck
    {
        std::string Name{};
        std::vector<std::string> Arguments{};
    };

    // Players an action or a request of the bench applies to.
    enum class BenchPlayers
    {
        All,
        // Players without a local index: the bots of Artemis.
        Bots,
        // Local users of the split-screen.
        Locals,
    };

    // Test mode of the simulation tab played by some players during a window of ticks (DA0109, DA0119).
    struct BenchAction
    {
        BenchPlayers Players{ BenchPlayers::All };
        LocalPlayerAction Mode{ LocalPlayerAction::Engine };
        // Ticks of the match, from 1. ToTick 0 = until the end.
        std::uint64_t FromTick{ 0 };
        std::uint64_t ToTick{ 0 };
    };

    // AgentInput the bench gives some players during a window of ticks (VW.9c.3 C, DA0362): the same input every WindowTicks ticks, each delivery a new
    // window for the client of Artemis. The bench samples the ticks, so a delivery waits for the next sample after it is due and the ticks between
    // samples repeat the held controls and the move axes without a press or a look.
    struct BenchInput
    {
        BenchPlayers Players{ BenchPlayers::All };
        // Ticks of the match, from 1. ToTick 0 = until the end.
        std::uint64_t FromTick{ 0 };
        std::uint64_t ToTick{ 0 };
        std::uint32_t WindowTicks{ 4 };
        AgentInput Input{};
        // Radians per tick and per axis the look may ask, 0 = no limit.
        float TurnLimit{ 0.0f };
    };

    // Client request (next weapon, grenade or zoom level, DA0120) sent once to some players at a tick of the match.
    struct BenchRequest
    {
        BenchPlayers Players{ BenchPlayers::All };
        ClientRequests Requests{};
        std::uint64_t AtTick{ 0 };
    };

    // Bytes of game memory written to a CSV whenever they change. Development tool for hypotheses of the reverse (DA0072).
    struct BenchProbe
    {
        std::string Name{};
        // haloreach, mcc or abs: the base the first offset is added to.
        std::string Module{};
        // First offset from the base. Each next one: read a pointer at the address, then add it.
        std::vector<std::uintptr_t> Offsets{};
        std::size_t Size{ 4 };
    };

    // A match setup a scenario asks for (DA0286), by names: what a field leaves out stays as the engine holds it.
    struct BenchSetup
    {
        // Gametype preset. Empty text asks for the base values of the gametype (DA0264).
        std::optional<std::string> Preset{};
        // Map variant (name of a recorded config whose map variant is used, Q98, DA0266). Empty text asks for the one of the load.
        std::optional<std::string> MapVariant{};
        std::optional<Roster> Bots{};
    };

    // A .mvar the scenario has the engine decode, once in the lobby (before the launch) or while the match runs (Q106).
    struct BenchDecode
    {
        bool IsLobby{ true };
        std::filesystem::path File{};
        // Config the decoded one is compared with: its map variant block, or its whole file when the decode creates a config. Empty for no
        // comparison.
        std::string CompareConfig{};
        // Empty for a plain decode. Otherwise the decode creates the config Name from the config Template and the map variant (Q106), after
        // moving an older config of that name to _deleted so a scenario can run again.
        std::string Template{};
        std::string Name{};
        // The file is a film, whose map variant is read without the engine (BOT3). It always creates a config, with or without the movable objects.
        bool IsFilm{ false };
        bool IsWithoutMovable{ true };
    };

    // One match of a scenario: what to launch, who plays, how fast, when to stop and what to check at the end.
    struct BenchMatch
    {
        std::string Name{};
        // Recorded match config transplanted at the start (DA0123).
        std::string Config{};
        // Local users of the split-screen, the primary one included. Empty leaves the count as it is.
        std::optional<std::size_t> Locals{};
        // The setup of the load (DA0286): preset and map variant written into the start and the bots added at the first tick, one request
        // made before the launch. A match with no roster has no bots: the one of the previous match is cleared (DA0284).
        BenchSetup SetupAtLoad{};
        // A setup per next round, each one requested while the round before it runs and applied at the end of that round.
        std::vector<BenchSetup> RoundSetups{};
        std::vector<BenchDecode> Decodes{};
        // Engine speed during the match. Empty leaves it as it is, 0 = the engine speed.
        std::optional<float> TimeScale{};
        // Limits after which the bench sends Leave (DA0131). 0 = none: the gametype ends the match.
        std::uint64_t MaxTicks{ 0 };
        double MaxSeconds{ 0.0 };
        std::vector<BenchCheck> Checks{};
        std::vector<BenchAction> Actions{};
        std::vector<BenchInput> Inputs{};
        std::vector<BenchRequest> Requests{};
        std::vector<BenchProbe> Probes{};
        // Records the .tdump of the match with the TickDump, and the .sdump too when IsTickDumpFull (the storage folder of the TickDump tool).
        bool IsTickDump{ false };
        bool IsTickDumpFull{ false };
        // Writes every event of the match to a CSV in the events folder of the bench (DA0104, A14).
        bool IsEvents{ false };
        // Raises the every-tick demand for the whole match (Q101). Off lets a client run the sparse mode during it: the bench then
        // sees only the ticks of the decisions, which its 5 Hz checks and probes do not notice. Off cannot go with tickdump or events.
        bool IsEveryTick{ true };
        // Sequence of the shot library of the map that the director of the Viewer plays from the load of the match (VW.16). Empty asks for nothing.
        std::string Director{};
        // Keeps the first local player out of the match (Q128): the spawn hook refuses his biped for this match only. The Viewer option is not touched.
        bool IsLocalStayingOut{ false };
        // Turns the pose recorder off for this match only (DA0426, the speed measurements): the Workbench option is not touched.
        bool IsPosesOff{ false };
        // Turns the match recorder on or off for this match only (BOT1). Nothing leaves it to the Workbench options.
        std::optional<bool> IsMatchData{};
        // Announcer volume of this match in whole percent, 0 to 100 (RE.1). Nothing leaves the volume of the Viewer option.
        std::optional<std::uint32_t> AnnouncerPercent{};
    };

    // List of matches the bench plays in order (H3). The same list is a rotation or a list of tests (DA0130).
    struct BenchScenario
    {
        std::string Id{};
        std::string Name{};
        // Speed of the films of the theater from now on, 0 = the one of the theater (BOT4). It stays after the scenario. Empty leaves it as it is.
        std::optional<float> FilmSpeed{};
        // May be empty only with a FilmSpeed.
        std::vector<BenchMatch> Matches{};
    };

    // Step of the current match.
    enum class BenchPhase
    {
        // No match running: the next one starts on the next update.
        Idle,
        // Launch requested, waiting for the engine start (the request waits for the lobby).
        Launching,
        // Engine started, waiting for the first tick.
        Loading,
        // Ticks arriving.
        Running,
        // Leave sent, waiting for the engine to be destroyed.
        Leaving,
    };

    // Result of one check.
    struct BenchCheckResult
    {
        std::string Name{};
        bool IsOk{ false };
        std::string Detail{};
    };

    // What happened in one match.
    struct BenchMatchReport
    {
        std::size_t Index{ 0 };
        std::string Name{};
        std::string Config{};
        // pending, running, ok, fail.
        std::string Result{ "pending" };
        // How the match ended: gametype, limit, run-timeout, launch-timeout, load-timeout, leave-timeout, destroyed-while-loading, no-config, no-preset.
        std::string End{};
        std::uint64_t Ticks{ 0 };
        double LaunchSeconds{ 0.0 };
        double LoadSeconds{ 0.0 };
        double RunSeconds{ 0.0 };
        std::vector<BenchCheckResult> Checks{};
        // WARNING and ERROR lines of the log during the match.
        std::vector<std::string> Log{};
        // Files written during the match (probes, TickDump), as name and path.
        std::vector<std::pair<std::string, std::string>> Files{};
        // The "perf" JSON object of the report: where the wall clock of the run went. Empty when the match ran no sweeps.
        std::string Perf{};
    };

    // One round start the bench saw (the roster_ok and setup_ok checks): what the setups asked for up to that round and what the engine
    // held, with the result of the last request.
    struct BenchSetupRow
    {
        std::int16_t Round{ 0 };

        // What the requests asked for up to this round, each field only if some request set it.
        std::optional<std::string> ExpectedPreset{};
        std::optional<std::string> ExpectedMap{};
        std::optional<std::array<std::size_t, k_MaxTeams>> ExpectedBots{};

        // The names the engine holds, and the bots per team of the Tick (the players without a local index).
        std::string SeenPreset{};
        std::string SeenMap{};
        std::array<std::size_t, k_MaxTeams> SeenBots{};
        // Bots seen on a team that is not 0 to k_MaxTeams - 1.
        std::size_t SeenElsewhere{ 0 };

        // Whether any request was made up to this round, and what became of the last one.
        bool IsRequested{ false };
        MatchSetupOutcome Outcome{ MatchSetupOutcome::None };
        std::string Reason{};

        auto IsBotsOk() const -> bool
        {
            return (!ExpectedBots || *ExpectedBots == SeenBots) && SeenElsewhere == 0;
        }

        auto IsOk() const -> bool
        {
            const bool isApplied{ Outcome == MatchSetupOutcome::AtLoad || Outcome == MatchSetupOutcome::Applied };

            return this->IsBotsOk() && (!ExpectedPreset || *ExpectedPreset == SeenPreset) && (!ExpectedMap || *ExpectedMap == SeenMap) &&
                (!IsRequested || (isApplied && Reason.empty()));
        }
    };

    // What the bench remembers of a player from the first sampled tick where it was alive, for the checks.
    struct BenchPlayerSample
    {
        Vec3 Position{};
        std::uint32_t Weapon{ k_NoHandle };
        // Largest distance from Position on a sampled tick while alive: a player walking in circles still counts as moved.
        float FarthestDistance{ 0.0f };
    };

    // Output of one probe during a match.
    struct BenchProbeState
    {
        std::filesystem::path File{};
        std::vector<std::byte> Last{};
        bool IsReadable{ false };
        std::size_t Rows{ 0 };
    };

    // The AgentInput the bench gave a player: which input of the match and the tick of the last delivery.
    struct BenchAppliedInput
    {
        std::size_t Index{ 0 };
        std::uint64_t DeliveredTick{ 0 };
    };

    // How the last finished scenario ended, for the status line of the panel.
    struct BenchLastResult
    {
        std::string Scenario{};
        bool IsOk{ false };
        // Local time of the end as HH:MM.
        std::string Time{};
    };

    // Progress of the running scenario.
    // note: Bench thread only.
    struct BenchRun
    {
        std::optional<BenchScenario> Scenario{};
        std::vector<BenchMatchReport> Reports{};
        std::size_t MatchIndex{ 0 };
        BenchPhase Phase{ BenchPhase::Idle };
        std::chrono::steady_clock::time_point ScenarioStart{};
        std::chrono::steady_clock::time_point PhaseStart{};
        // Last time the launch was requested for the current match.
        std::chrono::steady_clock::time_point LaunchRequest{};
        // Engine counters when the match began.
        std::uint64_t EngineStarts{ 0 };
        std::uint64_t EngineDestroys{ 0 };
        // Generation of the last tick seen before the start, of the first tick of the match and of the last one.
        std::uint64_t GenerationBefore{ 0 };
        std::uint64_t FirstGeneration{ 0 };
        std::uint64_t LastGeneration{ 0 };
        // Last tick of the match, for the checks.
        std::shared_ptr<const Tick> LastTick{};
        // Log sequence when the match began.
        std::uint64_t LogSequence{ 0 };
        // Telemetry and Lockstep counters when the run began, empty once the perf of the match was closed.
        std::optional<PerfSnapshot> PerfStart{};
        BridgeCounters LockstepStart{};
        // Players seen alive, by handle, and whether any of them held the objective on a sampled tick.
        std::unordered_map<std::uint32_t, BenchPlayerSample> FirstSamples{};
        bool IsObjectiveSeen{ false };
        // Test mode each player plays because of the bench, by player handle (a new player at an index has another handle), and the
        // requests already sent.
        std::unordered_map<std::uint32_t, LocalPlayerAction> AppliedModes{};
        // AgentInput each player plays because of the bench, by player handle.
        std::unordered_map<std::uint32_t, BenchAppliedInput> AppliedInputs{};
        std::vector<bool> SentRequests{};
        // Rounds of the setup checks: the last round seen in play, the round setups requested so far and the rows.
        std::int16_t LastRound{ -1 };
        std::size_t SetupsRequested{ 0 };
        std::vector<BenchSetupRow> SetupRows{};
        std::vector<BenchProbeState> Probes{};
        // Decodes of the match already reported, the ticket and the start of the one waiting for the hook.
        std::vector<bool> DecodesDone{};
        std::uint64_t DecodeTicket{ 0 };
        std::chrono::steady_clock::time_point DecodeStart{};
        bool IsDecodeStarted{ false };
        // CSV of the events of the match, and the sequence of the last event written to it.
        std::filesystem::path EventsFile{};
        std::uint32_t EventCursor{ 0 };
        bool IsTickDumpNoted{ false };
        std::chrono::steady_clock::time_point LastStateWrite{};
        // Last look at the skip request while the match ran.
        std::chrono::steady_clock::time_point LastSkipCheck{};
        // Last look at the cancel request, in any phase.
        std::chrono::steady_clock::time_point LastCancelCheck{};
        // Last look at the request to open the lobby, with a scenario or without one.
        std::chrono::steady_clock::time_point LastLobbyCheck{};
        // The scenario was cancelled: the running match ends as "cancelled" and the ones left are not played.
        bool IsCancelled{ false };
        std::string Message{};
    };
}