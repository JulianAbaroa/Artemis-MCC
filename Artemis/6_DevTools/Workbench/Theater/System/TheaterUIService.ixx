export module DevTools.Workbench.Theater.System;

import Common.Log.System;
import Services.Observed.State;
import Services.Settings.State;
import Engine.Base.Memory.System;
import Engine.Base.Puppet.System;
import Engine.Base.MatchSetup.System;
import Engine.Match.State;
import Engine.Match.System;
import Engine.Render.DrawCapture.State;
import Blam.MapModel.Tag.System;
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
    // were recorded on), then Play leaves the match
    // that runs, launches the one of the training with a bot, loads the runs, captures the recipe from the bot and the flag pole, hides the bot and draws
    // one ghost per run. While the ghosts play, each class of object the runs draw and the recipe lacks is captured from a live object of it in view
    // (Diseno/28 sec. 2). The controls of the player (pause, loop, real time, speed, time) and the runs follow.
    // note: Render thread. It only writes requests to the stores of the engine and the Viewer, as the panels of the Simulation and Viewer tabs do.
    class TheaterUIService
    {
    private:
        using Log = Common::Log::System::Log;
        using ObservedPlayerStore = Services::Observed::State::ObservedPlayerStore;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using RenderProbeService = Engine::Base::Puppet::System::RenderProbeService;
        using MatchSetupService = Engine::Base::MatchSetup::System::MatchSetupService;
        using MatchConfigStore = Engine::Match::State::MatchConfigStore;
        using MatchCycleStore = Engine::Match::State::MatchCycleStore;
        using MatchConfigService = Engine::Match::System::MatchConfigService;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawRecipeStore = Engine::Render::DrawCapture::State::DrawRecipeStore;
        using TagResolverService = Blam::MapModel::Tag::System::TagResolverService;
        using TickStore = Bridge::Codec::Tick::State::TickStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;
        using TheaterPlay = DevTools::Workbench::Theater::Type::TheaterPlay;
        using TheaterTraining = DevTools::Workbench::Theater::Type::TheaterTraining;
        using TheaterUIStore = DevTools::Workbench::Theater::State::TheaterUIStore;

    public:
        TheaterUIService(Log& log, const ObservedPlayerStore& observedStore, const SettingsStore& settingsStore, TickStore& tickStore, MatchConfigStore& matchConfigStore,
            MatchConfigService& matchConfigService, MatchCycleStore& matchCycleStore, MatchSetupService& matchSetupService, DrawCaptureStore& drawCaptureStore,
            DrawRecipeStore& drawRecipeStore, GameCameraService& gameCameraService, RenderProbeService& renderProbeService, const TagResolverService& tagResolverService,
            const DirectorStore& directorStore, TheaterStore& theaterStore, TheaterUIStore& theaterUIStore);
        ~TheaterUIService() = default;

        TheaterUIService(const TheaterUIService&) = delete;
        auto operator=(const TheaterUIService&) -> TheaterUIService& = delete;

        // Takes the next step of a Play. Called every frame, with the launcher open or not, so a Play goes on with the menu closed.
        auto Update() -> void;

        // Draws the content of the tab.
        auto Draw() -> void;

    private:
        Log& m_Log;
        const ObservedPlayerStore& m_ObservedStore;
        const SettingsStore& m_SettingsStore;
        TickStore& m_TickStore;
        MatchConfigStore& m_MatchConfigStore;
        MatchConfigService& m_MatchConfigService;
        MatchCycleStore& m_MatchCycleStore;
        MatchSetupService& m_MatchSetupService;
        DrawCaptureStore& m_DrawCaptureStore;
        DrawRecipeStore& m_DrawRecipeStore;
        GameCameraService& m_GameCameraService;
        RenderProbeService& m_RenderProbeService;
        const TagResolverService& m_TagResolverService;
        const DirectorStore& m_DirectorStore;
        TheaterStore& m_TheaterStore;
        TheaterUIStore& m_TheaterUIStore;

        // Draws the runs folder, the training, the configuration of its map and the filter of the runs.
        auto DrawTraining() -> void;

        // Draws Play or Stop, where the Play is and why it stopped.
        auto DrawPlay() -> void;

        // Draws the controls of the player and the runs, once they are loaded.
        auto DrawPlayback() -> void;

        // Draws the classes of object of the runs: in the recipe, missing (with the captures that added nothing) or given up.
        auto DrawClasses(const TheaterPlay& play) -> void;

        // Starts a Play: forgets the runs and the emission of the last one, so the runs are read again on the map of the training.
        auto Play() -> void;

        // Ends a Play: unloads the runs, stops the emission and lets the bot be seen again. The recipe stays for the next Play.
        auto Stop() -> void;

        // Leaves a failure: the launches and the captures are counted again from 0.
        auto Retry() -> void;

        // Launches the match of the training with one bot to capture the recipe from.
        // return: False when the configuration cannot be read.
        auto Launch(TheaterPlay& play, const std::string& config) -> bool;

        // return: The map variant the runs of a training were recorded on, read from its index and the .gpose files the first time and kept until the trainings
        // are listed again. Empty for runs recorded without the name.
        // note: Reads the table of every .gpose file of the poses folder on the first call for a training: once when it is chosen, never every frame.
        auto FindRunsMapVariant(const TheaterTraining& training) -> std::string;

        // Asks for the runs of the training, filtered by the map variant of the game.
        auto LoadRuns() -> void;

        // Reads the tag name of each class of the runs not named yet this Play, from the tag table of the map that runs.
        // note: Once per class and Play: the resolver logs a warning for a handle it does not know.
        auto NameClasses(TheaterPlay& play, std::span<const DevTools::Viewer::Theater::Type::TheaterClass> classes) -> void;

        // return: The live objects of the tick (bipeds, vehicles, weapons, equipment) whose class is missing, with their class read from the engine.
        // note: Reads the definition tag of each such object from its datum: called at most every k_ClassScanDelay, never every frame.
        auto ListClassObjects(std::span<const std::uint32_t> missing) -> std::vector<DevTools::Workbench::Theater::Type::TheaterClassObject>;
    };
}