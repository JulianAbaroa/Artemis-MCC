export module Blam.Layout.Snapshot.Type:Data;

import :Raw;
import :Objects;
import :Region;

import Blam.Layout.Object.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::Constant::k_PlacementSize;
}

export namespace Blam::Layout::Snapshot::Type
{
    // Kind id of the entry of the object table of the weapons. The flags are weapons, and a light snapshot keeps only the objects of this kind.
    // note: It is the value of Blam::MapModel::Definitions::Type::Object::ObjectKind::Weapon, which this project cannot import (a test checks it).
    inline constexpr std::uint8_t k_LightKindId{ 0x02 };

    // Levels of nesting of the chain of children the pose of a tick follows below a biped (DA0432). The capture keeps the siblings still to visit of each level,
    // and BuildPoseFrame stops at the same depth, so a chain deeper than this (the engine has none) is cut in both.
    inline constexpr std::size_t k_PoseChainDepth{ 64 };

    // Everything the tick reads from the game, copied at its start: the live objects and the regions of memory (or, when IsLight, the little the flags need).
    // note: Built by the capture on the AI thread and never modified once published. Reads never touch the game.
    struct Snapshot
    {
        // The thread context of the engine was already found.
        bool HasThreadContext{};
        // The object table was already found. Objects can still be empty (no live object).
        bool HasObjectTable{};

        // A light snapshot (Q101): only the objects of kind k_LightKindId and the regions IsLightRegion says, to date the events of the flags on the
        // ticks the pipeline does not run. The full pipeline never runs on one.
        bool IsLight{};

        // A light snapshot of a pose sample tick (DA0432): besides the light content it holds the region PlayerArray and the objects of the live player
        // bipeds, their parent and the chain of their children, so the pose frame of the tick can be built from it.
        bool IsPoseSample{};

        // Teardown epoch of the engine (LifecycleStore) when the capture began, so the services that report once per map load can tell
        // a new load without touching the engine. 0 in recordings.
        std::uint64_t TeardownEpoch{};

        // Every live object.
        RawObjectTable RawObjects{};

        // Indexed by RegionId.
        std::array<Region, k_RegionCount> Regions{};

        // return: Whether the region was copied.
        auto IsCaptured(RegionId id) const -> bool
        {
            return !Regions[static_cast<std::size_t>(id)].Bytes.empty();
        }

        // return: The value at offset from the start of the region, or a zero-initialized value if the region is missing or the value does not fit.
        template<typename T>
            requires std::is_trivially_copyable_v<T>
        auto Read(RegionId id, std::size_t offset) const -> T
        {
            T value{};

            const std::vector<std::uint8_t>& bytes{ Regions[static_cast<std::size_t>(id)].Bytes };
            if (offset <= bytes.size() && sizeof(T) <= bytes.size() - offset)
            {
                std::memcpy(&value, bytes.data() + offset, sizeof(T));
            }

            return value;
        }

        // return: The N values starting at offset from the start of the region, or zeros if the region is missing or they do not fit.
        template<typename T, std::size_t N>
            requires std::is_trivially_copyable_v<T>
        auto ReadArray(RegionId id, std::size_t offset) const -> std::array<T, N>
        {
            std::array<T, N> values{};

            const std::vector<std::uint8_t>& bytes{ Regions[static_cast<std::size_t>(id)].Bytes };
            if (offset <= bytes.size() && sizeof(values) <= bytes.size() - offset)
            {
                std::memcpy(values.data(), bytes.data() + offset, sizeof(values));
            }

            return values;
        }

        // return: The value at offset inside the placement, or nothing if the snapshot has no placements or it does not fit in the placement.
        template<typename T>
            requires std::is_trivially_copyable_v<T>
        auto ReadPlacement(std::size_t index, std::size_t offset) const -> std::optional<T>
        {
            if (offset + sizeof(T) > k_PlacementSize) return std::nullopt;

            const std::vector<std::uint8_t>& placements{ Regions[static_cast<std::size_t>(RegionId::Placements)].Bytes };

            const std::size_t start{ (index * k_PlacementSize) + offset };
            if (start + sizeof(T) > placements.size()) return std::nullopt;

            T value{};
            std::memcpy(&value, placements.data() + start, sizeof(T));

            return value;
        }
    };
}