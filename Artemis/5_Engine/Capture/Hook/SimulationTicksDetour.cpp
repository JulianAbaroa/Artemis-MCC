module;

#include <windows.h>
#include "External/minhook/include/MinHook.h"

module Engine.Capture.Hook;
import :SimulationTicks;

import Engine.Base.Memory.Type;
import Engine.Base.Lifecycle.Type;
import Engine.Base.Hook.System;
import Blam.Layout.Object.Type;
import std;

namespace
{
    namespace Signature = Engine::Base::Memory::Type::Signature;
    using Engine::Base::Lifecycle::Type::Status;

    using Engine::Base::Hook::System::k_DrainTimeout;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextTimeGlobalsOffset;
    using Blam::Layout::Object::Type::Constant::k_TimeGlobalsScaleOffset;
    constexpr float k_DefaultTimeScale{ 1.0f };

    // Arguments of the end_round action of Megalo: no fixed winner, reason 0 (DA0144).
    constexpr std::int32_t k_EndRoundNoWinner{ -1 };
    constexpr std::int32_t k_EndRoundScriptReason{ 0 };
}

namespace Engine::Capture::Hook
{
    auto __fastcall SimulationTicksDetour::HookedSimulationTicks(int ticksToAdvance, float* remainingTime) -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        auto* self{ s_Instance };
        auto& frameDetour{ self->m_ExecuteGameFrameDetour };
        const bool isCounting{ frameDetour.IsInstalled() };

        self->m_LifecycleStore.SetStatus(Status::Running);
        self->ApplyTimeScale();
        self->ApplyFilmSpeed();
        self->ApplyEndRound();
        self->ApplyMatchSetup();
        self->ApplyPov();
        self->ApplyOwnCamera();
        self->WatchRequests();
        self->ApplyAnnouncer();
        self->ApplyObjectHide();

        // A pause runs the frame without ticks (DA0143): the engine returns at once when asked for none, and the time left is dropped
        // as its own pause check does, so nothing piles up for the frames after it.
        const bool isPaused{ self->m_LifecycleStore.IsPauseRequested() };
        const int requestedTicks{ isPaused ? 0 : ticksToAdvance };

        if (isCounting) frameDetour.BeginSimulation();

        // note: On a frame the tick gate held, callNs includes the wait of the hold (up to k_LockstepHoldBudget).
        auto start{ steady_clock::now() };
        s_OriginalFunction(requestedTicks, remainingTime);
        auto end{ steady_clock::now() };

        if (isPaused)
        {
            if (remainingTime != nullptr) *remainingTime = 0.0f;
            self->m_LifecycleStore.AddPausedFrame();
        }

        const auto callNs{ static_cast<std::uint64_t>(std::chrono::duration_cast<nanoseconds>(end - start).count()) };

        if (!isCounting)
        {
            const int ticks{ (std::max)(requestedTicks, 0) };
            self->m_TelemetryStore.RecordSimTick(ticks, callNs);
            if (ticks > 0) frameDetour.ProduceTick();

            // One tick is produced per call, so the others of a call that ran several are not captured: they count as lost.
            if (ticks > 1) self->m_TelemetryStore.RecordDroppedTicks(static_cast<std::uint64_t>(ticks - 1));
            return;
        }

        // The engine can stop before ticksToAdvance (pause, menus), so the hook count is the real one.
        const int ticks{ frameDetour.EndSimulation() };
        const std::uint64_t waitNs{ frameDetour.GetSimulationWaitNs() };

        self->m_TelemetryStore.RecordSimTick(ticks, callNs > waitNs ? callNs - waitNs : 0);

        // The last tick of the call is complete now.
        if (ticks > 0) frameDetour.CloseTick();
    }

    auto SimulationTicksDetour::ApplyTimeScale() -> void
    {
        const float requested{ m_LifecycleStore.GetRequestedTimeScale() };
        if (requested <= 0.0f && !m_IsTimeScaleOverridden) return;

        const std::uintptr_t threadContext{ m_CaptureStore.GetThreadContext() };
        if (threadContext == 0) return;

        const std::uintptr_t timeGlobals{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextTimeGlobalsOffset) };
        if (timeGlobals == 0) return;

        auto* scale{ reinterpret_cast<float*>(timeGlobals + k_TimeGlobalsScaleOffset) };
        const float target{ requested > 0.0f ? requested : k_DefaultTimeScale };

        if (*scale != target) *scale = target;

        m_IsTimeScaleOverridden = requested > 0.0f;
    }

    auto SimulationTicksDetour::ApplyFilmSpeed() -> void
    {
        m_FilmSpeedService.Update(m_CaptureStore.GetThreadContext(), steady_clock::now());
    }

    auto SimulationTicksDetour::ApplyEndRound() -> void
    {
        if (!m_LifecycleStore.TakeEndRound()) return;

        if (m_EndRound == nullptr || m_CaptureStore.GetThreadContext() == 0)
        {
            m_Log.Message("[SimulationTicksDetour] WARNING: End of round dropped (no engine function or no game).");
            return;
        }

        m_EndRound(k_EndRoundNoWinner, false, k_EndRoundScriptReason);
        m_Log.Message("[SimulationTicksDetour] INFO: Round ended on request.");
    }

    auto SimulationTicksDetour::ApplyMatchSetup() -> void
    {
        m_MatchSetupService.UpdateBreak(m_CaptureStore.GetThreadContext());
    }

    auto SimulationTicksDetour::ApplyPov() -> void
    {
        m_PovService.Update(m_CaptureStore.GetThreadContext());
    }

    auto SimulationTicksDetour::ApplyOwnCamera() -> void
    {
        m_OwnCameraService.Update(m_CaptureStore.GetThreadContext());
    }

    auto SimulationTicksDetour::WatchRequests() -> void
    {
        m_RequestWatchService.Update(GetCurrentThreadId(), steady_clock::now());
    }

    auto SimulationTicksDetour::ApplyAnnouncer() -> void
    {
        m_AnnouncerService.Update(m_CaptureStore.GetThreadContext());
    }

    auto SimulationTicksDetour::ApplyObjectHide() -> void
    {
        m_PuppetService.Update(m_CaptureStore.GetThreadContext());
    }

    auto SimulationTicksDetour::Install() -> void
    {
        if (m_IsHookInstalled.load()) return;
        s_Instance = this;

        m_EndRound = reinterpret_cast<EndRoundFunction>(m_AOBService.FindPattern(Signature::k_EndRound));

        void* functionAddress{ reinterpret_cast<void*>(
            m_AOBService.FindPattern(Signature::k_SimulationTicks)) };
        m_FunctionAddress.store(functionAddress);

        if (!Engine::Base::Hook::System::InstallDetour(functionAddress,
            reinterpret_cast<void*>(&HookedSimulationTicks),
            reinterpret_cast<void**>(&s_OriginalFunction),
            "[SimulationTicksDetour]", m_Log))
        {
            return;
        }

        m_IsHookInstalled.store(true);
    }

    auto SimulationTicksDetour::GetFunctionAddress() const -> void*
    {
        return m_IsHookInstalled.load() ? m_FunctionAddress.load() : nullptr;
    }

    auto SimulationTicksDetour::Uninstall() -> void
    {
        if (!m_IsHookInstalled.load()) return;

        Engine::Base::Hook::System::DisableDetour(m_FunctionAddress.load());
        // note: Uninstalled from RaiseUnhook, which runs on the game thread inside DestroySubsystems, outside the tick loop, so no
        // call of this hook is in flight on that thread. On eject the tick wait wakes with the shutdown signal.
        if (!Engine::Base::Hook::System::WaitForDrain(s_InFlight, k_DrainTimeout))
        {
            m_Log.Message("[SimulationTicksDetour] WARNING:"
                " A call was still running when the hook was removed.");
        }
        Engine::Base::Hook::System::RemoveDetour(m_FunctionAddress.load(),
            "[SimulationTicksDetour]", m_Log);

        m_IsHookInstalled.store(false);
        s_Instance = nullptr;
    }
}