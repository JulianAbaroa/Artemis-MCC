export module DevTools.Workbench.Animator.System;

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Bridge.Codec.Tick.State;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::k_MaxLookNameBytes;
}

export namespace DevTools::Workbench::Animator::System
{
    // Draws the Animator tab (AN.1): the looks with a name, and the button that keeps the one of the local player.
    // note: Render thread. It only writes requests to the store of the looks. It knows nothing of the theater.
    class AnimatorUIService
    {
    private:
        using GhostLookStore = Engine::Render::DrawCapture::State::GhostLookStore;
        using TickStore = Bridge::Codec::Tick::State::TickStore;

    public:
        AnimatorUIService(GhostLookStore& lookStore, const TickStore& tickStore);
        ~AnimatorUIService() = default;

        AnimatorUIService(const AnimatorUIService&) = delete;
        auto operator=(const AnimatorUIService&) -> AnimatorUIService& = delete;

        // Draws the content of the Animator tab.
        auto Draw() -> void;

    private:
        GhostLookStore& m_LookStore;
        const TickStore& m_TickStore;

        std::array<char, k_MaxLookNameBytes + 1> m_LookName{};

        auto DrawLooks() -> void;
    };
}