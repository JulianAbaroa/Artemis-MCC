export module Engine.Base.Puppet.State:Status;

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Engine::Base::Puppet::Type::PuppetBudget;
    using Engine::Base::Puppet::Type::PuppetHandles;
    using Engine::Base::Puppet::Type::PuppetStatus;
}

export namespace Engine::Base::Puppet::State
{
    // What the puppet probe reports to the Viewer (TEMPORAL RE-G1a). The game thread publishes it, the render thread reads it.
    // note: One atomic per field, so a read can mix two publications. It is a display, not a decision.
    class PuppetStatusStore
    {
    public:
        PuppetStatusStore() = default;
        ~PuppetStatusStore() = default;

        PuppetStatusStore(const PuppetStatusStore&) = delete;
        auto operator=(const PuppetStatusStore&) -> PuppetStatusStore& = delete;

        auto Publish(const PuppetStatus& status) -> void;
        auto Get() const -> PuppetStatus;

        // The handles of the puppets alive, for the thread that draws (RE-G1e). The game thread publishes them when they change.
        auto PublishHandles(const PuppetHandles& handles) -> void;
        auto GetHandles() const -> PuppetHandles;

        // What the engine had left at the last creation or at the failure (RE-G1f).
        auto PublishBudget(const PuppetBudget& budget) -> void;
        auto GetBudget() const -> PuppetBudget;

    private:
        std::atomic<std::uint32_t> m_Alive{ 0 };
        std::atomic<std::uint32_t> m_Requested{ 0 };
        std::atomic<std::uint32_t> m_Created{ 0 };
        std::atomic<std::uint32_t> m_Failed{ 0 };
        std::atomic<std::uint32_t> m_WritesPerTick{ 0 };
        std::atomic<std::uint32_t> m_Faults{ 0 };
        std::atomic<std::uint64_t> m_WriteNanoseconds{ 0 };
        std::atomic<std::uint64_t> m_SlotsWritten{ 0 };
        std::atomic<std::uint64_t> m_SlotsNoBuffer{ 0 };
        std::atomic<std::uint64_t> m_SlotsInactive{ 0 };
        std::atomic<std::uint64_t> m_SlotsInsideTick{ 0 };
        std::atomic<std::uint64_t> m_SlotsForeign{ 0 };
        std::atomic<std::uint64_t> m_SlotsInvalid{ 0 };
        std::atomic<std::uint64_t> m_AppearanceCopied{ 0 };
        std::atomic<std::uint64_t> m_AppearanceSkipped{ 0 };
        std::atomic<std::uint32_t> m_FirstHandle{ k_NoHandle };
        std::atomic<std::uint32_t> m_SourceHandle{ k_NoHandle };
        std::atomic<float> m_FirstDeltaX{ 0.0f };
        std::atomic<float> m_FirstDeltaY{ 0.0f };
        std::atomic<float> m_FirstDeltaZ{ 0.0f };
        std::atomic<std::uint32_t> m_FrozenPuppets{ 0 };
        std::atomic<std::uint64_t> m_FreezeRestored{ 0 };
        std::atomic<std::uint32_t> m_SlotPuppets{ 0 };
        std::atomic<std::uint64_t> m_SlotsSourceInvalid{ 0 };
        std::atomic<std::uint64_t> m_SlotNanoseconds{ 0 };
        std::atomic<std::uint64_t> m_SlotBytes{ 0 };

        mutable std::mutex m_HandlesMutex{};
        PuppetHandles m_Handles{};

        mutable std::mutex m_BudgetMutex{};
        PuppetBudget m_Budget{};
    };
}