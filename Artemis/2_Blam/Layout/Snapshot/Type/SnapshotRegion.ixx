export module Blam.Layout.Snapshot.Type:Region;

import Common.Engine.Type;
import Blam.Layout.Action.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import Blam.Layout.Interaction.Type;
import std;

namespace
{
    using Common::Engine::Type::k_MaxPlayers;
    using Common::Engine::Type::k_MaxLocalUsers;
    using Blam::Layout::Action::Type::Offset::k_AppliedActionsOffset;
    using Blam::Layout::Action::Type::Size::k_MaxActionPlayers;
    using Blam::Layout::Action::Type::Size::k_PlayerActionSize;
    using Blam::Layout::Object::Type::Constant::k_MappingGlobalsSize;
    using Blam::Layout::Object::Type::Constant::k_TimeGlobalsSize;
    using Blam::Layout::Object::Type::Constant::k_GameEngineGlobalsSize;
    using Blam::Layout::Object::Type::Constant::k_EventGlobalsSize;
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsSize;
    using Blam::Layout::Object::Type::Constant::k_MaxPlacements;
    using Blam::Layout::Object::Type::Constant::k_PlacementSize;
    using Blam::Layout::Object::Type::Constant::k_MaxMegaloObjects;
    using Blam::Layout::Object::Type::Constant::k_MegaloObjectSize;
    using Blam::Layout::Player::Type::Size::k_Base;
    using Blam::Layout::Interaction::Type::Offset::k_OutputUserStride;
}

export namespace Blam::Layout::Snapshot::Type
{
    // Block of game memory that is copied whole into the snapshot, one per structure the tick reads field by field.
    // note: The order is the index in Snapshot::Regions.
    enum class RegionId : std::uint8_t
    {
        PlayerArray,
        PlayerMapping,
        Interaction,
        TimeGlobals,
        GameEngineGlobals,
        EventGlobals,
        Placements,
        GameGlobals,
        // Elements of the megalo objects data array: the Megalo state of each object (DA0250).
        MegaloObjects,
        // The mask and the 16 actions the simulation applied in the tick (DA0371, DA0249: the whole block, the interaction at +0x54 of each
        // action is the first reader). Layout: Blam.Layout.Action.Type k_AppliedMaskOffset and k_AppliedActionsOffset.
        // note: Not memory the capture reads: Engine.Capture copies it from the owner of the applied actions through a port, and leaves
        // it empty without one and in recordings made before it existed. The actions are those of the same tick as the rest of the
        // Snapshot (the hook publishes them before the engine applies them, inside the tick, and the capture closes the tick after).
        PlayerActions
    };

    // Number of regions, the size of Snapshot::Regions.
    inline constexpr std::size_t k_RegionCount{ 10 };

    // One block of game memory as it was when the snapshot was taken.
    struct Region
    {
        // Address the bytes were copied from. Only for tools and logs, nothing reads memory with it.
        std::uintptr_t OriginalAddress{};
        // Empty when the region was not captured.
        std::vector<std::uint8_t> Bytes{};
    };

    // return: Whether a light snapshot (Snapshot::IsLight) copies the region: the ones the flag pass reads, which are the game clock
    // (EngineTick), the game engine globals (round, team mapping and scores) and the megalo objects (the state of each flag).
    constexpr auto IsLightRegion(RegionId id) -> bool
    {
        return id == RegionId::TimeGlobals || id == RegionId::GameEngineGlobals || id == RegionId::MegaloObjects;
    }

    // return: Bytes that Capture copies for the region: the whole block the engine registers, or the whole array (DA0249).
    // note: A field read later is then already in the recordings made before it.
    constexpr auto RegionSize(RegionId id) -> std::size_t
    {
        switch (id)
        {
        case RegionId::PlayerArray: return k_MaxPlayers * k_Base;
        case RegionId::PlayerMapping: return k_MappingGlobalsSize;
        case RegionId::Interaction: return k_MaxLocalUsers * k_OutputUserStride;
        case RegionId::TimeGlobals: return k_TimeGlobalsSize;
        case RegionId::GameEngineGlobals: return k_GameEngineGlobalsSize;
        case RegionId::EventGlobals: return k_EventGlobalsSize;
        case RegionId::Placements: return static_cast<std::size_t>(k_MaxPlacements) * k_PlacementSize;
        case RegionId::GameGlobals: return k_GameGlobalsSize;
        case RegionId::MegaloObjects: return k_MaxMegaloObjects * k_MegaloObjectSize;
        case RegionId::PlayerActions: return k_AppliedActionsOffset + (k_MaxActionPlayers * k_PlayerActionSize);
        }

        return 0;
    }
}