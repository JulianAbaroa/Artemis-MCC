module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostInstancing;

import :GhostLod;
import :GhostVertexDump;
import :GhostPartBox;
import :GhostHiZ;
import :GhostPartCull;
import :GhostPaletteSkin;
import :GhostGpuMeter;

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::k_GhostPartOtherPass;
    using Engine::Render::DrawCapture::Type::k_MaxCapturedPalettes;
    using Engine::Render::DrawCapture::Type::k_NoPartBox;
}

export namespace Engine::Render::DrawCapture::System
{
    // A copy of the bytecode of each vertex shader the game creates, by the pointer the creation returned, so the shaders the ghosts are drawn with can be
    // patched later. No reference is held to a shader: when its pointer comes again the new bytecode replaces the old and its version goes up (a variant made from
    // the old bytecode is not used again). The copies together may not pass k_ShaderBytecodeMaxBytes: what does not fit is counted and not kept.
    // note: Any thread (the game creates shaders on loading threads), a mutex guards the data. Nothing here is saved.
    class ShaderBytecodeStore
    {
    public:
        ShaderBytecodeStore() = default;
        ~ShaderBytecodeStore() = default;

        ShaderBytecodeStore(const ShaderBytecodeStore&) = delete;
        auto operator=(const ShaderBytecodeStore&) -> ShaderBytecodeStore& = delete;

        // Keeps a copy of the bytecode of a created shader (replacing the one of the same pointer) if it fits.
        auto Add(const void* shader, std::span<const std::byte> bytecode) -> void;

        // return: A copy of the bytecode of the shader and its version, or nothing.
        auto Find(const void* shader) const -> std::optional<std::pair<std::vector<std::byte>, std::uint32_t>>;

        // return: The shaders kept and the ones not kept for the cap.
        auto GetKept() const -> std::uint32_t;
        auto GetDropped() const -> std::uint32_t;

    private:
        mutable std::mutex m_Mutex{};
        std::unordered_map<std::uintptr_t, std::pair<std::vector<std::byte>, std::uint32_t>> m_Shaders{};
        std::uint32_t m_Version{ 0 };
        std::uint32_t m_Dropped{ 0 };
        std::uint64_t m_Bytes{ 0 };
    };

    // R2a (GR0): the ghost objects of one definition, team and cell are drawn as one. The engine draws only the first object of the group (its palette is the
    // one in the shared slot of the cache), and each of its draws is made one DrawIndexedInstanced of the whole group, with the vertex shader of the draw patched
    // to read its palette by instance (Common::Dxbc PatchInstancing, IN.1) and the palettes of the objects in a ring buffer: every other state of the draw (vertex
    // and index buffers, the other constant buffers, so the light and the team color, textures and render state) is the one of the first object.
    // The palette of a draw is read when the engine writes it (Map with discard of a constant buffer, Unmap) and its rows are found in the palette of the first
    // object, so the same rows are copied from the palette of each other object. A row that is not found is the row of the first object (the real objects
    // have zeros there). A definition is checked once (Probe): its first group is drawn one by one while the draws of its first object are tried. If one of them cannot
    // be instanced the definition stays drawn one by one. A draw that fails later is drawn alone (the others miss it in that frame) and counted.
    // GR5 (R3 on the CPU): the palettes of the objects of the groups are uploaded once per frame (PrepareFrame) and the rows of every instanced draw of the frame are
    // built before the passes by ONE dispatch of a compute shader (a job per batch of each known draw of each group, found from the draws of earlier frames), into one
    // output buffer that is copied into chunk constant buffers (default buffers, at most k_MaxFrameChunks of k_FrameChunkFloat4s), so a draw only binds the window of its
    // job. The map of a draw (where each of its rows is in the palette of an object) is kept by definition, geometry of the draw (start, count, base vertex), size and shader,
    // all the maps in one buffer, and checked against the constants of the first object each time (a few rows of it, the whole map once every few frames). A draw with no job (new, or its map changed) and every draw when the compute shader or the copy do not
    // work (checked once with known data) build their rows on the CPU as before.
    // note: Render thread only (the group is per thread), immediate context of the game. The vertex shader and the palette binding of the engine are put back
    // after each instanced draw, and so is the compute state.
    class GhostInstancing
    {
    private:
        using DrawIndexedFunction = Engine::Render::DrawCapture::Type::DrawIndexedFunction;
        using FakePalette = Engine::Render::DrawCapture::Type::FakePalette;
        using GhostInstanceCounts = Engine::Render::DrawCapture::Type::GhostInstanceCounts;
        using GhostGpuState = Engine::Render::DrawCapture::Type::GhostGpuState;
        using GhostMapCheck = Engine::Render::DrawCapture::Type::GhostMapCheck;
        using GhostMapEntry = Engine::Render::DrawCapture::Type::GhostMapEntry;
        using GhostMapKey = Engine::Render::DrawCapture::Type::GhostMapKey;
        using GhostLodDraw = Engine::Render::DrawCapture::Type::GhostLodDraw;
        using GhostPartDraw = Engine::Render::DrawCapture::Type::GhostPartDraw;
        using GhostPartKey = Engine::Render::DrawCapture::Type::GhostPartKey;
        using GhostPartTable = Engine::Render::DrawCapture::Type::GhostPartTable;
        using GhostVertexPart = Engine::Render::DrawCapture::Type::GhostVertexPart;
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;
        using GhostCullJob = Engine::Render::DrawCapture::Type::GhostCullJob;
        using GhostCullCounts = Engine::Render::DrawCapture::Type::GhostCullCounts;
        using GhostCullGeometry = Engine::Render::DrawCapture::Type::GhostCullGeometry;
        using GhostCullStats = Engine::Render::DrawCapture::Type::GhostCullStats;
        using GhostCullView = Engine::Render::DrawCapture::Type::GhostCullView;
        using GhostBoxChecks = Engine::Render::DrawCapture::Type::GhostBoxChecks;
        using GhostBoxDraw = Engine::Render::DrawCapture::Type::GhostBoxDraw;
        using GhostBoxDrawn = Engine::Render::DrawCapture::Type::GhostBoxDrawn;
        using InjectionPass = Engine::Render::DrawCapture::Type::InjectionPass;
        using GhostJobList = Engine::Render::DrawCapture::Type::GhostJobList;
        using GhostJobPlace = Engine::Render::DrawCapture::Type::GhostJobPlace;
        using GhostJobSource = Engine::Render::DrawCapture::Type::GhostJobSource;
        using GhostPaletteEntry = Engine::Render::DrawCapture::Type::GhostPaletteEntry;
        using GhostPaletteUpload = Engine::Render::DrawCapture::Type::GhostPaletteUpload;
        using GhostRowJob = Engine::Render::DrawCapture::Type::GhostRowJob;
        using GhostSkinSource = Engine::Render::DrawCapture::Type::GhostSkinSource;
        using InstanceCell = Engine::Render::DrawCapture::Type::InstanceCell;
        using GhostFramePlan = Engine::Render::DrawCapture::Type::GhostFramePlan;
        using GhostPlanSlot = Engine::Render::DrawCapture::Type::GhostPlanSlot;
        using GhostSlotState = Engine::Render::DrawCapture::Type::GhostSlotState;
        using InstanceFallback = Engine::Render::DrawCapture::Type::InstanceFallback;
        using InstanceMember = Engine::Render::DrawCapture::Type::InstanceMember;
        using InstanceMode = Engine::Render::DrawCapture::Type::InstanceMode;
        using InstanceTagState = Engine::Render::DrawCapture::Type::InstanceTagState;
        using InstanceVariant = Engine::Render::DrawCapture::Type::InstanceVariant;
        using PaletteRowMatch = Engine::Render::DrawCapture::Type::PaletteRowMatch;
        using Vec3 = Common::Math::Type::Vec3;
        using InstanceCapture = Engine::Render::DrawCapture::Type::InstanceCapture;
        using InstanceVariantEntry = Engine::Render::DrawCapture::Type::InstanceVariantEntry;

    public:
        GhostInstancing() = default;
        ~GhostInstancing() = default;

        GhostInstancing(const GhostInstancing&) = delete;
        auto operator=(const GhostInstancing&) -> GhostInstancing& = delete;

        // The CreateVertexShader detour calls it after the original, with the shader it made.
        static auto OnCreateVertexShader(const void* shader, std::span<const std::byte> bytecode) -> void;

        // Whether the hook of CreateVertexShader is installed.
        static auto SetShaderHooked(bool isHooked) -> void;

        // The Map and Unmap detours call them (Map after the original, Unmap before it): inside an open group, the writes of a constant buffer with a discard are kept.
        static auto OnMap(ID3D11Resource* resource, D3D11_MAP mapType, HRESULT result, void* data) -> void;
        static auto OnUnmap(ID3D11Resource* resource) -> void;

        // The DrawIndexed detour calls it first: inside a group of Instance, draws the whole group instanced. Inside a group of Probe, checks the draw.
        // return: Whether the draw was made here (the original must not run then).
        static auto TryDraw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool;

        // Opens the group of the draws of its first object on this thread (members[0] is that object, the engine draws it with its palette in the slot).
        // param level: The level of the own LOD of the whole group (0 = the mesh of the engine). In a group of Instance at level 1 or more each instanced draw
        // uses the simplified mesh of that level from lod, and a draw whose mesh cannot be had is drawn with the mesh of the engine, without failing the definition.
        // param lod: The own LOD to take the meshes from, or null.
        auto Begin(InstanceMode mode, std::uint32_t definitionTag, std::span<const InstanceMember> members, std::uint8_t level, GhostLod* lod) -> void;

        // Closes the group. After a Probe, notes whether the definition works (a Probe that saw no draw leaves it unknown).
        // return: For a Probe, whether every draw of the first object can be instanced (and there was one). False otherwise.
        auto End() -> bool;

        // return: What is known of the definition.
        auto GetState(std::uint32_t definitionTag) const -> InstanceTagState;

        // Skins every vertex of an instanced draw with the first bone of its object (a test of what the bones cost, Common::Dxbc PatchInstancing): the variants
        // of the shaders are kept apart for each way.
        auto SetOneBone(bool isOneBone) -> void;

        // GR8: which pass the groups that follow are drawn in (nothing for a pass that is not albedo or color), and whether the parts they draw are counted (they
        // are while 'Log timings' is on: it costs a lookup and some reads of the engine's bindings per instanced draw).
        auto SetPass(std::optional<InjectionPass> pass) -> void;
        auto SetCountingParts(bool isCounting) -> void;

        // return: The parts counted since the last call. Forgets them.
        auto TakeParts() -> GhostPartTable;

        // GR9a B, C and D: the exact boxes of the parts of the instanced draws. Called once per frame before the draws: isChecking skins a few objects of each part on the
        // CPU and counts the vertices outside its box (Log timings), isShowing keeps the boxes of the objects nearest to the eye for the Viewer. With both off the draws
        // do no work for them.
        auto ConfigureBoxes(bool isChecking, bool isShowing, const Vec3& eye) -> void;

        // return: What the checks of the boxes saw since the last call (GhostPartBoxes::DescribeChecks says it). Forgets it.
        auto TakeBoxChecks() -> Engine::Render::DrawCapture::Type::GhostBoxChecks;

        // GR9b: turns the culling of the parts on the GPU on or off for the frame, with the camera of the frame, the pyramid of the depth of the frames before and the frame.
        // With it on, every instanced draw looks for the box of its part, its jobs are per part, and the dispatch of the culling runs before the one of the rows. Without a
        // camera it is off. The pyramid is read when the frame is prepared and must live until then.
        // meter: Where the GPU time of the culling dispatches, of the copy of the palettes and of the rows is measured (not owned, may be none). Given every frame, also with
        // the culling off.
        auto ConfigureCulling(bool isCulling, const std::optional<GameCamera>& camera, const GhostHiZ& pyramid, std::uint32_t frame, GhostGpuMeter* meter = nullptr) -> void;

        // GR9b F: with it on, the palettes of the frame are copied from the dynamic buffer (memory of the CPU) to a buffer in video memory before the rows are built, so
        // the compute shaders read them from video memory and not over the bus.
        auto SetCopyingPalettes(bool isCopying) -> void;

        // GR9b G: whether the palettes of the members of the groups built from nodes can be built on the GPU in the next frame: the rows are built on the GPU, the palettes
        // are copied to video memory and the build did not fail. The first frame builds them on the CPU (the GPU is made and tested in it).
        auto IsSkinningReady() const -> bool;

        // GR9b G: what builds the palette of a member on the CPU when a draw needs its bytes and it was built on the GPU (the draws that build their rows on the CPU and the
        // checks of the boxes): it fills the palette of the slot. Not called for a member whose palette has bytes.
        auto SetPaletteBuilder(std::function<void(std::uint32_t)> builder) -> void;

        // Reads back the counters of the culling dispatches of the frames before, without waiting (once per frame).
        auto CollectCulling(ID3D11DeviceContext* context) -> void;

        // return: What the culling tested and decided since the last call (read back some frames later). Forgets it.
        auto TakeCullCounts() -> GhostCullCounts;

        // return: What the culling cost on the CPU and how many batches it drew indirect since the last call. Forgets it.
        auto TakeCullStats() -> GhostCullStats;

        // return: Whether the culling failed (a resource or the shader) and stays off until Release. The draws go on as they were.
        auto IsCullBroken() const -> bool;

        // return: The boxes kept for the Viewer since the last call. Forgets them.
        auto TakeShownBoxes() -> std::vector<Engine::Render::DrawCapture::Type::GhostBoxDrawn>;

        // GR9a: asks for the dump of the vertex format: from now every part drawn instanced for the first time (at most k_MaxVertexDumpParts) has the state of its
        // draw read (GhostVertexDump::Collect), until TakeVertexParts. It costs reads of the GPU buffers, once.
        auto ArmVertexDump() -> void;

        // return: Whether the dump is asked for and some part was read.
        auto HasVertexParts() const -> bool;

        // return: The parts read. Ends the dump (it is not asked for any more).
        auto TakeVertexParts() -> std::vector<GhostVertexPart>;

        // Adds one instanced draw to a part of the table (a new key past k_MaxGhostParts is only counted as dropped).
        // param material: A hash of the pixel shader and the resources it has bound. The materials of a definition and pass are numbered in the order they come.
        static auto AddPart(GhostPartTable& table, const GhostPartKey& key, std::uint64_t material, const GhostPartDraw& draw) -> void;

        // return: The lines the log says of the parts of a window: a summary per definition and pass, then the k_TopGhostParts parts with most objects per frame.
        // Without the prefix and the final period. Nothing for an empty table.
        static auto DescribeParts(const GhostPartTable& table, std::uint64_t frames) -> std::vector<std::string>;

        // Counts a group drawn as one (at its level of the own LOD), and objects drawn one by one.
        auto CountGroup(std::size_t objects, std::uint8_t level) -> void;
        auto CountSingles(std::size_t objects) -> void;

        // A device other than the one of the ring buffer and the variants lets them go.
        auto OnDevice(ID3D11Device* device) -> void;

        // return: The counts since the last call. Forgets them.
        auto TakeCounts() -> GhostInstanceCounts;

        // return: One line per definition checked since the last call. Forgets them.
        auto TakeNotes() -> std::vector<std::string>;

        // return: The reasons the GPU build of the rows failed since the last call (each one is said once). Forgets them.
        auto TakeWarnings() -> std::vector<std::string>;

        // Uploads once for the frame the palettes of the objects of the groups of Instance (GR5) and gives each group its place in the table (plan.Groups[].TableStart),
        // so every draw of every pass of the frame builds its rows on the GPU from them. The first call makes the compute shader and tests it. A frame it cannot
        // prepare keeps its draws on the CPU path.
        // param context: The immediate context of the game, on its thread. Only used when plan.IsInstancing.
        // param skins: GR9b G, by slot (or empty): the members whose palette is built on the GPU (their palette has no bytes). Only given when IsSkinningReady.
        auto PrepareFrame(ID3D11DeviceContext* context, GhostFramePlan& plan, std::span<const FakePalette> palettes, std::span<const GhostSkinSource> skins = {}) -> void;

        // Lets go of the ring buffer and the variants, and forgets the definitions.
        auto Release() -> void;

        // return: The cell of a root (a size of 0 or less gives the same cell to every root).
        static auto MakeCell(const Vec3& root, float size) -> InstanceCell;

        // Arranges the list of a frame from plan.Slots: the visible objects, their levels, the objects with no palette and the groups (by key, in the order of their first
        // object, each one drawn as plan.IsInstancing and the state of its definition say). The state of a definition is read here, once for the frame.
        static auto BuildPlan(GhostFramePlan& plan, const std::function<InstanceTagState(std::uint32_t)>& stateOf) -> void;

        // GR6 B: marks the groups of Instance whose definition has a palette layout (hasLayout of its tag): only their first object is prepared by the engine, the
        // others take their palette from their nodes. A group of another action is prepared by the engine whole.
        static auto MarkNodeGroups(GhostFramePlan& plan, const std::function<bool(std::uint32_t)>& hasLayout) -> void;

        // GR6 B fix: in each group of Instance, the object that the engine prepares (the first) is one that already holds a block of render state of the
        // engine (isPreferred), if there is one: an object that has none waits for the object messaging queue and the whole group with it.
        // return: The groups whose first object changed.
        // GR6 B fix 2: marks (1 in isDeferred) the objects after the first of each group of Instance that the engine prepares whole: they are prepared only when the
        // engine does not see the first object as not visible.
        // return: The objects marked.
        static auto MarkDeferred(const GhostFramePlan& plan, std::span<std::uint8_t> isDeferred) -> std::uint32_t;

        static auto ChooseLeads(GhostFramePlan& plan, const std::function<bool(std::uint32_t)>& isPreferred) -> std::uint32_t;

        // GR6 B: settles the list of the frame after the preparation, which is when it is known what each object became. An object that is neither drawn with the
        // engine (an entry) nor built from its nodes leaves the list, one the engine built with no palette goes to the objects drawn alone, and a group left with one
        // object is drawn alone. Order is kept.
        static auto SettlePlan(GhostFramePlan& plan, const std::function<GhostSlotState(std::uint32_t)>& stateOf) -> void;

        // return: Where each row of the palette constant buffer is in the palette of the object (at its nodes, after the header), the offset of the first row and the rows found.
        // No rows when none is anywhere.
        static auto FindPaletteRows(std::span<const std::uint8_t> constants, std::span<const std::uint8_t> palette) -> PaletteRowMatch;

        // Writes the palette constants of another object of the group: the found rows from the same place of its palette, the other rows as they are in the
        // constants of the first object (also a row whose place its palette is too short to have).
        // param out: As many bytes as constants.
        // return: The rows copied from the first object (not from its palette).
        static auto BuildMemberRows(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::span<const std::uint8_t> palette,
            std::span<std::uint8_t> out) -> std::uint32_t;

        // Gives the groups of Instance of the plan their place in the table and decides where the palettes of their objects go, one after the other, each at a multiple
        // of 16 bytes (only offsets: no bytes are copied). Only an object with no palette gets an empty entry (the first object of a group has its palette there too: the
        // fixed rows of a cached map are another object's).
        // GR9b G: a member with no bytes and a layout in skins (by slot) has its palette built on the GPU: its entry comes after the palettes copied as they are, and the
        // source gets its job, its nodes, the layout of its definition (once) and the palette of its first object (when no entry has it).
        static auto BuildPaletteUpload(GhostFramePlan& plan, std::span<const FakePalette> palettes, std::span<const GhostSkinSource> skins = {}) -> GhostPaletteUpload;

        // Writes the source of the upload: the palettes copied as they are at their offsets, straight from their objects (the gaps up to the multiple of 16 are zeros), then
        // the jobs, the layouts and the nodes of the palettes built on the GPU.
        // param out: At least upload.SourceBytes bytes (the mapped palette buffer, write-combined memory: written in order, never read).
        static auto WritePalettes(const GhostPaletteUpload& upload, std::span<const FakePalette> palettes, std::span<std::uint8_t> out, std::span<const GhostSkinSource> skins = {}) -> void;

        // GR9b G2: a check of the build on the GPU with the nodes of the frame: the palettes of the first members as the shader builds them (its twin on the CPU, over the
        // same source) against the ones of the CPU from the nodes as they are, and how far the rotations of the nodes are from turns (the shader makes up again from them).
        // return: One line for the log.
        static auto CheckSkin(const GhostPaletteUpload& upload, std::span<const FakePalette> palettes, std::span<const GhostSkinSource> skins) -> std::string;

        // return: Where the constants of the first object start in the map of a draw (after the offset of each row, at a multiple of 16 bytes).
        static auto GetFixedOffset(std::size_t rows) -> std::uint32_t;

        // return: The map of a draw as the compute shader reads it: the byte offset of each row (k_NoPaletteRow when it is in no palette), then the constants of the first
        // object as they are, as many float4 as step.
        static auto BuildDrawData(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::uint32_t step) -> std::vector<std::uint8_t>;

        // return: Why a map made for some constants does not hold for these (the rows found are where the map says in the palette of this first object, the rows not
        // found are what they were, the size and the bytes after the rows are the same), or None when it holds and needs no new search.
        // param isFull: Every row is checked. Otherwise only the rows of entry.Samples.
        static auto CheckMap(const GhostMapEntry& entry, std::span<const std::uint8_t> constants, std::span<const std::uint8_t> lead, bool isFull) -> GhostMapCheck;

        // return: The rows a draw checks of a map: the first, middle and last of the found rows and of the rows not found.
        static auto PickSampleRows(const PaletteRowMatch& match) -> std::vector<std::uint32_t>;

        // Lists the jobs of a frame: for every group of Instance, every known draw of its definition and every batch of it (ChooseBatch), one job with its place in the
        // chunks (a window of 4096 float4 from a multiple of 16 never passes the end of a chunk). The batches that have the same first table index and map offset
        // share one job. A job that does not fit in maxChunks chunks is left out (counted in list.Dropped, the draw is built on the CPU).
        // param sources: The known draws of each definition (by its tag).
        static auto BuildJobList(const GhostFramePlan& plan, const std::unordered_map<std::uint32_t, std::vector<GhostJobSource>>& sources, std::uint32_t chunkFloat4s,
            std::uint32_t maxChunks, GhostJobList& list) -> void;

        // return: The place of the job of a batch (its first table index and the offset of the map of the draw), or nothing.
        static auto FindJob(const GhostJobList& list, std::uint32_t firstTable, std::uint32_t mapOffset, std::uint32_t partBox = k_NoPartBox) -> const GhostJobPlace*;

        // return: The job a thread of the dispatch belongs to (the last one that starts at or before it), as the shader looks it up. jobs may not be empty.
        static auto FindJobIndex(std::span<const GhostRowJob> jobs, std::uint32_t thread) -> std::size_t;

        // return: What the compute shader writes for the jobs, computed here the same way (the reference of the shader): the output buffer up to the end of the last job.
        // param maps: The buffer of maps (the map of each job at its MapOffset).
        static auto BuildRowsReference(std::span<const std::uint8_t> palettes, std::span<const GhostPaletteEntry> table, std::span<const std::uint8_t> maps,
            std::span<const GhostRowJob> jobs) -> std::vector<std::uint8_t>;

        // return: The instances of one batch for a palette of step float4 (0 when it does not fit).
        static auto ChooseBatch(std::uint32_t stepFloat4s) -> std::uint32_t;

        // return: A short text for the reason ("no palette rows found").
        static auto DescribeFallback(InstanceFallback reason) -> std::string_view;

    private:
        InstanceMode m_Mode{ InstanceMode::None };
        std::uint32_t m_Tag{ 0 };
        std::vector<InstanceMember> m_Members{};
        // The level of the own LOD of the open group and where its meshes come from (identity only for the pointer, owned by EntryInjectionService).
        std::uint8_t m_Level{ 0 };
        GhostLod* m_Lod{ nullptr };
        std::array<InstanceCapture, k_MaxCapturedPalettes> m_Captured{};
        std::size_t m_CapturedCount{ 0 };
        bool m_IsEmitting{ false };
        bool m_IsOneBone{ false };
        // GR8: the pass of the open group (k_GhostPartOtherPass when it is neither albedo nor color), whether parts are counted, and the ones of the window.
        std::uint8_t m_Pass{ k_GhostPartOtherPass };
        bool m_IsCountingParts{ false };
        // GR9a: whether the dump of the vertex format is asked for, and the parts read for it.
        GhostPartBoxes m_Boxes{};
        // GR9b: the culling of the parts. Whether it is on for the frame, whether it failed, the view of the frame, the view of the pyramid of the depth (not owned), the
        // boxes of the parts and the jobs of the culling on the GPU, and the jobs of the culling of the frame.
        GhostPartCull m_Cull{};
        bool m_IsCulling{ false };
        bool m_IsCullBroken{ false };
        // GR9b C and D: whether the culling dispatches ran in this frame (the rows are then built with the slots), where they are timed (not owned), the geometry of each job for the
        // compaction (its buffer) and the culled variant of the shader of the rows.
        bool m_IsCullRan{ false };
        GhostGpuMeter* m_GpuMeter{ nullptr };
        bool m_IsCopyingPalettes{ true };
        bool m_IsPaletteCopied{ false };
        // GR9b G: the build of the palettes from the nodes on the GPU, whether it failed (it stays off until the device changes) and what builds a palette on the CPU when a
        // draw needs its bytes.
        GhostPaletteSkin m_Skin{};
        bool m_IsSkinBroken{ false };
        // GR9b G2: the frames built on the GPU since the last check of the build (CheckSkin).
        std::uint32_t m_SkinCheckFrames{ 0 };
        std::function<void(std::uint32_t)> m_PaletteBuilder{};
        GhostCullStats m_CullStats{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_GeometryBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_GeometryView{};
        std::uint32_t m_GeometryCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_CullRowShader{};
        GhostCullView m_CullView{};
        ID3D11ShaderResourceView* m_PyramidView{ nullptr };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_BoxBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_BoxView{};
        std::uint32_t m_BoxCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_CullJobBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_CullJobView{};
        std::uint32_t m_CullJobCapacity{ 0 };
        std::vector<GhostCullJob> m_CullJobs{};
        bool m_IsDumpingVertices{ false };
        std::vector<GhostVertexPart> m_VertexParts{};
        GhostPartTable m_Parts{};

        // The check of the open Probe: its draws, whether they all passed, the first reason one did not, and the rows seen.
        std::uint32_t m_ProbeDraws{ 0 };
        InstanceFallback m_ProbeReason{ InstanceFallback::None };
        std::string m_ProbeDetail{};
        std::uint32_t m_ProbeRows{ 0 };
        std::uint32_t m_ProbeMatchedRows{ 0 };

        std::unordered_map<std::uint32_t, InstanceTagState> m_Tags{};
        std::map<std::tuple<std::uintptr_t, std::uint32_t, std::uint32_t, bool>, InstanceVariantEntry> m_Variants{};
        std::vector<std::string> m_Notes{};
        GhostInstanceCounts m_Counts{};

        // The ring of palettes of the CPU path: the buffer, its size in float4 and the next free float4.
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Ring{};
        std::uint32_t m_RingNext{ 0 };

        // GR5, the build of the rows on the GPU: the draw of the first object that is being drawn, the serial of the frame, the state of the path, the compute shader,
        // its constants, the output buffer it writes (a UAV, copied into the chunks, constant buffers a window of a batch is bound from), the palettes, the table, the
        // maps and the jobs of the frame, and the list of the jobs of the frame.
        std::uint32_t m_DrawIndex{ 0 };
        // B1c: the draws of the open group by key (to number the ones of the same geometry), and what the draws of the first objects looked like in this window (to count).
        std::vector<std::pair<GhostMapKey, std::uint32_t>> m_Occurrences{};
        std::unordered_set<std::uint64_t> m_SeenGeometries{};
        std::unordered_map<std::uint64_t, std::uint32_t> m_SeenIndexes{};
        std::uint32_t m_FrameSerial{ 0 };
        GhostGpuState m_GpuState{ GhostGpuState::Unknown };
        bool m_IsFrameReady{ false };
        bool m_IsMapWarned{ false };
        bool m_IsJobWarned{ false };
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_RowShader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_FrameConstants{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_OutBuffer{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_OutView{};
        std::uint32_t m_OutCapacity{ 0 };
        std::vector<Microsoft::WRL::ComPtr<ID3D11Buffer>> m_Chunks{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_PaletteBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_PaletteView{};
        std::uint32_t m_PaletteCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_PaletteVideoBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_PaletteVideoView{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_PaletteVideoUnordered{};
        std::uint32_t m_PaletteVideoCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_TableBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_TableView{};
        std::uint32_t m_TableCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_MapBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_MapView{};
        std::uint32_t m_MapCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_JobBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_JobView{};
        std::uint32_t m_JobCapacity{ 0 };
        // The maps of the draws, their data one after the other (m_MapData, what m_MapBuffer holds once uploaded) and where each different data is (by its bytes and rows).
        std::map<GhostMapKey, GhostMapEntry> m_Maps{};
        std::vector<std::uint8_t> m_MapData{};
        std::unordered_map<std::string, std::uint32_t> m_MapContents{};
        bool m_IsMapDataDirty{ false };
        GhostJobList m_FrameList{};
        std::vector<std::string> m_Warnings{};
        // The device of the ring and the variants (identity only, never called through).
        ID3D11Device* m_Device{ nullptr };

        // return: The kept bytes of the buffer, or nothing.
        auto FindCaptured(ID3D11Resource* resource) const -> const std::vector<std::uint8_t>*;

        // return: The variant of the shader for the step (made the first time), or the reason there is none.
        auto GetVariant(ID3D11Device* device, ID3D11VertexShader* original, std::uint32_t step, std::string& detail) -> InstanceVariant;

        // return: The capture slot of a resource (a new one takes the next, the oldest goes when all are used).
        auto AcquireCapture(ID3D11Resource* resource) -> InstanceCapture&;

        // The state of the GPU path: made and tested on the first call, then kept (a failure is kept too and warned once).
        auto EnsureGpu(ID3D11DeviceContext* context, ID3D11Device* device) -> bool;
        auto CreateGpu(ID3D11Device* device, std::string& reason) -> bool;
        auto TestGpu(ID3D11DeviceContext* context, ID3D11Device* device, std::string& reason) -> bool;
        auto ReleaseGpu() -> void;

        // Writes the palettes and the table of the frame into their buffers (made larger when they do not fit), each palette straight into the mapped buffer. With palettes
        // built on the GPU (GR9b G) the copy to video memory and their build must work, or the frame is not prepared.
        auto UploadFrame(ID3D11DeviceContext* context, ID3D11Device* device, const GhostPaletteUpload& upload, std::span<const FakePalette> palettes,
            std::span<const GhostSkinSource> skins) -> bool;

        // Makes the buffer of the palettes in video memory larger when they do not fit (it is read by the rows and written by the copy and the build of the palettes).
        auto FitVideoPalettes(ID3D11Device* device, std::uint32_t bytes) -> bool;

        // return: The palette of a member of the open group, built on the CPU first when it was built on the GPU and a draw needs its bytes (GR9b G).
        auto GetMemberPalette(const InstanceMember& member) -> const std::vector<std::uint8_t>*;

        // Counts the draw of a first object by its index and by its geometry (the diagnosis of the maps).
        auto NoteGeometry(const GhostMapKey& key, std::uint32_t drawIndex) -> void;

        // return: The map of the draw if it is kept and still holds for these constants (counting why not otherwise), or nothing.
        auto FindMap(const GhostMapKey& key, std::span<const std::uint8_t> constants, std::span<const std::uint8_t> lead) -> GhostMapEntry*;

        // return: The map made and kept for the draw (its data is added to the maps unless the same data is there), or nothing when the maps are full.
        auto MakeMap(const GhostMapKey& key, std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::uint32_t step) -> GhostMapEntry*;

        // Writes the jobs of the frame and, when it changed, the data of the maps into their buffers (made larger when they do not fit).
        auto UploadJobs(ID3D11DeviceContext* context, ID3D11Device* device) -> bool;

        // Tests the members of the jobs of the frame against the view and the depth with one dispatch (GR9b). The compute state of the engine is put back.
        // param views: The palettes, the table, the maps and the jobs of the rows, in the order of the shader.
        // return: Whether it could be done.
        auto RunCull(ID3D11DeviceContext* context, ID3D11Device* device, std::span<ID3D11ShaderResourceView* const> views) -> bool;

        // return: The box a job of this draw is made for: the one of its part with the culling on, none otherwise (so the jobs are as before).
        // param level: The level of the group (its geometry must be known: the arguments of the indirect draw come from it).
        auto GetJobBox(const GhostMapEntry& entry, std::uint32_t level) const -> std::uint32_t;

        // Makes the output buffer and the chunks the dispatch needs.
        auto EnsureOutput(ID3D11Device* device, std::uint64_t bytes) -> bool;
        auto EnsureChunk(ID3D11Device* device, std::size_t index) -> bool;

        // Builds the rows of the jobs with one dispatch into the output buffer and copies its used part into the chunks. The compute state of the engine is put back.
        // param views: The palettes, the table, the maps and the jobs, in the order of the shader.
        // param chunkFloat4s: How many float4 of each chunk are used.
        // return: Whether the buffers could be made.
        auto RunRows(ID3D11DeviceContext* context, ID3D11Device* device, std::span<ID3D11ShaderResourceView* const> views, std::uint32_t jobs, std::uint32_t threads,
            std::span<const std::uint32_t> chunkFloat4s) -> bool;

        // GR9a: reads the state of an instanced draw into the dump of the vertex format if its part was not read yet and the dump has room.
        auto DumpPart(ID3D11DeviceContext* context, ID3D11VertexShader* vertexShader, UINT indexCount, UINT startIndex, INT baseVertex, std::uint64_t objects) -> void;

        // Counts the instanced draw just made as part of the window's parts (the engine's bindings are back in place).
        auto CountPart(ID3D11DeviceContext* context, ID3D11VertexShader* vertexShader, UINT indexCount, UINT startIndex, INT baseVertex,
            const std::optional<GhostLodDraw>& lodDraw, std::uint64_t objects, std::uint32_t rows) -> void;

        auto Draw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool;
        auto Fail(InstanceFallback reason, std::string detail) -> bool;
    };
}