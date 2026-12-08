export module Engine.Base.Puppet.System;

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

    // Gives the place of the puppet with this slot in a grid around the source: column slot % k_GridColumns, row slot / k_GridColumns. A column is
    // offset * (column + 1) world units to the right of the source (its forward turned a quarter to the right on the horizontal plane) and a row is
    // offset * row units behind it, at the height of the source.
    // note: A forward that points straight up or down has no horizontal direction, so a source facing +X is assumed.
    auto PlacePuppet(const Common::Math::Type::Vec3& source, const Common::Math::Type::Vec3& forward, float offset, std::size_t slot) -> Common::Math::Type::Vec3;

    // return: The nodes both objects have: the smaller of their node matrix blocks, in matrices.
    auto CountPuppetNodes(std::uint16_t sourceBlockSize, std::uint16_t puppetBlockSize) -> std::size_t;

    // return: The matrix with its translation moved by delta. The scale and the rotation do not change.
    auto TranslateBoneMatrix(const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& matrix, const Common::Math::Type::Vec3& delta)
        -> Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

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
        using Puppet = Engine::Base::Puppet::Type::Puppet;
        using PuppetPendingDetail = Engine::Base::Puppet::Type::PuppetPendingDetail;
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
        // and the center of the bounding sphere with them. Does nothing when the matrix write is off or the source is not alive.
        // note: Game thread only, at the end of each tick, after the update of the objects.
        auto WriteMatrices(std::uintptr_t threadContext) -> void;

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
        bool m_IsInstalled{ false };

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

        // The cost of the writing since the last line of the log.
        std::uint64_t m_WriteNanosecondsSum{ 0 };
        std::uint64_t m_WriteTicks{ 0 };
        std::uint64_t m_WritesSum{ 0 };
        steady_clock::time_point m_WriteWindowStart{};

        // Forgets the puppets and the counts when the game was torn down since the last call.
        auto CheckEpoch() -> void;

        // Drops the puppets the engine no longer has.
        auto Prune(std::uintptr_t threadContext) -> void;

        auto DeleteAll(std::uintptr_t threadContext) -> void;

        // Creates count puppets next to the source of the request.
        auto Spawn(std::uintptr_t threadContext, std::uint32_t count) -> void;

        // Logs the state of one puppet: its handle, tag, the flags of its entry and datum, and its Havok component.
        auto LogDetail(std::uintptr_t threadContext, std::uint32_t handle, std::string_view when) -> void;

        // Logs the first bytes of the Havok component array, to read how many are in use.
        auto LogHavokArray() -> void;

        auto LogPendingDetails(std::uintptr_t threadContext) -> void;

        // Turns the probe off until the next epoch after a fault in an engine call.
        auto Disable(std::string_view what) -> void;

        auto Publish() -> void;
    };
}