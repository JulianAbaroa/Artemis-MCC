export module DevTools.Viewer.Layer;

import Common.Engine.Type;
import Services.Layer;
import Services.Observed.State;
import Services.Preferences.System;
import Engine.Base.Memory.Type;
import Engine.Render.Type;
import Engine.Render.Window.Type;
import Blam.Map.Reader.State;
import Blam.MapModel.Definitions.State;
import Blam.MapModel.World.System;
import Blam.Runtime.Object.State;
import Perception.Layer;
import DevTools.Viewer.Access.Type;
import DevTools.Gui.Layer;
import DevTools.Gui.Backend.System;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Camera.System;
import DevTools.Viewer.Collidable.State;
import DevTools.Viewer.Collidable.System;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Selection.State;
import DevTools.Viewer.Selection.System;
import DevTools.Viewer.Latency.State;
import DevTools.Viewer.Latency.System;
import DevTools.Viewer.Overlay.State;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Options.State;
import DevTools.Viewer.Control.System;
import DevTools.Viewer.Map.System;
import DevTools.Viewer.Hud.System;
import DevTools.Viewer.Inspector.System;
import DevTools.Viewer.Roster.System;
import DevTools.Viewer.Scene.System;
import DevTools.Viewer.Wall.System;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import DevTools.Viewer.Recap.State;
import DevTools.Viewer.Recap.System;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;

    using Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;
    using Engine::Render::Type::SceneStage;

    using DevTools::Viewer::Camera::System::DecideOwnCamera;
    using DevTools::Viewer::Director::System::DecidePovRequest;
    using DevTools::Viewer::Director::System::ResolveMapName;
    using DevTools::Viewer::Director::Type::PovDecision;
    using DevTools::Viewer::Roster::System::DecidePossession;
}

export namespace DevTools::Viewer
{
    // Root of the Viewer layer. Owns the camera, the selection, the overlay options and the services that draw the scene and the HUD.
    // note: Hooks into the Platform events. It draws the 3D passes inside the game frame (the scene point), the labels and the HUD at Present, and handles the window and mouse input.
    class Layer
    {
    private:
        using PreferencesService = Services::Preferences::System::PreferencesService;

        using FrameContext = Engine::Render::Type::FrameContext;
        using WindowMessage = Engine::Render::Window::Type::WindowMessage;

        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using CollidableStore = DevTools::Viewer::Collidable::State::CollidableStore;
        using SelectionStore = DevTools::Viewer::Selection::State::SelectionStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using ActorModelStore = DevTools::Viewer::Animator::State::ActorModelStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using CorrectionStore = DevTools::Viewer::Animator::State::CorrectionStore;
        using PoseEditStore = DevTools::Viewer::Animator::State::PoseEditStore;
        using PropStore = DevTools::Viewer::Animator::State::PropStore;
        using TrackStore = DevTools::Viewer::Director::State::TrackStore;
        using PathStore = DevTools::Viewer::Director::State::PathStore;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;
        using TheaterWindowStore = DevTools::Viewer::Theater::State::TheaterWindowStore;
        using LatencyStore = DevTools::Viewer::Latency::State::LatencyStore;
        using OverlayStore = DevTools::Viewer::Overlay::State::OverlayStore;
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;
        using RecapStore = DevTools::Viewer::Recap::State::RecapStore;
        using Flag = DevTools::Viewer::Options::Type::Flag;
        using Scalar = DevTools::Viewer::Options::Type::Scalar;

        using AnimatorService = DevTools::Viewer::Animator::System::AnimatorService;
        using StageCastService = DevTools::Viewer::Animator::System::StageCastService;
        using ClipPlayerService = DevTools::Viewer::Animator::System::ClipPlayerService;
        using ClipReaderService = DevTools::Viewer::Animator::System::ClipReaderService;
        using CameraService = DevTools::Viewer::Camera::System::CameraService;
        using DirectorService = DevTools::Viewer::Director::System::DirectorService;
        using HeadNodeService = DevTools::Viewer::Director::System::HeadNodeService;
        using TrackService = DevTools::Viewer::Director::System::TrackService;
        using PathService = DevTools::Viewer::Director::System::PathService;
        using TheaterService = DevTools::Viewer::Theater::System::TheaterService;
        using CollidableSceneService = DevTools::Viewer::Collidable::System::CollidableSceneService;
        using WallCastService = DevTools::Viewer::Wall::System::WallCastService;
        using SelectionService = DevTools::Viewer::Selection::System::SelectionService;
        using ControlService = DevTools::Viewer::Control::System::ControlService;
        using SceneService = DevTools::Viewer::Scene::System::SceneService;
        using LatencyService = DevTools::Viewer::Latency::System::LatencyService;
        using MapService = DevTools::Viewer::Map::System::MapService;
        using HudService = DevTools::Viewer::Hud::System::HudService;
        using LabelService = DevTools::Viewer::Hud::System::LabelService;
        using RecapReaderService = DevTools::Viewer::Recap::System::RecapReaderService;
        using VideoPlanService = DevTools::Viewer::Recap::System::VideoPlanService;
        using RecapService = DevTools::Viewer::Hud::System::RecapService;
        using AgentStripService = DevTools::Viewer::Hud::System::AgentStripService;
        using InspectorService = DevTools::Viewer::Inspector::System::InspectorService;

    public:
        // param environment: Source of the debug collidables, which are not part of the Tick.
        // note: Draws the Tick that comes with the collidable scene, not the Tick store (DA0294).
        Layer(Services::Layer& service, DevTools::Viewer::Access::Type::EngineAccess& engine, Perception::Layer& environment,
            DevTools::Gui::Layer& gui,
            PreferencesService& preferences, const Blam::Map::Reader::State::TagIndexStore& tagIndexStore,
            const Blam::MapModel::Definitions::State::DefinitionsStore& definitionsStore, const Blam::MapModel::World::System::Raycaster& raycaster,
            const Blam::Runtime::Object::State::ObjectTableStore& objectStore) :
            m_DirectorService(m_DirectorStore, m_TrackStore, m_PathStore, m_ClockStore, m_ActorModelStore, service.m_Log),
            m_TheaterService(service.m_Log, service.m_SettingsStore, service.m_TelemetryStore, m_TheaterStore, m_TheaterWindowStore, engine.m_GhostFrameStore),
            m_HeadNodeService(tagIndexStore, definitionsStore, m_TrackStore),
            m_TrackService(service.m_Log, m_TheaterStore, m_TrackStore),
            m_PathService(service.m_Log, service.m_SettingsStore, m_CameraStore, m_DirectorStore, m_PathStore, m_AnimatorStore, m_ActorModelStore),
            m_CameraService(m_CameraStore, engine.m_GameCameraService),
            m_CollidableSceneService(environment.m_CollidableService, m_CollidableStore),
            m_WallCastService(raycaster, objectStore, environment.m_CollidableService, m_DirectorStore),
            m_AnimatorService(service.m_Log, service.m_SettingsStore, m_AnimatorStore, m_PoseEditStore, m_PropStore, m_ClockStore, m_ActorModelStore, m_ClipStore, engine.m_GhostLookStore, engine.m_ActorFrameStore),
            m_ClipReaderService(service.m_Log, service.m_SettingsStore, m_AnimatorStore, m_ClipStore, m_PoseEditStore, m_CorrectionStore),
            m_ClipPlayerService(service.m_Log, m_ClipStore, m_PoseEditStore, m_PropStore, m_ClockStore, m_ActorModelStore, m_CorrectionStore),
            m_StageCastService(raycaster, objectStore, environment.m_CollidableService, tagIndexStore, m_AnimatorStore),
            m_SelectionService(m_SelectionStore),
            m_ControlService(service.m_SettingsStore, m_CameraStore, m_SelectionStore, m_OptionsStore, m_DirectorStore),
            m_SceneService(service.m_ObservedPlayerStore, m_CameraStore, m_CameraService, m_SelectionService,
                engine.m_RenderStore, engine.m_PovRequestStore, engine.m_PossessRequestStore, engine.m_BotStore, m_OptionsStore, m_DirectorStore, m_DirectorService, m_TheaterService,
                m_TheaterStore, m_AnimatorStore),
            m_LatencyService(m_LatencyStore, engine.m_FrameClockReader, engine.m_CaptureStore),
            m_MapService(service.m_Log, m_CollidableStore, m_SceneService, m_OptionsStore, m_LatencyService,
                engine.m_LifecycleStore),
            m_HudService(service.m_TelemetryStore, engine.m_RenderStore, engine.m_PovStatusStore, engine.m_OwnCameraStore, engine.m_PossessionStore, engine.m_AgentClientStore, m_CollidableStore, m_OverlayStore, m_DirectorStore, m_SceneService,
                m_LatencyService),
            m_LabelService(m_CollidableStore, m_CameraService, m_SceneService, m_OptionsStore, m_SelectionStore),
            m_AgentStripService(m_SceneService, m_OptionsStore, m_SelectionStore),
            m_InspectorService(m_SceneService, m_CollidableStore, m_SelectionStore, engine.m_PlayerActionStore, engine.m_BotStore),
            m_RecapReaderService(service.m_Log, service.m_SettingsStore, m_RecapStore),
            m_VideoPlanService(m_RecapStore, m_TheaterStore),
            m_RecapService(m_RecapStore, m_SceneService, m_CameraService, m_OptionsStore)
        {
            auto& lifecycle = engine.m_LifecycleService;

            preferences.RegisterSection(std::string{ OptionsStore::k_PreferencePrefix },
                [this](std::ostream& stream) { m_OptionsStore.Save(stream); },
                [this](std::string_view key, std::string_view value) { m_OptionsStore.Load(key, value); });

            // The render probe reads the render context at the exit of the opaque pass (the 3D point) and in Present, active or not: the draw capture reads the
            // mirror through it.
            engine.m_RenderService.OnSceneProbe([&engine](SceneStage stage) {
                if (stage != SceneStage::Opaque) return;

                engine.m_RenderProbeService.Sample(engine.m_FrameClockReader.ReadOwnContext());
            });

            engine.m_RenderService.OnFrame([this, &gui, &engine, &service](const FrameContext&) {
                engine.m_RenderProbeService.Sample(engine.m_FrameClockReader.ReadOwnContext());

                // The theater (P6) moves its clock and gives the engine path the ghosts of the frame that starts, with the Viewer active or not.
                m_TheaterService.OnFrame(engine.m_EntryInjectionStore.IsLoggingTimings());
                m_TrackService.OnFrame();
                m_PathService.OnFrame();

                // The actors of the Animator (AN.1) go to the engine path on their own way, with the Viewer active or not.
                m_AnimatorService.OnFrame();
                m_ClipReaderService.OnFrame();

                // The director plays for the map that is loaded. Its file is loaded when the map changes and saved after every edit, here, so the panel
                // works with the Viewer inactive too (VW.14).
                // note: The engine start count is read BEFORE the map name. The start hook adopts the map variant of the setup (ApplyToStart) before it counts
                // the start, so a count that is new guarantees the name is the one of the new match, and the sequence of the bench is looked up in its file.
                const std::uint64_t engineStarts{ engine.m_MatchCycleStore.GetEngineStarts() };
                m_RecapStore.ObserveEngineStarts(engineStarts);

                // The match of the film the theater plays is the one of the recap, at the tick of the ghosts in this image.
                const auto film{ m_TheaterService.GetFilmTick() };
                m_RecapReaderService.FollowTheater(film);
                if (m_VideoPlanService.Follow(film)) m_RecapReaderService.FollowAgain();
                m_DirectorStore.SetMapName(ResolveMapName(engine.m_MapVariantService.GetActiveName(), engine.m_MatchConfigService.GetStartConfigName()),
                    m_RecapStore.GetMapVariant());
                m_DirectorStore.SetMatchId(engineStarts);
                m_DirectorService.Persist(service.m_SettingsStore.GetAppDataDirectory());

                // A match that starts and must play from the load (Auto-play, or the sequence of the bench) makes the Viewer active here, at the first Present
                // that sees the new engine start, so the scene point of the next frame already has the director on the camera (VW.16).
                if (m_DirectorService.Observe(engineStarts, m_OptionsStore.IsEnabled(Flag::DirectorAutoPlay))) m_CameraStore.SetActive(true);

                // note: The HUD of a dead watched player is not hidden (DA0346): hiding it showed the first frames of the death text animation.
                engine.m_RenderStore.SetGameHudHidden(m_OptionsStore.IsEnabled(Flag::HideGameHud));
                engine.m_RenderStore.SetFirstPersonHidden(m_OptionsStore.IsEnabled(Flag::HideFirstPerson));
                engine.m_LocalSpawnStore.SetOptionOn(m_OptionsStore.IsEnabled(Flag::LocalStaysOut));

                // The slider is a whole percent, the engine takes a linear amplitude. At 100 % the announcer is never touched (RE.1).
                engine.m_AnnouncerStore.SetViewerGain(std::round(m_OptionsStore.GetScalar(Scalar::AnnouncerVolume)) / 100.0f);

                // While the local player is out of the match the view never goes back to him: he has no camera and the frame would be black (VW.22).
                const bool isLocalOut{ engine.m_LocalSpawnStore.IsKeptOut() };
                m_SceneService.SetLocalOut(isLocalOut);

                // note: The overlay needs the depth copies of the first person mask, and the scene point draws only for an active Viewer. Without
                // the Viewer neither is done.
                const bool isActive{ m_SceneService.IsActive() };
                const auto scenePasses{ m_SceneService.GetScenePasses() };
                engine.m_RenderStore.SetFirstPersonMaskRequested(isActive && scenePasses.NeedMask);
                engine.m_RenderStore.SetSceneDrawRequested(isActive);

                // The game shows the observed player in the view of user 0 while the Viewer is active and the option is on. Without a request (the
                // option off, no player selected) the request is withdrawn so the view goes back to the local player in the next frame of the game.
                // An inactive Viewer withdraws it in Deactivate.
                if (isActive)
                {
                    const std::uint32_t observed{ service.m_ObservedPlayerStore.Get() };

                    // While the director plays the request is its own: a POV shot publishes its player, which stays until the next shot has a picture,
                    // and any other shot withdraws it, even with Watch POV on (VW.14f). The options are not changed: when the director stops, they rule again.
                    const std::uint32_t directed{ m_DirectorStore.GetPovPlayer() };

                    const PovDecision povRequest{ DecidePovRequest(m_DirectorStore.IsPlaying(), directed, m_OptionsStore.IsEnabled(Flag::WatchPov), observed, isLocalOut,
                        m_SceneService.GetPovAnchor()) };
                    if (povRequest.Player) engine.m_PovRequestStore.Publish(*povRequest.Player);
                    else engine.m_PovRequestStore.Clear();

                    m_SceneService.SetPovAnchored(povRequest.IsAnchor);

                    // note: The possession follows the selected player, not its body, so it survives the death of the bot (DA0352). A human, the Free
                    // camera or the option off withdraw it and the next tick of the game gives the bot back.
                    const std::optional<std::uint32_t> possessed{ DecidePossession(m_OptionsStore.IsEnabled(Flag::PossessBot), m_SceneService.IsGameMode(), observed, m_SceneService.IsBot(observed)) };
                    if (possessed) engine.m_PossessRequestStore.Publish(*possessed);
                    else engine.m_PossessRequestStore.Clear();
                }

                // The own camera of the engine is asked for while the Viewer is active in Free mode. It is asked every Present, active or not: a request that
                // is not repeated ages out, so a Viewer that stops turns it off by itself (DA0399).
                engine.m_OwnCameraStore.Publish(DecideOwnCamera(isActive, !m_SceneService.IsGameMode()),
                    m_OptionsStore.IsEnabled(Flag::FreeCameraStatic) ? OwnCameraMode::Static : OwnCameraMode::Fly);

                // The scene point does not run for an inactive Viewer, so the reset (override, flying state, scene, poses, observed player) is made
                // here. It is idempotent and on the same thread as the scene point.
                // note: Asked again: a key (F8) may have turned the Viewer on since, and the reset would drop the retake it asked for.
                if (!isActive && !m_SceneService.IsActive()) m_SceneService.Deactivate();

                // note: No check of the hook of the opaque color pass here: FirstPersonDetour logs its own ERROR when it cannot install it, and
                // the Viewer can be active before the game module loads (the director, VW.16), when the hook does not exist yet.

                // note: The store keeps the scale for the next scene draw.
                engine.m_RenderStore.SetSceneColorSlider(m_OptionsStore.GetScalar(Scalar::SceneColorScale));

                // The 3D passes are drawn at the scene point of the game frame (OnScene), not here. The labels use the scene of that update: a frame
                // without one (a menu, a pause without a draw) has none, and draws no labels.
                const bool isSceneUpdated{ m_SceneService.HasFrameUpdate() };
                m_SceneService.EndFrame();

                if (!gui.m_BackendGuiService.IsReady()) return;

                // The strip has the gate of the labels: the same scene update, so never the data of another frame.
                if (isSceneUpdated)
                {
                    m_RecapService.Draw(scenePasses, film);
                    m_LabelService.Draw(scenePasses);
                    m_AgentStripService.Draw();
                }

                m_HudService.Draw();
            });

            engine.m_RenderService.OnScene([this](const FrameContext& frame) {
                return m_MapService.RenderScene(frame);
            });

            engine.m_RenderService.OnShutdown([this] {
                m_MapService.Release();
            });

            engine.m_InputService.OnWindowMessage([this](WindowMessage& message) {
                return m_ControlService.HandleMessage(message);
            });

            lifecycle.OnCleanup([this] {
                m_CollidableSceneService.Cleanup();
                m_WallCastService.Cleanup();
                m_StageCastService.Cleanup();
                m_ActorModelStore.Clear();
                m_HeadNodeService.Cleanup();
            });

            lifecycle.OnUnhook([this] {
                m_MapService.Suspend();
            });

            lifecycle.OnEngineInitialized([this] {
                m_MapService.Resume();
            });
        }
        ~Layer() = default;

        // Not copyable. Members hold references to each other.
        Layer(const Layer&) = delete;
        auto operator=(const Layer&) -> Layer& = delete;

        // --- State ---
        CameraStore m_CameraStore{};
        CollidableStore m_CollidableStore{};
        SelectionStore m_SelectionStore{};
        OverlayStore m_OverlayStore{};
        OptionsStore m_OptionsStore{};
        LatencyStore m_LatencyStore{};
        DirectorStore m_DirectorStore{};
        TrackStore m_TrackStore{};
        PathStore m_PathStore{};
        AnimatorStore m_AnimatorStore{};
        ClipStore m_ClipStore{};
        CorrectionStore m_CorrectionStore{};
        PoseEditStore m_PoseEditStore{};
        PropStore m_PropStore{};
        ClockStore m_ClockStore{};
        ActorModelStore m_ActorModelStore{};
        TheaterStore m_TheaterStore{};
        TheaterWindowStore m_TheaterWindowStore{};
        RecapStore m_RecapStore{};

        // --- System ---
        DirectorService m_DirectorService;
        TheaterService m_TheaterService;
        HeadNodeService m_HeadNodeService;
        TrackService m_TrackService;
        PathService m_PathService;
        CameraService m_CameraService;
        CollidableSceneService m_CollidableSceneService;
        WallCastService m_WallCastService;
        AnimatorService m_AnimatorService;
        ClipReaderService m_ClipReaderService;
        ClipPlayerService m_ClipPlayerService;
        StageCastService m_StageCastService;
        SelectionService m_SelectionService;
        ControlService m_ControlService;
        SceneService m_SceneService;
        LatencyService m_LatencyService;
        MapService m_MapService;
        HudService m_HudService;
        LabelService m_LabelService;
        AgentStripService m_AgentStripService;
        InspectorService m_InspectorService;
        RecapReaderService m_RecapReaderService;
        VideoPlanService m_VideoPlanService;
        RecapService m_RecapService;
    };
}