export module Engine.Base.Puppet.System:RenderProbe;

import Common.Log.System;
import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.System;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import std;

export namespace Engine::Base::Puppet::System
{
    // return: How two thread contexts relate: Unknown when one was not read, Same for the same address, SameTable for another address with the same
    // object table (a mirror), Different otherwise.
    auto CompareContexts(const Engine::Base::Puppet::Type::RenderContextView& render, const Engine::Base::Puppet::Type::RenderContextView& game)
        -> Engine::Base::Puppet::Type::ContextRelation;

    // return: Whether an entry of an object table with this capacity is the one of the handle: the index is inside the table and the salt of the entry is
    // not 0 and the one of the handle.
    auto IsEntrySaltValid(std::uint32_t handle, std::int32_t capacity, std::uint16_t entrySalt) -> bool;

    // return: The distances between the nodes of the puppet in the mirror and in the game, and between the ones in the game and where they must be
    // (the nodes of the source plus delta). A distance is only there when both sides were read.
    auto ComputeMirrorDistances(const Engine::Base::Puppet::Type::NodeTranslations& mirror, const Engine::Base::Puppet::Type::NodeTranslations& game,
        const Engine::Base::Puppet::Type::NodeTranslations& source, const Common::Math::Type::Vec3& delta) -> Engine::Base::Puppet::Type::MirrorDistances;

    // return: Why the render would not interpolate a puppet, the first condition that fails in the order of LookupAndVerifyEntryConsistency (pose
    // interpolation on, no tick running, both frames valid, flag clear, handle in both frames, same tag), None when it would.
    auto DecideInterpolationBlock(const Engine::Base::Puppet::Type::InterpolationConditions& conditions) -> Engine::Base::Puppet::Type::InterpolationBlock;

    // return: A short name of the reason, for the log and the panel.
    auto DescribeInterpolationBlock(Engine::Base::Puppet::Type::InterpolationBlock block) -> std::string_view;

    // return: Whether the cache used is within margin bytes of the limit or past it.
    auto IsNearCacheLimit(std::int32_t used, std::int32_t limit, std::int32_t margin) -> bool;

    // return: The sample of one read as the record of a frame. The list is full when its count reached its capacity.
    auto MakeFrameRecord(const Engine::Base::Puppet::Type::RenderCacheSample& sample) -> Engine::Base::Puppet::Type::RenderFrameRecord;

    // return: Both records of the same frame in one: the most used, the most objects, and a full list if either was.
    auto MergeFrameRecords(const Engine::Base::Puppet::Type::RenderFrameRecord& first, const Engine::Base::Puppet::Type::RenderFrameRecord& second)
        -> Engine::Base::Puppet::Type::RenderFrameRecord;

    // Adds a frame to the window. When it holds k_RenderWindowFrames the oldest one goes.
    auto PushRenderFrame(Engine::Base::Puppet::Type::RenderFrameWindow& window, const Engine::Base::Puppet::Type::RenderFrameRecord& record) -> void;

    // return: The most used and the most objects of the frames in the window, and how many were near the limit or had the list full.
    auto SummarizeRenderWindow(const Engine::Base::Puppet::Type::RenderFrameWindow& window) -> Engine::Base::Puppet::Type::RenderWindowSummary;

    // return: Whether a frame is near the limit: the cache within k_NearLimitMargin of the normal limit, or the list full.
    auto IsFrameNearLimit(const Engine::Base::Puppet::Type::RenderFrameRecord& record) -> bool;

    // TEMPORAL RE-G1c (A22 sec. 8): measures what the thread that draws sees. Read only: nothing is written into the engine.
    // At each point of the frame (the exit of the opaque color pass 0x26E500, and Present) it reads the thread context of the thread, the globals of the
    // render, the slot of the first puppet, the cache allocator of the frame and the list of objects to draw. At Present it closes the frame, keeps a
    // window of 600 frames, publishes the reading and logs it.
    // note: Both points run on the thread that draws, one at a time (a mutex keeps them apart). It takes no lock the game thread uses and never waits for it.
    // Every read is guarded, so a bad address gives no value and never a fault.
    class RenderProbeService
    {
    private:
        using Log = Common::Log::System::Log;
        using steady_clock = std::chrono::steady_clock;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;
        using TagGlobals = Engine::Base::Memory::Type::TagMemory::TagGlobals;
        using PuppetStatusStore = Engine::Base::Puppet::State::PuppetStatusStore;
        using RenderProbeStore = Engine::Base::Puppet::State::RenderProbeStore;
        using RenderFrameRecord = Engine::Base::Puppet::Type::RenderFrameRecord;
        using RenderFrameWindow = Engine::Base::Puppet::Type::RenderFrameWindow;
        using RenderProbePoint = Engine::Base::Puppet::Type::RenderProbePoint;
        using RenderProbeReading = Engine::Base::Puppet::Type::RenderProbeReading;
        using RenderCacheSample = Engine::Base::Puppet::Type::RenderCacheSample;

    public:
        RenderProbeService(Log& log, MemoryReaderService& reader, AOBService& aobService, PuppetStatusStore& puppetStatusStore, RenderProbeStore& store) :
            m_Log(log), m_Reader(reader), m_AOBService(aobService), m_PuppetStatusStore(puppetStatusStore), m_Store(store) {}
        ~RenderProbeService() = default;

        RenderProbeService(const RenderProbeService&) = delete;
        auto operator=(const RenderProbeService&) -> RenderProbeService& = delete;

        // Reads at one point of the frame. At Present it also closes the frame.
        // param point: Where in the frame this read is made.
        // param ownContext: The thread context of the calling thread, 0 if it has none.
        // param gameContext: The thread context the game thread published, 0 if none.
        auto Sample(RenderProbePoint point, std::uintptr_t ownContext, std::uintptr_t gameContext) -> void;

        // Reads the translation of the first and the last node block entry (0x178) of an object in the mirror the render reads, the context of the last Sample.
        // return: The nodes, not read when there was no Sample yet or the handle is not alive in the mirror.
        auto ReadMirrorNodes(std::uint32_t handle) -> Engine::Base::Puppet::Type::NodeTranslations;

        // Reads every node matrix of an object in the mirror the render reads (the same entry ReadMirrorNodes looks up) and the tag of its render model (TEMPORAL RE-G2c,
        // D424). RE-G2c.2 adds the child and the next sibling of the object and, when the slot of
        // both frames holds the object, the matrices of the two frames.
        // param output: Filled in place (its vectors are reused between calls).
        // return: Whether the matrices were read. The model tag is 0 when it was not found, the slot fields are empty when there is no valid slot.
        auto ReadMirrorMatrices(std::uint32_t handle, Engine::Base::Puppet::Type::MirrorMatrices& output) -> bool;

        // RE-G2c.3: reads the render context of the thread that calls (the TLS context FrameClockReader::ReadOwnContext gives) at this moment: state bytes, object
        // data and table. It touches nothing of the last Sample, so the panel of the probe stays as it is.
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
        auto ReadCache(std::uintptr_t module) -> RenderCacheSample;
        auto ReadNodes(const Engine::Base::Puppet::Type::RenderContextView& context, std::uint32_t handle) -> Engine::Base::Puppet::Type::NodeTranslations;
        auto FindMirrorBlock(const Engine::Base::Puppet::Type::RenderContextView& context, std::uint32_t handle) -> std::optional<Engine::Base::Puppet::Type::MirrorBlock>;
        auto ReadMirror(const Engine::Base::Puppet::Type::PuppetStatus& status) -> Engine::Base::Puppet::Type::RenderMirrorView;
        auto ReadInterpolation(std::uintptr_t module, const Engine::Base::Puppet::Type::PuppetStatus& status) -> Engine::Base::Puppet::Type::RenderInterpolationView;
        auto CloseFrame() -> void;
        auto LogReading(const RenderProbeReading& reading, bool isPuppetLine) -> void;

        Log& m_Log;
        MemoryReaderService& m_Reader;
        AOBService& m_AOBService;
        PuppetStatusStore& m_PuppetStatusStore;
        RenderProbeStore& m_Store;

        std::mutex m_Mutex{};
        std::uintptr_t m_Module{ 0 };
        std::uintptr_t m_TagModule{ 0 };
        bool m_IsTagLookedUp{ false };
        TagGlobals m_TagGlobals{};
        bool m_IsWarned{ false };
        RenderProbeReading m_Reading{};
        RenderFrameWindow m_Window{};
        RenderFrameRecord m_FrameRecord{};
        bool m_IsFrameRecorded{ false };
        steady_clock::time_point m_LastPuppetLog{};
        steady_clock::time_point m_LastCacheLog{};
    };
}