export module Engine.Base.Puppet.System:RenderProbe;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.System;
import Engine.Base.Puppet.Type;
import std;

export namespace Engine::Base::Puppet::System
{
    // return: Whether an entry of an object table with this capacity is the one of the handle: the index is inside the table and the salt of the entry is
    // not 0 and the one of the handle.
    auto IsEntrySaltValid(std::uint32_t handle, std::int32_t capacity, std::uint16_t entrySalt) -> bool;

    // Reads, from the thread that draws, the mirror of the objects the render reads (A22 sec. 8). Read only: nothing is written into the engine.
    // At each point of the frame (the exit of the opaque color pass 0x26E500, and Present) it reads the render context of the thread. The draw capture and the
    // draw recipe read the mirror and the interpolation slot of an object through it. The puppets it was made for, its panel and its frame cache reads were
    // removed on 2026-12-12 (A22 sec. 17).
    // note: Both points run on the thread that draws, one at a time (a mutex keeps them apart). It takes no lock the game thread uses and never waits for it.
    // Every read is guarded, so a bad address gives no value and never a fault.
    class RenderProbeService
    {
    private:
        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;
        using TagGlobals = Engine::Base::Memory::Type::TagMemory::TagGlobals;

    public:
        RenderProbeService(Log& log, MemoryReaderService& reader, AOBService& aobService) :
            m_Log(log), m_Reader(reader), m_AOBService(aobService) {}
        ~RenderProbeService() = default;

        RenderProbeService(const RenderProbeService&) = delete;
        auto operator=(const RenderProbeService&) -> RenderProbeService& = delete;

        // Reads the render context of the thread that draws at one point of the frame. ReadMirrorNodes and ReadMirrorMatrices read through it.
        // param ownContext: The thread context of the calling thread, 0 if it has none.
        auto Sample(std::uintptr_t ownContext) -> void;

        // Reads the translation of the first and the last node block entry (0x178) of an object in the mirror the render reads, the context of the last Sample.
        // return: The nodes, not read when there was no Sample yet or the handle is not alive in the mirror.
        auto ReadMirrorNodes(std::uint32_t handle) -> Engine::Base::Puppet::Type::NodeTranslations;

        // Reads every node matrix of an object in the mirror the render reads (the same entry ReadMirrorNodes looks up) and the tag of its render model (TEMPORAL RE-G2c,
        // D424). RE-G2c.2 adds the child and the next sibling of the object and, when the slot of
        // both frames holds the object, the matrices of the two frames.
        // param output: Filled in place (its vectors are reused between calls).
        // return: Whether the matrices were read. The model tag is 0 when it was not found, the slot fields are empty when there is no valid slot.
        auto ReadMirrorMatrices(std::uint32_t handle, Engine::Base::Puppet::Type::MirrorMatrices& output) -> bool;

        // Reads the tag of the definition of an object (the u32 at the start of its datum) in the mirror the render reads, the context of the last Sample. The theater
        // looks with it for a live object of a class its runs need (one recipe per class of object).
        // return: The tag, 0 when there was no Sample yet, the handle is not alive in the mirror or the read fails.
        auto ReadDefinitionTag(std::uint32_t handle) -> std::uint32_t;

        // RE-G2c.3: reads the render context of the thread that calls (the TLS context FrameClockReader::ReadOwnContext gives) at this moment: state bytes, object
        // data and table. It touches nothing of the last Sample.
        // return: A view with IsRead false when the context or its state cannot be read.
        auto ReadContextView(std::uintptr_t context) -> Engine::Base::Puppet::Type::RenderContextView;

        // RE-G2c.3: ReadMirrorMatrices against a context the caller read just now (ReadContextView), not the one of the last Sample. The output also keeps the table
        // and the state bytes of that context.
        // note: Takes no lock: it reads no state of the probe, only memory, from the thread that draws.
        auto ReadMirrorMatricesIn(const Engine::Base::Puppet::Type::RenderContextView& context, std::uint32_t handle, Engine::Base::Puppet::Type::MirrorMatrices& output) -> bool;

        // return: The address a dir (a tag block or data reference of the tag hierarchy) points to, or 0 when it is not valid or the tag globals are not known.
        // note: The tag globals are decoded from the tag flag test, as the unit facts of the bots do, once per game module.
        auto ResolveTagData(std::uint32_t dir) -> std::uintptr_t;

        // return: The address of the data of a tag, from the tag of an interpolation slot (the low 16 bits are its index in the node map), or 0 when it cannot be resolved.
        auto ResolveTag(std::uint32_t tag) -> std::uintptr_t;

        // Copies bytes of the game with an access violation guard.
        // return: Whether all of them were read.
        auto ReadMemory(std::uintptr_t address, void* destination, std::size_t bytes) -> bool;

    private:
        auto ReadModule() -> std::uintptr_t;
        auto ReadSlotFrames(const Engine::Base::Puppet::Type::RenderContextView& render, std::uint32_t handle, Engine::Base::Puppet::Type::MirrorMatrices& output) -> void;
        auto ReadTagGlobals() -> TagGlobals;
        auto ReadNodes(const Engine::Base::Puppet::Type::RenderContextView& context, std::uint32_t handle) -> Engine::Base::Puppet::Type::NodeTranslations;
        auto FindMirrorBlock(const Engine::Base::Puppet::Type::RenderContextView& context, std::uint32_t handle) -> std::optional<Engine::Base::Puppet::Type::MirrorBlock>;

        Log& m_Log;
        MemoryReaderService& m_Reader;
        AOBService& m_AOBService;

        std::mutex m_Mutex{};
        std::uintptr_t m_TagModule{ 0 };
        bool m_IsTagLookedUp{ false };
        TagGlobals m_TagGlobals{};
        Engine::Base::Puppet::Type::RenderContextView m_Render{};
    };
}