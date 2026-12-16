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
    // note: Render thread only (the group is per thread), immediate context of the game. The vertex shader and the palette binding of the engine are put back
    // after each instanced draw.
    class GhostInstancing
    {
    private:
        using DrawIndexedFunction = Engine::Render::DrawCapture::Type::DrawIndexedFunction;
        using GhostInstanceCounts = Engine::Render::DrawCapture::Type::GhostInstanceCounts;
        using InstanceCell = Engine::Render::DrawCapture::Type::InstanceCell;
        using ColorWatchBuffer = Engine::Render::DrawCapture::Type::ColorWatchBuffer;
        using ColorWatchCounts = Engine::Render::DrawCapture::Type::ColorWatchCounts;
        using ColorWatchObject = Engine::Render::DrawCapture::Type::ColorWatchObject;
        using ColorWatchMode = Engine::Render::DrawCapture::Type::ColorWatchMode;
        using GhostFramePlan = Engine::Render::DrawCapture::Type::GhostFramePlan;
        using GhostPlanDifferences = Engine::Render::DrawCapture::Type::GhostPlanDifferences;
        using GhostPlanSlot = Engine::Render::DrawCapture::Type::GhostPlanSlot;
        using InstanceFallback = Engine::Render::DrawCapture::Type::InstanceFallback;
        using InstanceMember = Engine::Render::DrawCapture::Type::InstanceMember;
        using InstanceMode = Engine::Render::DrawCapture::Type::InstanceMode;
        using InstanceTagState = Engine::Render::DrawCapture::Type::InstanceTagState;
        using InstanceVariant = Engine::Render::DrawCapture::Type::InstanceVariant;
        using PaletteRowMatch = Engine::Render::DrawCapture::Type::PaletteRowMatch;
        using Vec3 = Common::Math::Type::Vec3;
        using BoundStage = Engine::Render::DrawCapture::Type::BoundStage;
        using DrawSnapshot = Engine::Render::DrawCapture::Type::DrawSnapshot;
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

        // The Map and Unmap detours call them (Map after the original, Unmap before it): inside an open group, the writes of a constant buffer are kept.
        static auto OnMap(ID3D11Resource* resource, D3D11_MAP mapType, HRESULT result, void* data) -> void;
        static auto OnUnmap(ID3D11Resource* resource) -> void;

        // The UpdateSubresource and UpdateSubresource1 detours call it before the original: inside a group that keeps every buffer, a write of a buffer is kept.
        static auto OnUpdate(ID3D11Resource* resource, const D3D11_BOX* box, const void* data) -> void;

        // The team color of the ghost draws (GR3 B0 2, only while the times are logged): the Map, Unmap and Update detours keep the last bytes written to the buffers seen as
        // PS cb0 at the draws of the ghost objects, and the DrawIndexed detour calls WatchDraw before anything else.
        static auto WatchDraw(ID3D11DeviceContext* context) -> void;

        // Turns the watch on or off for this thread (the render thread).
        auto SetWatching(bool isWatching) -> void;

        // Opens and closes the draws of one ghost object (not of a Compare): its slot, team (k_NoTeam when unknown) and how it is drawn.
        auto WatchBegin(std::uint32_t slot, std::uint8_t team, ColorWatchMode mode, bool isColorPass) -> void;
        auto WatchEnd() -> void;

        // return: What the watch saw since the last call. Forgets it.
        auto TakeWatch() -> ColorWatchCounts;

        // The DrawIndexed detour calls it first: inside a group of Instance, draws the whole group instanced. Inside a group of Probe, checks the draw.
        // return: Whether the draw was made here (the original must not run then).
        static auto TryDraw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool;

        // Opens the group of the draws of its first object on this thread (members[0] is that object, the engine draws it with its palette in the slot).
        // param level: The level of the own LOD of the whole group (0 = the mesh of the engine). In a group of Instance at level 1 or more each instanced draw
        // uses the simplified mesh of that level from lod, and a draw whose mesh cannot be had is drawn with the mesh of the engine, without failing the definition.
        // param lod: The own LOD to take the meshes from, or null.
        auto Begin(InstanceMode mode, std::uint32_t definitionTag, std::span<const InstanceMember> members, std::uint8_t level, GhostLod* lod) -> void;

        // Turns on the diagnosis of the groups drawn instanced (the Probe of a definition always diagnoses): the first draw of a group of two or more objects
        // writes a note with the rows of its constants that are not in its palette, and the second object is drawn by the engine in a Compare group.
        auto SetDiagnosing(bool isDiagnosing) -> void;

        // return: Whether the group just closed for the definition kept the constants of its draws for a Compare (the caller draws its second object in a group
        // of Compare with the second object first and the first object second). Takes the request.
        auto TakeCompare(std::uint32_t definitionTag) -> bool;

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

        // Lets go of the ring buffer and the variants, and forgets the definitions.
        auto Release() -> void;

        // return: The cell of a root (a size of 0 or less gives the same cell to every root).
        static auto MakeCell(const Vec3& root, float size) -> InstanceCell;

        // Arranges the list of a frame from plan.Slots: the visible objects, their levels, the objects with no palette and the groups (by key, in the order of their first
        // object, each one drawn as plan.IsInstancing and the state of its definition say). The state of a definition is read here, once for the frame.
        static auto BuildPlan(GhostFramePlan& plan, const std::function<InstanceTagState(std::uint32_t)>& stateOf) -> void;

        // Counts what a later pass would have decided differently from the list of the frame: the objects seen or not, their level, their group and the first
        // object of their group (an object counts once, for the first reason).
        static auto CompareSlots(std::span<const GhostPlanSlot> planned, std::span<const GhostPlanSlot> now, GhostPlanDifferences& totals) -> void;

        // return: Where each row of the palette constant buffer is in the palette of the object (at its nodes, after the header), the offset of the first row and the rows found.
        // No rows when none is anywhere.
        static auto FindPaletteRows(std::span<const std::uint8_t> constants, std::span<const std::uint8_t> palette) -> PaletteRowMatch;

        // Writes the palette constants of another object of the group: the found rows from the same place of its palette, the other rows as they are in the
        // constants of the first object (also a row whose place its palette is too short to have).
        // param out: As many bytes as constants.
        // return: The rows copied from the first object (not from its palette).
        static auto BuildMemberRows(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::span<const std::uint8_t> palette,
            std::span<std::uint8_t> out) -> std::uint32_t;

        // return: The instances of one batch for a palette of step float4 (0 when it does not fit).
        static auto ChooseBatch(std::uint32_t stepFloat4s) -> std::uint32_t;

        // return: A short text for the reason ("no palette rows found").
        static auto DescribeFallback(InstanceFallback reason) -> std::string_view;

        // return: A text for the log when the rows of a draw are not in the palette of its object: the root of the object, the first rows of the constants
        // and the start of the palette (as floats), and for the first row of the constants the place of the palette nearest in its rotation, read by rows
        // (float3x4) and read by columns (float4x3, the translation last), with how much the rotation differs and the translation of the constants minus the
        // one of the palette there.
        static auto DescribeRowMismatch(std::span<const std::uint8_t> constants, std::span<const std::uint8_t> palette, const Vec3& root) -> std::string;

        // return: What differs between two draws of the same model of two objects, for the log: for each buffer bound in both (stage, slot) whose bytes were seen
        // in both, how many rows of 16 bytes differ and the first two (floats and hex). Also the buffers bound in only one, the ones bound to another buffer whose bytes
        // were not seen, the offsets that differ, the equal ones, and the slots of the pixel stage with another view.
        static auto DescribeBufferDifferences(const DrawSnapshot& first, const DrawSnapshot& second) -> std::string;

        // return: The rows of the constants of a draw that are not in the palette of the first object, for the log: how many and where (ranges), the sizes and
        // the header of both palettes and, for the first rows not found, their floats, how far their rotation is from a rotation, where those bytes are in either
        // palette (any offset), and what BuildMemberRows writes for the second object. Empty when every row is found.
        static auto DescribeUnmatchedRows(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::span<const std::uint8_t> lead,
            std::span<const std::uint8_t> member) -> std::string;

        // return: How BuildMemberRows does against the real constants of the second object (the same draw): the rows it writes wrong (found in the palette or moved),
        // the rows that differ between both objects, and the first wrong rows with the real, the written and the first object values. Empty when the sizes differ.
        // param delta: Root of the second object minus the root of the first.
        static auto DescribeMemberComparison(std::span<const std::uint8_t> lead, std::span<const std::uint8_t> real, const PaletteRowMatch& match,
            std::span<const std::uint8_t> member, const Vec3& delta) -> std::string;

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

        // The diagnosis: whether the open group diagnoses (its second object has a palette and the definition was not diagnosed yet), the index of the next draw
        // of the group, the notes it wrote, the constants kept per draw for a Compare (the empty ones are draws that had none) and whether one waits for it.
        bool m_IsDiagnosing{ false };
        bool m_IsDiagGroup{ false };
        bool m_IsComparePending{ false };
        std::uint32_t m_DrawIndex{ 0 };
        std::uint32_t m_DiagNotes{ 0 };
        std::uint32_t m_CompareTag{ 0 };
        std::vector<std::vector<std::uint8_t>> m_CompareDraws{};
        std::vector<DrawSnapshot> m_LeadSnapshots{};
        // Whether the open group keeps every buffer written (a group of the diagnosis or a Compare), not only the constant buffers written with a discard.
        bool m_IsCaptureAll{ false };
        // The definitions diagnosed at their Probe, and in this window.
        std::unordered_set<std::uint32_t> m_Diagnosed{};
        std::unordered_set<std::uint32_t> m_DiagnosedWindow{};

        std::unordered_map<std::uint32_t, InstanceTagState> m_Tags{};
        // The definitions whose rows not found were already written to the log.
        std::unordered_set<std::uint32_t> m_Dumped{};
        std::map<std::tuple<std::uintptr_t, std::uint32_t, std::uint32_t>, InstanceVariantEntry> m_Variants{};
        std::vector<std::string> m_Notes{};
        GhostInstanceCounts m_Counts{};
        std::vector<std::uint8_t> m_Scratch{};

        // The watch of the team color: the buffers seen as PS cb0 with the last bytes written to them, the writes counted, the object open, the one before it and the totals.
        std::unordered_map<const void*, ColorWatchBuffer> m_WatchBuffers{};
        std::uint64_t m_WriteCount{ 0 };
        bool m_IsWatchOpen{ false };
        ColorWatchObject m_WatchObject{};
        std::optional<ColorWatchObject> m_WatchPrevious{};
        std::uint64_t m_WatchPreviousEnd{ 0 };
        ColorWatchCounts m_WatchCounts{};

        static auto WatchMapped(ID3D11Resource* resource, D3D11_MAP mapType, HRESULT result, void* data) -> void;
        static auto WatchUnmapped(ID3D11Resource* resource) -> void;
        static auto WatchUpdated(ID3D11Resource* resource, const D3D11_BOX* box, const void* data) -> void;

        // Looks at the PS cb0 bound at a draw of the open object.
        auto CheckColor(ID3D11DeviceContext* context) -> void;

        // The ring of palettes: the buffer, its size in float4 and the next free float4.
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Ring{};
        std::uint32_t m_RingNext{ 0 };
        // The device of the ring and the variants (identity only, never called through).
        ID3D11Device* m_Device{ nullptr };

        // return: The kept bytes of the buffer, or nothing.
        auto FindCaptured(ID3D11Resource* resource) const -> const std::vector<std::uint8_t>*;

        // return: The variant of the shader for the step (made the first time), or the reason there is none.
        auto GetVariant(ID3D11Device* device, ID3D11VertexShader* original, std::uint32_t step, std::string& detail) -> InstanceVariant;

        // Keeps the constants and the snapshot of a draw of the first object and writes the note of its rows not found (the diagnosis).
        auto DiagnoseLead(ID3D11DeviceContext1* context, std::uint32_t drawIndex, std::span<const std::uint8_t> constants, const PaletteRowMatch& match) -> void;

        // return: What the draw binds now (the buffers with the bytes seen of them, and the views of the pixel stage).
        auto TakeSnapshot(ID3D11DeviceContext1* context) const -> DrawSnapshot;

        // return: The capture slot of a resource (a new one takes the next, the oldest goes when all are used).
        auto AcquireCapture(ID3D11Resource* resource) -> InstanceCapture&;

        // The draw of a Compare group: compares its constants (the second object) with the ones kept for the same draw. Never instances, never fails the definition.
        // return: false (the engine draws it).
        auto CompareDraw(ID3D11DeviceContext* context) -> bool;

        auto Draw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool;
        auto Fail(InstanceFallback reason, std::string detail) -> bool;
    };
}