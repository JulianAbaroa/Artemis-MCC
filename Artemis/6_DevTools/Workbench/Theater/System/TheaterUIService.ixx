export module DevTools.Workbench.Theater.System;

import Common.Log.System;
import Services.Settings.State;
import Engine.Base.Lifecycle.State;
import Engine.Base.MapVariant.System;
import Engine.Base.MatchSetup.System;
import Engine.Base.Preset.System;
import Engine.Base.Memory.State;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Engine.Match.State;
import Engine.Match.System;
import Engine.Render.DrawCapture.State;
import Bridge.Transport.System;
import Bridge.Codec.Tick.State;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Workbench.Theater.Type;
import DevTools.Workbench.Theater.State;
import DevTools.Workbench.Bench.State;
import std;

namespace
{
    using DevTools::Viewer::Theater::Type::k_DefaultVideoSeconds;
}

export namespace DevTools::Workbench::Theater::System
{
    // The Theater tab of the launcher (Teatro v2): pick a training of the runs folder and the recorded configuration of its map (by default the one its runs
    // were recorded on), then Play leaves the match that runs, launches the one of the training with a bot, loads the runs and draws one ghost per run as
    // objects of the engine (EntryInjectionStore). The bot is a live object of each model a spartan ghost needs, so the engine can take its datum the first
    // time (later matches take the datums saved on disk). The controls of the player (pause, loop, real time, speed, time) and the runs follow. The Play
    // ends by itself when its match ends, and with Start when game engine starts every match on the map of the runs plays them by itself (DA0435). The bot of a
    // launch is hidden once the ghost bipeds have a template (DA0436). Another map of the runs chosen while it plays changes the map of the match that runs,
    // between two rounds and without the lobby (DA0544).
    // note: Render thread. It only writes requests to the stores of the engine and the Viewer, as the panels of the Simulation and Viewer tabs do.
    class TheaterUIService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using LifecycleStore = Engine::Base::Lifecycle::State::LifecycleStore;
        using MapVariantService = Engine::Base::MapVariant::System::MapVariantService;
        using MatchSetupService = Engine::Base::MatchSetup::System::MatchSetupService;
        using PresetService = Engine::Base::Preset::System::PresetService;
        using LocalSpawnStore = Engine::Base::Memory::State::LocalSpawnStore;
        using MatchConfigStore = Engine::Match::State::MatchConfigStore;
        using MatchCycleStore = Engine::Match::State::MatchCycleStore;
        using MatchConfigService = Engine::Match::System::MatchConfigService;
        using EntryInjectionStore = Engine::Render::DrawCapture::State::EntryInjectionStore;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using ObjectHide = Engine::Base::Puppet::Type::ObjectHide;
        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using BridgeService = Bridge::Transport::System::BridgeService;
        using TickStore = Bridge::Codec::Tick::State::TickStore;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using RunsMap = DevTools::Viewer::Theater::Type::RunsMap;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;
        using TheaterEliteNote = DevTools::Workbench::Theater::Type::TheaterEliteNote;
        using TheaterLaunchWait = DevTools::Workbench::Theater::Type::TheaterLaunchWait;
        using TheaterMapNote = DevTools::Workbench::Theater::Type::TheaterMapNote;
        using TheaterPlay = DevTools::Workbench::Theater::Type::TheaterPlay;
        using TheaterRound = DevTools::Workbench::Theater::Type::TheaterRound;
        using TheaterTraining = DevTools::Workbench::Theater::Type::TheaterTraining;
        using TheaterUIStore = DevTools::Workbench::Theater::State::TheaterUIStore;
        using BenchUIStore = DevTools::Workbench::Bench::State::BenchUIStore;

    public:
        TheaterUIService(Log& log, const SettingsStore& settingsStore, MatchConfigStore& matchConfigStore, MatchConfigService& matchConfigService,
            MatchCycleStore& matchCycleStore, MatchSetupService& matchSetupService, EntryInjectionStore& entryInjectionStore, const DirectorStore& directorStore,
            TheaterStore& theaterStore, TheaterUIStore& theaterUIStore, const TickStore& tickStore, PuppetRequestStore& puppetRequestStore,
            const DrawCaptureStore& drawCaptureStore, LifecycleStore& lifecycleStore, MapVariantService& mapVariantService, const BridgeService& bridgeService,
            const BenchUIStore& benchUIStore, PresetService& presetService, LocalSpawnStore& localSpawnStore,
            CameraStore& cameraStore);
        ~TheaterUIService() = default;

        TheaterUIService(const TheaterUIService&) = delete;
        auto operator=(const TheaterUIService&) -> TheaterUIService& = delete;

        // Takes the next step of a Play, or starts one for a match that started (Start when game engine starts). Called every frame, with the launcher open or
        // not, so a Play goes on with the menu closed.
        auto Update() -> void;

        // Draws the content of the tab.
        auto Draw() -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        MatchConfigStore& m_MatchConfigStore;
        MatchConfigService& m_MatchConfigService;
        MatchCycleStore& m_MatchCycleStore;
        MatchSetupService& m_MatchSetupService;
        EntryInjectionStore& m_EntryInjectionStore;
        const DirectorStore& m_DirectorStore;
        TheaterStore& m_TheaterStore;
        TheaterUIStore& m_TheaterUIStore;
        const TickStore& m_TickStore;
        PuppetRequestStore& m_PuppetRequestStore;
        const DrawCaptureStore& m_DrawCaptureStore;
        LifecycleStore& m_LifecycleStore;
        MapVariantService& m_MapVariantService;
        const BridgeService& m_BridgeService;
        const BenchUIStore& m_BenchUIStore;
        PresetService& m_PresetService;
        LocalSpawnStore& m_LocalSpawnStore;
        CameraStore& m_CameraStore;

        // The last hide the theater asked for the bot of its launch (DecideBotHide), so it only replaces its own.
        ObjectHide m_BotHide{};
        // The definition of the last biped of the bot, for the frames in which it has none.
        std::uint32_t m_BotDefinition{ 0 };

        // The engine start of the last match a Play launched, so another Play in that same match still has its bot (BOT7 4). 0 for none.
        std::uint64_t m_LaunchedStart{ 0 };
        std::optional<TheaterLaunchWait> m_LaunchWait{};
        // Whether the theater kept the local player out of the match that ran in the last frame, and whether it made the Viewer active for it.
        bool m_IsLocalOut{ false };
        bool m_IsViewerActivated{ false };

        // The launch with Elites under way (BOT7 2), and the configurations that had one and the ones that lacked the model of a biped since the game was opened.
        TheaterEliteNote m_EliteNote{};
        std::set<std::string> m_EliteTried{};
        std::set<std::string> m_BipedMissing{};

        // The seconds asked for the video, and when it starts while it waits for the panel to be closed.
        float m_VideoSeconds{ k_DefaultVideoSeconds };
        std::optional<std::chrono::steady_clock::time_point> m_VideoStart{};
        // When the film of the video began to go, and how long it took to its end. In a game slower than the video it takes longer than the length asked.
        std::optional<std::chrono::steady_clock::time_point> m_VideoWent{};
        std::optional<std::chrono::steady_clock::duration> m_VideoTook{};
        // Frame by frame before the video (TheaterControls::VideoRate).
        std::uint32_t m_VideoRateBefore{ 0 };

        // The maps the theater put in the engine in the match that runs, let go once it is destroyed (DecideMapCleanup).
        TheaterMapNote m_MapNote{};

        // Draws the runs folder, the training, the configuration of its map and the filter of the runs.
        auto DrawTraining() -> void;

        // return: The trainings of the runs folder and then the films of this PC, each by the name of its .gmatch.
        auto ListRecordings() const -> std::vector<TheaterTraining>;

        // Draws the map of a film: the recorded configuration it is played on.
        auto DrawFilmMap(const std::string& training, const std::string& mapVariant) -> void;

        // Draws the combo with the recorded configurations of a training.
        auto DrawConfigCombo(const std::string& training) -> void;

        // Draws the combo with the maps of the runs of a training. While a Play runs a choice changes the map of the match (ChangeMap).
        auto DrawRunsMap(const std::string& training, const std::vector<RunsMap>& runsMaps, const std::string& chosen) -> void;

        // Draws Play or Stop, where the Play is and why it stopped.
        auto DrawPlay() -> void;

        // Draws the video of the whole match of a film: how long it lasts, its start and where it is.
        auto DrawVideo() -> void;

        // Puts the switches back as they were before the video, when there is one.
        auto LeaveVideo(DevTools::Viewer::Theater::Type::TheaterControls& controls) const -> void;

        // Lets the film go once the wait before its video is over (k_VideoWait).
        auto StepVideo() -> void;

        // Draws the controls of the player and the runs, once they are loaded.
        auto DrawPlayback() -> void;

        // Starts a Play from the button: the configuration of the training, launched when another match or none runs.
        auto Play() -> void;

        // Starts a Play: forgets the runs of the last one, so the runs are read again on the map of the training.
        // param config: The recorded configuration to launch, empty for the match that runs now.
        auto BeginPlay(std::string config) -> void;

        // Starts a Play on the match that started, when Start when game engine starts asks for it (ShouldStartWithEngine).
        auto StartWithEngine(std::uint64_t engineStarts, bool isMatchRunning) -> void;

        // Ends a Play: unloads the runs, stops drawing the ghosts and withdraws its launch if MCC did not take it yet. The templates and the saved datums stay for the next Play.
        // param handledStart: The engine start Start when game engine starts leaves alone from now on: the match of the Play, or the one that runs.
        auto Stop(std::uint64_t handledStart) -> void;

        // Follows the match of the last launch until it starts, with the Play or after Stop, and then notes it (m_LaunchedStart).
        auto UpdateLaunchWait(std::uint64_t engineStarts) -> void;

        // Makes the Viewer active once the local player is kept out of the match that runs, as he has no camera and the frame would be black. One it made active is not
        // so any more once the match ends.
        auto UpdateViewer(bool isLocalOut, bool isMatchRunning) -> void;

        // Withdraws the launch of a Play if MCC did not take it yet. The launches of the bench and of the Simulation tab are left alone.
        auto WithdrawLaunch(const TheaterPlay& play) -> void;

        // Changes the map of the match that runs to another one of the runs, or the wanted one of a change under way: the last choice wins (DA0544).
        // param map: The name of the map, which is the one of its recorded configuration.
        auto ChangeMap(const std::string& map) -> void;

        // Takes the next step of the change of map of a Play (DecideMapChange).
        auto StepMapChange(TheaterPlay& play) -> void;

        // Asks the engine for the map of the change at the next end of a round, and notes it for the clean-up.
        auto RequestMap(TheaterPlay& play) -> void;

        // Takes back the last map asked for if it still waits, and the end of the round asked with it. The request of another one is left alone.
        auto WithdrawMap() -> void;

        // Notes the round the last map was put in, and lets the map go once its match is destroyed, with or without a Play (DecideMapCleanup).
        auto UpdateMapNote(std::uint64_t engineDestroys) -> void;

        // Takes back the preset of a launch with Elites as soon as its match has it, so no later start does, and its request when the Play ended before.
        auto UpdateElites() -> void;

        // return: Whether the match of that configuration is launched with Elites (ShouldLaunchElites).
        auto IsElitesLaunch(const std::string& config) const -> bool;

        // Leaves the match and launches the one of the map of a change that failed. Only from its button.
        auto LeaveAndLaunch() -> void;

        // return: Whether the last map the theater asked for still waits for the end of a round.
        auto IsMapPending() const -> bool;

        // return: Whether a client owns the instance or a bench scenario runs.
        auto IsMatchRuled() const -> bool;

        // return: The name of the active map variant, else the one of the configuration of the match.
        auto GetMapName() const -> std::string;

        // return: The round of the last tick. Empty when it has no match.
        auto ReadRound() const -> std::optional<TheaterRound>;

        // Hides the bot of the launch of a Play once the ghost bipeds have a template (on a film, once its own model has one, which it asks the engine for), and shows it again when one lacks it or the Play ends (DA0436).
        auto UpdateBotHide(const TheaterPlay& play) -> void;

        // Leaves a failure: the launches are counted again from 0.
        auto Retry() -> void;

        // Launches the match of the training with one bot, a live spartan the templates of the ghosts are taken from.
        // return: False when the configuration cannot be read.
        auto Launch(TheaterPlay& play, const std::string& config) -> bool;

        // return: The map of the runs to play: the one chosen for the training, else the one with the most runs. Empty for runs recorded without the name.
        auto FindRunsMapVariant(const TheaterTraining& training) -> std::string;

        // return: The map variants the runs of a training were recorded on, read from its index the first time and kept until the trainings are listed again.
        // note: Reads the table of every .gpose file of the poses folder too when the index has runs without map: once for a training, never every frame.
        auto FindRunsMaps(const TheaterTraining& training) -> const std::vector<RunsMap>&;

        // Asks for the runs of the training, filtered by the map variant of the game.
        // param map: The map of a change of map: only its runs are loaded, never the ones of another. Empty for the one of the game.
        auto LoadRuns(const std::string& map) -> void;
    };
}