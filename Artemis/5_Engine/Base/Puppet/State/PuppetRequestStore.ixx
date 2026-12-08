export module Engine.Base.Puppet.State:Request;

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Base::Puppet::Type::PuppetWritePoint;
    using Engine::Base::Puppet::Type::RenderSlotMode;
    using Engine::Base::Puppet::Type::k_OffsetDefault;
}

export namespace Engine::Base::Puppet::State
{
    // What the Viewer asks of the puppet probe (TEMPORAL RE-G1a): puppets to create, a request to delete them all, the controls and the biped they copy.
    // note: Atomics only: the render thread writes it and the game thread reads it. The controls stay between matches, the requests do not (Cleanup).
    class PuppetRequestStore
    {
    public:
        PuppetRequestStore() = default;
        ~PuppetRequestStore() = default;

        PuppetRequestStore(const PuppetRequestStore&) = delete;
        auto operator=(const PuppetRequestStore&) -> PuppetRequestStore& = delete;

        // Asks for more puppets.
        auto AddSpawns(std::uint32_t count) -> void;

        // return: The puppets asked for since the last call, and forgets them.
        auto TakeSpawns() -> std::uint32_t;

        // Asks for puppets to be created one per Update until the engine refuses one or the probe limit is reached (RE-G1f).
        auto RequestSpawnUntilFail() -> void;

        // return: Whether that was asked for since the last call, and forgets it.
        auto TakeSpawnUntilFail() -> bool;

        // Asks for every puppet to be deleted.
        auto RequestDeleteAll() -> void;

        // return: Whether a deletion was asked for since the last call, and forgets it.
        auto TakeDeleteAll() -> bool;

        // param offset: World units between puppets. Clamped to k_OffsetMin..k_OffsetMax, a value that is not a number counts as the default.
        auto SetOffset(float offset) -> void;
        auto GetOffset() const -> float;

        // Whether a puppet is taken out of Havok as soon as it is created. On by default.
        auto SetPhysicsOff(bool isOff) -> void;
        auto IsPhysicsOff() const -> bool;

        // Whether the matrices of the source are copied onto the puppets at the end of each tick. On by default.
        auto SetMatrixWrite(bool isOn) -> void;
        auto IsMatrixWrite() const -> bool;

        // What is written in the slots of the interpolation buffer the render reads (RE-G1b, RE-G1e). Valid by default.
        auto SetRenderSlotMode(RenderSlotMode mode) -> void;
        auto GetRenderSlotMode() const -> RenderSlotMode;

        // Whether the children of a puppet (its weapon) are deleted right after it is created (RE-G1f). Off by default.
        auto SetNoWeapon(bool isOn) -> void;
        auto IsNoWeapon() const -> bool;

        // Whether the colors and the permutations of the source are copied onto the puppets (RE-G1b). On by default.
        auto SetCopyAppearance(bool isOn) -> void;
        auto IsCopyAppearance() const -> bool;

        // Where the matrices are copied again (RE-G1d). After sim by default.
        auto SetWritePoint(PuppetWritePoint point) -> void;
        auto GetWritePoint() const -> PuppetWritePoint;

        // Whether the probe clears the update bit of the entries of the puppets before the ticks of each frame (RE-G1d). Off by default.
        auto SetFreezeUpdate(bool isOn) -> void;
        auto IsFreezeUpdate() const -> bool;

        // Sets the biped the puppets copy, none for no one. The game thread validates it before it reads it.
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

        // Drops the requests, the hide and the source. The controls stay.
        auto Cleanup() -> void;

    private:
        std::atomic<std::uint32_t> m_PendingSpawns{ 0 };
        std::atomic<bool> m_IsDeleteAllPending{ false };
        std::atomic<bool> m_IsSpawnUntilFailPending{ false };
        std::atomic<bool> m_IsNoWeapon{ false };
        std::atomic<float> m_Offset{ k_OffsetDefault };
        std::atomic<bool> m_IsPhysicsOff{ true };
        std::atomic<bool> m_IsMatrixWrite{ true };
        std::atomic<RenderSlotMode> m_RenderSlotMode{ RenderSlotMode::Valid };
        std::atomic<bool> m_IsCopyAppearance{ true };
        std::atomic<PuppetWritePoint> m_WritePoint{ PuppetWritePoint::AfterSim };
        std::atomic<bool> m_IsFreezeUpdate{ false };
        std::atomic<std::uint32_t> m_SourceBiped{ k_NoHandle };

        // An ObjectHide packed in 64 bits (the handle and the hidden bit), so a reader never sees half of one.
        std::atomic<bool> m_IsHideAvailable{ false };
        std::atomic<std::uint64_t> m_HideRequest{ k_NoHandle };
        std::atomic<std::uint64_t> m_HideApplied{ k_NoHandle };
    };
}