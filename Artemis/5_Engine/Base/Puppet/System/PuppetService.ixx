export module Engine.Base.Puppet.System;

export import :RenderProbe;

import Common.Log.System;
import Common.Math.Type;
import Engine.Base.Memory.System;
import Engine.Base.Lifecycle.State;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Blam.Layout.Object.Type;
import std;

export namespace Engine::Base::Puppet::System
{
    // Turns the pending requests into what the probe does at this Update: a deletion first, then the creations, up to maxPuppets alive.
    // param pendingSpawns: Puppets asked for since the last Update.
    // param isDeleteAll: Whether every puppet is to be deleted first.
    // param alive: Puppets alive now, before the deletion.
    // return: The puppets to create and, in Rejected, the ones that do not fit under maxPuppets.
    auto DecidePuppetActions(std::uint32_t pendingSpawns, bool isDeleteAll, std::size_t alive, std::size_t maxPuppets) -> Engine::Base::Puppet::Type::PuppetActions;

    // Gives the place of the puppet with this slot in a square spiral around the source, at the height of the source. Cell (x, y) is offset * x world units
    // to the right of the source (its forward turned a quarter to the right on the horizontal plane) and offset * y ahead of it. The source cell (0, 0) is
    // skipped, so slot 0 is the cell to the right. The spiral holds the cells within k_PlacementRadius of the source (at least one ring), and the slot wraps
    // to the first cell after the last one, so puppets overlap instead of leaving the map.
    // note: A forward that points straight up or down has no horizontal direction, so a source facing +X is assumed.
    auto PlacePuppet(const Common::Math::Type::Vec3& source, const Common::Math::Type::Vec3& forward, float offset, std::size_t slot) -> Common::Math::Type::Vec3;

    // return: Whether the matrices are copied again right after SimulationTicks returned: with the write point After sim. The copy at the end of each tick
    // is always done.
    auto DecideWriteAfterSim(Engine::Base::Puppet::Type::PuppetWritePoint point) -> bool;

    // return: The flags the entry of a puppet is left with (the update bit cleared), whether that changes them, and whether the engine set the bit again
    // since the probe cleared it (the bit is set and wasFrozen).
    auto DecideFreeze(std::uint16_t flags, bool wasFrozen) -> Engine::Base::Puppet::Type::FreezeDecision;

    // return: The nodes both objects have: the smaller of their node matrix blocks, in matrices.
    auto CountPuppetNodes(std::uint16_t sourceBlockSize, std::uint16_t puppetBlockSize) -> std::size_t;

    // return: The matrix with its translation moved by delta. The scale and the rotation do not change.
    auto TranslateBoneMatrix(const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& matrix, const Common::Math::Type::Vec3& delta)
        -> Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    // TEMPORAL RE-G1b (A22 sec. 7): where the slot of an object is in a frame of the interpolation buffer the render reads.
    // param buffer: The buffer the game keeps (0 when it has none).
    // param frame: 0 to 3, the four frames of the ring.
    // return: buffer + frame * frame size + (handle & 0xFFFF) * slot size, nothing for a buffer 0, a frame out of range or an index of 0x800 or more.
    auto FindInterpolationSlot(std::uintptr_t buffer, std::size_t frame, std::uint32_t handle) -> std::optional<std::uintptr_t>;

    // return: Whether nodes matrices fit in a slot of the interpolation buffer: at least one and ending inside the slot, which spans from +4 to +0x3414
    // (the engine copies 0x3410 bytes from +4), so 255 fit.
    auto IsRenderSlotNodeCountValid(std::size_t nodes) -> bool;

    // TEMPORAL RE-G1e (A22 sec. 12): the slot of a puppet is written so the render interpolates it.
    // return: The mode of the combo at this position (Off, Matrices, Valid), Valid for a position out of range.
    auto ChooseRenderSlotMode(int position) -> Engine::Base::Puppet::Type::RenderSlotMode;

    // return: Whether a frame of the slot of the source can be copied: the slot is the source's (its handle at +4) and the source is interpolated (its flag
    // 0xC4F960 is 0, not marked as copied from the previous frame).
    auto IsSourceFrameCopyable(std::uint32_t slotHandle, std::uint32_t sourceHandle, std::uint32_t sourceFlag) -> bool;

    // return: The bytes a slot write touches for nodes matrices: from +4 (the handle) to the end of the last matrix.
    auto GetSlotSpanBytes(std::size_t nodes) -> std::size_t;

    // Writes the slot of a puppet in one frame from the slot of the source in the same frame: the handle of the puppet at +4, the tag and the five vec3 raw
    // (+8 to +0x48) and nodes matrices translated by delta. Nothing outside GetSlotSpanBytes(nodes) from +4 changes.
    // param destination: Address of the slot of the puppet in the frame.
    // param source: Address of the slot of the source in the frame.
    // note: Raw memory without a guard: the caller guards the fault and has checked IsRenderSlotNodeCountValid(nodes).
    auto WriteValidSlot(std::uintptr_t destination, std::uintptr_t source, std::uint32_t handle, const Common::Math::Type::Vec3& delta, std::size_t nodes) -> void;

    // Marks the slot of the handle as written this tick and not copied from the previous frame, as 0x1800CE340 does: copiedFlags[index] = 0 and
    // writtenFlags[index] = 1 (u32 each). No other index changes. Nothing has to undo it: the tick loop zeroes writtenFlags before every tick (0x0005 decomp,
    // before ExecuteGameFrame), so when the writing stops 0x1800CE100 copies the slot at the next tick end, sets copiedFlags[index] = 1 and the render falls
    // back to 0x178 (A22 sec. 12).
    // note: Raw memory without a guard: the caller guards the fault and has bounded the index of handle below k_MaxObjects (FindInterpolationSlot).
    auto MarkSlotValid(std::uintptr_t copiedFlags, std::uintptr_t writtenFlags, std::uint32_t handle) -> void;

    // TEMPORAL RE-G1f (A22 sec. 14): walks the list of children of an object (the first child, then each next sibling) and returns the handles in order.
    // param first: The handle of the first child, none when there are no children.
    // param nextSibling: The next sibling of a child, nothing when the handle is not a live object (a stale handle ends the walk and is not listed).
    // param cap: Children listed at most, which also bounds a list that loops back.
    // return: The handles listed, and whether the walk stopped at cap with more to go.
    auto ListChildren(std::uint32_t first, const std::function<std::optional<std::uint32_t>(std::uint32_t)>& nextSibling, std::size_t cap)
        -> Engine::Base::Puppet::Type::PuppetChildren;

    // return: The bytes the pool lost between two readings of its free bytes. Zero when it grew (the engine compacted it).
    auto GetPoolDelta(std::uint64_t freeBefore, std::uint64_t freeAfter) -> std::uint64_t;

    // return: What ran out at a refusal. Table when the object table is full (used reached the capacity), else Pool when the pool has fewer free bytes
    // than the last biped plus k_PoolFailureMargin, else Other. A part that could not be read is not what failed.
    // param bipedBytes: The size of the datum of the last biped created, 0 when none was.
    auto DiagnoseFailure(const Engine::Base::Puppet::Type::PuppetBudget& budget, std::size_t bipedBytes) -> Engine::Base::Puppet::Type::PuppetFailure;

    // return: A short name of the failure, for the log and the panel.
    auto DescribeFailure(Engine::Base::Puppet::Type::PuppetFailure failure) -> std::string_view;

    // Decides what the game thread does with the hide state the draw capture asked for (RE-G2a).
    // param request: What was asked for.
    // param applied: What the game thread applied last.
    // param isAlive: Whether the object of the request is alive.
    // return: None when both are the same, Drop when the request names no object or a dead one (it is taken as applied without calling the engine), else Call.
    auto DecideObjectHide(const Engine::Base::Puppet::Type::ObjectHide& request, const Engine::Base::Puppet::Type::ObjectHide& applied, bool isAlive)
        -> Engine::Base::Puppet::Type::ObjectHideAction;

    // Decides whether a variable block of the datum (descriptor of a u16 size and a u16 offset) can be copied from the source to the puppet.
    // return: True when both sizes are the same and not zero and both blocks end inside the datum of their object (the size of its table entry).
    auto CanCopyBlock(std::uint16_t sourceSize, std::uint16_t sourceOffset, std::size_t sourceDatumSize, std::uint16_t puppetSize, std::uint16_t puppetOffset,
        std::size_t puppetDatumSize) -> bool;

    // TEMPORAL RE-G1a (A22, D416): creates puppets (bipeds the engine draws), takes them out of Havok and copies the node matrices of a living agent
    // onto them at the end of every tick, and logs what the engine does with them. Without a request the game does not change at all.
    // note: Game thread only: it calls engine functions and writes object memory. Update runs before the ticks of the frame and WriteMatrices at the
    // end of each tick, after the engine updated the objects. Only handles are kept, never addresses: the datums move. A function not found is one ERROR
    // and the probe does nothing. A fault in a call turns the probe off until the next teardown epoch (the next map load).
    // The engine deletes every object when it unloads the map, so the puppets are forgotten at a new epoch and never deleted then.
    // note: There is no Release. When the DLL is ejected in the middle of a match the puppets stay in the running match, as idle bipeds nobody writes
    // any more, until the map unloads.
    // The source must have no parent: the origin and forward of an attached object are local to its parent, so a source in a seat is no source (no
    // spawn, no write). The first CreateObject the engine refuses stops the batch and further spawns are refused until a delete all or a new epoch.
    class PuppetService
    {
    private:
        using Log = Common::Log::System::Log;
        using steady_clock = std::chrono::steady_clock;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using LifecycleStore = Engine::Base::Lifecycle::State::LifecycleStore;
        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using PuppetStatusStore = Engine::Base::Puppet::State::PuppetStatusStore;
        using InitObjectCreationParametersFunction = Engine::Base::Puppet::Type::InitObjectCreationParametersFunction;
        using CreateObjectFunction = Engine::Base::Puppet::Type::CreateObjectFunction;
        using ObjectSetPhysicsDisabledFunction = Engine::Base::Puppet::Type::ObjectSetPhysicsDisabledFunction;
        using ObjectDeleteFunction = Engine::Base::Puppet::Type::ObjectDeleteFunction;
        using ObjectHideFunction = Engine::Base::Puppet::Type::ObjectHideFunction;
        using Puppet = Engine::Base::Puppet::Type::Puppet;
        using PuppetBudget = Engine::Base::Puppet::Type::PuppetBudget;
        using PuppetPendingDetail = Engine::Base::Puppet::Type::PuppetPendingDetail;
        using PuppetPendingKept = Engine::Base::Puppet::Type::PuppetPendingKept;
        using PuppetStatus = Engine::Base::Puppet::Type::PuppetStatus;

    public:
        PuppetService(Log& log, AOBService& aobService, LifecycleStore& lifecycleStore, PuppetRequestStore& requestStore, PuppetStatusStore& statusStore) :
            m_Log(log), m_AOBService(aobService), m_LifecycleStore(lifecycleStore), m_RequestStore(requestStore), m_StatusStore(statusStore) {}
        ~PuppetService() = default;

        PuppetService(const PuppetService&) = delete;
        auto operator=(const PuppetService&) -> PuppetService& = delete;

        // Finds the four engine functions by rva and prologue.
        // return: Whether all four were found. Each one missing is an ERROR and the probe does nothing.
        // note: Call it when the engine is created, they are code of the game module.
        auto Install() -> bool;

        // Forgets the functions and the puppets, without deleting anything.
        auto Uninstall() -> void;

        // Serves the requests of the Viewer: deletes, then creates, and logs the state of the new puppets one second later.
        // param threadContext: The engine thread context of the game thread, 0 if there is none.
        // note: Game thread only, before the ticks of the frame. Also in a pause. Requests that cannot be served (probe not installed or off) are dropped.
        auto Update(std::uintptr_t threadContext) -> void;

        // Copies the node matrices of the source onto every puppet that has the same tag, moved by the distance each one keeps from it, and the origin
        // and the center of the bounding sphere with them. Then, with its own switch (RE-G1b), copies the color and region blocks of the source. Does
        // nothing when the matrix write is off or the source is not alive.
        // note: Game thread only, at the end of each tick, after the update of the objects.
        auto WriteMatrices(std::uintptr_t threadContext) -> void;

        // Writes the slots of each puppet in the current and in the previous frame of the interpolation buffer the render reads, by the mode of the
        // request. Matrices (RE-G1b): the matrices the last WriteMatrices left in the datum, in the slots that are already the puppet's. Valid (RE-G1e): the
        // two slots of the source, translated by the delta of the puppet, with the handle, tag and vectors, and the slot marked valid. Nothing is written when
        // the byte of the render state that says a tick is running is not 0.
        // note: Game thread only, ONCE per call of SimulationTicks, right after the original returned: no tick runs, so the engine writes no slot until
        // the next call, and the render of the frame comes after. Does nothing when the matrix write or the render slot write is off.
        auto WriteRenderSlots(std::uintptr_t threadContext) -> void;

        // Shows the object the draw capture hid, if it is hidden: asks for the show and waits for the game thread to apply it. On the game thread it applies it at once.
        // param timeout: Longest wait when called from another thread.
        // note: Call it before Uninstall (which drops the hide without calling the engine), with the draw capture stopped so nothing hides again. Does nothing
        // when object_hide was not found. A WARNING if the game thread did not apply the show in time.
        auto ReleaseHide(std::chrono::milliseconds timeout) -> void;

        // Copies the matrices, the origin, the sphere and the appearance again (the same as WriteMatrices) when the write point is After sim (RE-G1d).
        // note: Game thread only, ONCE per call of SimulationTicks, right after the original returned and before WriteRenderSlots.
        auto WriteAfterSim(std::uintptr_t threadContext) -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        LifecycleStore& m_LifecycleStore;
        PuppetRequestStore& m_RequestStore;
        PuppetStatusStore& m_StatusStore;

        InitObjectCreationParametersFunction m_InitParameters{ nullptr };
        CreateObjectFunction m_CreateObject{ nullptr };
        ObjectSetPhysicsDisabledFunction m_SetPhysicsDisabled{ nullptr };
        ObjectDeleteFunction m_DeleteObject{ nullptr };

        // object_hide (RE-G2a), found apart from the four: without it the draw capture refuses and the probe goes on.
        ObjectHideFunction m_ObjectHide{ nullptr };
        bool m_IsInstalled{ false };

        // The game thread and its context of the last Update, so ReleaseHide called from that thread can apply the show itself.
        std::atomic<std::thread::id> m_GameThread{};
        std::atomic<std::uintptr_t> m_GameThreadContext{ 0 };

        // Turned on by a fault until the next epoch. The writing has its own so a fault there does not stop the creation.
        bool m_IsDisabled{ false };
        bool m_IsWriteDisabled{ false };

        std::uint64_t m_Epoch{ std::numeric_limits<std::uint64_t>::max() };
        std::vector<Puppet> m_Puppets{};
        std::vector<PuppetPendingDetail> m_PendingDetails{};

        // The counts of the epoch, shown in the Viewer.
        PuppetStatus m_Status{};
        std::size_t m_DetailsLogged{ 0 };

        // The slot of the next puppet in the grid. It only grows, so the slot of a puppet the engine deleted is not reused. Zero after a delete all.
        std::size_t m_NextSlot{ 0 };

        // Whether the engine refused a CreateObject: no more spawns until a delete all or a new epoch.
        bool m_IsCeilingHit{ false };

        // RE-G1f: one puppet is attempted per Update until the engine refuses one or k_MaxPuppets attempts were made. The budget of the last creation and the
        // size of its biped (what the diagnosis of the failure compares the pool with), and the last puppet whose kept cost is still to be measured.
        bool m_IsSpawningUntilFail{ false };
        std::size_t m_UntilFailAttempts{ 0 };
        std::optional<PuppetPendingKept> m_PendingKept{};
        PuppetBudget m_LastBudget{};
        std::size_t m_LastPuppetBytes{ 0 };

        // The cost of the writing since the last line of the log.
        std::uint64_t m_WriteNanosecondsSum{ 0 };
        std::uint64_t m_WriteTicks{ 0 };
        std::uint64_t m_WritesSum{ 0 };
        steady_clock::time_point m_WriteWindowStart{};

        std::size_t m_FreezeLogged{ 0 };

        // The cost of the slot writing since the last line of the log (RE-G1e) and the handles last published to the thread that draws.
        std::uint64_t m_SlotNanosecondsSum{ 0 };
        std::uint64_t m_SlotBytesSum{ 0 };
        std::uint64_t m_SlotPuppetsSum{ 0 };
        std::uint64_t m_SlotTicks{ 0 };
        steady_clock::time_point m_SlotWindowStart{};
        Engine::Base::Puppet::Type::PuppetHandles m_PublishedHandles{};

        // Applies the hide state the draw capture asked for (RE-G2a) and publishes what was applied. The show is always applied, also with the probe off.
        auto ApplyHide(std::uintptr_t threadContext) -> void;

        // The slots of the Matrices mode.
        auto WriteMatrixSlots(std::uintptr_t threadContext, std::uintptr_t gameModule) -> void;

        // The slots of the Valid mode: the two slots of the source copied for each puppet.
        auto WriteValidSlots(std::uintptr_t threadContext, std::uintptr_t gameModule) -> void;

        // The copy of WriteMatrices and WriteAfterSim.
        auto WriteAll(std::uintptr_t threadContext) -> void;

        // Clears the update bit of the entry of each puppet (RE-G1d) while the control is on, counts the ones the engine set again and logs the first ones.
        auto FreezeUpdate(std::uintptr_t threadContext) -> void;

        // Forgets the puppets and the counts when the game was torn down since the last call.
        auto CheckEpoch() -> void;

        // Drops the puppets the engine no longer has.
        auto Prune(std::uintptr_t threadContext) -> void;

        auto DeleteAll(std::uintptr_t threadContext) -> void;

        // Creates count puppets next to the source of the request.
        auto Spawn(std::uintptr_t threadContext, std::uint32_t count) -> void;

        // Logs the state of one puppet: its handle, tag, the flags of its entry and datum, and its Havok component.
        auto LogDetail(std::uintptr_t threadContext, std::uint32_t handle, std::string_view when) -> void;

        // Deletes the children of a puppet (its weapon) right after it was created, each one verified against the object table first (RE-G1f). Logs the tag
        // and handle of each when isLogged.
        // return: The handles of the children deleted, nothing when ObjectDelete faulted (the caller turns the probe off).
        // note: ObjectDelete only marks the entry, so the objects are still in the table until the engine frees them later.
        auto DeleteChildren(std::uintptr_t threadContext, std::uint32_t handle, bool isLogged) -> std::optional<std::vector<std::uint32_t>>;

        // Measures the cost the last puppet kept, at the Update after its creation and before anything is created (the engine frees the deleted objects
        // later). Reads the budget again, and for the first puppets logs whether each deleted child and the child of the puppet are still there.
        auto MeasureKept(std::uintptr_t threadContext) -> void;

        // Logs what the engine has left: object table, pool and Havok, and the diagnosis when the budget carries one (RE-G1f).
        auto LogBudget(const PuppetBudget& budget, std::string_view when) -> void;

        // Logs the first bytes of the Havok component array, to read how many are in use.
        auto LogHavokArray() -> void;

        // Logs the first bytes of the pool the objects are allocated from, raw (RE-G1b): its layout is not known.
        auto LogObjectPool(std::uintptr_t threadContext, std::string_view when) -> void;

        // Logs the size of the color and region blocks of the source and the puppet and the first bytes of the color block of both (RE-G1b).
        auto LogAppearance(std::uint32_t sourceHandle, std::uint32_t puppetHandle, std::uintptr_t threadContext) -> void;

        auto LogPendingDetails(std::uintptr_t threadContext) -> void;

        // Turns the probe off until the next epoch after a fault in an engine call.
        auto Disable(std::string_view what) -> void;

        // Counts what writing the slots did, times for the puppets that share the outcome.
        auto CountSlots(const Engine::Base::Puppet::Type::PuppetSlotOutcome& outcome, std::size_t times) -> void;

        // Turns the matrix write off until the next epoch after a fault in the middle of it.
        auto DisableWrite(std::string_view what) -> void;

        auto Publish() -> void;
    };
}