module Engine.Base.Puppet.State;
import :Status;

import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Engine::Base::Puppet::Type::PuppetBudget;
    using Engine::Base::Puppet::Type::PuppetHandles;
    using Engine::Base::Puppet::Type::PuppetStatus;
}

namespace Engine::Base::Puppet::State
{
    auto PuppetStatusStore::Publish(const PuppetStatus& status) -> void
    {
        m_Alive.store(status.Alive, std::memory_order_relaxed);
        m_Requested.store(status.Requested, std::memory_order_relaxed);
        m_Created.store(status.Created, std::memory_order_relaxed);
        m_Failed.store(status.Failed, std::memory_order_relaxed);
        m_WritesPerTick.store(status.WritesPerTick, std::memory_order_relaxed);
        m_Faults.store(status.Faults, std::memory_order_relaxed);
        m_WriteNanoseconds.store(status.WriteNanoseconds, std::memory_order_relaxed);
        m_SlotsWritten.store(status.SlotsWritten, std::memory_order_relaxed);
        m_SlotsNoBuffer.store(status.SlotsNoBuffer, std::memory_order_relaxed);
        m_SlotsInactive.store(status.SlotsInactive, std::memory_order_relaxed);
        m_SlotsInsideTick.store(status.SlotsInsideTick, std::memory_order_relaxed);
        m_SlotsForeign.store(status.SlotsForeign, std::memory_order_relaxed);
        m_SlotsInvalid.store(status.SlotsInvalid, std::memory_order_relaxed);
        m_AppearanceCopied.store(status.AppearanceCopied, std::memory_order_relaxed);
        m_AppearanceSkipped.store(status.AppearanceSkipped, std::memory_order_relaxed);
        m_FirstHandle.store(status.FirstHandle, std::memory_order_relaxed);
        m_SourceHandle.store(status.SourceHandle, std::memory_order_relaxed);
        m_FirstDeltaX.store(status.FirstDelta.X, std::memory_order_relaxed);
        m_FirstDeltaY.store(status.FirstDelta.Y, std::memory_order_relaxed);
        m_FirstDeltaZ.store(status.FirstDelta.Z, std::memory_order_relaxed);
        m_FrozenPuppets.store(status.FrozenPuppets, std::memory_order_relaxed);
        m_FreezeRestored.store(status.FreezeRestored, std::memory_order_relaxed);
        m_SlotPuppets.store(status.SlotPuppets, std::memory_order_relaxed);
        m_SlotsSourceInvalid.store(status.SlotsSourceInvalid, std::memory_order_relaxed);
        m_SlotNanoseconds.store(status.SlotNanoseconds, std::memory_order_relaxed);
        m_SlotBytes.store(status.SlotBytes, std::memory_order_relaxed);
    }

    auto PuppetStatusStore::Get() const -> PuppetStatus
    {
        return PuppetStatus{
            .Alive = m_Alive.load(std::memory_order_relaxed),
            .Requested = m_Requested.load(std::memory_order_relaxed),
            .Created = m_Created.load(std::memory_order_relaxed),
            .Failed = m_Failed.load(std::memory_order_relaxed),
            .WritesPerTick = m_WritesPerTick.load(std::memory_order_relaxed),
            .Faults = m_Faults.load(std::memory_order_relaxed),
            .WriteNanoseconds = m_WriteNanoseconds.load(std::memory_order_relaxed),
            .SlotsWritten = m_SlotsWritten.load(std::memory_order_relaxed),
            .SlotsNoBuffer = m_SlotsNoBuffer.load(std::memory_order_relaxed),
            .SlotsInactive = m_SlotsInactive.load(std::memory_order_relaxed),
            .SlotsInsideTick = m_SlotsInsideTick.load(std::memory_order_relaxed),
            .SlotsForeign = m_SlotsForeign.load(std::memory_order_relaxed),
            .SlotsInvalid = m_SlotsInvalid.load(std::memory_order_relaxed),
            .AppearanceCopied = m_AppearanceCopied.load(std::memory_order_relaxed),
            .AppearanceSkipped = m_AppearanceSkipped.load(std::memory_order_relaxed),
            .FirstHandle = m_FirstHandle.load(std::memory_order_relaxed),
            .SourceHandle = m_SourceHandle.load(std::memory_order_relaxed),
            .FirstDelta = { m_FirstDeltaX.load(std::memory_order_relaxed), m_FirstDeltaY.load(std::memory_order_relaxed), m_FirstDeltaZ.load(std::memory_order_relaxed) },
            .FrozenPuppets = m_FrozenPuppets.load(std::memory_order_relaxed),
            .FreezeRestored = m_FreezeRestored.load(std::memory_order_relaxed),
            .SlotPuppets = m_SlotPuppets.load(std::memory_order_relaxed),
            .SlotsSourceInvalid = m_SlotsSourceInvalid.load(std::memory_order_relaxed),
            .SlotNanoseconds = m_SlotNanoseconds.load(std::memory_order_relaxed),
            .SlotBytes = m_SlotBytes.load(std::memory_order_relaxed) };
    }

    auto PuppetStatusStore::PublishHandles(const PuppetHandles& handles) -> void
    {
        std::lock_guard<std::mutex> lock(m_HandlesMutex);
        m_Handles = handles;
    }

    auto PuppetStatusStore::GetHandles() const -> PuppetHandles
    {
        std::lock_guard<std::mutex> lock(m_HandlesMutex);
        return m_Handles;
    }

    auto PuppetStatusStore::PublishBudget(const PuppetBudget& budget) -> void
    {
        std::lock_guard<std::mutex> lock(m_BudgetMutex);
        m_Budget = budget;
    }

    auto PuppetStatusStore::GetBudget() const -> PuppetBudget
    {
        std::lock_guard<std::mutex> lock(m_BudgetMutex);
        return m_Budget;
    }
}