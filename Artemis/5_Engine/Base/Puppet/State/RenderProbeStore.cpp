module Engine.Base.Puppet.State;
import :RenderProbe;

import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Engine::Base::Puppet::Type::RenderProbeReading;
}

namespace Engine::Base::Puppet::State
{
    auto RenderProbeStore::Publish(const RenderProbeReading& reading) -> void
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Reading = reading;
    }

    auto RenderProbeStore::Get() const -> RenderProbeReading
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Reading;
    }
}