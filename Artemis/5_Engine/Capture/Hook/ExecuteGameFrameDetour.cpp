module;

#include "External/minhook/include/MinHook.h"

module Engine.Capture.Hook;
import :ExecuteGameFrame;

import Engine.Base.Memory.Type;
import Engine.Base.Hook.System;
import Engine.Capture.Type;
import std;

namespace
{
    namespace Signature = Engine::Base::Memory::Type::Signature;

    using Engine::Capture::Type::ProducedTick;

    using Engine::Base::Hook::System::k_DrainTimeout;
}

namespace Engine::Capture::Hook
{
    auto __fastcall ExecuteGameFrameDetour::HookedExecuteGameFrame() -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        auto* self{ s_Instance };

        if (self->m_IsInSimulation)
        {
            // The previous tick of this call is complete once the next one starts.
            if (self->m_SimulationTicks > 0) self->CloseTick();
            self->m_SimulationTicks++;
        }

        s_OriginalFunction();
    }

    auto ExecuteGameFrameDetour::Install() -> bool
    {
        if (m_IsHookInstalled.load()) return true;
        s_Instance = this;

        void* functionAddress{ reinterpret_cast<void*>(
            m_AOBService.FindPattern(Signature::k_ExecuteGameFrame)) };
        m_FunctionAddress.store(functionAddress);

        if (!Engine::Base::Hook::System::InstallDetour(functionAddress,
            reinterpret_cast<void*>(&HookedExecuteGameFrame),
            reinterpret_cast<void**>(&s_OriginalFunction),
            "[ExecuteGameFrameDetour]", m_Log))
        {
            return false;
        }

        m_IsHookInstalled.store(true);
        return true;
    }

    auto ExecuteGameFrameDetour::Uninstall() -> void
    {
        if (!m_IsHookInstalled.load()) return;

        Engine::Base::Hook::System::DisableDetour(m_FunctionAddress.load());
        // note: Uninstalled from RaiseUnhook, which runs on the game thread inside DestroySubsystems, outside the tick loop, so no
        // call of this hook is in flight on that thread. On eject the tick wait wakes with the shutdown signal.
        if (!Engine::Base::Hook::System::WaitForDrain(s_InFlight, k_DrainTimeout))
        {
            m_Log.Message("[ExecuteGameFrameDetour] WARNING:"
                " A call was still running when the hook was removed.");
        }
        Engine::Base::Hook::System::RemoveDetour(m_FunctionAddress.load(),
            "[ExecuteGameFrameDetour]", m_Log);

        m_IsHookInstalled.store(false);
    }

    auto ExecuteGameFrameDetour::IsInstalled() const -> bool
    {
        return m_IsHookInstalled.load();
    }

    auto ExecuteGameFrameDetour::BeginSimulation() -> void
    {
        m_IsInSimulation = true;
        m_SimulationTicks = 0;
        m_SimulationWaitNs = 0;
    }

    auto ExecuteGameFrameDetour::EndSimulation() -> int
    {
        m_IsInSimulation = false;
        return m_SimulationTicks;
    }

    auto ExecuteGameFrameDetour::GetSimulationWaitNs() const -> std::uint64_t
    {
        return m_SimulationWaitNs;
    }

    auto ExecuteGameFrameDetour::SetTickProducer(TickProducer& tickProducer) -> void
    {
        m_TickProducer = &tickProducer;
    }

    auto ExecuteGameFrameDetour::CloseTick() -> void
    {
        this->ProduceTick();

        // The copy of the tick is complete and the game thread is between two ticks: the oracle runs after the read, as it did when the
        // AI thread read the tick (DA0272, DA0305).
        m_OracleService.Run();
    }

    auto ExecuteGameFrameDetour::ProduceTick() -> void
    {
        if (m_TickProducer == nullptr) return;

        auto start{ steady_clock::now() };
        const ProducedTick produced{ m_TickProducer->Produce() };
        auto end{ steady_clock::now() };

        const auto readNs{ static_cast<std::uint64_t>(std::chrono::duration_cast<nanoseconds>(end - start).count()) };
        m_SimulationWaitNs += readNs;
        m_TelemetryStore.RecordReadWait(readNs, produced.IsLost);
        m_TelemetryStore.RecordTickQueue(produced.CaptureNs, produced.QueueWaitNs, produced.QueueDepth);

        // A lost tick is counted here, when it happens: the next queued tick may be discarded and would take the count with it.
        if (produced.IsLost) m_TelemetryStore.RecordDroppedTicks(1);
    }
}