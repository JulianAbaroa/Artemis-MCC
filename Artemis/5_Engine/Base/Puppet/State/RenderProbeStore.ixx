export module Engine.Base.Puppet.State:RenderProbe;

import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Engine::Base::Puppet::Type::RenderProbeReading;
}

export namespace Engine::Base::Puppet::State
{
    // What the render probe read (TEMPORAL RE-G1c). The thread that draws publishes it at every Present and the panel of the Workbench reads it.
    // note: Neither thread is the game thread, which never touches this store, so a mutex is enough.
    class RenderProbeStore
    {
    public:
        RenderProbeStore() = default;
        ~RenderProbeStore() = default;

        RenderProbeStore(const RenderProbeStore&) = delete;
        auto operator=(const RenderProbeStore&) -> RenderProbeStore& = delete;

        auto Publish(const RenderProbeReading& reading) -> void;
        auto Get() const -> RenderProbeReading;

    private:
        mutable std::mutex m_Mutex{};
        RenderProbeReading m_Reading{};
    };
}