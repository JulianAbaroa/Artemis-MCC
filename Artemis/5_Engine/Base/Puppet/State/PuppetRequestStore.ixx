export module Engine.Base.Puppet.State:Request;

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Engine::Base::Puppet::Type::ObjectHide;
}

export namespace Engine::Base::Puppet::State
{
    // The hide state of the draw capture and the draw recipe (TEMPORAL RE-G2a) and the object they work on. The puppets of RE-G1 it was made for were
    // removed on 2026-12-12 (A22 sec. 17).
    // note: Atomics only: the render thread writes it and the game thread reads it. Cleanup drops all of it between matches.
    class PuppetRequestStore
    {
    public:
        PuppetRequestStore() = default;
        ~PuppetRequestStore() = default;

        PuppetRequestStore(const PuppetRequestStore&) = delete;
        auto operator=(const PuppetRequestStore&) -> PuppetRequestStore& = delete;

        // Sets the object the draw capture and the draw recipe work on (the player the Viewer follows), none for no one.
        auto SetSourceBiped(std::uint32_t bipedHandle) -> void;
        auto GetSourceBiped() const -> std::uint32_t;

        // The hide of the draw capture (RE-G2a). The capture asks for the state of an object and the game thread applies it in its next Update, then
        // publishes what it applied. Availability is set by the puppet service when it found object_hide.
        auto SetHideAvailable(bool isAvailable) -> void;
        auto IsHideAvailable() const -> bool;
        auto SetHideRequest(const ObjectHide& request) -> void;
        auto GetHideRequest() const -> ObjectHide;
        auto SetHideApplied(const ObjectHide& applied) -> void;
        auto GetHideApplied() const -> ObjectHide;

        // Drops the hide request and what was applied, without touching the object (the engine deletes it when the map unloads).
        auto ClearHide() -> void;

        // Drops the hide and the source.
        auto Cleanup() -> void;

    private:
        std::atomic<std::uint32_t> m_SourceBiped{ k_NoHandle };

        // An ObjectHide packed in 64 bits (the handle and the hidden bit), so a reader never sees half of one.
        std::atomic<bool> m_IsHideAvailable{ false };
        std::atomic<std::uint64_t> m_HideRequest{ k_NoHandle };
        std::atomic<std::uint64_t> m_HideApplied{ k_NoHandle };
    };
}