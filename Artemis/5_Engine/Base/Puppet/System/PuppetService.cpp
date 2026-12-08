module;

#include <windows.h>

module Engine.Base.Puppet.System;

import Common.Engine.Type;
import Common.Math.System;
import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import std;

namespace
{
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;

    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_MaxObjects;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_SaltShift;
    using Common::Math::Type::Vec3;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Memory::Type::Signature::k_CreateObjectPrologue;
    using Engine::Base::Memory::Type::Signature::k_CreateObjectRva;
    using Engine::Base::Memory::Type::Signature::k_InitObjectCreationParametersPrologue;
    using Engine::Base::Memory::Type::Signature::k_InitObjectCreationParametersRva;
    using Engine::Base::Memory::Type::Signature::k_ObjectDeletePrologue;
    using Engine::Base::Memory::Type::Signature::k_ObjectDeleteRva;
    using Engine::Base::Memory::Type::Signature::k_ObjectHidePrologue;
    using Engine::Base::Memory::Type::Signature::k_ObjectHideRva;
    using Engine::Base::Memory::Type::Signature::k_ObjectSetPhysicsDisabledPrologue;
    using Engine::Base::Memory::Type::Signature::k_ObjectSetPhysicsDisabledRva;
    using Engine::Base::Memory::Type::Signature::k_PuppetWindow;
    using Engine::Base::Puppet::Type::CreateObjectFunction;
    using Engine::Base::Puppet::Type::InitObjectCreationParametersFunction;
    using Engine::Base::Puppet::Type::ObjectDeleteFunction;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Base::Puppet::Type::ObjectHideAction;
    using Engine::Base::Puppet::Type::ObjectHideFunction;
    using Engine::Base::Puppet::Type::ObjectSetPhysicsDisabledFunction;
    using Engine::Base::Puppet::Type::k_CreationForwardOffset;
    using Engine::Base::Puppet::Type::k_CreationParametersSize;
    using Engine::Base::Puppet::Type::k_CreationPositionOffset;
    using Engine::Base::Puppet::Type::k_CreationUpOffset;
    using Engine::Base::Memory::Type::FrameClock::k_ThreadContextRenderStateOffset;
    using Engine::Base::Memory::Type::Signature::k_InterpolationBufferRva;
    using Engine::Base::Puppet::Type::FreezeDecision;
    using Engine::Base::Puppet::Type::PuppetSlotOutcome;
    using Engine::Base::Puppet::Type::PuppetWritePoint;
    using Engine::Base::Puppet::Type::k_EntryUpdateBit;
    using Engine::Base::Puppet::Type::k_FreezeLogMax;
    using Engine::Base::Puppet::Type::RenderSlotMode;
    using Engine::Base::Puppet::Type::RenderSlotSkip;
    using Engine::Base::Puppet::Type::k_InterpolationSlotTagOffset;
    using Engine::Base::Puppet::Type::k_RenderSlotModeCount;
    using Engine::Base::Puppet::Type::k_SlotFlagsRva;
    using Engine::Base::Puppet::Type::k_SlotFlagsSecondRva;
    using Engine::Base::Puppet::Type::k_SlotLogPeriod;
    using Engine::Base::Puppet::Type::k_AppearanceDumpBytes;
    using Engine::Base::Puppet::Type::k_InterpolationFrameCount;
    using Engine::Base::Puppet::Type::k_InterpolationFrameStride;
    using Engine::Base::Puppet::Type::k_InterpolationSlotHandleOffset;
    using Engine::Base::Puppet::Type::k_InterpolationSlotMatricesOffset;
    using Engine::Base::Puppet::Type::k_InterpolationSlotMaxNodes;
    using Engine::Base::Puppet::Type::k_InterpolationSlotStride;
    using Engine::Base::Puppet::Type::k_ObjectPoolDumpWords;
    using Engine::Base::Puppet::Type::k_RenderStateCurrentFrameOffset;
    using Engine::Base::Puppet::Type::k_RenderStateInsideTickOffset;
    using Engine::Base::Puppet::Type::k_RenderStatePreviousFrameOffset;
    using Engine::Base::Puppet::Type::k_ThreadContextObjectPoolOffset;
    using Engine::Base::Puppet::Type::k_DetailLogDelay;
    using Engine::Base::Puppet::Type::k_DetailLogMax;
    using Engine::Base::Puppet::Type::k_PlacementRadius;
    using Engine::Base::Puppet::Type::k_HavokArrayDumpWords;
    using Engine::Base::Puppet::Type::k_HavokComponentBodyCountOffset;
    using Engine::Base::Puppet::Type::k_HavokComponentFlagsOffset;
    using Engine::Base::Puppet::Type::k_HavokComponentStride;
    using Engine::Base::Puppet::Type::k_HavokComponentsRva;
    using Engine::Base::Puppet::Type::k_MaxPuppets;
    using Engine::Base::Puppet::Type::k_BudgetLogPeriod;
    using Engine::Base::Puppet::Type::k_ChildrenMax;
    using Engine::Base::Puppet::Type::k_HavokArrayCapacityOffset;
    using Engine::Base::Puppet::Type::k_HavokArrayInUseOffset;
    using Engine::Base::Puppet::Type::k_ObjectPoolFreeBytesOffset;
    using Engine::Base::Puppet::Type::k_PoolFailureMargin;
    using Engine::Base::Puppet::Type::k_PuppetUp;
    using Engine::Base::Puppet::Type::k_WriteLogPeriod;
    using Engine::Base::Puppet::Type::PuppetActions;
    using Engine::Base::Puppet::Type::PuppetBudget;
    using Engine::Base::Puppet::Type::PuppetChildren;
    using Engine::Base::Puppet::Type::PuppetFailure;
    using Engine::Base::Puppet::Type::PuppetPendingKept;
    using Engine::Base::Puppet::Type::PuppetStatus;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Object::Type::Constant::k_DataArrayCapacity;
    using Blam::Layout::Object::Type::Constant::k_DataArrayData;
    using Blam::Layout::Object::Type::Constant::k_DataArrayLiveCount;
    using Blam::Layout::Object::Type::Constant::k_EntryAddressOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryDatumSizeOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryFlagsOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySaltOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySize;
    using Blam::Layout::Object::Type::Constant::k_MinDatumSize;
    using Blam::Layout::Object::Type::Constant::k_ObjectDataTableOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextObjectDataOffset;

    // Where an object lives, as the object table says at this moment. Never kept across ticks.
    struct DatumView
    {
        std::uintptr_t Address{ 0 };
        std::uintptr_t EntryAddress{ 0 };
        std::uint16_t EntryFlags{ 0 };
        std::uint16_t Size{ 0 };
    };

    // What the probe reads of the source to place and tag a puppet.
    struct SourcePose
    {
        std::uint32_t Tag{ 0 };
        std::uint32_t Parent{ k_NoHandle };
        Vec3 Origin{};
        Vec3 Forward{};
    };

    // What the probe logs of a puppet.
    struct Detail
    {
        std::uint32_t Tag{ 0 };
        std::uint32_t Flags{ 0 };
        std::uint32_t Flags2{ 0 };
        std::uint32_t State{ 0 };
        std::uint32_t Child{ k_NoHandle };
        std::uint32_t Havok{ k_NoHandle };
        std::uint32_t HavokFlags{ 0 };
        std::int32_t HavokBodies{ 0 };
    };

    struct CreateResult
    {
        std::uint32_t Handle{ k_NoHandle };
        bool IsFault{ false };
    };

    // The matrices of a puppet after they were copied: where the block starts and how many nodes it has.
    struct CopiedBlock
    {
        std::uintptr_t Matrices{ 0 };
        std::size_t Nodes{ 0 };
    };

    struct AppearanceOutcome
    {
        std::uint32_t Copied{ 0 };
        std::uint32_t Skipped{ 0 };
        bool IsFault{ false };
    };

    // The blocks the probe copies as appearance: the color block (descriptor 0x188) and the region permutations (0x17C), each as the offsets of its size
    // and of its offset inside the datum.
    // Wait between two looks at whether the game thread applied the show of the hidden object.
    constexpr std::chrono::milliseconds k_HideReleasePoll{ 5 };

    constexpr std::array<std::pair<std::size_t, std::size_t>, 2> k_AppearanceBlocks{ {
        { ObjeOffset::k_Block188Size, ObjeOffset::k_Block188Offset }, { ObjeOffset::k_RegionStateSize, ObjeOffset::k_RegionStateOffset } } };

    // What the log shows of the appearance of the source and of a puppet.
    struct AppearanceDump
    {
        std::uint16_t SourceColorSize{ 0 };
        std::uint16_t PuppetColorSize{ 0 };
        std::uint16_t SourceRegionSize{ 0 };
        std::uint16_t PuppetRegionSize{ 0 };
        std::size_t SourceLength{ 0 };
        std::size_t PuppetLength{ 0 };
        std::array<std::uint8_t, k_AppearanceDumpBytes> SourceBytes{};
        std::array<std::uint8_t, k_AppearanceDumpBytes> PuppetBytes{};
    };

    enum class CopyResult : std::uint8_t
    {
        Done,
        Skipped,
        Fault
    };

    // Exception filter: only an access violation is handled, anything else goes on to its own handler.
    auto FilterAccessViolation(unsigned long exceptionCode) -> int
    {
        return exceptionCode == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
    }

    // Looks the handle up in the object table of the game thread. The salt of the entry must be the one of the handle, so a handle of an object that
    // was deleted (and its slot reused) is not found.
    // note: Guarded: it reads engine memory.
    auto FindDatum(std::uintptr_t threadContext, std::uint32_t handle, DatumView& view) -> bool
    {
        __try
        {
            const std::uintptr_t objectArray{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextObjectDataOffset) };
            if (objectArray == 0) return false;

            const std::uintptr_t table{ *reinterpret_cast<const std::uintptr_t*>(objectArray + k_ObjectDataTableOffset) };
            const std::int32_t capacity{ *reinterpret_cast<const std::int32_t*>(objectArray + k_DataArrayCapacity) };
            const std::uint32_t index{ handle & k_HandleIndexMask };
            if (table == 0 || capacity <= 0 || index >= static_cast<std::uint32_t>(capacity)) return false;

            const std::uintptr_t entry{ table + (index * k_EntrySize) };
            const std::uint16_t salt{ *reinterpret_cast<const std::uint16_t*>(entry + k_EntrySaltOffset) };
            if (salt == 0 || salt != (handle >> k_SaltShift)) return false;

            const std::uintptr_t address{ *reinterpret_cast<const std::uintptr_t*>(entry + k_EntryAddressOffset) };
            const std::uint16_t size{ *reinterpret_cast<const std::uint16_t*>(entry + k_EntryDatumSizeOffset) };
            if (address == 0 || size < k_MinDatumSize) return false;

            view = DatumView{ .Address = address, .EntryAddress = entry, .EntryFlags = *reinterpret_cast<const std::uint16_t*>(entry + k_EntryFlagsOffset), .Size = size };
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // What clearing the update bit of an entry did.
    struct FreezeOutcome
    {
        std::uint16_t Before{ 0 };
        std::uint16_t After{ 0 };
        FreezeDecision Decision{};
        bool IsFault{ false };
    };

    // Clears the update bit in the flags of the entry of the object (the handle with its salt verified).
    // return: False when the object is not in the table. A fault is in the outcome.
    // note: Guarded: it writes engine memory.
    auto ClearUpdateBit(std::uintptr_t threadContext, std::uint32_t handle, bool wasFrozen, FreezeOutcome& outcome) -> bool
    {
        DatumView view{};
        if (!FindDatum(threadContext, handle, view)) return false;

        __try
        {
            auto* flags{ reinterpret_cast<std::uint16_t*>(view.EntryAddress + k_EntryFlagsOffset) };
            outcome.Before = *flags;
            outcome.Decision = Engine::Base::Puppet::System::DecideFreeze(*flags, wasFrozen);
            if (outcome.Decision.IsChanged) *flags = outcome.Decision.Flags;
            outcome.After = *flags;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            outcome.IsFault = true;
        }

        return true;
    }

    auto ReadSourcePose(const DatumView& datum, SourcePose& pose) -> bool
    {
        __try
        {
            pose.Tag = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_TagHandle);
            pose.Parent = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_ParentHandle);
            pose.Origin = *reinterpret_cast<const Vec3*>(datum.Address + ObjeOffset::k_Origin);
            pose.Forward = *reinterpret_cast<const Vec3*>(datum.Address + ObjeOffset::k_Forward);
            return Common::Math::System::IsFinite(pose.Origin) && Common::Math::System::IsFinite(pose.Forward);
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // Reads what the log shows of a puppet, with its Havok component when it has one.
    auto ReadDetail(std::uintptr_t gameModule, const DatumView& datum, Detail& detail) -> bool
    {
        __try
        {
            detail.Tag = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_TagHandle);
            detail.Flags = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_Unknown4);
            detail.Flags2 = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_ObjectFlags2);
            detail.State = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_StateFlags);
            detail.Child = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_ChildHandle);
            detail.Havok = *reinterpret_cast<const std::uint32_t*>(datum.Address + ObjeOffset::k_HavokComponentHandle);
            if (detail.Havok == k_NoHandle) return true;

            const std::uintptr_t array{ *reinterpret_cast<const std::uintptr_t*>(gameModule + k_HavokComponentsRva) };
            const std::uintptr_t data{ *reinterpret_cast<const std::uintptr_t*>(array + k_DataArrayData) };
            const std::uintptr_t component{ data + ((detail.Havok & k_HandleIndexMask) * k_HavokComponentStride) };
            detail.HavokFlags = *reinterpret_cast<const std::uint32_t*>(component + k_HavokComponentFlagsOffset);
            detail.HavokBodies = *reinterpret_cast<const std::int32_t*>(component + k_HavokComponentBodyCountOffset);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    auto ReadHavokArray(std::uintptr_t gameModule, std::array<std::uint64_t, k_HavokArrayDumpWords>& words) -> bool
    {
        __try
        {
            const std::uintptr_t array{ *reinterpret_cast<const std::uintptr_t*>(gameModule + k_HavokComponentsRva) };
            if (array == 0) return false;

            std::memcpy(words.data(), reinterpret_cast<const void*>(array), sizeof(words));
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // Asks the engine for an object of the tag at the place, facing forward and upright.
    auto CallCreate(InitObjectCreationParametersFunction init, CreateObjectFunction create, std::uint32_t tag, const Vec3& position, const Vec3& forward)
        -> CreateResult
    {
        alignas(16) std::array<std::uint8_t, k_CreationParametersSize> parameters{};

        __try
        {
            init(parameters.data(), tag, k_NoHandle, nullptr);
            std::memcpy(parameters.data() + k_CreationPositionOffset, &position, sizeof(Vec3));
            std::memcpy(parameters.data() + k_CreationForwardOffset, &forward, sizeof(Vec3));
            std::memcpy(parameters.data() + k_CreationUpOffset, &k_PuppetUp, sizeof(Vec3));
            return CreateResult{ .Handle = create(parameters.data()), .IsFault = false };
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return CreateResult{ .Handle = k_NoHandle, .IsFault = true };
        }
    }

    // return: False if the engine function faulted.
    auto CallSetPhysicsDisabled(ObjectSetPhysicsDisabledFunction setPhysicsDisabled, std::uint32_t handle, bool isDisabled) -> bool
    {
        __try
        {
            setPhysicsDisabled(handle, isDisabled);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // return: False if the engine function faulted.
    auto CallDelete(ObjectDeleteFunction deleteObject, std::uint32_t handle) -> bool
    {
        __try
        {
            deleteObject(handle);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // return: False if the engine function faulted.
    auto CallHide(ObjectHideFunction hide, std::uint32_t handle, bool isHidden) -> bool
    {
        __try
        {
            hide(handle, isHidden);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // Copies the node matrices of the source onto the puppet with the translation moved by delta, and the origin and the center of the bounding sphere
    // (which the culling reads) with it. Skipped when the tags differ, when there are no nodes or when a block does not fit in its datum.
    auto CopyMatrices(const DatumView& source, const DatumView& puppet, const Vec3& delta, CopiedBlock& block) -> CopyResult
    {
        __try
        {
            if (*reinterpret_cast<const std::uint32_t*>(source.Address + ObjeOffset::k_TagHandle) !=
                *reinterpret_cast<const std::uint32_t*>(puppet.Address + ObjeOffset::k_TagHandle)) return CopyResult::Skipped;

            const std::uint16_t sourceBlockSize{ *reinterpret_cast<const std::uint16_t*>(source.Address + ObjeOffset::k_NodeMatricesSize) };
            const std::uint16_t sourceBlockOffset{ *reinterpret_cast<const std::uint16_t*>(source.Address + ObjeOffset::k_NodeMatricesOffset) };
            const std::uint16_t puppetBlockSize{ *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_NodeMatricesSize) };
            const std::uint16_t puppetBlockOffset{ *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_NodeMatricesOffset) };

            const std::size_t nodes{ Engine::Base::Puppet::System::CountPuppetNodes(sourceBlockSize, puppetBlockSize) };
            if (nodes == 0) return CopyResult::Skipped;

            const std::size_t bytes{ nodes * sizeof(BoneMatrix) };
            if (sourceBlockOffset + bytes > source.Size || puppetBlockOffset + bytes > puppet.Size) return CopyResult::Skipped;

            const auto* from{ reinterpret_cast<const BoneMatrix*>(source.Address + sourceBlockOffset) };
            auto* to{ reinterpret_cast<BoneMatrix*>(puppet.Address + puppetBlockOffset) };
            block = CopiedBlock{ .Matrices = reinterpret_cast<std::uintptr_t>(to), .Nodes = nodes };
            for (std::size_t node{ 0 }; node < nodes; ++node)
            {
                to[node] = Engine::Base::Puppet::System::TranslateBoneMatrix(from[node], delta);
            }

            *reinterpret_cast<Vec3*>(puppet.Address + ObjeOffset::k_Origin) =
                Common::Math::System::Add(*reinterpret_cast<const Vec3*>(source.Address + ObjeOffset::k_Origin), delta);
            *reinterpret_cast<Vec3*>(puppet.Address + ObjeOffset::k_BoundingCenter) =
                Common::Math::System::Add(*reinterpret_cast<const Vec3*>(source.Address + ObjeOffset::k_BoundingCenter), delta);
            return CopyResult::Done;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return CopyResult::Fault;
        }
    }

    // Writes the matrices in the slot of the puppet of the current and of the previous frame of the interpolation buffer, the two the render reads. A slot
    // that is not the puppet's (another handle) is left alone: its other fields (tag, the five vectors) are never touched.
    auto WriteSlotsOfPuppet(std::uintptr_t gameModule, std::uintptr_t threadContext, std::uint32_t handle, const CopiedBlock& block) -> PuppetSlotOutcome
    {
        PuppetSlotOutcome outcome{};
        if (!Engine::Base::Puppet::System::IsRenderSlotNodeCountValid(block.Nodes))
        {
            outcome.Skip = RenderSlotSkip::Invalid;
            return outcome;
        }

        __try
        {
            const std::uintptr_t buffer{ gameModule != 0 ? *reinterpret_cast<const std::uintptr_t*>(gameModule + k_InterpolationBufferRva) : 0 };
            if (buffer == 0)
            {
                outcome.Skip = RenderSlotSkip::NoBuffer;
                return outcome;
            }

            // The render state of the thread: the frames to write and whether the interpolation is in use.
            const std::uintptr_t state{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextRenderStateOffset) };
            const auto* bytes{ reinterpret_cast<const std::uint8_t*>(state) };
            if (state == 0)
            {
                outcome.Skip = RenderSlotSkip::Inactive;
                return outcome;
            }

            // The byte is 1 while a tick runs: the engine fills the slots then.
            if (bytes[k_RenderStateInsideTickOffset] != 0)
            {
                outcome.Skip = RenderSlotSkip::InsideTick;
                return outcome;
            }

            const std::array<std::size_t, 2> frames{ bytes[k_RenderStateCurrentFrameOffset], bytes[k_RenderStatePreviousFrameOffset] };
            for (const std::size_t frame : frames)
            {
                const std::optional<std::uintptr_t> slot{ Engine::Base::Puppet::System::FindInterpolationSlot(buffer, frame, handle) };
                if (!slot)
                {
                    outcome.Skip = RenderSlotSkip::Invalid;
                    return outcome;
                }

                if (*reinterpret_cast<const std::uint32_t*>(*slot + k_InterpolationSlotHandleOffset) != handle)
                {
                    ++outcome.Foreign;
                    continue;
                }

                std::memcpy(reinterpret_cast<void*>(*slot + k_InterpolationSlotMatricesOffset), reinterpret_cast<const void*>(block.Matrices), block.Nodes * sizeof(BoneMatrix));
                ++outcome.Written;
            }

            return outcome;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            outcome.IsFault = true;
            return outcome;
        }
    }

    // What the Valid mode copies from: the slots of the source in the two frames the render reads and where the flag words are.
    struct SlotSource
    {
        std::uintptr_t Buffer{ 0 };
        std::array<std::size_t, 2> Frames{};
        std::array<std::uintptr_t, 2> Slots{};
        std::uintptr_t CopiedFlags{ 0 };
        std::uintptr_t WrittenFlags{ 0 };
    };

    // Reads the render state and checks that the source has a slot to copy in the current and in the previous frame (RE-G1e).
    // return: Skip says why nothing can be written (no buffer, no state, inside a tick, source slot not copyable), None when slots is filled.
    auto PrepareValidSlots(std::uintptr_t gameModule, std::uintptr_t threadContext, std::uint32_t sourceHandle, bool isSourceAlive, SlotSource& slots) -> PuppetSlotOutcome
    {
        PuppetSlotOutcome outcome{};
        __try
        {
            const std::uintptr_t buffer{ gameModule != 0 ? *reinterpret_cast<const std::uintptr_t*>(gameModule + k_InterpolationBufferRva) : 0 };
            if (buffer == 0)
            {
                outcome.Skip = RenderSlotSkip::NoBuffer;
                return outcome;
            }

            const std::uintptr_t state{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextRenderStateOffset) };
            const auto* bytes{ reinterpret_cast<const std::uint8_t*>(state) };
            if (state == 0)
            {
                outcome.Skip = RenderSlotSkip::Inactive;
                return outcome;
            }

            if (bytes[k_RenderStateInsideTickOffset] != 0)
            {
                outcome.Skip = RenderSlotSkip::InsideTick;
                return outcome;
            }

            if (!isSourceAlive)
            {
                outcome.Skip = RenderSlotSkip::SourceInvalid;
                return outcome;
            }

            slots.Buffer = buffer;
            slots.Frames = { bytes[k_RenderStateCurrentFrameOffset], bytes[k_RenderStatePreviousFrameOffset] };
            slots.CopiedFlags = gameModule + k_SlotFlagsRva;
            slots.WrittenFlags = gameModule + k_SlotFlagsSecondRva;

            for (std::size_t frame{ 0 }; frame < slots.Frames.size(); ++frame)
            {
                const std::optional<std::uintptr_t> slot{ Engine::Base::Puppet::System::FindInterpolationSlot(buffer, slots.Frames[frame], sourceHandle) };
                if (!slot)
                {
                    outcome.Skip = RenderSlotSkip::Invalid;
                    return outcome;
                }

                // The flag is read after FindInterpolationSlot bounded the index below k_MaxObjects.
                const std::uint32_t sourceFlag{ *reinterpret_cast<const std::uint32_t*>(slots.CopiedFlags + ((sourceHandle & k_HandleIndexMask) * sizeof(std::uint32_t))) };
                const std::uint32_t slotHandle{ *reinterpret_cast<const std::uint32_t*>(*slot + k_InterpolationSlotHandleOffset) };
                if (!Engine::Base::Puppet::System::IsSourceFrameCopyable(slotHandle, sourceHandle, sourceFlag))
                {
                    outcome.Skip = RenderSlotSkip::SourceInvalid;
                    return outcome;
                }

                slots.Slots[frame] = *slot;
            }

            return outcome;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            outcome.IsFault = true;
            return outcome;
        }
    }

    // return: How many nodes the slots of a puppet take: those CopyMatrices copies, 0 when the tags differ.
    auto ReadSlotNodes(const DatumView& source, const DatumView& puppet) -> std::size_t
    {
        __try
        {
            if (*reinterpret_cast<const std::uint32_t*>(source.Address + ObjeOffset::k_TagHandle) !=
                *reinterpret_cast<const std::uint32_t*>(puppet.Address + ObjeOffset::k_TagHandle)) return 0;

            return Engine::Base::Puppet::System::CountPuppetNodes(*reinterpret_cast<const std::uint16_t*>(source.Address + ObjeOffset::k_NodeMatricesSize),
                *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_NodeMatricesSize));
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return 0;
        }
    }

    // Writes the slot of the puppet in the two frames from the slots of the source, then marks it valid: the frames first, the flags last, so a fault leaves the
    // flags as they were. Written is the frames done.
    auto WriteValidSlotsOfPuppet(const SlotSource& slots, std::uint32_t handle, const Vec3& delta, std::size_t nodes) -> PuppetSlotOutcome
    {
        PuppetSlotOutcome outcome{};
        if (!Engine::Base::Puppet::System::IsRenderSlotNodeCountValid(nodes))
        {
            outcome.Skip = RenderSlotSkip::Invalid;
            return outcome;
        }

        __try
        {
            std::array<std::uintptr_t, 2> destinations{};
            for (std::size_t frame{ 0 }; frame < destinations.size(); ++frame)
            {
                const std::optional<std::uintptr_t> slot{ Engine::Base::Puppet::System::FindInterpolationSlot(slots.Buffer, slots.Frames[frame], handle) };
                if (!slot)
                {
                    outcome.Skip = RenderSlotSkip::Invalid;
                    return outcome;
                }

                destinations[frame] = *slot;
            }

            // note: With no tick in the call the two frames are the ones the render may be reading now, with plain stores. That is benign only because the
            // content is the same as the last write (same source slot, same delta). A delta or tag change can show one torn frame, accepted in the probe.
            for (std::size_t frame{ 0 }; frame < destinations.size(); ++frame)
            {
                Engine::Base::Puppet::System::WriteValidSlot(destinations[frame], slots.Slots[frame], handle, delta, nodes);
                ++outcome.Written;
            }

            Engine::Base::Puppet::System::MarkSlotValid(slots.CopiedFlags, slots.WrittenFlags, handle);
            return outcome;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            outcome.IsFault = true;
            return outcome;
        }
    }

    // Reads where the node matrices of the puppet are now and how many there are, as the last copy left them.
    auto ReadMatrixBlock(const DatumView& puppet, CopiedBlock& block) -> bool
    {
        __try
        {
            const std::uint16_t size{ *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_NodeMatricesSize) };
            const std::uint16_t offset{ *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_NodeMatricesOffset) };
            const std::size_t nodes{ size / sizeof(BoneMatrix) };
            if (nodes == 0 || offset + (nodes * sizeof(BoneMatrix)) > puppet.Size) return false;

            block = CopiedBlock{ .Matrices = puppet.Address + offset, .Nodes = nodes };
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // Copies the color block and the region block of the source onto the puppet when each one has the same size in both and fits in both datums.
    auto CopyAppearance(const DatumView& source, const DatumView& puppet) -> AppearanceOutcome
    {
        AppearanceOutcome outcome{};

        __try
        {
            for (const auto& [sizeOffset, blockOffset] : k_AppearanceBlocks)
            {
                const std::uint16_t sourceSize{ *reinterpret_cast<const std::uint16_t*>(source.Address + sizeOffset) };
                const std::uint16_t sourceOffset{ *reinterpret_cast<const std::uint16_t*>(source.Address + blockOffset) };
                const std::uint16_t puppetSize{ *reinterpret_cast<const std::uint16_t*>(puppet.Address + sizeOffset) };
                const std::uint16_t puppetOffset{ *reinterpret_cast<const std::uint16_t*>(puppet.Address + blockOffset) };

                if (!Engine::Base::Puppet::System::CanCopyBlock(sourceSize, sourceOffset, source.Size, puppetSize, puppetOffset, puppet.Size))
                {
                    ++outcome.Skipped;
                    continue;
                }

                std::memcpy(reinterpret_cast<void*>(puppet.Address + puppetOffset), reinterpret_cast<const void*>(source.Address + sourceOffset), sourceSize);
                ++outcome.Copied;
            }

            return outcome;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            outcome.IsFault = true;
            return outcome;
        }
    }

    // Reads what the log shows of the appearance: the two sizes of each object and the first bytes of its color block (as many as it has, up to the dump).
    auto ReadAppearance(const DatumView& source, const DatumView& puppet, AppearanceDump& dump) -> bool
    {
        __try
        {
            dump.SourceColorSize = *reinterpret_cast<const std::uint16_t*>(source.Address + ObjeOffset::k_Block188Size);
            dump.PuppetColorSize = *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_Block188Size);
            dump.SourceRegionSize = *reinterpret_cast<const std::uint16_t*>(source.Address + ObjeOffset::k_RegionStateSize);
            dump.PuppetRegionSize = *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_RegionStateSize);

            const std::uint16_t sourceOffset{ *reinterpret_cast<const std::uint16_t*>(source.Address + ObjeOffset::k_Block188Offset) };
            const std::uint16_t puppetOffset{ *reinterpret_cast<const std::uint16_t*>(puppet.Address + ObjeOffset::k_Block188Offset) };

            dump.SourceLength = (std::min)(static_cast<std::size_t>(dump.SourceColorSize), k_AppearanceDumpBytes);
            dump.PuppetLength = (std::min)(static_cast<std::size_t>(dump.PuppetColorSize), k_AppearanceDumpBytes);
            if (sourceOffset + dump.SourceLength > source.Size) dump.SourceLength = 0;
            if (puppetOffset + dump.PuppetLength > puppet.Size) dump.PuppetLength = 0;

            std::memcpy(dump.SourceBytes.data(), reinterpret_cast<const void*>(source.Address + sourceOffset), dump.SourceLength);
            std::memcpy(dump.PuppetBytes.data(), reinterpret_cast<const void*>(puppet.Address + puppetOffset), dump.PuppetLength);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // return: The pointer of the thread context to the object pool and its first bytes. False when it cannot be read.
    auto ReadObjectPool(std::uintptr_t threadContext, std::uintptr_t& pool, std::array<std::uint64_t, k_ObjectPoolDumpWords>& words) -> bool
    {
        __try
        {
            pool = *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextObjectPoolOffset);
            if (pool == 0) return false;

            std::memcpy(words.data(), reinterpret_cast<const void*>(pool), sizeof(words));
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // A cell of the square spiral the puppets stand in: x to the right of the source and y ahead of it, in cells.
    struct SpiralCell
    {
        int X{ 0 };
        int Y{ 0 };
    };

    // return: The cell at this position of the square spiral that starts at the source cell (index 0). Ring k holds the 8 * k cells at Chebyshev distance k,
    // from (k, 1 - k) up the right side, then left along the top, down the left side and right along the bottom to (k, -k).
    auto GetSpiralCell(std::size_t index) -> SpiralCell
    {
        if (index == 0) return SpiralCell{};

        int ring{ 1 };
        while (index >= static_cast<std::size_t>((2 * ring + 1) * (2 * ring + 1))) ++ring;

        const int position{ static_cast<int>(index) - ((2 * ring - 1) * (2 * ring - 1)) };
        const int side{ 2 * ring };
        switch (position / side)
        {
        case 0: return SpiralCell{ .X = ring, .Y = 1 - ring + position };
        case 1: return SpiralCell{ .X = ring - 1 - (position - side), .Y = ring };
        case 2: return SpiralCell{ .X = -ring, .Y = ring - 1 - (position - (2 * side)) };
        default: return SpiralCell{ .X = 1 - ring + (position - (3 * side)), .Y = -ring };
        }
    }

    // return: The u32 of the datum at the offset. False when it cannot be read.
    auto ReadDatumWord(const DatumView& datum, std::size_t offset, std::uint32_t& value) -> bool
    {
        __try
        {
            value = *reinterpret_cast<const std::uint32_t*>(datum.Address + offset);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // return: The free bytes of the pool of objects. False when it cannot be read.
    auto ReadPoolFree(std::uintptr_t threadContext, std::uint64_t& freeBytes) -> bool
    {
        __try
        {
            const std::uintptr_t pool{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextObjectPoolOffset) };
            if (pool == 0) return false;

            freeBytes = *reinterpret_cast<const std::uint64_t*>(pool + k_ObjectPoolFreeBytesOffset);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // return: The capacity and the live count of the object table. False when it cannot be read.
    auto ReadTableCounts(std::uintptr_t threadContext, std::uint32_t& capacity, std::uint32_t& used) -> bool
    {
        __try
        {
            const std::uintptr_t objectArray{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextObjectDataOffset) };
            if (objectArray == 0) return false;

            capacity = *reinterpret_cast<const std::uint32_t*>(objectArray + k_DataArrayCapacity);
            used = *reinterpret_cast<const std::uint32_t*>(objectArray + k_DataArrayLiveCount);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // return: What the engine has left in the object table, the pool of objects and the Havok array. The deltas and the failure are left empty.
    auto ReadBudget(std::uintptr_t gameModule, std::uintptr_t threadContext) -> PuppetBudget
    {
        PuppetBudget budget{};
        budget.HasTable = ReadTableCounts(threadContext, budget.TableCapacity, budget.TableUsed);
        budget.HasPool = ReadPoolFree(threadContext, budget.PoolFree);

        std::array<std::uint64_t, k_HavokArrayDumpWords> words{};
        if (ReadHavokArray(gameModule, words))
        {
            std::memcpy(&budget.HavokUsed, reinterpret_cast<const std::uint8_t*>(words.data()) + k_HavokArrayInUseOffset, sizeof(budget.HavokUsed));
            std::memcpy(&budget.HavokCapacity, reinterpret_cast<const std::uint8_t*>(words.data()) + k_HavokArrayCapacityOffset, sizeof(budget.HavokCapacity));
            budget.HasHavok = true;
        }

        return budget;
    }

    // return: The base of the game module in this process, 0 when it is not loaded.
    auto FindGameModule() -> std::uintptr_t
    {
        return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(k_GameModuleName));
    }
}

namespace Engine::Base::Puppet::System
{
    auto FindInterpolationSlot(std::uintptr_t buffer, std::size_t frame, std::uint32_t handle) -> std::optional<std::uintptr_t>
    {
        const std::uint32_t index{ handle & k_HandleIndexMask };
        if (buffer == 0 || frame >= k_InterpolationFrameCount || index >= k_MaxObjects) return std::nullopt;

        return buffer + (frame * k_InterpolationFrameStride) + (index * k_InterpolationSlotStride);
    }

    auto DecideWriteAfterSim(PuppetWritePoint point) -> bool
    {
        return point == PuppetWritePoint::AfterSim;
    }

    auto DecideFreeze(std::uint16_t flags, bool wasFrozen) -> FreezeDecision
    {
        const std::uint16_t cleared{ static_cast<std::uint16_t>(flags & ~k_EntryUpdateBit) };

        return FreezeDecision{ .Flags = cleared, .IsChanged = cleared != flags, .IsRestored = wasFrozen && (flags & k_EntryUpdateBit) != 0 };
    }

    auto ChooseRenderSlotMode(int position) -> RenderSlotMode
    {
        if (position < 0 || position >= static_cast<int>(k_RenderSlotModeCount)) return RenderSlotMode::Valid;

        return static_cast<RenderSlotMode>(position);
    }

    auto IsSourceFrameCopyable(std::uint32_t slotHandle, std::uint32_t sourceHandle, std::uint32_t sourceFlag) -> bool
    {
        return sourceHandle != k_NoHandle && slotHandle == sourceHandle && sourceFlag == 0;
    }

    auto GetSlotSpanBytes(std::size_t nodes) -> std::size_t
    {
        return k_InterpolationSlotMatricesOffset - k_InterpolationSlotHandleOffset + (nodes * sizeof(BoneMatrix));
    }

    auto WriteValidSlot(std::uintptr_t destination, std::uintptr_t source, std::uint32_t handle, const Vec3& delta, std::size_t nodes) -> void
    {
        std::memcpy(reinterpret_cast<void*>(destination + k_InterpolationSlotTagOffset), reinterpret_cast<const void*>(source + k_InterpolationSlotTagOffset),
            k_InterpolationSlotMatricesOffset - k_InterpolationSlotTagOffset);
        *reinterpret_cast<std::uint32_t*>(destination + k_InterpolationSlotHandleOffset) = handle;

        const auto* from{ reinterpret_cast<const BoneMatrix*>(source + k_InterpolationSlotMatricesOffset) };
        auto* to{ reinterpret_cast<BoneMatrix*>(destination + k_InterpolationSlotMatricesOffset) };
        for (std::size_t node{ 0 }; node < nodes; ++node)
        {
            to[node] = TranslateBoneMatrix(from[node], delta);
        }
    }

    auto MarkSlotValid(std::uintptr_t copiedFlags, std::uintptr_t writtenFlags, std::uint32_t handle) -> void
    {
        const std::size_t offset{ (handle & k_HandleIndexMask) * sizeof(std::uint32_t) };

        *reinterpret_cast<std::uint32_t*>(copiedFlags + offset) = 0;
        *reinterpret_cast<std::uint32_t*>(writtenFlags + offset) = 1;
    }

    auto IsRenderSlotNodeCountValid(std::size_t nodes) -> bool
    {
        return nodes > 0 && nodes <= k_InterpolationSlotMaxNodes && k_InterpolationSlotMatricesOffset + (nodes * sizeof(BoneMatrix)) <= k_InterpolationSlotHandleOffset + k_InterpolationSlotStride;
    }

    auto ListChildren(std::uint32_t first, const std::function<std::optional<std::uint32_t>(std::uint32_t)>& nextSibling, std::size_t cap) -> PuppetChildren
    {
        PuppetChildren children{};
        std::uint32_t handle{ first };
        while (handle != k_NoHandle)
        {
            if (children.Handles.size() == cap)
            {
                children.IsTruncated = true;
                break;
            }

            const std::optional<std::uint32_t> next{ nextSibling(handle) };
            if (!next) break;

            children.Handles.push_back(handle);
            handle = *next;
        }

        return children;
    }

    auto GetPoolDelta(std::uint64_t freeBefore, std::uint64_t freeAfter) -> std::uint64_t
    {
        return freeBefore > freeAfter ? freeBefore - freeAfter : 0;
    }

    auto DiagnoseFailure(const PuppetBudget& budget, std::size_t bipedBytes) -> PuppetFailure
    {
        if (budget.HasTable && budget.TableUsed >= budget.TableCapacity) return PuppetFailure::Table;
        if (budget.HasPool && budget.PoolFree < bipedBytes + k_PoolFailureMargin) return PuppetFailure::Pool;

        return PuppetFailure::Other;
    }

    auto DescribeFailure(PuppetFailure failure) -> std::string_view
    {
        switch (failure)
        {
        case PuppetFailure::None: return "none";
        case PuppetFailure::Table: return "object table full";
        case PuppetFailure::Pool: return "pool of objects full";
        case PuppetFailure::Other: return "other";
        }

        return "unknown";
    }

    auto CanCopyBlock(std::uint16_t sourceSize, std::uint16_t sourceOffset, std::size_t sourceDatumSize, std::uint16_t puppetSize, std::uint16_t puppetOffset,
        std::size_t puppetDatumSize) -> bool
    {
        return sourceSize != 0 && sourceSize == puppetSize && static_cast<std::size_t>(sourceOffset) + sourceSize <= sourceDatumSize &&
            static_cast<std::size_t>(puppetOffset) + puppetSize <= puppetDatumSize;
    }

    auto DecideObjectHide(const ObjectHide& request, const ObjectHide& applied, bool isAlive) -> ObjectHideAction
    {
        if (request == applied) return ObjectHideAction::None;
        return request.Handle == k_NoHandle || !isAlive ? ObjectHideAction::Drop : ObjectHideAction::Call;
    }

    auto DecidePuppetActions(std::uint32_t pendingSpawns, bool isDeleteAll, std::size_t alive, std::size_t maxPuppets) -> PuppetActions
    {
        const std::size_t standing{ isDeleteAll ? 0 : alive };
        const std::size_t room{ maxPuppets > standing ? maxPuppets - standing : 0 };
        const std::uint32_t spawn{ static_cast<std::uint32_t>((std::min)(static_cast<std::size_t>(pendingSpawns), room)) };

        return PuppetActions{ .IsDeleteAll = isDeleteAll, .Spawn = spawn, .Rejected = pendingSpawns - spawn };
    }

    auto PlacePuppet(const Vec3& source, const Vec3& forward, float offset, std::size_t slot) -> Vec3
    {
        // The forward on the horizontal plane, and its right with the world up: forward x up.
        const Vec3 ahead{ Common::Math::System::Normalize(Vec3{ forward.X, forward.Y, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) };
        const Vec3 right{ ahead.Y, -ahead.X, 0.0f };
        const std::size_t radius{ (std::max)(std::size_t{ 1 }, static_cast<std::size_t>(k_PlacementRadius / offset)) };
        const std::size_t cells{ ((2 * radius + 1) * (2 * radius + 1)) - 1 };
        const SpiralCell cell{ GetSpiralCell(1 + (slot % cells)) };

        return Common::Math::System::Add(Common::Math::System::Add(source, Common::Math::System::Scale(right, offset * static_cast<float>(cell.X))),
            Common::Math::System::Scale(ahead, offset * static_cast<float>(cell.Y)));
    }

    auto CountPuppetNodes(std::uint16_t sourceBlockSize, std::uint16_t puppetBlockSize) -> std::size_t
    {
        return (std::min)(static_cast<std::size_t>(sourceBlockSize), static_cast<std::size_t>(puppetBlockSize)) / sizeof(BoneMatrix);
    }

    auto TranslateBoneMatrix(const BoneMatrix& matrix, const Vec3& delta) -> BoneMatrix
    {
        BoneMatrix moved{ matrix };
        moved.Translation[0] += delta.X;
        moved.Translation[1] += delta.Y;
        moved.Translation[2] += delta.Z;
        return moved;
    }

    auto PuppetService::Install() -> bool
    {
        this->Uninstall();

        m_InitParameters = reinterpret_cast<InitObjectCreationParametersFunction>(
            m_AOBService.FindFunctionAtRva(k_InitObjectCreationParametersPrologue, k_InitObjectCreationParametersRva, k_PuppetWindow));
        m_CreateObject = reinterpret_cast<CreateObjectFunction>(m_AOBService.FindFunctionAtRva(k_CreateObjectPrologue, k_CreateObjectRva, k_PuppetWindow));
        m_SetPhysicsDisabled = reinterpret_cast<ObjectSetPhysicsDisabledFunction>(
            m_AOBService.FindFunctionAtRva(k_ObjectSetPhysicsDisabledPrologue, k_ObjectSetPhysicsDisabledRva, k_PuppetWindow));
        m_DeleteObject = reinterpret_cast<ObjectDeleteFunction>(m_AOBService.FindFunctionAtRva(k_ObjectDeletePrologue, k_ObjectDeleteRva, k_PuppetWindow));

        // The hide is for the draw capture only: its absence does not turn the probe off.
        m_ObjectHide = reinterpret_cast<ObjectHideFunction>(m_AOBService.FindFunctionAtRva(k_ObjectHidePrologue, k_ObjectHideRva, k_PuppetWindow));
        if (m_ObjectHide == nullptr) m_Log.Message("[PuppetProbe] ERROR: ObjectHide was not found at rva {:X}, the draw capture is refused.", k_ObjectHideRva);
        m_RequestStore.SetHideAvailable(m_ObjectHide != nullptr);

        const std::array<std::pair<bool, std::pair<std::string_view, std::uint32_t>>, 4> found{ {
            { m_InitParameters != nullptr, { "InitObjectCreationParameters", k_InitObjectCreationParametersRva } },
            { m_CreateObject != nullptr, { "CreateObject", k_CreateObjectRva } },
            { m_SetPhysicsDisabled != nullptr, { "ObjectSetPhysicsDisabled", k_ObjectSetPhysicsDisabledRva } },
            { m_DeleteObject != nullptr, { "ObjectDelete", k_ObjectDeleteRva } } } };

        for (const auto& [isFound, what] : found)
        {
            if (!isFound) m_Log.Message("[PuppetProbe] ERROR: {} was not found at rva {:X}, the puppet probe does nothing.", what.first, what.second);
        }

        m_IsInstalled = std::ranges::all_of(found, [](const auto& entry) { return entry.first; });
        if (m_IsInstalled) m_Log.Message("[PuppetProbe] INFO: The four engine functions of the puppet probe were found.");
        else this->Uninstall();

        return m_IsInstalled;
    }

    auto PuppetService::Uninstall() -> void
    {
        m_InitParameters = nullptr;
        m_CreateObject = nullptr;
        m_SetPhysicsDisabled = nullptr;
        m_DeleteObject = nullptr;
        m_ObjectHide = nullptr;
        m_RequestStore.SetHideAvailable(false);
        m_RequestStore.ClearHide();
        m_IsInstalled = false;
        m_Puppets.clear();
        m_PendingDetails.clear();
        m_PublishedHandles.clear();
        m_StatusStore.PublishHandles(m_PublishedHandles);
    }

    auto PuppetService::CountSlots(const PuppetSlotOutcome& outcome, std::size_t times) -> void
    {
        m_Status.SlotsWritten += outcome.Written * times;
        m_Status.SlotsForeign += outcome.Foreign * times;

        if (outcome.IsFault) this->DisableWrite("Writing the render slots");
        if (outcome.Skip == RenderSlotSkip::NoBuffer) m_Status.SlotsNoBuffer += times;
        if (outcome.Skip == RenderSlotSkip::Inactive) m_Status.SlotsInactive += times;
        if (outcome.Skip == RenderSlotSkip::InsideTick) m_Status.SlotsInsideTick += times;
        if (outcome.Skip == RenderSlotSkip::Invalid) m_Status.SlotsInvalid += times;
        if (outcome.Skip == RenderSlotSkip::SourceInvalid) m_Status.SlotsSourceInvalid += times;
    }

    auto PuppetService::DisableWrite(std::string_view what) -> void
    {
        m_Log.Message("[PuppetProbe] ERROR: {} faulted, the matrix write is off until the next map.", what);
        m_IsWriteDisabled = true;
        ++m_Status.Faults;
    }

    auto PuppetService::Publish() -> void
    {
        m_Status.Alive = static_cast<std::uint32_t>(m_Puppets.size());
        m_Status.FirstHandle = m_Puppets.empty() ? k_NoHandle : m_Puppets.front().Handle;
        m_Status.FirstDelta = m_Puppets.empty() ? Vec3{} : m_Puppets.front().Delta;
        m_Status.SourceHandle = m_RequestStore.GetSourceBiped();
        m_StatusStore.Publish(m_Status);

        if (!std::ranges::equal(m_Puppets, m_PublishedHandles, std::ranges::equal_to{}, &Puppet::Handle))
        {
            m_PublishedHandles.clear();
            for (const Puppet& puppet : m_Puppets) m_PublishedHandles.push_back(puppet.Handle);

            m_StatusStore.PublishHandles(m_PublishedHandles);
        }
    }

    auto PuppetService::Disable(std::string_view what) -> void
    {
        m_Log.Message("[PuppetProbe] ERROR: The engine function {} faulted, the puppet probe is off until the next map and the match may be unstable until the map unloads.", what);
        m_IsDisabled = true;
        ++m_Status.Faults;
    }

    auto PuppetService::CheckEpoch() -> void
    {
        const std::uint64_t epoch{ m_LifecycleStore.GetTeardownEpoch() };
        if (epoch == m_Epoch) return;

        if (!m_Puppets.empty())
        {
            m_Log.Message("[PuppetProbe] INFO: The map was unloaded, {} puppets are forgotten (the engine deletes them).", m_Puppets.size());
        }

        m_Epoch = epoch;

        // The object that was hidden is gone with the map: nothing to show again.
        m_RequestStore.ClearHide();
        m_Puppets.clear();
        m_PendingDetails.clear();
        m_Status = PuppetStatus{};
        m_DetailsLogged = 0;
        m_FreezeLogged = 0;
        m_NextSlot = 0;
        m_IsCeilingHit = false;
        m_IsSpawningUntilFail = false;
        m_UntilFailAttempts = 0;
        m_PendingKept.reset();
        m_LastBudget = PuppetBudget{};
        m_LastPuppetBytes = 0;
        m_StatusStore.PublishBudget(m_LastBudget);
        m_IsDisabled = false;
        m_IsWriteDisabled = false;
        m_WriteNanosecondsSum = 0;
        m_WriteTicks = 0;
        m_WritesSum = 0;
        m_WriteWindowStart = steady_clock::time_point{};
        m_SlotNanosecondsSum = 0;
        m_SlotBytesSum = 0;
        m_SlotPuppetsSum = 0;
        m_SlotTicks = 0;
        m_SlotWindowStart = steady_clock::time_point{};
        this->Publish();
    }

    auto PuppetService::Prune(std::uintptr_t threadContext) -> void
    {
        const std::size_t before{ m_Puppets.size() };
        std::erase_if(m_Puppets, [threadContext](const Puppet& puppet) {
            DatumView view{};
            return !FindDatum(threadContext, puppet.Handle, view);
        });

        if (m_Puppets.size() != before) m_Log.Message("[PuppetProbe] INFO: {} puppets are gone from the object table.", before - m_Puppets.size());
    }

    auto PuppetService::DeleteAll(std::uintptr_t threadContext) -> void
    {
        std::size_t deleted{ 0 };
        for (const Puppet& puppet : m_Puppets)
        {
            DatumView view{};
            if (!FindDatum(threadContext, puppet.Handle, view)) continue;

            if (!CallDelete(m_DeleteObject, puppet.Handle))
            {
                this->Disable("ObjectDelete");
                break;
            }

            ++deleted;
        }

        m_Log.Message("[PuppetProbe] INFO: Delete all: {} of {} puppets deleted.", deleted, m_Puppets.size());
        m_Puppets.clear();
        m_NextSlot = 0;
        m_IsCeilingHit = false;
        m_PendingDetails.clear();
    }

    auto PuppetService::Spawn(std::uintptr_t threadContext, std::uint32_t count) -> void
    {
        DatumView sourceView{};
        SourcePose source{};
        const std::uint32_t sourceHandle{ m_RequestStore.GetSourceBiped() };
        if (sourceHandle == k_NoHandle || !FindDatum(threadContext, sourceHandle, sourceView) || !ReadSourcePose(sourceView, source))
        {
            m_Status.Failed += count;
            m_Log.Message("[PuppetProbe] WARNING: No living source biped (handle {:08X}), {} puppets were not created.", sourceHandle, count);
            return;
        }

        // The origin and forward of an attached object are local to its parent: a source in a seat cannot be mirrored.
        if (source.Parent != k_NoHandle)
        {
            m_Status.Failed += count;
            m_Log.Message("[PuppetProbe] WARNING: The source biped {:08X} has a parent ({:08X}), {} puppets were not created.", sourceHandle, source.Parent, count);
            return;
        }

        const float offset{ m_RequestStore.GetOffset() };
        const bool isPhysicsOff{ m_RequestStore.IsPhysicsOff() };
        std::uint32_t created{ 0 };
        std::uint32_t failed{ 0 };

        for (std::uint32_t index{ 0 }; index < count && !m_IsDisabled; ++index)
        {
            const Vec3 place{ PlacePuppet(source.Origin, source.Forward, offset, m_NextSlot) };
            std::uint64_t poolBefore{ 0 };
            const bool hasPoolBefore{ ReadPoolFree(threadContext, poolBefore) };
            const CreateResult result{ CallCreate(m_InitParameters, m_CreateObject, source.Tag, place, source.Forward) };
            if (result.IsFault)
            {
                this->Disable("CreateObject");
                break;
            }

            // The handle is checked against the object table (its salt) before anything else touches the object.
            DatumView view{};
            if (result.Handle == k_NoHandle)
            {
                // The engine refused: that is its ceiling. The rest of the batch is dropped and no more is made until a delete all or a new map.
                m_IsCeilingHit = true;
                failed += count - index;
                m_Log.Message("[PuppetProbe] INFO: CreateObject refused at {} puppets alive.", m_Puppets.size());
                this->LogObjectPool(threadContext, "at the first refusal");
                this->LogHavokArray();

                PuppetBudget refusal{ ReadBudget(FindGameModule(), threadContext) };
                refusal.PoolDeltaCreated = m_LastBudget.PoolDeltaCreated;
                refusal.PoolDeltaKept = m_LastBudget.PoolDeltaKept;
                refusal.Failure = DiagnoseFailure(refusal, m_LastPuppetBytes);
                m_LastBudget = refusal;
                m_StatusStore.PublishBudget(refusal);
                this->LogBudget(refusal, std::format("at the failure, {} puppets alive", m_Puppets.size()));
                break;
            }

            if (!FindDatum(threadContext, result.Handle, view))
            {
                ++failed;
                continue;
            }

            ++m_NextSlot;

            m_Puppets.push_back(Puppet{ .Handle = result.Handle, .Delta = Common::Math::System::Subtract(place, source.Origin) });
            ++created;

            if (isPhysicsOff && !CallSetPhysicsDisabled(m_SetPhysicsDisabled, result.Handle, true))
            {
                this->Disable("ObjectSetPhysicsDisabled");
                break;
            }

            std::uint64_t poolCreated{ 0 };
            const bool hasPoolCreated{ ReadPoolFree(threadContext, poolCreated) };
            std::vector<std::uint32_t> removed{};
            if (m_RequestStore.IsNoWeapon())
            {
                std::optional<std::vector<std::uint32_t>> deleted{ this->DeleteChildren(threadContext, result.Handle, m_DetailsLogged < k_DetailLogMax) };
                if (!deleted)
                {
                    this->Disable("ObjectDelete");
                    break;
                }

                removed = std::move(*deleted);
            }

            PuppetBudget budget{ ReadBudget(FindGameModule(), threadContext) };
            budget.PoolDeltaCreated = hasPoolBefore && hasPoolCreated ? GetPoolDelta(poolBefore, poolCreated) : 0;
            budget.PoolDeltaKept = m_LastBudget.PoolDeltaKept;
            m_PendingKept = PuppetPendingKept{ .Handle = result.Handle, .HasPoolBefore = hasPoolBefore, .PoolBefore = poolBefore, .Children = std::move(removed),
                .IsLogged = m_DetailsLogged < k_DetailLogMax };
            m_LastBudget = budget;
            m_LastPuppetBytes = view.Size;
            m_StatusStore.PublishBudget(budget);
            if (m_Puppets.size() == 1 || m_Puppets.size() % k_BudgetLogPeriod == 0) this->LogBudget(budget, std::format("at {} puppets alive", m_Puppets.size()));

            if (m_DetailsLogged < k_DetailLogMax)
            {
                ++m_DetailsLogged;
                this->LogDetail(threadContext, result.Handle, "created");
                this->LogAppearance(sourceHandle, result.Handle, threadContext);
                m_PendingDetails.push_back(PuppetPendingDetail{ .Handle = result.Handle, .Due = steady_clock::now() + k_DetailLogDelay });
            }

            // The datum may have moved since the first look: it is looked up again.
            if (m_RequestStore.IsCopyAppearance() && FindDatum(threadContext, sourceHandle, sourceView) && FindDatum(threadContext, result.Handle, view))
            {
                const AppearanceOutcome copy{ CopyAppearance(sourceView, view) };
                m_Status.AppearanceCopied += copy.Copied;
                m_Status.AppearanceSkipped += copy.Skipped;
                if (copy.IsFault)
                {
                    this->Disable("the appearance copy");
                    break;
                }
            }
        }

        m_Status.Created += created;
        m_Status.Failed += failed;

        // Spawning until the failure creates one per Update: the line and the dumps of a batch would repeat for each one.
        if (m_IsSpawningUntilFail) return;

        m_Log.Message("[PuppetProbe] INFO: Spawn: {} asked, {} created, {} failed, {} alive, tag {:08X}, offset {:.2f}, physics off {}.", count, created, failed,
            m_Puppets.size(), source.Tag, offset, isPhysicsOff);

        if (created > 0)
        {
            this->LogHavokArray();
            this->LogObjectPool(threadContext, "after the batch");
        }
    }

    auto PuppetService::LogDetail(std::uintptr_t threadContext, std::uint32_t handle, std::string_view when) -> void
    {
        DatumView view{};
        Detail detail{};
        if (!FindDatum(threadContext, handle, view) || !ReadDetail(FindGameModule(), view, detail))
        {
            m_Log.Message("[PuppetProbe] INFO: Puppet {:08X} {}: not readable in the object table.", handle, when);
            return;
        }

        std::string child{ ", no child" };
        DatumView childView{};
        if (detail.Child != k_NoHandle) child = FindDatum(threadContext, detail.Child, childView) ? std::format(", child {:08X} entry size {:04X}", detail.Child, childView.Size)
            : std::format(", child {:08X} not found", detail.Child);

        const std::string havok{ detail.Havok == k_NoHandle ? std::string{ ", no Havok component" }
            : std::format(", Havok flags {:08X} bodies {}", detail.HavokFlags, detail.HavokBodies) };
        m_Log.Message("[PuppetProbe] INFO: Puppet {:08X} {}: tag {:08X} entry flags {:04X} size {:04X} datum flags {:08X} flags2 {:08X} state {:08X} havok handle {:08X}{}{}.",
            handle, when, detail.Tag, view.EntryFlags, view.Size, detail.Flags, detail.Flags2, detail.State, detail.Havok, havok, child);
    }

    auto PuppetService::DeleteChildren(std::uintptr_t threadContext, std::uint32_t handle, bool isLogged) -> std::optional<std::vector<std::uint32_t>>
    {
        DatumView view{};
        std::uint32_t first{ k_NoHandle };
        if (!FindDatum(threadContext, handle, view) || !ReadDatumWord(view, ObjeOffset::k_ChildHandle, first)) return std::vector<std::uint32_t>{};

        const PuppetChildren children{ ListChildren(first, [threadContext](std::uint32_t child) -> std::optional<std::uint32_t> {
            DatumView childView{};
            std::uint32_t next{ k_NoHandle };
            if (!FindDatum(threadContext, child, childView) || !ReadDatumWord(childView, ObjeOffset::k_NextSiblingHandle, next)) return std::nullopt;

            return next;
        }, k_ChildrenMax) };

        if (children.IsTruncated) m_Log.Message("[PuppetProbe] WARNING: Puppet {:08X} has more than {} children, the rest are left.", handle, k_ChildrenMax);

        std::vector<std::uint32_t> deleted{};
        for (const std::uint32_t child : children.Handles)
        {
            DatumView childView{};
            std::uint32_t tag{ k_NoHandle };
            if (!FindDatum(threadContext, child, childView) || !ReadDatumWord(childView, ObjeOffset::k_TagHandle, tag)) continue;

            if (isLogged) m_Log.Message("[PuppetProbe] INFO: Puppet {:08X}: deleting child {:08X}, tag {:08X}.", handle, child, tag);
            if (!CallDelete(m_DeleteObject, child)) return std::nullopt;

            deleted.push_back(child);
        }

        return deleted;
    }

    auto PuppetService::MeasureKept(std::uintptr_t threadContext) -> void
    {
        if (!m_PendingKept) return;

        const PuppetPendingKept pending{ std::move(*m_PendingKept) };
        m_PendingKept.reset();

        PuppetBudget budget{ ReadBudget(FindGameModule(), threadContext) };
        budget.PoolDeltaCreated = m_LastBudget.PoolDeltaCreated;
        budget.PoolDeltaKept = pending.HasPoolBefore && budget.HasPool ? GetPoolDelta(pending.PoolBefore, budget.PoolFree) : 0;
        budget.Failure = m_LastBudget.Failure;
        m_LastBudget = budget;
        m_StatusStore.PublishBudget(budget);

        if (!pending.IsLogged) return;

        DatumView view{};
        std::uint32_t child{ k_NoHandle };
        std::string state{ FindDatum(threadContext, pending.Handle, view) && ReadDatumWord(view, ObjeOffset::k_ChildHandle, child)
            ? std::format("child handle {:08X}", child) : std::string{ "not readable" } };
        for (const std::uint32_t deleted : pending.Children)
        {
            DatumView deletedView{};
            state += std::format(", deleted child {:08X} {}", deleted, FindDatum(threadContext, deleted, deletedView) ? "still in the table" : "gone from the table");
        }

        m_Log.Message("[PuppetProbe] INFO: Puppet {:08X} one Update after its creation: {}.", pending.Handle, state);
        this->LogBudget(budget, std::format("one Update after puppet {:08X}", pending.Handle));
    }

    auto PuppetService::LogBudget(const PuppetBudget& budget, std::string_view when) -> void
    {
        std::string unread{};
        if (!budget.HasTable) unread += " object table not read.";
        if (!budget.HasPool) unread += " pool not read.";
        if (!budget.HasHavok) unread += " Havok array not read.";

        const std::string failure{ budget.Failure == PuppetFailure::None ? std::string{} : std::format(" Failure: {}.", DescribeFailure(budget.Failure)) };
        m_Log.Message("[PuppetProbe] INFO: Budget {}: object table {} of {}, pool free {} bytes (the last creation took {} with its weapon and kept {} when measured one Update later), Havok array {} of {}.{}{}",
            when, budget.TableUsed, budget.TableCapacity, budget.PoolFree, budget.PoolDeltaCreated, budget.PoolDeltaKept, budget.HavokUsed, budget.HavokCapacity, unread, failure);
    }

    auto PuppetService::LogHavokArray() -> void
    {
        std::array<std::uint64_t, k_HavokArrayDumpWords> words{};
        if (!ReadHavokArray(FindGameModule(), words))
        {
            m_Log.Message("[PuppetProbe] INFO: The Havok component array is not readable.");
            return;
        }

        std::string text{};
        for (const std::uint64_t word : words) text += std::format(" {:016X}", word);
        m_Log.Message("[PuppetProbe] INFO: Havok component array, first {} bytes:{}.", sizeof(words), text);
    }

    auto PuppetService::LogObjectPool(std::uintptr_t threadContext, std::string_view when) -> void
    {
        std::uintptr_t pool{ 0 };
        std::array<std::uint64_t, k_ObjectPoolDumpWords> words{};
        if (!ReadObjectPool(threadContext, pool, words))
        {
            m_Log.Message("[PuppetProbe] INFO: The object pool is not readable {}.", when);
            return;
        }

        std::string text{};
        for (const std::uint64_t word : words) text += std::format(" {:016X}", word);
        m_Log.Message("[PuppetProbe] INFO: Object pool {} at {:X}, first {} bytes:{}.", when, pool, sizeof(words), text);
    }

    auto PuppetService::LogAppearance(std::uint32_t sourceHandle, std::uint32_t puppetHandle, std::uintptr_t threadContext) -> void
    {
        DatumView sourceView{};
        DatumView puppetView{};
        AppearanceDump dump{};
        if (!FindDatum(threadContext, sourceHandle, sourceView) || !FindDatum(threadContext, puppetHandle, puppetView) || !ReadAppearance(sourceView, puppetView, dump))
        {
            m_Log.Message("[PuppetProbe] INFO: Appearance of puppet {:08X}: not readable.", puppetHandle);
            return;
        }

        std::string sourceText{};
        std::string puppetText{};
        for (std::size_t index{ 0 }; index < dump.SourceLength; ++index) sourceText += std::format(" {:02X}", dump.SourceBytes[index]);
        for (std::size_t index{ 0 }; index < dump.PuppetLength; ++index) puppetText += std::format(" {:02X}", dump.PuppetBytes[index]);

        m_Log.Message("[PuppetProbe] INFO: Appearance of puppet {:08X}: color block size source {} puppet {}, region block size source {} puppet {}, color bytes source{} puppet{}.",
            puppetHandle, dump.SourceColorSize, dump.PuppetColorSize, dump.SourceRegionSize, dump.PuppetRegionSize, sourceText, puppetText);
    }

    auto PuppetService::LogPendingDetails(std::uintptr_t threadContext) -> void
    {
        const auto now{ steady_clock::now() };
        std::erase_if(m_PendingDetails, [this, threadContext, now](const PuppetPendingDetail& pending) {
            if (now < pending.Due) return false;

            this->LogDetail(threadContext, pending.Handle, "after 1 s");
            return true;
        });
    }

    auto PuppetService::ApplyHide(std::uintptr_t threadContext) -> void
    {
        const ObjectHideFunction hide{ m_ObjectHide };
        if (hide == nullptr) return;

        const ObjectHide request{ m_RequestStore.GetHideRequest() };
        const ObjectHide applied{ m_RequestStore.GetHideApplied() };

        DatumView datum{};
        const ObjectHideAction action{ DecideObjectHide(request, applied, request.Handle != k_NoHandle && FindDatum(threadContext, request.Handle, datum)) };
        if (action == ObjectHideAction::None) return;

        if (action == ObjectHideAction::Call && !CallHide(hide, request.Handle, request.IsHidden))
        {
            m_Log.Message("[PuppetProbe] ERROR: ObjectHide faulted {} the object {:X}, the draw capture is refused.{}", request.IsHidden ? "hiding" : "showing", request.Handle,
                request.IsHidden ? "" : " The object may stay hidden.");
            m_ObjectHide = nullptr;
            m_RequestStore.SetHideAvailable(false);
            m_RequestStore.ClearHide();
            return;
        }

        m_RequestStore.SetHideApplied(request);
    }

    auto PuppetService::ReleaseHide(std::chrono::milliseconds timeout) -> void
    {
        if (m_ObjectHide == nullptr) return;

        ObjectHide request{ m_RequestStore.GetHideRequest() };
        if (request.Handle == k_NoHandle) return;

        request.IsHidden = false;
        m_RequestStore.SetHideRequest(request);

        if (std::this_thread::get_id() == m_GameThread.load())
        {
            const std::uintptr_t threadContext{ m_GameThreadContext.load() };
            if (threadContext != 0) this->ApplyHide(threadContext);
            return;
        }

        const auto deadline{ steady_clock::now() + timeout };
        while (m_RequestStore.GetHideApplied().IsHidden)
        {
            if (steady_clock::now() >= deadline)
            {
                m_Log.Message("[PuppetProbe] WARNING: The game thread did not show the object hidden by the draw capture in time.");
                return;
            }

            std::this_thread::sleep_for(k_HideReleasePoll);
        }
    }

    auto PuppetService::Update(std::uintptr_t threadContext) -> void
    {
        if (threadContext == 0) return;

        m_GameThread.store(std::this_thread::get_id());
        m_GameThreadContext.store(threadContext);

        // The requests are taken even when the probe cannot serve them, so they do not pile up for a later map.
        std::uint32_t spawns{ m_RequestStore.TakeSpawns() };
        const bool isDeleteAll{ m_RequestStore.TakeDeleteAll() };
        const bool isUntilFail{ m_RequestStore.TakeSpawnUntilFail() };

        this->CheckEpoch();
        this->ApplyHide(threadContext);
        if (!m_IsInstalled || m_IsDisabled)
        {
            if (isUntilFail || m_IsSpawningUntilFail)
            {
                m_Log.Message("[PuppetProbe] WARNING: Spawn until fail ended after {} attempts: the probe is {}.", m_UntilFailAttempts, m_IsInstalled ? "off after a fault" : "not installed");
            }

            m_IsSpawningUntilFail = false;
            return;
        }

        // A delete all ends the run until the failure, and a request made with it starts a new one after the deletion. A new run tries again even if the
        // engine refused a creation before.
        if (isDeleteAll) m_IsSpawningUntilFail = false;
        if (isUntilFail)
        {
            m_IsSpawningUntilFail = true;
            m_IsCeilingHit = false;
            m_UntilFailAttempts = 0;
        }

        if (m_IsSpawningUntilFail)
        {
            ++m_UntilFailAttempts;
            ++spawns;
        }

        this->FreezeUpdate(threadContext);
        this->MeasureKept(threadContext);

        if (!m_PendingDetails.empty()) this->LogPendingDetails(threadContext);
        if (spawns == 0 && !isDeleteAll) return;

        this->Prune(threadContext);

        const std::uint32_t createdBefore{ m_Status.Created };
        const PuppetActions actions{ DecidePuppetActions(spawns, isDeleteAll, m_Puppets.size(), k_MaxPuppets) };
        m_Status.Requested += spawns;

        if (actions.IsDeleteAll) this->DeleteAll(threadContext);

        if (actions.Rejected > 0)
        {
            m_Status.Failed += actions.Rejected;
            m_Log.Message("[PuppetProbe] WARNING: {} puppets were not created: the probe holds at most {}.", actions.Rejected, k_MaxPuppets);
        }

        if (actions.Spawn > 0 && m_IsCeilingHit)
        {
            m_Status.Failed += actions.Spawn;
            m_Log.Message("[PuppetProbe] WARNING: {} puppets were not created: the engine refused CreateObject at {} alive, delete all to try again.", actions.Spawn, m_Puppets.size());
        }
        else if (actions.Spawn > 0 && !m_IsDisabled)
        {
            this->Spawn(threadContext, actions.Spawn);
        }

        if (m_IsSpawningUntilFail && (m_IsCeilingHit || m_IsDisabled || m_UntilFailAttempts >= k_MaxPuppets || m_Status.Created == createdBefore))
        {
            std::string_view reason{ "no puppet could be created" };
            if (m_IsCeilingHit) reason = "the engine refused CreateObject";
            else if (m_IsDisabled) reason = "the probe was turned off by a fault";
            else if (m_Puppets.size() >= k_MaxPuppets) reason = "the probe limit of puppets alive was reached";
            else if (m_UntilFailAttempts >= k_MaxPuppets) reason = "the limit of attempts was reached";

            m_IsSpawningUntilFail = false;
            m_Log.Message("[PuppetProbe] INFO: Spawn until fail ended after {} attempts at {} puppets alive: {}.", m_UntilFailAttempts, m_Puppets.size(), reason);
            if (!m_IsCeilingHit) this->LogBudget(m_LastBudget, "at the end");
        }

        this->Publish();
    }

    auto PuppetService::FreezeUpdate(std::uintptr_t threadContext) -> void
    {
        if (m_Puppets.empty() || m_IsWriteDisabled) return;

        if (!m_RequestStore.IsFreezeUpdate())
        {
            if (m_Status.FrozenPuppets != 0)
            {
                for (Puppet& puppet : m_Puppets) puppet.IsFrozen = false;
                m_Status.FrozenPuppets = 0;
                this->Publish();
            }

            return;
        }

        std::uint32_t frozen{ 0 };
        for (Puppet& puppet : m_Puppets)
        {
            FreezeOutcome outcome{};
            if (!ClearUpdateBit(threadContext, puppet.Handle, puppet.IsFrozen, outcome))
            {
                puppet.IsFrozen = false;
                continue;
            }

            if (outcome.IsFault)
            {
                this->DisableWrite("Clearing the update bit");
                break;
            }

            if (outcome.Decision.IsRestored) ++m_Status.FreezeRestored;

            if (!puppet.IsFrozen && m_FreezeLogged < k_FreezeLogMax)
            {
                ++m_FreezeLogged;
                m_Log.Message("[PuppetProbe] INFO: Puppet {:08X} entry flags {:04X} -> {:04X}, its update is held.", puppet.Handle, outcome.Before, outcome.After);
            }

            puppet.IsFrozen = true;
            ++frozen;
        }

        m_Status.FrozenPuppets = frozen;
        this->Publish();
    }

    auto PuppetService::WriteAfterSim(std::uintptr_t threadContext) -> void
    {
        if (DecideWriteAfterSim(m_RequestStore.GetWritePoint())) this->WriteAll(threadContext);
    }

    auto PuppetService::WriteMatrices(std::uintptr_t threadContext) -> void
    {
        this->WriteAll(threadContext);
    }

    auto PuppetService::WriteRenderSlots(std::uintptr_t threadContext) -> void
    {
        if (threadContext == 0 || m_Puppets.empty() || !m_IsInstalled || m_IsDisabled || m_IsWriteDisabled) return;
        if (m_LifecycleStore.GetTeardownEpoch() != m_Epoch) return;

        const RenderSlotMode mode{ m_RequestStore.GetRenderSlotMode() };
        if (!m_RequestStore.IsMatrixWrite() || mode == RenderSlotMode::Off) return;

        const auto start{ steady_clock::now() };
        m_Status.SlotPuppets = 0;
        m_Status.SlotBytes = 0;

        const std::uintptr_t gameModule{ FindGameModule() };
        if (mode == RenderSlotMode::Valid) this->WriteValidSlots(threadContext, gameModule);
        else this->WriteMatrixSlots(threadContext, gameModule);

        const auto end{ steady_clock::now() };
        m_Status.SlotNanoseconds = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
        this->Publish();

        if (m_SlotWindowStart == steady_clock::time_point{}) m_SlotWindowStart = start;
        m_SlotNanosecondsSum += m_Status.SlotNanoseconds;
        m_SlotBytesSum += m_Status.SlotBytes;
        m_SlotPuppetsSum += m_Status.SlotPuppets;
        ++m_SlotTicks;

        if (end - m_SlotWindowStart >= k_SlotLogPeriod)
        {
            const double ticks{ static_cast<double>(m_SlotTicks) };
            m_Log.Message("[PuppetProbe] INFO: Render slots ({}): {:.1f} puppets written, {:.1f} us and {:.0f} bytes per tick over {} ticks, {} puppets alive. Since the start: source invalid {}, inside tick {} (puppet x call).",
                mode == RenderSlotMode::Valid ? "valid" : "matrices", static_cast<double>(m_SlotPuppetsSum) / ticks, static_cast<double>(m_SlotNanosecondsSum) / ticks / 1000.0,
                static_cast<double>(m_SlotBytesSum) / ticks, m_SlotTicks, m_Puppets.size(), m_Status.SlotsSourceInvalid, m_Status.SlotsInsideTick);
            m_SlotNanosecondsSum = 0;
            m_SlotBytesSum = 0;
            m_SlotPuppetsSum = 0;
            m_SlotTicks = 0;
            m_SlotWindowStart = end;
        }
    }

    auto PuppetService::WriteMatrixSlots(std::uintptr_t threadContext, std::uintptr_t gameModule) -> void
    {
        for (const Puppet& puppet : m_Puppets)
        {
            DatumView view{};
            CopiedBlock block{};
            if (!FindDatum(threadContext, puppet.Handle, view) || !ReadMatrixBlock(view, block)) continue;

            const PuppetSlotOutcome outcome{ WriteSlotsOfPuppet(gameModule, threadContext, puppet.Handle, block) };
            this->CountSlots(outcome, 1);
            if (m_IsWriteDisabled) break;

            if (outcome.Written != 0) ++m_Status.SlotPuppets;
            m_Status.SlotBytes += outcome.Written * block.Nodes * sizeof(BoneMatrix);
        }
    }

    auto PuppetService::WriteValidSlots(std::uintptr_t threadContext, std::uintptr_t gameModule) -> void
    {
        // note: The source is looked up once per call, and so are its slots: every puppet copies the same two.
        const std::uint32_t sourceHandle{ m_RequestStore.GetSourceBiped() };
        DatumView sourceView{};
        SourcePose source{};
        SlotSource slots{};
        const bool isSourceAlive{ FindDatum(threadContext, sourceHandle, sourceView) && ReadSourcePose(sourceView, source) && source.Parent == k_NoHandle };
        const PuppetSlotOutcome prepared{ PrepareValidSlots(gameModule, threadContext, sourceHandle, isSourceAlive, slots) };

        if (prepared.IsFault || prepared.Skip != RenderSlotSkip::None)
        {
            this->CountSlots(prepared, m_Puppets.size());
            return;
        }

        for (const Puppet& puppet : m_Puppets)
        {
            DatumView view{};
            if (!FindDatum(threadContext, puppet.Handle, view)) continue;

            const std::size_t nodes{ ReadSlotNodes(sourceView, view) };
            const PuppetSlotOutcome outcome{ nodes != 0 ? WriteValidSlotsOfPuppet(slots, puppet.Handle, puppet.Delta, nodes) : PuppetSlotOutcome{ .Skip = RenderSlotSkip::Invalid } };
            this->CountSlots(outcome, 1);
            if (m_IsWriteDisabled) break;

            if (outcome.Written != 0) ++m_Status.SlotPuppets;
            m_Status.SlotBytes += outcome.Written * Engine::Base::Puppet::System::GetSlotSpanBytes(nodes);
        }
    }

    auto PuppetService::WriteAll(std::uintptr_t threadContext) -> void
    {
        if (threadContext == 0 || m_Puppets.empty() || !m_IsInstalled || m_IsDisabled || m_IsWriteDisabled) return;
        if (m_LifecycleStore.GetTeardownEpoch() != m_Epoch) return;

        if (!m_RequestStore.IsMatrixWrite())
        {
            if (m_Status.WritesPerTick != 0)
            {
                m_Status.WritesPerTick = 0;
                this->Publish();
            }

            return;
        }

        const auto start{ steady_clock::now() };
        std::uint32_t written{ 0 };
        const bool isCopyAppearance{ m_RequestStore.IsCopyAppearance() };

        DatumView sourceView{};
        SourcePose source{};
        if (FindDatum(threadContext, m_RequestStore.GetSourceBiped(), sourceView) && ReadSourcePose(sourceView, source) && source.Parent == k_NoHandle)
        {
            const std::size_t before{ m_Puppets.size() };
            std::erase_if(m_Puppets, [&](const Puppet& puppet) {
                DatumView puppetView{};
                if (m_IsWriteDisabled) return false;
                if (!FindDatum(threadContext, puppet.Handle, puppetView)) return true;

                CopiedBlock block{};
                const CopyResult result{ CopyMatrices(sourceView, puppetView, puppet.Delta, block) };
                if (result == CopyResult::Done)
                {
                    ++written;
                    if (isCopyAppearance)
                    {
                        const AppearanceOutcome copy{ CopyAppearance(sourceView, puppetView) };
                        m_Status.AppearanceCopied += copy.Copied;
                        m_Status.AppearanceSkipped += copy.Skipped;
                        if (copy.IsFault) this->DisableWrite("Copying the appearance");
                    }
                }
                if (result == CopyResult::Fault)
                {
                    this->DisableWrite("Writing the matrices");
                }

                return false;
            });

            if (m_Puppets.size() != before) m_Log.Message("[PuppetProbe] INFO: {} puppets are gone from the object table.", before - m_Puppets.size());
        }

        const auto end{ steady_clock::now() };
        const auto nanoseconds{ static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count()) };

        m_Status.WritesPerTick = written;
        m_Status.WriteNanoseconds = nanoseconds;
        this->Publish();

        if (m_WriteWindowStart == steady_clock::time_point{}) m_WriteWindowStart = start;
        m_WriteNanosecondsSum += nanoseconds;
        m_WritesSum += written;
        ++m_WriteTicks;

        if (end - m_WriteWindowStart >= k_WriteLogPeriod)
        {
            m_Log.Message("[PuppetProbe] INFO: Matrix write: {:.1f} puppets and {:.1f} us per tick over {} ticks, {} puppets alive. Render slots written {}, skipped: no buffer {}, no state {}, inside tick {}, foreign {}, invalid {}. Appearance blocks copied {}, skipped {}.",
                static_cast<double>(m_WritesSum) / static_cast<double>(m_WriteTicks),
                static_cast<double>(m_WriteNanosecondsSum) / static_cast<double>(m_WriteTicks) / 1000.0, m_WriteTicks, m_Puppets.size(), m_Status.SlotsWritten,
                m_Status.SlotsNoBuffer, m_Status.SlotsInactive, m_Status.SlotsInsideTick, m_Status.SlotsForeign, m_Status.SlotsInvalid, m_Status.AppearanceCopied, m_Status.AppearanceSkipped);
            m_WriteNanosecondsSum = 0;
            m_WritesSum = 0;
            m_WriteTicks = 0;
            m_WriteWindowStart = end;
        }
    }
}