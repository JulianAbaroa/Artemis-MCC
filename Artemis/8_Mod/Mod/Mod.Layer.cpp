module;

#include <windows.h>
#include "External/minhook/include/MinHook.h"

module Mod.Layer;

import Engine.Render.Type;
import std;

namespace
{
    using Engine::Render::Type::FrameContext;
}

using namespace std::chrono_literals;

namespace Mod
{
    Layer::Layer(HMODULE handleModule) : m_Module(handleModule)
    {
        // The lifecycle wiring of the pure components lives here, not in them (DA0178). The one of the engine is WireEngine, a member.
        // Every layer is cleaned up in the order of its dependencies, the ones that read first: Environment (which includes Relations),
        // Egocentric and Export, then Tables, Map and Resolved. The tables read the resolved data, which is built from the map (DA0195, DA0200).
        auto& lifecycle = m_Base.m_LifecycleService;

        // The tick marks the bot the user possesses (VW.9c.2 B, DA0351). The status is atomic, so the AI thread reads it without a lock.
        m_Export.m_TickService.SetPossessedSource([this] { return m_Control.m_PossessionStore.GetStatus().Player; });

        // The log of the skeleton names the nodes with the string ids of the loaded map (AN.1): Engine.Render cannot see Blam.Map.
        m_Render.m_EntryInjectionService.SetNodeNameSource([this](std::uint32_t stringId) { return m_Map.m_StringIdService.Resolve(stringId); });
        m_Render.m_EntryInjectionService.SetClipPlayer([this](const auto& request, auto nodes) { return m_Viewer.m_ClipPlayerService.Play(request, nodes); });
        m_Render.m_EntryInjectionService.SetPropPlacer([this](const auto& request) { return m_Viewer.m_ClipPlayerService.Place(request); });

        lifecycle.OnMapFileOpened([this](const std::string& filePath) {
            m_Map.m_MapLoaderService.OpenFile(filePath);
        });

        lifecycle.OnCleanup([this] {
            m_Environment.Cleanup();
            m_Egocentric.Cleanup();
            m_Export.Cleanup();
            m_Tables.Cleanup();
            m_Map.Cleanup();
            m_Resolved.Cleanup();
        });

        m_AI.AddObserver([this](const ObservedTick& tick) {
            this->OnTick(tick);
        });
    }

    auto Layer::Start() -> bool
    {
        auto& logs = m_Service.m_Log;

        char buffer[MAX_PATH]{};
        GetModuleFileNameA(m_Module, buffer, MAX_PATH);
        std::string directory = std::filesystem::path(buffer).parent_path().string();

        m_Service.m_SettingsService.InitializePaths(directory);
        std::ofstream{ m_Service.m_SettingsStore.GetLoggerPath(), std::ios::trunc };

        if (m_Service.m_SettingsStore.IsAppDataEnabled())
        {
            m_Preferences.Load();
        }

        if (MH_Initialize() != MH_OK)
        {
            logs.Message("[Core] ERROR: MH_Initialize failed.");
            return false;
        }

        m_IsMinHookReady = true;

        m_Base.m_LifecycleStore.SetRunning(true);

        logs.Message("[Core] INFO: Artemis initialized.");
        return true;
    }

    auto Layer::Run() -> void
    {
        m_AIThread = std::jthread([this] { m_AI.Run(); });
        m_BenchThread = std::jthread([this] { m_Bench.Run(); });
        m_BridgeThread = std::jthread([this] { m_Bridge.Run(); });
        m_DumpThread = std::jthread([this] { m_Dump.Run(); });
        m_PoseThread = std::jthread([this] { m_Pose.Run(); });
        m_MatchThread = std::jthread([this] { m_MatchWriter.Run(); });
        m_FilmThread = std::jthread([this] { m_Film.Run(); });

        m_Main.Run();
    }

    auto Layer::RequestShutdown() -> void
    {
        m_Base.m_LifecycleService.SignalShutdown();
    }

    Layer::~Layer()
    {
        m_Preferences.Save();

        m_Base.m_LifecycleService.SignalShutdown();

        m_Base.m_LifecycleService.RaiseUnhook();
        m_Base.m_MatchSetupService.SetRosterPort(nullptr);
        m_Capture.m_CaptureService.SetAppliedActionsPort(nullptr);

        m_Base.m_LifecycleService.RaiseShutdown();

        // Gives the other threads time to react to the shutdown signal and the raises.
        std::this_thread::sleep_for(200ms);

        if (m_IsMinHookReady) MH_Uninitialize();
    }

    auto Layer::WireEngine() -> bool
    {
        // The action source is connected before any hook goes in (DA0243).
        m_Control.m_PlayerActionDetour.SetActionSource(m_BridgeActionSource);
        m_Control.m_PlayerActionDetour.SetPossession(m_Control.m_PossessRequestStore, m_Control.m_PossessionStore);
        m_Control.m_ClientOracleDetour.SetPossession(m_Control.m_PossessionService);

        // The tick producer is connected before the tick hooks go in too.
        m_Capture.m_ExecuteGameFrameDetour.SetTickProducer(m_TickProducer);
        m_Capture.m_TickGateDetour.SetTickGate(m_TickGate);

        // The capture copies the applied actions of the tick from the store of Engine.Control (DA0371): neither project sees the other.
        m_Capture.m_CaptureService.SetAppliedActionsPort(&m_Control.m_PlayerActionStore);

        // The setup service applies the bots through the bots service (DA0286): Engine.Base cannot see Engine.Control.
        m_Base.m_MatchSetupService.SetRosterPort(&m_Control.m_BotService);

        // The host hooks also go in here, before the network session forms, so the Artemis users can join it.
        // The bot service finds its functions before the SetMachines hook overwrites the bytes of their signature.
        m_Base.m_LifecycleService.OnEngineInitialized([this] {
            m_Transport.m_BridgeService.BeginMatch();
            m_Control.m_PlayerActionDetour.Install();
            m_Control.m_ClientOracleDetour.Install();
            m_Control.m_BotService.ResolveFunctions();
            m_Control.m_SetMachinesDetour.Install();
            this->InstallHostHooks();
            m_Base.m_OpenMapDetour.Install();
            m_Capture.m_ObjectTableLocator.FindAndStoreTableBase();
            m_Capture.m_PlayerTableLocator.FindAndStoreTableBase();
            m_Capture.m_InteractionTableLocator.FindAndStoreTableBase();

            // ExecuteGameFrame goes first, so the first SimulationTicks call already counts every tick.
            m_Capture.m_ExecuteGameFrameDetour.Install();
            // The speed of the films is data of the game module too: found before the hook that writes it goes in (BOT4).
            m_Base.m_FilmSpeedService.Install();
            m_Capture.m_SimulationTicksDetour.Install();
            m_Capture.m_TickGateDetour.Install(m_Capture.m_SimulationTicksDetour.GetFunctionAddress(), m_Capture.m_ExecuteGameFrameDetour.IsInstalled());

            // The HUD passes are code of the game module like the hooks above: the engine is created again, so they go in with it.
            m_Render.m_ChudDetour.Install();
            m_Render.m_FirstPersonDetour.Install();

            // The test of the render entry table (TEMPORAL RE-H1): the functions it calls are found first, then the pass list it reads and draws in is hooked.
            m_Render.m_EntryInjectionService.ResolveFunctions();
            m_Render.m_PassListDetour.Install();

            // The draw capture was stopped by the unhook of the previous engine, if there was one.
            m_Render.m_DrawCaptureService.Resume();

            // The camera of the game is built by code of the game module too: its hook goes in and out with the engine.
            m_Base.m_ObserverCameraDetour.Install();

            // The spawn of a player is code of the game module too: its hook keeps the local player out of the match when asked (Q128).
            m_Base.m_PlayerSpawnDetour.Install();

            // The view assignment is called, not hooked, and it is code of the game module too.
            m_Base.m_PovService.Install();

            // The own camera of the Viewer finds the director functions of the engine, which are code of the game module too (DA0399).
            m_Base.m_OwnCameraService.Install();

            // object_hide of the draw capture is code of the game module too (TEMPORAL RE-G2a).
            m_Base.m_PuppetService.Install();
        });

        // The bridge stops first, so a Lockstep wait of the game thread ends before the PlayerAction hook drains.
        m_Base.m_LifecycleService.OnUnhook([this] {
            m_Transport.m_BridgeService.Stop();
            this->UninstallHostHooks();

            // The view goes back to the local player before the engine is destroyed and before the tick hook goes out: on the game thread at once,
            // from another thread by the game thread in its next frames (the tick hook is removed last, below).
            m_Base.m_PovService.Release(k_PovReleaseTimeout);
            m_Base.m_PovService.Uninstall();

            // The director type goes back too, in the same frames (DA0399).
            m_Base.m_OwnCameraService.Release(k_PovReleaseTimeout);
            m_Base.m_OwnCameraService.Uninstall();

            // A capture in progress has the object hidden: it is stopped and the object is shown again by the game thread before the hide goes.
            m_Render.m_DrawCaptureService.Stop();
            m_Base.m_PuppetService.ReleaseHide(k_PovReleaseTimeout);
            m_Base.m_PuppetService.Uninstall();
            m_Base.m_PlayerSpawnDetour.Uninstall();
            m_Base.m_ObserverCameraDetour.Uninstall();
            m_Render.m_PassListDetour.Uninstall();
            m_Render.m_EntryInjectionService.Stop();
            m_Render.m_FirstPersonDetour.Uninstall();
            m_Render.m_ChudDetour.Uninstall();
            m_Control.m_SetMachinesDetour.Uninstall();
            m_Control.m_ClientOracleDetour.Uninstall();
            m_Control.m_PlayerActionDetour.Uninstall();
            m_Base.m_OpenMapDetour.Uninstall();
            m_Capture.m_TickGateDetour.Uninstall();
            m_Capture.m_SimulationTicksDetour.Uninstall();

            // The tick hook ran it: with the hook out, the match can be closed in the log.
            m_Base.m_RequestWatchService.Finish();
            m_Base.m_FilmSpeedService.Uninstall();
            m_Capture.m_ExecuteGameFrameDetour.Uninstall();
        });

        // The virtual input is not cleared: the sources picked in the UI stay across matches.
        m_Base.m_LifecycleService.OnCleanup([this] {
            m_Base.m_LocalUserStore.Cleanup();
            m_Base.m_LocalSpawnStore.Cleanup();
            m_Base.m_PuppetRequestStore.Cleanup();
            m_Control.m_PlayerActionStore.Cleanup();
            m_Control.m_AgentClientStore.Cleanup();
            m_Control.m_BotStore.Cleanup();
            m_Base.m_MatchSetupStore.Cleanup();
            m_Capture.m_CaptureService.Cleanup();
        });

        // The game window is only known once the swap chain is bound.
        m_Render.m_RenderService.OnInitialized([this](const FrameContext& frame) {
            m_Render.m_WndProcDetour.Install(frame.Window);

            // The draw methods are hooked by the vtable of the context, which is only known once the swap chain is bound (TEMPORAL RE-G2a).
            m_Render.m_DrawContextDetour.Install(frame.Context);
        });

        m_Base.m_LifecycleService.OnShutdown([this] {
            this->ShutdownRenderAndInput();
        });

        return true;
    }

    auto Layer::OnTick(const ObservedTick& tick) -> void
    {
        const bool isViewerActive{ m_Viewer.m_CameraStore.IsActive() };

        m_Viewer.m_CollidableSceneService.Update(tick.Tick, isViewerActive);
        m_Viewer.m_WallCastService.Update(tick.Tick);
        m_Viewer.m_StageCastService.Update(tick.Tick);
        m_Viewer.m_HeadNodeService.Update(tick.IsFirstAfterLoad);

        m_UI.m_OracleUIService.OnTick(tick);

        if (m_UI.m_TickDumpUIService.IsRecording())
        {
            m_UI.m_TickDumpUIService.Push(tick.Tick, tick.Snapshot, tick.Generation, tick.DroppedBefore,
                tick.IsFirstAfterLoad, isViewerActive);
        }
    }

    auto Layer::ShutdownRenderAndInput() -> void
    {
        m_Render.m_WndProcDetour.Uninstall();
        m_Render.m_GetRawInputDataDetour.Uninstall();
        m_Base.m_PlayerSpawnDetour.Uninstall();
        m_Base.m_ObserverCameraDetour.Uninstall();

        m_Render.m_RenderService.RequestShutdown();
        m_Render.m_RenderService.WaitForShutdown(k_RenderShutdownTimeout);

        m_Render.m_PassListDetour.Uninstall();
        m_Render.m_FirstPersonDetour.Uninstall();
        m_Render.m_ChudDetour.Uninstall();
        m_Render.m_DrawContextDetour.Uninstall();
        m_Render.m_PresentDetour.Uninstall();
        m_Render.m_ResizeBuffersDetour.Uninstall();

        m_Render.m_RenderService.Shutdown();
    }

    auto Layer::InstallHostHooks() -> void
    {
        m_Base.m_LocalUserGetPlayerDetour.Install();
        m_Base.m_LocalUserGetProfileDetour.Install();
        m_Base.m_LocalUserGetGamepadMappingDetour.Install();
        m_Base.m_CanAcceptAnyJoinRequestDetour.Install();
        m_Base.m_SessionJoinCheckPatch.Install();
        m_Control.m_InputUpdateDetour.Install();
    }

    auto Layer::UninstallHostHooks() -> void
    {
        m_Control.m_InputUpdateDetour.Uninstall();
        m_Base.m_SessionJoinCheckPatch.Uninstall();
        m_Base.m_CanAcceptAnyJoinRequestDetour.Uninstall();
        m_Base.m_LocalUserGetGamepadMappingDetour.Uninstall();
        m_Base.m_LocalUserGetProfileDetour.Uninstall();
        m_Base.m_LocalUserGetPlayerDetour.Uninstall();
    }
}