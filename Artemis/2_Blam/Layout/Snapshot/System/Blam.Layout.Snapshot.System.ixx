export module Blam.Layout.Snapshot.System;

import Common.Engine.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import Blam.Layout.Snapshot.Type;
import std;

export namespace Blam::Layout::Snapshot::System
{
    // return: The light snapshot (Snapshot::IsLight) of a full one: the same flags, the objects of kind k_LightKindId in their order and the regions
    // IsLightRegion says, with the same content CaptureService::CaptureLight copies from the game. The other regions are empty.
    // param sampleEveryTicks: The period of the pose samples in game ticks (DA0431), 0 for none. See IsPoseSample.
    // note: On a pose sample tick the light snapshot also holds the pose objects (SelectPoseObjects) and the region PlayerArray (IsPoseSample).
    auto MakeLight(const Type::Snapshot& full, std::uint32_t sampleEveryTicks = 0) -> Type::Snapshot;

    // return: Whether the tick of the TimeGlobals of the snapshot is a pose sample tick: the period is not 0 and the engine tick is a multiple of it.
    // note: The capture and MakeLight decide with this one function.
    auto IsPoseSample(const Type::Snapshot& snapshot, std::uint32_t sampleEveryTicks) -> bool;

    // Walks the objects the pose frame of a tick needs besides the weapons (DA0432): for each player slot in use with a live biped, the biped, the
    // object it is attached to and the chain of its children (ChildHandle, NextSiblingHandle, recursively), as BuildPoseFrame walks them.
    // param players: The bytes of the region PlayerArray.
    // param copy: Called with each handle to visit. It returns the bytes of the datum of the object, and the same bytes again when it is called for a
    // handle it already copied. It returns nothing when no live object has that handle, which ends the chain it was walking.
    // note: A handle is visited more than once only when the links make a loop, and the walk stops after k_MaxObjects visits. No recursion. The bytes copy
    // returns are used before the next call of copy, which can invalidate them.
    // return: How many siblings it did not visit because the chain was nested deeper than k_PoseChainDepth levels (0 with every real object).
    template <typename Copy>
    auto SelectPoseObjects(std::span<const std::uint8_t> players, Copy&& copy) -> std::uint32_t
    {
        using Common::Engine::Type::k_MaxObjects;
        using Common::Engine::Type::k_MaxPlayers;
        using Common::Engine::Type::k_NoHandle;
        using Blam::Layout::Player::Type::Size::k_Base;
        namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
        namespace PlayerOffset = Blam::Layout::Player::Type::Offset;

        const auto ReadHandleAt = [](std::span<const std::uint8_t> bytes, std::size_t offset) -> std::uint32_t
        {
            if (offset + sizeof(std::uint32_t) > bytes.size()) return k_NoHandle;

            std::uint32_t handle{};
            std::memcpy(&handle, bytes.data() + offset, sizeof(handle));
            return handle;
        };

        std::uint32_t budget{ k_MaxObjects };
        std::uint32_t dropped{ 0 };

        // Walks a chain of siblings with the children of each, depth first, with a stack of its own: it runs on the game thread, so no recursion.
        // The stack holds the siblings still to visit. One that does not fit is not visited.
        const auto walkChain = [&](std::uint32_t first) -> void
        {
            std::array<std::uint32_t, Type::k_PoseChainDepth> pending{};
            std::size_t count{ 0 };

            std::uint32_t handle{ first };
            while (budget > 0)
            {
                if (handle == k_NoHandle)
                {
                    if (count == 0) return;

                    handle = pending[--count];
                    continue;
                }

                --budget;
                const std::span<const std::uint8_t> datum{ copy(handle) };
                if (datum.empty())
                {
                    handle = k_NoHandle;
                    continue;
                }

                const std::uint32_t sibling{ ReadHandleAt(datum, ObjeOffset::k_NextSiblingHandle) };
                if (sibling != k_NoHandle)
                {
                    if (count < pending.size()) pending[count++] = sibling;
                    else ++dropped;
                }
                handle = ReadHandleAt(datum, ObjeOffset::k_ChildHandle);
            }
        };

        for (std::size_t index{ 0 }; index < k_MaxPlayers && budget > 0; ++index)
        {
            const std::size_t entry{ index * k_Base };
            if (entry + k_Base > players.size()) break;

            std::uint16_t salt{};
            std::memcpy(&salt, players.data() + entry + PlayerOffset::k_Handle, sizeof(salt));
            if (salt == 0) continue;

            const std::uint32_t biped{ ReadHandleAt(players, entry + PlayerOffset::k_AliveBipedHandle) };
            if (biped == k_NoHandle) continue;

            --budget;
            const std::span<const std::uint8_t> datum{ copy(biped) };
            if (datum.empty()) continue;

            // The links are read now: the bytes of a datum are valid only until the next copy, which can grow the arena of the snapshot.
            const std::uint32_t parent{ ReadHandleAt(datum, ObjeOffset::k_ParentHandle) };
            const std::uint32_t child{ ReadHandleAt(datum, ObjeOffset::k_ChildHandle) };
            if (parent != k_NoHandle && budget > 0)
            {
                --budget;
                copy(parent);
            }

            walkChain(child);
        }
        return dropped;
    }

    // Writes the header of a .sdump file (DA0202).
    // param bridgeLayoutHash: The hash of the layout of the .tdump written beside this file.
    // return: Bytes written.
    auto WriteFileHeader(std::ostream& stream, std::uint64_t bridgeLayoutHash, std::string_view startTime,
        std::string_view source) -> std::uint64_t;

    // Writes one record: what changed in the snapshot against the one of the previous record, byte by byte.
    // param flags: k_SnapshotFirstAfterLoad and k_SnapshotViewerActive. The snapshot sets the other flags.
    // param loadInfo: Written only with k_SnapshotFirstAfterLoad.
    // return: Bytes written.
    // note: The state keeps the snapshot as the base of the next record only if the stream is still good afterwards.
    auto WriteRecord(std::ostream& stream, const std::shared_ptr<const Type::Snapshot>& snapshot, std::uint64_t generation,
        std::uint32_t droppedBefore, std::uint32_t flags, const std::optional<Type::SnapshotLoadInfo>& loadInfo,
        Type::SnapshotWriterState& state) -> std::uint64_t;

    // Writes the footer of a complete .sdump file.
    // return: Bytes written.
    auto WriteFooter(std::ostream& stream, const Type::SnapshotDumpFooter& footer) -> std::uint64_t;

    // Reads and checks the header of a .sdump file.
    // return: Empty when the file can be read, else why not (not a .sdump, other version, other layout of the regions).
    auto OpenReader(std::istream& stream, Type::SnapshotReaderState& state) -> std::string;

    // Reads the next record and rebuilds its snapshot, identical to the recorded one, with the objects inserted in ascending
    // index order as the capture does.
    // return: The record, or why there is none: footer read (End), file cut (Cut) or corrupt (Error). Never throws on bad data.
    // note: After End the footer is in the state.
    auto ReadRecord(std::istream& stream, Type::SnapshotReaderState& state) -> Type::SnapshotReadResult;
}