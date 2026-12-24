module Blam.Runtime.Game.State;

namespace
{
    using Common::State::Type::Snapshot;
    using Blam::Runtime::Game::Type::Alive::AliveGame;
}

namespace Blam::Runtime::Game::State
{
    auto GameStore::GetEventCursor() const -> std::uint32_t
    {
        return m_EventCursor.load();
    }

    auto GameStore::SetEventCursor(std::uint32_t sequence) -> void
    {
        m_EventCursor.store(sequence);
    }

    auto GameStore::GetDroppedEvents() const -> std::uint64_t
    {
        return m_DroppedEvents.load();
    }

    auto GameStore::AddDroppedEvents(std::uint64_t count) -> void
    {
        m_DroppedEvents.fetch_add(count);
    }

    auto GameStore::IsEventHole(std::uint32_t slot) const -> bool
    {
        return m_EventHoles[slot].load();
    }

    auto GameStore::SetEventHole(std::uint32_t slot, bool isHole) -> void
    {
        m_EventHoles[slot].store(isHole);
    }

    auto GameStore::ClearEventHoles() -> void
    {
        for (std::atomic<bool>& hole : m_EventHoles) hole.store(false);
    }

    auto GameStore::Cleanup() -> void
    {
        this->Snapshot<AliveGame>::Cleanup();
        m_EventCursor.store(0);
        m_DroppedEvents.store(0);
        this->ClearEventHoles();
    }
}