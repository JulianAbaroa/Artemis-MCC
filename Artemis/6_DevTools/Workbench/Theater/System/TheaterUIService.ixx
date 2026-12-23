export module DevTools.Workbench.Theater.System;

import Common.Log.System;
import Services.Settings.State;
import Engine.Base.MatchSetup.System;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Engine.Match.State;
import Engine.Match.System;
import Engine.Render.DrawCapture.State;
import Bridge.Codec.Tick.State;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Workbench.Theater.Type;
import DevTools.Workbench.Theater.State;
import std;

export namespace DevTools::Workbench::Theater::System
{
    // The Theater tab of the launcher (Teatro v2): pick a training of the runs folder and the recorded configuration of its map (by default the one its runs
    // were recorded on), then Play leaves the match that runs, launches the one of the training with a bot, loads the runs and draws one ghost per run as
    // objects of the engine (EntryInjectionStore). The bot is a live object of each model a spartan ghost needs, so the engine can take its datum the first
    // time (later matches take the datums saved on disk). The controls of the player (pause, loop, real time, speed, time) and the runs follow. The Play
    // ends by itself when its match ends, and with Start when game engine starts every match on the map of the runs plays them by itself (DA0435). The bot of a
    // launch is hidden once the ghost bipeds have a template (DA0436).
    // note: Render thread. It only writes requests to the stores of the engine and the Viewer, as the panels of the Simulation and Viewer tabs do.
    class TheaterUIService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using MatchSetupService = Engine::Base::MatchSetup::System::MatchSetupService;
        using MatchConfigStore = Engine::Match::State::MatchConfigStore;
        using MatchCycleStore = Engine::Match::State::MatchCycleStore;
        using MatchConfigService = Engine::Match::System::MatchConfigService;
        using EntryInjectionStore = Engine::Render::DrawCapture::State::EntryInjectionStore;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using ObjectHide = Engine::Base::Puppet::Type::ObjectHide;
        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using TickStore = Bridge::Codec::Tick::State::TickStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using RunsMap = DevTools::Viewer::Theater::Type::RunsMap;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;
        using TheaterPlay = DevTools::Workbench::Theater::Type::TheaterPlay;
        using TheaterTraining = DevTools::Workbench::Theater::Type::TheaterTraining;
        using TheaterUIStore = DevTools::Workbench::Theater::State::TheaterUIStore;

    public:
        TheaterUIService(Log& log, const SettingsStore& settingsStore, MatchConfigStore& matchConfigStore, MatchConfigService& matchConfigService,
            MatchCycleStore& matchCycleStore, MatchSetupService& matchSetupService, EntryInjectionStore& entryInjectionStore, const DirectorStore& directorStore,
            TheaterStore& theaterStore, TheaterUIStore& theaterUIStore, const TickStore& tickStore, PuppetRequestStore& puppetRequestStore,
            const DrawCaptureStore& drawCaptureStore);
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

        // The last hide the theater asked for the bot of its launch (DecideBotHide), so it only replaces its own.
        ObjectHide m_BotHide{};

        // Draws the runs folder, the training, the configuration of its map and the filter of the runs.
        auto DrawTraining() -> void;

        // Draws Play or Stop, where the Play is and why it stopped.
        auto DrawPlay() -> void;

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

        // Withdraws the launch of a Play if MCC did not take it yet. The launches of the bench and of the Simulation tab are left alone.
        auto WithdrawLaunch(const TheaterPlay& play) -> void;

        // Hides the bot of the launch of a Play once the ghost bipeds have a template, and shows it again when one lacks it or the Play ends (DA0436).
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
        auto LoadRuns() -> void;
    };
}