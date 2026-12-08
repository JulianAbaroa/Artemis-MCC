module Engine.Base.Puppet.State;
import :Status;

import Engine.Base.Puppet.Type;
import std;

namespace
{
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
            .WriteNanoseconds = m_WriteNanoseconds.load(std::memory_order_relaxed) };
    }
}