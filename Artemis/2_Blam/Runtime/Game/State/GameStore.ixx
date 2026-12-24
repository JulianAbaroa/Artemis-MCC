export module Blam.Runtime.Game.State;

import Common.State.Type;
import Blam.Layout.Game.Type;
import Blam.Runtime.Game.Type;
import std;

namespace
{
    using Blam::Runtime::Game::Type::Alive::AliveGame;
    using Blam::Layout::Game::Type::Offset::k_EventRingSlots;
}

export namespace Blam::Runtime::Game::State
{
    // Holds the game globals of the last tick and the cursor of the event ring.
    // note: The cursor, the holes and the dropped count are written by the AI thread only, except for Cleanup.
    class GameStore : public Common::State::Type::Snapshot<AliveGame>
    {
    public:
        // return: Last sequence of the event ring already read, 0 before the first one of the engine.
        auto GetEventCursor() const -> std::uint32_t;
        auto SetEventCursor(std::uint32_t sequence) -> void;

        // return: Entries of the event ring overwritten before they were read, since the engine started.
        auto GetDroppedEvents() const -> std::uint64_t;
        auto AddDroppedEvents(std::uint64_t count) -> void;

        // Slots of the event ring the cursor passed while they had no entry: in a client the event of one may still arrive.
        auto IsEventHole(std::uint32_t slot) const -> bool;
        auto SetEventHole(std::uint32_t slot, bool isHole) -> void;
        auto ClearEventHoles() -> void;

        // Drops the published globals and resets the cursor, the holes and the dropped count.
        auto Cleanup() -> void;

    private:
        std::atomic<std::uint32_t> m_EventCursor{ 0 };
        std::atomic<std::uint64_t> m_DroppedEvents{ 0 };
        std::array<std::atomic<bool>, k_EventRingSlots> m_EventHoles{};
    };
}