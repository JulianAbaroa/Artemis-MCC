export module DevTools.Viewer.Layer;

import Common.Engine.Type;
import Services.Layer;
import Services.Observed.State;
import Services.Preferences.System;
import Engine.Base.Memory.Type;
import Engine.Render.Type;
import Engine.Render.Window.Type;
import Perception.Layer;
import DevTools.Viewer.Access.Type;
import DevTools.Gui.Layer;
import DevTools.Gui.Backend.System;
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
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;

    using Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;

    using DevTools::Viewer::Camera::System::DecideOwnCamera;
    using DevTools::Viewer::Director::System::DecidePovRequest;
    using DevTools::Viewer::Director::System::ResolveMapName;
    using DevTools::Viewer::Director::Type::PovDecision;
    using DevTools::Viewer::Roster::System::DecidePossession;
    using DevTools::Viewer::Options::State::OptionsStore;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::Level;

    using DevTools::Viewer::Options::Type::k_Layers;

    // Q110 probe (temporary): the flags of the Viewer that the report of the probe prints: the camera mode, Watch POV and the level of each layer.
    auto DescribeProbeFlags(const OptionsStore& options, bool isFreeCamera) -> std::string
    {
        std::string text{ std::format("camera {} | watch POV {}", isFreeCamera ? "Free" : "Game", options.IsEnabled(Flag::WatchPov) ? "on" : "off") };

        for (const auto& info : k_Layers)
        {
            const Level level{ options.GetLevel(info.Id) };
            text += std::format(" | {} {}", info.Label, level == Level::Off ? "Off" : level == Level::Custom ? "Custom" : "Full");
        }

        return text;
    }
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

        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using CollidableStore = DevTools::Viewer::Collidable::State::CollidableStore;
        using SelectionStore = DevTools::Viewer::Selection::State::SelectionStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using LatencyStore = DevTools::Viewer::Latency::State::LatencyStore;
        using OverlayStore = DevTools::Viewer::Overlay::State::OverlayStore;
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;
        using Flag = DevTools::Viewer::Options::Type::Flag;
        using Scalar = DevTools::Viewer::Options::Type::Scalar;

        using CameraService = DevTools::Viewer::Camera::System::CameraService;
        using DirectorService = DevTools::Viewer::Director::System::DirectorService;
        using CollidableSceneService = DevTools::Viewer::Collidable::System::CollidableSceneService;
        using SelectionService = DevTools::Viewer::Selection::System::SelectionService;
        using ControlService = DevTools::Viewer::Control::System::ControlService;
        using SceneService = DevTools::Viewer::Scene::System::SceneService;
        using LatencyService = DevTools::Viewer::Latency::System::LatencyService;
        using MapService = DevTools::Viewer::Map::System::MapService;
        using HudService = DevTools::Viewer::Hud::System::HudService;
        using LabelService = DevTools::Viewer::Hud::System::LabelService;
        using AgentStripService = DevTools::Viewer::Hud::System::AgentStripService;
        using InspectorService = DevTools::Viewer::Inspector::System::InspectorService;

    public:
        // param environment: Source of the debug collidables, which are not part of the Tick.
        // note: Draws the Tick that comes with the collidable scene, not the Tick store (D294).
        Layer(Services::Layer& service, DevTools::Viewer::Access::Type::EngineAccess& engine, Perception::Layer& environment,
            DevTools::Gui::Layer& gui,
            PreferencesService& preferences) :
            m_DirectorService(m_DirectorStore, service.m_Log),
            m_CameraService(m_CameraStore, engine.m_GameCameraService),
            m_CollidableSceneService(environment.m_CollidableService, m_CollidableStore),
            m_SelectionService(m_SelectionStore),
            m_ControlService(service.m_SettingsStore, m_CameraStore, m_SelectionStore, m_OptionsStore, m_DirectorStore),
            m_SceneService(service.m_ObservedPlayerStore, m_CameraStore, m_CameraService, m_SelectionService,
                engine.m_RenderStore, engine.m_PovRequestStore, engine.m_PossessRequestStore, engine.m_BotStore, m_OptionsStore, m_DirectorStore, m_DirectorService),
            m_LatencyService(m_LatencyStore, engine.m_FrameClockReader, engine.m_CaptureStore),
            m_MapService(service.m_Log, m_CollidableStore, m_SceneService, m_OptionsStore, m_LatencyService,
                engine.m_LifecycleStore),
            m_HudService(service.m_TelemetryStore, engine.m_RenderStore, engine.m_PovStatusStore, engine.m_OwnCameraStore, engine.m_PossessionStore, engine.m_AgentClientStore, m_CollidableStore, m_OverlayStore, m_DirectorStore, m_SceneService,
                m_LatencyService),
            m_LabelService(m_CollidableStore, m_CameraService, m_SceneService, m_OptionsStore, m_SelectionStore),
            m_AgentStripService(m_SceneService, m_OptionsStore, m_SelectionStore),
            m_InspectorService(m_SceneService, m_CollidableStore, m_SelectionStore, engine.m_PlayerActionStore, engine.m_BotStore)
        {
            auto& lifecycle = engine.m_LifecycleService;

            preferences.RegisterSection(std::string{ OptionsStore::k_PreferencePrefix },
                [this](std::ostream& stream) { m_OptionsStore.Save(stream); },
                [this](std::string_view key, std::string_view value) { m_OptionsStore.Load(key, value); });

            engine.m_RenderService.OnFrame([this, &gui, &engine, &service](const FrameContext&) {
                // The director plays for the map that is loaded. Its file is loaded when the map changes and saved after every edit, here, so the panel
                // works with the Viewer inactive too (VW.14).
                // note: The engine start count is read BEFORE the map name. The start hook adopts the map variant of the setup (ApplyToStart) before it counts
                // the start, so a count that is new guarantees the name is the one of the new match, and the sequence of the bench is looked up in its file.
                const std::uint64_t engineStarts{ engine.m_MatchCycleStore.GetEngineStarts() };
                m_DirectorStore.SetMapName(ResolveMapName(engine.m_MapVariantService.GetActiveName(), engine.m_MatchConfigService.GetStartConfigName()));
                m_DirectorStore.SetMatchId(engineStarts);
                m_DirectorService.Persist(service.m_SettingsStore.GetAppDataDirectory());

                // A match that starts and must play from the load (Auto-play, or the sequence of the bench) makes the Viewer active here, at the first Present
                // that sees the new engine start, so the scene point of the next frame already has the director on the camera (VW.16).
                if (m_DirectorService.Observe(engineStarts, m_OptionsStore.IsEnabled(Flag::DirectorAutoPlay))) m_CameraStore.SetActive(true);

                // note: The HUD of a dead watched player is not hidden (D346): hiding it showed the first frames of the death text animation.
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
                engine.m_RenderStore.SetSceneGameDepthRequested(m_OptionsStore.IsEnabled(Flag::SceneGameDepth));
                engine.m_RenderStore.SetGameDepthBiasValues(static_cast<int>(std::lround(m_OptionsStore.GetScalar(Scalar::GameDepthBias))),
                    m_OptionsStore.GetScalar(Scalar::GameDepthSlopeBias));
                engine.m_RenderStore.SetGamePullValues(m_OptionsStore.GetScalar(Scalar::GamePullObjects), m_OptionsStore.GetScalar(Scalar::GamePullLines));

                // Q110 probe (temporary): the text of the flags is made only while a probe is pending.
                if (engine.m_RenderStore.GetProbe().IsPending())
                {
                    engine.m_RenderStore.GetProbe().SetContextText(DescribeProbeFlags(m_OptionsStore, m_CameraStore.GetMode() == DevTools::Viewer::Camera::Type::Mode::Free));
                }

                // The game shows the observed player in the view of user 0 while the Viewer is active and the option is on. Without a request (the
                // option off, no player selected) the request is withdrawn so the view goes back to the local player in the next frame of the game.
                // An inactive Viewer withdraws it in Deactivate.
                if (isActive)
                {
                    const std::uint32_t observed{ service.m_ObservedPlayerStore.Get() };

                    // While the director plays the request is its own: a POV shot publishes its player and any other shot withdraws it, even with Watch POV
                    // on (VW.14f). The options are not changed: when the director stops, they rule again.
                    const std::uint32_t directed{ m_DirectorStore.GetPovPlayer() };

                    const PovDecision povRequest{ DecidePovRequest(m_DirectorStore.IsPlaying(), directed, m_OptionsStore.IsEnabled(Flag::WatchPov), observed, isLocalOut,
                        m_SceneService.GetPovAnchor()) };
                    if (povRequest.Player) engine.m_PovRequestStore.Publish(*povRequest.Player);
                    else engine.m_PovRequestStore.Clear();

                    m_SceneService.SetPovAnchored(povRequest.IsAnchor);

                    // note: The possession follows the selected player, not its body, so it survives the death of the bot (D352). A human, the Free
                    // camera or the option off withdraw it and the next tick of the game gives the bot back.
                    const std::optional<std::uint32_t> possessed{ DecidePossession(m_OptionsStore.IsEnabled(Flag::PossessBot), m_SceneService.IsGameMode(), observed, m_SceneService.IsBot(observed)) };
                    if (possessed) engine.m_PossessRequestStore.Publish(*possessed);
                    else engine.m_PossessRequestStore.Clear();
                }

                // The own camera of the engine is asked for while the Viewer is active in Free mode. It is asked every Present, active or not: a request that
                // is not repeated ages out, so a Viewer that stops turns it off by itself (D399).
                engine.m_OwnCameraStore.Publish(DecideOwnCamera(isActive, !m_SceneService.IsGameMode()),
                    m_OptionsStore.IsEnabled(Flag::FreeCameraStatic) ? OwnCameraMode::Static : OwnCameraMode::Fly);

                // The scene point does not run for an inactive Viewer, so the reset (override, flying state, scene, poses, observed player) is made
                // here. It is idempotent and on the same thread as the scene point.
                if (!isActive) m_SceneService.Deactivate();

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

        // --- System ---
        DirectorService m_DirectorService;
        CameraService m_CameraService;
        CollidableSceneService m_CollidableSceneService;
        SelectionService m_SelectionService;
        ControlService m_ControlService;
        SceneService m_SceneService;
        LatencyService m_LatencyService;
        MapService m_MapService;
        HudService m_HudService;
        LabelService m_LabelService;
        AgentStripService m_AgentStripService;
        InspectorService m_InspectorService;
    };
}