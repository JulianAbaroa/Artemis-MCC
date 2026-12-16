module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostInstancing;

import :GhostLod;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::k_MaxCapturedPalettes;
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
    // GR5 (R3 on the CPU): the palettes of the objects of the groups are uploaded once per frame (PrepareFrame) and the rows of each draw are built by a compute
    // shader in a work buffer, copied to a ring of constants (a default buffer) at the place of each batch. The map of a draw (where each of its rows is in the
    // palette of an object) is kept by definition, draw, size and shader and checked against the constants of the first object each time. If the compute shader or
    // the copy do not work (checked once with known data) the rows are built on the CPU as before.
    // note: Render thread only (the group is per thread), immediate context of the game. The vertex shader and the palette binding of the engine are put back
    // after each instanced draw, and so is the compute state.
    class GhostInstancing
    {
    private:
        using DrawIndexedFunction = Engine::Render::DrawCapture::Type::DrawIndexedFunction;
        using FakePalette = Engine::Render::DrawCapture::Type::FakePalette;
        using GhostInstanceCounts = Engine::Render::DrawCapture::Type::GhostInstanceCounts;
        using GhostGpuState = Engine::Render::DrawCapture::Type::GhostGpuState;
        using GhostMapEntry = Engine::Render::DrawCapture::Type::GhostMapEntry;
        using GhostMapKey = Engine::Render::DrawCapture::Type::GhostMapKey;
        using GhostPaletteEntry = Engine::Render::DrawCapture::Type::GhostPaletteEntry;
        using GhostPaletteUpload = Engine::Render::DrawCapture::Type::GhostPaletteUpload;
        using GhostRowJob = Engine::Render::DrawCapture::Type::GhostRowJob;
        using InstanceCell = Engine::Render::DrawCapture::Type::InstanceCell;
        using GhostFramePlan = Engine::Render::DrawCapture::Type::GhostFramePlan;
        using GhostPlanSlot = Engine::Render::DrawCapture::Type::GhostPlanSlot;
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
        auto PrepareFrame(ID3D11DeviceContext* context, GhostFramePlan& plan, std::span<const FakePalette> palettes) -> void;

        // Lets go of the ring buffer and the variants, and forgets the definitions.
        auto Release() -> void;

        // return: The cell of a root (a size of 0 or less gives the same cell to every root).
        static auto MakeCell(const Vec3& root, float size) -> InstanceCell;

        // Arranges the list of a frame from plan.Slots: the visible objects, their levels, the objects with no palette and the groups (by key, in the order of their first
        // object, each one drawn as plan.IsInstancing and the state of its definition say). The state of a definition is read here, once for the frame.
        static auto BuildPlan(GhostFramePlan& plan, const std::function<InstanceTagState(std::uint32_t)>& stateOf) -> void;

        // return: Where each row of the palette constant buffer is in the palette of the object (at its nodes, after the header), the offset of the first row and the rows found.
        // No rows when none is anywhere.
        static auto FindPaletteRows(std::span<const std::uint8_t> constants, std::span<const std::uint8_t> palette) -> PaletteRowMatch;

        // Writes the palette constants of another object of the group: the found rows from the same place of its palette, the other rows as they are in the
        // constants of the first object (also a row whose place its palette is too short to have).
        // param out: As many bytes as constants.
        // return: The rows copied from the first object (not from its palette).
        static auto BuildMemberRows(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::span<const std::uint8_t> palette,
            std::span<std::uint8_t> out) -> std::uint32_t;

        // Gives the groups of Instance of the plan their place in the table and lays the palettes of their objects one after the other, each at a multiple of 16
        // bytes. Only an object with no palette gets an empty entry (the first object of a group has its palette there too: the fixed rows of a cached map are
        // another object's).
        static auto BuildPaletteUpload(GhostFramePlan& plan, std::span<const FakePalette> palettes) -> GhostPaletteUpload;

        // return: Where the constants of the first object start in the map of a draw (after the offset of each row, at a multiple of 16 bytes).
        static auto GetFixedOffset(std::size_t rows) -> std::uint32_t;

        // return: The map of a draw as the compute shader reads it: the byte offset of each row (k_NoPaletteRow when it is in no palette), then the constants of the first
        // object as they are, as many float4 as step.
        static auto BuildDrawData(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::uint32_t step) -> std::vector<std::uint8_t>;

        // return: Whether the map made for some constants still holds for these (the rows found are where the map says in the palette of this first object, the rows
        // not found are what they were), so it needs no new search.
        static auto IsMapValid(const PaletteRowMatch& match, std::span<const std::uint8_t> madeFrom, std::span<const std::uint8_t> constants,
            std::span<const std::uint8_t> lead) -> bool;

        // return: What the compute shader writes for job.Members objects of a draw, step float4 each, computed here the same way (the reference of the shader).
        static auto BuildRowsReference(std::span<const std::uint8_t> palettes, std::span<const GhostPaletteEntry> table, std::span<const std::uint8_t> drawData,
            const GhostRowJob& job) -> std::vector<std::uint8_t>;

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

        // The check of the open Probe: its draws, whether they all passed, the first reason one did not, and the rows seen.
        std::uint32_t m_ProbeDraws{ 0 };
        InstanceFallback m_ProbeReason{ InstanceFallback::None };
        std::string m_ProbeDetail{};
        std::uint32_t m_ProbeRows{ 0 };
        std::uint32_t m_ProbeMatchedRows{ 0 };

        std::unordered_map<std::uint32_t, InstanceTagState> m_Tags{};
        std::map<std::tuple<std::uintptr_t, std::uint32_t, std::uint32_t>, InstanceVariantEntry> m_Variants{};
        std::vector<std::string> m_Notes{};
        GhostInstanceCounts m_Counts{};

        // The ring of palettes of the CPU path: the buffer, its size in float4 and the next free float4.
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Ring{};
        std::uint32_t m_RingNext{ 0 };

        // GR5, the build of the rows on the GPU: the draw of the first object that is being drawn, the state of the path, the compute shader, its constants, the
        // buffer it writes, the ring (a default buffer, filled by copies from the work buffer) and the palettes and table of the frame.
        std::uint32_t m_DrawIndex{ 0 };
        GhostGpuState m_GpuState{ GhostGpuState::Unknown };
        bool m_IsFrameReady{ false };
        bool m_IsMapWarned{ false };
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_RowShader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_JobBuffer{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_WorkBuffer{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_WorkView{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_GpuRing{};
        std::uint32_t m_GpuRingNext{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_PaletteBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_PaletteView{};
        std::uint32_t m_PaletteCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_TableBuffer{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_TableView{};
        std::uint32_t m_TableCapacity{ 0 };
        std::map<GhostMapKey, GhostMapEntry> m_Maps{};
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

        // Writes the palettes and the table of the frame into their buffers (made larger when they do not fit).
        auto UploadFrame(ID3D11DeviceContext* context, ID3D11Device* device, const GhostPaletteUpload& upload) -> bool;

        // return: The map of the draw if it is kept and still holds for these constants, or nothing.
        auto FindMap(const GhostMapKey& key, std::span<const std::uint8_t> constants, std::span<const std::uint8_t> lead) -> GhostMapEntry*;

        // return: The map made and kept for the draw, or nothing when its buffer could not be made.
        auto MakeMap(ID3D11Device* device, const GhostMapKey& key, std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::uint32_t step) -> GhostMapEntry*;

        // Builds the rows of job.Members objects in the work buffer. The compute state of the engine is put back.
        auto RunRows(ID3D11DeviceContext* context, const GhostRowJob& job, ID3D11ShaderResourceView* palettes, ID3D11ShaderResourceView* table,
            ID3D11ShaderResourceView* drawData) -> void;

        auto Draw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool;
        auto Fail(InstanceFallback reason, std::string detail) -> bool;
    };
}