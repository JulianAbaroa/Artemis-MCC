export module Engine.Base.Puppet.Type;

import Common.Engine.Type;
import Common.Math.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
}

export namespace Engine::Base::Puppet::Type
{
    // TEMPORAL RE-G1a (A22, D416): puppets are bipeds the engine draws, created by Artemis, taken out of Havok, with the node matrices of an agent
    // copied onto them. This probe measures what that costs and where it breaks. All of it goes when RE-G1 closes.

    // The four engine functions of the probe. They are called, not hooked.
    // Fills the creation parameters of an object: the tag, the owner (none = 0xFFFFFFFF) and the colors (null for the tag ones).
    using InitObjectCreationParametersFunction = auto(__fastcall*)(void* parameters, std::uint32_t tagIndex, std::uint32_t owner, void* colors) -> void;

    // Creates an object from its parameters. The handle, or 0xFFFFFFFF when the engine could not create it.
    using CreateObjectFunction = auto(__fastcall*)(void* parameters) -> std::uint32_t;

    // Takes the object out of Havok (true) or puts it back (false).
    using ObjectSetPhysicsDisabledFunction = auto(__fastcall*)(std::uint32_t handle, bool isDisabled) -> void;

    using ObjectDeleteFunction = auto(__fastcall*)(std::uint32_t handle) -> void;

    // Hides the object (true) or shows it again (false), object_hide of the engine (RE-G2a).
    using ObjectHideFunction = auto(__fastcall*)(std::uint32_t handle, bool isHidden) -> void;

    // The hide state of one object that the draw capture asks for and the one the game thread applied (RE-G2a). No handle = nothing asked.
    struct ObjectHide
    {
        std::uint32_t Handle{ k_NoHandle };
        bool IsHidden{ false };

        auto operator==(const ObjectHide&) const -> bool = default;
    };

    // What the game thread does with the hide state that was asked for.
    enum class ObjectHideAction : std::uint8_t
    {
        None,
        Call,
        Drop
    };

    // Creation parameters: bytes of the block (0x1A8, written in decimal because it is not the size of an object datum), and where the position, the forward and the up go inside it (CreateObject sec. 5).
    inline constexpr std::size_t k_CreationParametersSize{ 424 };
    inline constexpr std::size_t k_CreationPositionOffset{ 0x1C };
    inline constexpr std::size_t k_CreationForwardOffset{ 0x28 };
    inline constexpr std::size_t k_CreationUpOffset{ 0x34 };

    // The up of a puppet.
    inline constexpr Common::Math::Type::Vec3 k_PuppetUp{ 0.0f, 0.0f, 1.0f };

    // Puppets alive at once. Our own cap, a safety net: the engine usually refuses a CreateObject before it (the probe then stops, see PuppetService).
    inline constexpr std::size_t k_MaxPuppets{ 2000 };

    // How far from the source a puppet stands at most, in world units along each axis. The places wrap when there are more puppets than cells, so they
    // overlap (they have no physics) and stay inside the map.
    inline constexpr float k_PlacementRadius{ 40.0f };

    // Distance between a puppet and the source, in world units: the range of the control and its default.
    inline constexpr float k_OffsetMin{ 0.5f };
    inline constexpr float k_OffsetMax{ 5.0f };
    inline constexpr float k_OffsetDefault{ 1.5f };

    // Time after the creation of a puppet when its state is logged again, and how many puppets of an epoch are logged in detail.
    inline constexpr std::chrono::milliseconds k_DetailLogDelay{ 1000 };
    inline constexpr std::size_t k_DetailLogMax{ 10 };

    // Period of the line with the cost of the matrix writing.
    inline constexpr std::chrono::seconds k_WriteLogPeriod{ 5 };

    // The data array of Havok components (A10 sec. 1.2): u64 at this rva of the game module, the first bytes of it that the probe logs, and the
    // fields of a component the log reads (flags and number of bodies) with the component at the index of the object handle of Havok.
    inline constexpr std::uint32_t k_HavokComponentsRva{ 0xC519B8 };
    inline constexpr std::size_t k_HavokArrayDumpWords{ 12 };
    inline constexpr std::size_t k_HavokComponentStride{ 0xC0 };
    inline constexpr std::size_t k_HavokComponentFlagsOffset{ 0x18 };
    inline constexpr std::size_t k_HavokComponentBodyCountOffset{ 0x38 };

    // TEMPORAL RE-G1b (A22 sec. 7): the render does not read the node matrices of the datum but a slot of the interpolation buffer, which object_update
    // fills at the end of the update. The buffer (k_InterpolationBufferRva of the signatures) is a ring of four frames (SimulationTicks advances the index
    // with & 3), the render state of the thread context says which one is the current and which the previous (byte 0 and byte 1) and its byte 2 is 1 while a
    // tick runs (the engine sets it before the ticks and clears it after them), and a frame has one slot per
    // object index (k_MaxObjects, 0x800): the handle at +4, the matrices at +0x48 (at most 255 of 0x34 bytes, the slot spans from +4 to +0x3414) and, between them, the tag and five vectors the probe does not touch.
    inline constexpr std::size_t k_InterpolationFrameCount{ 4 };
    inline constexpr std::uintptr_t k_InterpolationFrameStride{ 0x1A2B834 };
    inline constexpr std::uintptr_t k_InterpolationSlotStride{ 0x3410 };
    inline constexpr std::uintptr_t k_InterpolationSlotHandleOffset{ 0x4 };
    inline constexpr std::uintptr_t k_InterpolationSlotMatricesOffset{ 0x48 };
    inline constexpr std::size_t k_InterpolationSlotMaxNodes{ 255 };
    inline constexpr std::size_t k_RenderStateCurrentFrameOffset{ 0 };
    inline constexpr std::size_t k_RenderStatePreviousFrameOffset{ 1 };
    inline constexpr std::size_t k_RenderStateInsideTickOffset{ 2 };

    // TEMPORAL RE-G1e (A22 sec. 12): inside a slot the tag of the model is at +8 and five vec3 (origin and axes of the object, raw: the pose does not
    // use them) from +0xC to the matrices at +0x48. The first byte of a frame is its validity mark (1 once SimulationTicks closed it), which the probe never writes.
    inline constexpr std::uintptr_t k_InterpolationSlotTagOffset{ 0x8 };

    // From an object to the tag of its render model (RE-G2c, D424): the datum starts with the tag of its definition, the definition of
    // every object type has its model (hlmt) reference at 0x64 and the model its render model (mode) reference at 0. A tag reference keeps
    // the tag at 0xC. The u32 at +8 of the interpolation slot was measured 0xFFFFFFFF for a spartan, so it is not the model.
    inline constexpr std::uintptr_t k_ObjectDefinitionTagOffset{ 0x0 };
    inline constexpr std::uintptr_t k_DefinitionModelOffset{ 0x64 };
    inline constexpr std::uintptr_t k_ModelRenderModelOffset{ 0x0 };
    inline constexpr std::uintptr_t k_TagReferenceTagOffset{ 0xC };
    inline constexpr std::uintptr_t k_InterpolationSlotVectorsOffset{ 0xC };
    inline constexpr std::size_t k_InterpolationSlotVectorCount{ 5 };
    inline constexpr std::uintptr_t k_InterpolationFrameValidOffset{ 0 };

    // Period of the line with the cost of the slot writing and of the render slot diagnostic.
    inline constexpr std::chrono::seconds k_SlotLogPeriod{ 1 };

    // The pool of objects of the thread context (AllocateObject): a pointer at this offset of the thread context, whose first bytes the log dumps raw.
    inline constexpr std::uintptr_t k_ThreadContextObjectPoolOffset{ 0x358 };
    inline constexpr std::size_t k_ObjectPoolDumpWords{ 8 };

    // TEMPORAL RE-G1f (A22 sec. 14): the budget measured at each creation. The pool of objects keeps its free bytes (u64) at this offset of its header
    // (MemoryManager_AllocateBlock), the Havok component array keeps the components in use and its capacity (i32 each) at these offsets, and the
    // object table is a data array (capacity and live count in DatumConstant).
    inline constexpr std::uintptr_t k_ObjectPoolFreeBytesOffset{ 0x40 };
    inline constexpr std::size_t k_HavokArrayInUseOffset{ 0x40 };
    inline constexpr std::size_t k_HavokArrayCapacityOffset{ 0x2C };

    // Children of a puppet the no weapon control deletes at most. A biped holds a weapon and little else.
    inline constexpr std::size_t k_ChildrenMax{ 16 };

    // Bytes added to the size of the last biped created: the pool is what failed when it has fewer free bytes than that.
    inline constexpr std::uint64_t k_PoolFailureMargin{ 0x30 };

    // The budget is logged at the first puppet and then every this many.
    inline constexpr std::size_t k_BudgetLogPeriod{ 25 };

    // Bytes of the color block of the source and the puppet that the log dumps.
    inline constexpr std::size_t k_AppearanceDumpBytes{ 0x30 };

    // Why a puppet was not written in the slots of the interpolation buffer.
    enum class RenderSlotSkip : std::uint8_t
    {
        None,
        NoBuffer,
        Inactive,
        InsideTick,
        Foreign,
        Invalid,
        // RE-G1e: the source has no valid slot to copy (not alive, in a seat, its slot not its own or not interpolated).
        SourceInvalid
    };

    // RE-G1e: what the probe does with the slot of the puppets in the interpolation buffer. Off leaves them, Matrices writes the matrices the datum holds
    // into a slot that is already the puppet's (RE-G1b), Valid copies the two slots of the source and marks the slot valid so the render interpolates it.
    enum class RenderSlotMode : std::uint8_t
    {
        Off,
        Matrices,
        Valid
    };

    // The modes the combo of the Viewer lists.
    inline constexpr std::size_t k_RenderSlotModeCount{ 3 };

    // What writing the slots of the interpolation buffer did for one puppet: the frames written, the frames whose slot was another object's, and why
    // nothing was written when that is the case.
    struct PuppetSlotOutcome
    {
        std::uint32_t Written{ 0 };
        std::uint32_t Foreign{ 0 };
        RenderSlotSkip Skip{ RenderSlotSkip::None };
        bool IsFault{ false };
    };

    // A puppet the probe made: its handle and where it stands from the source at the moment it was made (it keeps that distance).
    struct Puppet
    {
        std::uint32_t Handle{ k_NoHandle };
        Common::Math::Type::Vec3 Delta{};

        // RE-G1d: the update bit of its entry was cleared by the probe and not seen set again since.
        bool IsFrozen{ false };
    };

    // A puppet whose state is logged again when its time comes.
    struct PuppetPendingDetail
    {
        std::uint32_t Handle{ k_NoHandle };
        std::chrono::steady_clock::time_point Due{};
    };

    // What the pending requests turn into at one Update: delete everything first, then create.
    struct PuppetActions
    {
        bool IsDeleteAll{ false };
        std::uint32_t Spawn{ 0 };
        std::uint32_t Rejected{ 0 };
    };

    // What the probe shows in the line of the Viewer. Written by the game thread, read by the render thread, so a field can be a tick old.
    struct PuppetStatus
    {
        std::uint32_t Alive{ 0 };
        std::uint32_t Requested{ 0 };
        std::uint32_t Created{ 0 };
        std::uint32_t Failed{ 0 };
        std::uint32_t WritesPerTick{ 0 };
        std::uint32_t Faults{ 0 };
        std::uint64_t WriteNanoseconds{ 0 };

        // RE-G1b: slots of the interpolation buffer written, and the ones left alone by reason (per frame slot and per tick), and the blocks of the
        // appearance copied or left alone.
        std::uint64_t SlotsWritten{ 0 };
        std::uint64_t SlotsNoBuffer{ 0 };
        std::uint64_t SlotsInactive{ 0 };
        std::uint64_t SlotsInsideTick{ 0 };
        std::uint64_t SlotsForeign{ 0 };
        std::uint64_t SlotsInvalid{ 0 };
        std::uint64_t AppearanceCopied{ 0 };
        std::uint64_t AppearanceSkipped{ 0 };

        // RE-G1c: the handle of the first puppet alive (k_NoHandle when none), the one the render probe looks up.
        std::uint32_t FirstHandle{ k_NoHandle };

        // RE-G1d: the source it copies and the distance the first puppet keeps from it (the render probe computes where its nodes must be), the puppets
        // whose update bit the probe holds cleared and the times the engine set it again.
        std::uint32_t SourceHandle{ k_NoHandle };
        Common::Math::Type::Vec3 FirstDelta{};
        std::uint32_t FrozenPuppets{ 0 };
        std::uint64_t FreezeRestored{ 0 };

        // RE-G1e: puppets whose slots were written at the last tick, the puppets left alone because the source has no valid slot (all ticks), and the
        // cost of the last write of the slots alone (ns and bytes copied).
        std::uint32_t SlotPuppets{ 0 };
        std::uint64_t SlotsSourceInvalid{ 0 };
        std::uint64_t SlotNanoseconds{ 0 };
        std::uint64_t SlotBytes{ 0 };
    };

    // The handles of the puppets alive, published for the thread that draws.
    struct PuppetHandles : std::vector<std::uint32_t>
    {
        using vector::vector;
    };

    // RE-G1f: what ran out when the engine refused a CreateObject. Table is the object table full, Pool is the pool of objects without room for another
    // biped, Other is neither (or something that could not be read).
    enum class PuppetFailure : std::uint8_t
    {
        None,
        Table,
        Pool,
        Other
    };

    // RE-G1f: what the engine has left, read at a creation. Each Has says whether that part could be read.
    struct PuppetBudget
    {
        bool HasTable{ false };
        std::uint32_t TableUsed{ 0 };
        std::uint32_t TableCapacity{ 0 };
        bool HasPool{ false };
        std::uint64_t PoolFree{ 0 };

        // Bytes the last creation took from the pool with its weapon, and the ones it kept. ObjectDelete frees nothing at once (it marks the entry and the
        // free is deferred), so the kept ones are measured at the next Update and the budget of a creation carries the value of the previous one.
        std::uint64_t PoolDeltaCreated{ 0 };
        std::uint64_t PoolDeltaKept{ 0 };
        bool HasHavok{ false };
        std::int32_t HavokUsed{ 0 };
        std::int32_t HavokCapacity{ 0 };
        PuppetFailure Failure{ PuppetFailure::None };
    };

    // RE-G1f: the children of an object found by walking its list, and whether the walk stopped at the limit with more to go.
    struct PuppetChildren
    {
        std::vector<std::uint32_t> Handles{};
        bool IsTruncated{ false };
    };

    // RE-G1f: the last puppet created, whose cost is measured at the next Update: the free bytes of the pool before it, and the children that were deleted
    // right after it (their handles must not be found any more once the engine frees them).
    struct PuppetPendingKept
    {
        std::uint32_t Handle{ k_NoHandle };
        bool HasPoolBefore{ false };
        std::uint64_t PoolBefore{ 0 };
        std::vector<std::uint32_t> Children{};
        bool IsLogged{ false };
    };

    // TEMPORAL RE-G1c (A22 sec. 8): what the thread that draws sees, read only. Offsets from the game module base (rva).
    // Globals: pose interpolation enabled (u8), frame stamp of the skinning cache (u32), and the flag words of a slot by object index (u32 each).
    inline constexpr std::uint32_t k_PoseInterpolationEnabledRva{ 0xB01604 };
    inline constexpr std::uint32_t k_SkinningCacheStampRva{ 0xB43AC0 };
    inline constexpr std::uint32_t k_SlotFlagsRva{ 0xC4F960 };
    inline constexpr std::uint32_t k_SlotFlagsSecondRva{ 0xC4D960 };

    // The per frame cache allocator (FUN_18025093c): used bytes, high water mark and generation, and the two limits it works with.
    inline constexpr std::uint32_t k_FrameCacheUsedRva{ 0x4E3888C };
    inline constexpr std::uint32_t k_FrameCacheHighWaterRva{ 0x4E38880 };
    inline constexpr std::uint32_t k_FrameCacheGenerationRva{ 0x4E38884 };
    inline constexpr std::int32_t k_FrameCacheNormalLimit{ 0x30C00 };
    inline constexpr std::int32_t k_FrameCacheExtendedLimit{ 0x35C00 };

    // The list of objects to draw: count and capacity (i16 each).
    inline constexpr std::uint32_t k_RenderObjectCountRva{ 0x29207EA };
    inline constexpr std::uint32_t k_RenderObjectCapacityRva{ 0x29207E8 };

    // A frame is near the limit when the cache used is within this many bytes of the normal limit.
    inline constexpr std::int32_t k_NearLimitMargin{ 4096 };

    // Frames the window of the render probe keeps.
    inline constexpr std::size_t k_RenderWindowFrames{ 600 };

    // TEMPORAL RE-G1d (A22 sec. 10): the render reads a mirror of the object table, so the probe looks at the nodes of a puppet there, and holds the
    // update of the puppets still so the engine does not recompute them.
    // The bit of the flags of an entry (u16 at entry + 2) objects_update looks at: only entries with (flags & 0x14) == 4 are updated.
    inline constexpr std::uint16_t k_EntryUpdateBit{ 0x04 };

    // Puppets whose first freeze is logged.
    inline constexpr std::size_t k_FreezeLogMax{ 10 };

    // Where the probe copies the matrices again: only at the end of each tick, or also right after SimulationTicks returned.
    enum class PuppetWritePoint : std::uint8_t
    {
        TickEnd,
        AfterSim
    };

    // What the probe does with the flags of the entry of a puppet this tick.
    struct FreezeDecision
    {
        std::uint16_t Flags{ 0 };
        bool IsChanged{ false };
        // The probe had cleared the bit and the engine set it again.
        bool IsRestored{ false };
    };

    // The translation of the first node and of the last one (the head) of an object, read in one object table.
    struct NodeTranslations
    {
        bool IsRead{ false };
        std::uint32_t Nodes{ 0 };
        Common::Math::Type::Vec3 First{};
        Common::Math::Type::Vec3 Head{};
    };

    // Where the node matrix block of an object lives in one object table: the address of the first matrix and how many there are.
    struct MirrorBlock
    {
        std::uintptr_t Address{ 0 };
        std::size_t Count{ 0 };

        // The datum of the object in the mirror.
        std::uintptr_t Datum{ 0 };
    };

    // All the node matrices of an object in the mirror the render reads, and the tag of its model in the interpolation slot (TEMPORAL RE-G2c, D424).
    struct MirrorMatrices
    {
        bool IsRead{ false };

        // The tag of the render model (mode) of the object: datum -> definition -> model (hlmt) -> render model, 0 when not found.
        std::uint32_t ModelTag{ 0 };

        // P6 (Diseno/27): the tag of the definition of the object (the u32 at the start of its datum), 0 when not read. The poses of the theater keep the same tag
        // for each object (PoseObject::DefinitionIndex), so a ghost object is matched to the object of the recipe by it.
        std::uint32_t DefinitionTag{ 0 };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Matrices{};

        // RE-G2c.2: the first child and the next sibling of the object (the weapons and the armor ability hang from the biped), k_NoHandle when it has none.
        std::uint32_t ChildHandle{ k_NoHandle };
        std::uint32_t NextSiblingHandle{ k_NoHandle };

        // RE-G2c.2: the two frames of the interpolation slot of the object, the pose the render draws is between them (A22 sec. 12). Only there when the slot of
        // both frames is the object's, the frames are valid and each holds as many matrices as the mirror. Current is the frame of byte 0 of the render state,
        // Previous the one of byte 1.
        bool HasSlot{ false };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> SlotCurrent{};
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> SlotPrevious{};

        // RE-G2c.3: the context the object was read with: the address of its object table (the mirror the render reads, one of two copies) and the render state
        // bytes (0 and 1 name the frames of the slot). Zero when the read did not get that far.
        std::uint64_t ContextTable{ 0 };
        std::array<std::uint8_t, 3> ContextState{};
    };

    // The distances that say whether what the probe writes reaches the mirror: mirror to game, and game to source plus delta, for both nodes.
    struct MirrorDistances
    {
        bool HasMirrorGame{ false };
        bool HasGameExpected{ false };
        float MirrorGameFirst{ 0.0f };
        float MirrorGameHead{ 0.0f };
        float GameExpectedFirst{ 0.0f };
        float GameExpectedHead{ 0.0f };
    };

    struct RenderMirrorView
    {
        NodeTranslations Mirror{};
        NodeTranslations Game{};
        NodeTranslations Source{};
        Common::Math::Type::Vec3 Delta{};
        MirrorDistances Distances{};
    };

    // Where in the frame a read was made: at the exit of the opaque color pass 0x26E500 (the 3D point) or in Present.
    enum class RenderProbePoint : std::uint8_t
    {
        Scene,
        Present
    };

    // How the thread context of the thread that draws relates to the one of the game thread.
    enum class ContextRelation : std::uint8_t
    {
        // One of them could not be read (the thread has no context, or nothing is published).
        Unknown,
        // The same context.
        Same,
        // Another context that points to the same object table (a mirror).
        SameTable,
        Different
    };

    // What one thread context holds that matters here.
    struct RenderContextView
    {
        bool IsRead{ false };
        std::uint64_t Address{ 0 };
        std::array<std::uint8_t, 3> State{};
        std::uint64_t Data{ 0 };
        std::uint64_t Table{ 0 };
    };

    // Globals of the render read from the game module.
    struct RenderGlobalsView
    {
        bool IsRead{ false };
        bool HasInterpolationBuffer{ false };
        std::uint8_t PoseInterpolation{ 0 };
        std::uint32_t SkinningStamp{ 0 };
    };

    // The slot of the first puppet: its two flag words and who owns its slot in each frame of the ring.
    struct RenderPuppetView
    {
        bool IsRead{ false };
        std::uint32_t Handle{ k_NoHandle };
        std::uint32_t Flags{ 0 };
        std::uint32_t FlagsSecond{ 0 };
        std::array<bool, 4> HasOwner{};
        std::array<std::uint32_t, 4> Owner{};
    };

    // One read of the cache allocator and of the object list.
    struct RenderCacheSample
    {
        bool IsRead{ false };
        std::int32_t Used{ 0 };
        std::int32_t HighWater{ 0 };
        std::uint32_t Generation{ 0 };
        std::int32_t ObjectCount{ 0 };
        std::int32_t ObjectCapacity{ 0 };
    };

    // What a frame leaves in the window: the most it used (of every read in it) and the objects in the list.
    struct RenderFrameRecord
    {
        std::int32_t Used{ 0 };
        std::int32_t ObjectCount{ 0 };
        bool IsListFull{ false };
    };

    // The last k_RenderWindowFrames frames, a ring.
    struct RenderFrameWindow
    {
        std::array<RenderFrameRecord, k_RenderWindowFrames> Frames{};
        std::size_t Next{ 0 };
        std::size_t Count{ 0 };
    };

    struct RenderWindowSummary
    {
        std::size_t Frames{ 0 };
        std::int32_t MaxUsed{ 0 };
        std::int32_t MaxObjects{ 0 };
        // Frames with the cache within k_NearLimitMargin of the normal limit, or with the list full.
        std::size_t NearLimitFrames{ 0 };
        std::size_t ListFullFrames{ 0 };
    };

    // TEMPORAL RE-G1e (A22 sec. 12): why the render would not interpolate a puppet, in the order LookupAndVerifyEntryConsistency checks it. None is a puppet that
    // would interpolate. Unread is a read that failed.
    enum class InterpolationBlock : std::uint8_t
    {
        None,
        Unread,
        PoseInterpolationOff,
        InsideTick,
        FrameNotValid,
        FlagSet,
        HandleMismatch,
        TagMismatch
    };
    inline constexpr std::size_t k_InterpolationBlockCount{ 8 };

    // What the render reads to decide whether to interpolate one puppet.
    struct InterpolationConditions
    {
        bool IsRead{ false };
        bool IsPoseInterpolationOn{ false };
        bool IsInsideTick{ false };
        bool AreFramesValid{ false };
        bool IsFlagClear{ false };
        bool AreHandlesEqual{ false };
        bool AreTagsEqual{ false };
    };

    // The puppets that would interpolate and the ones that would not by reason (Counts is indexed by InterpolationBlock), and the five vec3 of the slot
    // of the first puppet and of the source in the current frame of the render.
    struct RenderInterpolationView
    {
        bool IsRead{ false };
        std::uint32_t Puppets{ 0 };
        std::array<std::uint32_t, k_InterpolationBlockCount> Counts{};
        bool HasVectors{ false };
        std::array<Common::Math::Type::Vec3, k_InterpolationSlotVectorCount> PuppetVectors{};
        std::array<Common::Math::Type::Vec3, k_InterpolationSlotVectorCount> SourceVectors{};
    };

    // Everything the render probe published at the last Present.
    struct RenderProbeReading
    {
        bool HasModule{ false };
        RenderContextView Render{};
        RenderContextView Game{};
        ContextRelation Relation{ ContextRelation::Unknown };
        RenderGlobalsView Globals{};
        RenderPuppetView Puppet{};
        RenderMirrorView Mirror{};
        RenderInterpolationView Interpolation{};
        RenderCacheSample Scene{};
        RenderCacheSample Present{};
        RenderFrameRecord Last{};
        RenderWindowSummary Window{};
        std::uint64_t Frames{ 0 };
    };
}