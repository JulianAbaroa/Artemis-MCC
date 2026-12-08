export module Engine.Capture.Hook:SimulationTicks;

import :ExecuteGameFrame;

import Common.Log.System;
import Services.Telemetry.State;
import Engine.Base.Memory.System;
import Engine.Base.Lifecycle.State;
import Engine.Base.MatchSetup.System;
import Engine.Base.Pov.System;
import Engine.Base.Audio.System;
import Engine.Base.Puppet.System;
import Engine.Capture.Type;
import Engine.Capture.State;
import std;

export namespace Engine::Capture::Hook
{
    // Hooks the engine function that runs the logic ticks of one frame. Marks the engine as running, keeps the engine speed requested by
    // Artemis, holds the ticks while a pause is requested (D143), ends the round when asked (D144), applies the match setup requested between rounds (D286), gives the POV its turn (D340), sets the volume of the announcer (RE.1), records the telemetry of the call
    // and closes its last tick (ExecuteGameFrameDetour closes the others).
    // note: Without the ExecuteGameFrame hook it produces once per call that advanced ticks, so only the last tick of a frame is seen.
    // note: Game main thread only.
    class SimulationTicksDetour
    {
    private:
        using steady_clock = std::chrono::steady_clock;
        using nanoseconds = std::chrono::nanoseconds;

        using Log = Common::Log::System::Log;
        using TelemetryStore = Services::Telemetry::State::TelemetryStore;
        using AOBService = Engine::Base::Memory::System::AOBService;
        using OwnCameraService = Engine::Base::Memory::System::OwnCameraService;
        using LifecycleStore = Engine::Base::Lifecycle::State::LifecycleStore;
        using MatchSetupService = Engine::Base::MatchSetup::System::MatchSetupService;
        using PovService = Engine::Base::Pov::System::PovService;
        using AnnouncerService = Engine::Base::Audio::System::AnnouncerService;
        using PuppetService = Engine::Base::Puppet::System::PuppetService;
        using CaptureStore = Engine::Capture::State::CaptureStore;
        using SimulationTicksFunction = Engine::Capture::Type::SimulationTicksFunction;
        using EndRoundFunction = Engine::Capture::Type::EndRoundFunction;

    public:
        SimulationTicksDetour(Log& log, TelemetryStore& telemetryStore, AOBService& aobService,
            LifecycleStore& lifecycleStore, CaptureStore& captureStore, MatchSetupService& matchSetupService,
            PovService& povService, OwnCameraService& ownCameraService, AnnouncerService& announcerService, PuppetService& puppetService, ExecuteGameFrameDetour& executeGameFrameDetour) :
            m_Log(log), m_TelemetryStore(telemetryStore), m_AOBService(aobService),
            m_LifecycleStore(lifecycleStore), m_CaptureStore(captureStore),
            m_MatchSetupService(matchSetupService), m_PovService(povService), m_OwnCameraService(ownCameraService),
            m_AnnouncerService(announcerService), m_PuppetService(puppetService),
            m_ExecuteGameFrameDetour(executeGameFrameDetour) {}
        ~SimulationTicksDetour() = default;

        // Finds the target by signature and installs the hook. Does nothing if already installed.
        auto Install() -> void;

        // Removes the hook. Does nothing if not installed.
        auto Uninstall() -> void;

        // return: The address of SimulationTicks that Install found, or null when the hook is not installed.
        // note: The start of the function is overwritten by the hook, so whoever needs it later asks here and does not scan again.
        auto GetFunctionAddress() const -> void*;

    private:
        Log& m_Log;
        TelemetryStore& m_TelemetryStore;
        AOBService& m_AOBService;
        LifecycleStore& m_LifecycleStore;
        CaptureStore& m_CaptureStore;
        MatchSetupService& m_MatchSetupService;
        PovService& m_PovService;
        OwnCameraService& m_OwnCameraService;
        AnnouncerService& m_AnnouncerService;
        PuppetService& m_PuppetService;
        ExecuteGameFrameDetour& m_ExecuteGameFrameDetour;

        static inline SimulationTicksDetour* s_Instance{ nullptr };
        static inline std::atomic<int> s_InFlight{ 0 };
        static inline SimulationTicksFunction s_OriginalFunction{ nullptr };

        std::atomic<void*> m_FunctionAddress{ nullptr };
        std::atomic<bool> m_IsHookInstalled{ false };

        // Whether the time scale in the engine is one Artemis wrote. Game thread only.
        bool m_IsTimeScaleOverridden{ false };

        // Resolved on Install. Null if its signature was not found.
        EndRoundFunction m_EndRound{ nullptr };

        static auto __fastcall HookedSimulationTicks(int ticksToAdvance, float* remainingTime) -> void;

        // Writes the requested speed into the time globals when it differs. With no request, restores 1 once after an override.
        // note: The engine turns the scale into ticks before calling SimulationTicks, so a change applies from the next frame.
        // note: In theater the engine writes its own scale (g_GameTimeScale). A request fights it, so leave it at 0 there.
        auto ApplyTimeScale() -> void;

        // Ends the round as the end_round action of Megalo does, if a request is pending (D144).
        // note: Runs before the ticks of the frame, also in a pause. The engine ignores it when no round is running.
        auto ApplyEndRound() -> void;

        // Applies the match setup (preset, map variant and bots) requested during the match, at a round break only (D286). The service
        // does the checks and the writing, this only gives it the thread context.
        // note: Runs after ApplyEndRound, so a request made with an end of round is served in the frame the round ends. Also in a pause.
        auto ApplyMatchSetup() -> void;

        // Makes the view of user 0 show the player the Viewer asks for, or the local player when nobody asks (VW.9a, D340). The service compares
        // the view with the wanted player and calls the engine only when they differ.
        // note: Runs after ApplyMatchSetup, before the ticks of the frame. Also in a pause.
        auto ApplyPov() -> void;

        // Gives the own camera of the Viewer its turn (D399): puts user 0 on the debug director while the Viewer asks for it and gives the type back when it
        // stops. The service does nothing without a request.
        // note: Runs after ApplyPov, before the ticks of the frame. Also in a pause.
        auto ApplyOwnCamera() -> void;

        // Sets the gain of the announcer sound class when the requested volume asks for it (RE.1). The service does nothing at the default gain.
        // note: Runs after ApplyPov, before the ticks of the frame. Also in a pause. The engine command runs on the game thread, as the others.
        auto ApplyAnnouncer() -> void;

        // Serves the requests of the puppet probe (TEMPORAL RE-G1a): creates and deletes the puppets. The service does nothing without a request.
        // note: Runs after ApplyAnnouncer, before the ticks of the frame. Also in a pause. The matrices are written at the end of each tick, by Mod.
        auto ApplyPuppets() -> void;

        // Copies the puppets again with the write point After sim (RE-G1d), then writes their render slots (TEMPORAL RE-G1b), once per call of SimulationTicks.
        // note: Runs right after the original SimulationTicks returned, when no tick runs. The service writes nothing if the engine says a tick is running.
        auto ApplyPuppetSlots() -> void;
    };
}