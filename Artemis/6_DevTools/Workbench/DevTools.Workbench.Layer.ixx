export module DevTools.Workbench.Layer;

import Services.Layer;
import Services.Preferences.System;
import Engine.Render.Window.Type;
import Engine.Render.Type;
import Blam.Map.Layer;
import Blam.MapModel.Layer;
import Blam.Runtime.Layer;
import Bridge.Codec.Layer;
import DevTools.Viewer.Access.Type;
import DevTools.Gui.Layer;
import DevTools.Gui.Backend.System;
import DevTools.Viewer.Layer;

import DevTools.Workbench.Hotkey.State;
import DevTools.Workbench.Hotkey.System;
import DevTools.Workbench.Launcher.State;
import DevTools.Workbench.Launcher.System;
import DevTools.Workbench.DefinitionsInspector.System;
import DevTools.Workbench.Settings.State;
import DevTools.Workbench.Settings.System;
import DevTools.Workbench.Simulation.State;
import DevTools.Workbench.Simulation.System;
import DevTools.Workbench.Viewer.System;
import DevTools.Workbench.Theater.State;
import DevTools.Workbench.Theater.System;
import DevTools.Workbench.Director.System;
import DevTools.Workbench.Animator.System;
import DevTools.Workbench.TickDump.State;
import DevTools.Workbench.TickDump.System;
import DevTools.Workbench.Bench.State;
import DevTools.Workbench.Bench.System;
import DevTools.Workbench.Logs.State;
import DevTools.Workbench.Logs.System;
import DevTools.Workbench.Oracle.State;
import DevTools.Workbench.Oracle.System;
import std;

export namespace DevTools::Workbench
{
    // Root of the UI layer. Owns the stores and the services of the launcher and its tab windows.
    // note: Hooks into the Platform events. It draws the windows with the game frame and handles the hotkeys of the window messages.
    class Layer
    {
    private:
        using PreferencesService = Services::Preferences::System::PreferencesService;

        using FrameContext = Engine::Render::Type::FrameContext;
        using WindowMessage = Engine::Render::Window::Type::WindowMessage;

        using BackendGuiService = DevTools::Gui::Backend::System::BackendGuiService;

        using HotkeyUIStore = DevTools::Workbench::Hotkey::State::HotkeyUIStore;
        using LauncherUIStore = DevTools::Workbench::Launcher::State::LauncherUIStore;
        using SettingsUIStore = DevTools::Workbench::Settings::State::SettingsUIStore;
        using SimulationUIStore = DevTools::Workbench::Simulation::State::SimulationUIStore;
        using TickDumpUIStore = DevTools::Workbench::TickDump::State::TickDumpUIStore;
        using BenchUIStore = DevTools::Workbench::Bench::State::BenchUIStore;
        using LogsUIStore = DevTools::Workbench::Logs::State::LogsUIStore;
        using OracleUIStore = DevTools::Workbench::Oracle::State::OracleUIStore;
        using TheaterUIStore = DevTools::Workbench::Theater::State::TheaterUIStore;

        using HotkeyUIService = DevTools::Workbench::Hotkey::System::HotkeyUIService;
        using LauncherUIService = DevTools::Workbench::Launcher::System::LauncherUIService;
        using DefinitionsInspectorUIService = DevTools::Workbench::DefinitionsInspector::System::DefinitionsInspectorUIService;
        using SettingsUIService = DevTools::Workbench::Settings::System::SettingsUIService;
        using SimulationUIService = DevTools::Workbench::Simulation::System::SimulationUIService;
        using ViewerUIService = DevTools::Workbench::Viewer::System::ViewerUIService;
        using TheaterUIService = DevTools::Workbench::Theater::System::TheaterUIService;
        using DirectorUIService = DevTools::Workbench::Director::System::DirectorUIService;
        using AnimatorUIService = DevTools::Workbench::Animator::System::AnimatorUIService;
        using TickDumpUIService = DevTools::Workbench::TickDump::System::TickDumpUIService;
        using BenchUIService = DevTools::Workbench::Bench::System::BenchUIService;
        using LogsUIService = DevTools::Workbench::Logs::System::LogsUIService;
        using OracleUIService = DevTools::Workbench::Oracle::System::OracleUIService;

    public:
        Layer(Services::Layer& service, DevTools::Viewer::Access::Type::EngineAccess& engine, Blam::Map::Layer& map, Blam::MapModel::Layer& resolved,
            Blam::Runtime::Layer& tables, Bridge::Codec::Layer& exportLayer, DevTools::Gui::Layer& gui, DevTools::Viewer::Layer& viewer,
            PreferencesService& preferences) :
            m_BackendGuiService(gui.m_BackendGuiService),
            m_HotkeyUIService(service.m_SettingsStore, m_HotkeyUIStore, m_LauncherUIStore, viewer.m_OverlayStore),
            m_LauncherUIService(service.m_SettingsStore, m_LauncherUIStore),
            m_DefinitionsInspectorUIService(exportLayer.m_TickStore, resolved.m_DefinitionsStore, viewer.m_SelectionStore, service.m_SettingsStore),
            m_SettingsUIService(service.m_SettingsStore, service.m_SettingsService, service.m_Log, m_HotkeyUIStore, preferences, m_SettingsUIStore),
            m_ViewerUIService(viewer.m_OptionsStore, viewer.m_CameraStore, service.m_ObservedPlayerStore, exportLayer.m_TickStore,
                viewer.m_InspectorService, engine.m_PuppetRequestStore,
                engine.m_DrawCaptureStore, engine.m_EntryInjectionStore, viewer.m_RecapStore, viewer.m_RecapReaderService),
            m_TheaterUIService(service.m_Log, service.m_SettingsStore, engine.m_MatchConfigStore, engine.m_MatchConfigService, engine.m_MatchCycleStore,
                engine.m_MatchSetupService, engine.m_EntryInjectionStore, viewer.m_DirectorStore, viewer.m_TheaterStore, m_TheaterUIStore, exportLayer.m_TickStore,
                engine.m_PuppetRequestStore, engine.m_DrawCaptureStore, engine.m_LifecycleStore, engine.m_MapVariantService, engine.m_BridgeService, m_BenchUIStore,
                engine.m_PresetService, engine.m_LocalSpawnStore, viewer.m_CameraStore),
            m_DirectorUIService(viewer.m_OptionsStore, viewer.m_CameraStore, viewer.m_DirectorStore, viewer.m_TheaterStore, viewer.m_TrackStore,
                viewer.m_PathStore, viewer.m_AnimatorStore, viewer.m_ClockStore),
            m_AnimatorUIService(engine.m_GhostLookStore, exportLayer.m_TickStore, viewer.m_AnimatorStore, engine.m_ActorFrameStore, viewer.m_ClipStore, viewer.m_PoseEditStore, viewer.m_PropStore,
                viewer.m_ClockStore, viewer.m_CorrectionStore, viewer.m_ActorModelStore, engine.m_GameCameraService),
            m_SimulationUIService(service.m_Log, service.m_TelemetryStore, engine.m_LifecycleStore, engine.m_MatchConfigStore,
                engine.m_MatchConfigService, engine.m_MapVariantCatalogService, engine.m_MapVariantDecodeStore, engine.m_LocalUserStore,
                engine.m_VirtualInputStore, engine.m_PlayerActionStore,
                engine.m_BotStore, engine.m_MatchSetupService, engine.m_MatchCycleStore, engine.m_BridgeService, exportLayer.m_TickStore, m_SimulationUIStore,
                m_TickDumpUIStore, m_BenchUIStore, engine.m_FilmSpeedStore),
            m_TickDumpUIService(service.m_Log, service.m_SettingsStore, map.m_FileStore, exportLayer.m_FlatService,
                m_TickDumpUIStore),
            m_LogsUIService(service.m_SettingsStore, service.m_LogsStore, m_LogsUIStore),
            m_BenchUIService(service.m_LogsStore, service.m_Log, service.m_SettingsStore, engine.m_MemoryReaderService,
                engine.m_LocalUserStore, engine.m_PlayerActionStore, engine.m_VirtualInputStore, engine.m_LifecycleStore,
                engine.m_MatchConfigStore, engine.m_MatchCycleStore, engine.m_MatchConfigService, engine.m_MapVariantDecodeStore, engine.m_MatchSetupService,
                engine.m_PresetService, engine.m_MapVariantService, exportLayer.m_TickStore, m_TickDumpUIStore, service.m_TelemetryStore, engine.m_BridgeService, m_BenchUIStore, viewer.m_DirectorStore,
                engine.m_LocalSpawnStore, engine.m_AnnouncerStore, engine.m_LobbyOpenStore, engine.m_FilmQueueStore, engine.m_FilmSpeedStore),
            m_OracleUIService(service.m_Log, service.m_SettingsStore, service.m_ObservedPlayerStore, engine.m_OracleStore, resolved.m_Raycaster, m_OracleUIStore)
        {
            // The raycast oracle saves its rays and period (DA0272), never whether it runs.
            preferences.RegisterSection(std::string{ OracleUIStore::k_OraclePreferencePrefix },
                [this](std::ostream& stream) { m_OracleUIStore.Save(stream); },
                [this](std::string_view key, std::string_view value) { m_OracleUIStore.Load(key, value); });

            // The sections of the settings tab remember whether they are open.
            preferences.RegisterSection(std::string{ SettingsUIStore::k_SettingsPreferencePrefix },
                [this](std::ostream& stream) { m_SettingsUIStore.Save(stream); },
                [this](std::string_view key, std::string_view value) { m_SettingsUIStore.Load(key, value); });

            // The sections of the simulation tab remember whether they are open.
            preferences.RegisterSection(std::string{ SimulationUIStore::k_SimulationPreferencePrefix },
                [this](std::ostream& stream) { m_SimulationUIStore.Save(stream); },
                [this](std::string_view key, std::string_view value) { m_SimulationUIStore.Load(key, value); });

            // The theater tab saves its runs folder, its training and the configuration of the map of each training.
            preferences.RegisterSection(std::string{ TheaterUIStore::k_TheaterPreferencePrefix },
                [this](std::ostream& stream) { m_TheaterUIStore.Save(stream); },
                [this](std::string_view key, std::string_view value) { m_TheaterUIStore.Load(key, value); });

            engine.m_RenderService.OnInitialized([this](const FrameContext& frame) {
                this->Initialize(frame);
            });

            engine.m_RenderService.OnFrame([this](const FrameContext& frame) {
                this->DrawFrame(frame);
            });

            engine.m_RenderService.OnShutdown([this] {
                this->Shutdown();
            });

            // The hotkeys run before every other handler, so the viewer cannot swallow them.
            engine.m_InputService.OnWindowMessage([this](WindowMessage& message) {
                return m_HotkeyUIService.HandleMessage(message);
            }, true);

            engine.m_InputService.OnWindowMessage([&gui](WindowMessage& message) {
                return gui.m_WndProcGuiService.HandleMessage(message);
            });
        }
        ~Layer() = default;

        Layer(const Layer&) = delete;
        auto operator=(const Layer&) -> Layer& = delete;

        // Backend of the Gui layer, used to know if the UI can be drawn.
        BackendGuiService& m_BackendGuiService;

        // --- State ---
        HotkeyUIStore m_HotkeyUIStore{};
        LauncherUIStore m_LauncherUIStore{};
        SettingsUIStore m_SettingsUIStore{};
        SimulationUIStore m_SimulationUIStore{};
        TickDumpUIStore m_TickDumpUIStore{};
        LogsUIStore m_LogsUIStore{};
        BenchUIStore m_BenchUIStore{};
        OracleUIStore m_OracleUIStore{};
        TheaterUIStore m_TheaterUIStore{};

        // --- System ---
        HotkeyUIService m_HotkeyUIService;
        LauncherUIService m_LauncherUIService;
        DefinitionsInspectorUIService m_DefinitionsInspectorUIService;
        SettingsUIService m_SettingsUIService;
        ViewerUIService m_ViewerUIService;
        TheaterUIService m_TheaterUIService;
        DirectorUIService m_DirectorUIService;
        AnimatorUIService m_AnimatorUIService;
        SimulationUIService m_SimulationUIService;
        TickDumpUIService m_TickDumpUIService;
        LogsUIService m_LogsUIService;
        BenchUIService m_BenchUIService;
        OracleUIService m_OracleUIService;

    private:
        // Releases the old icons and opens the launcher if the setting asks for it.
        auto Initialize(const FrameContext& frame) -> void;

        // Releases the icons and drops the table snapshots.
        auto Shutdown() -> void;

        // Draws the launcher and the visible tab windows.
        auto DrawFrame(const FrameContext& frame) -> void;
    };
}