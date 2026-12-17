module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:GhostLod;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
}

export namespace Engine::Render::DrawCapture::System
{
    // The own LOD of the ghosts (GR0): the engine has no lower level for the spartan (26535 triangles at any distance), so a far ghost object is drawn with
    // fewer triangles over the same vertices. Each draw of the engine inside the scope of a ghost object (Begin / End) is replaced, at levels 1 to
    // k_GhostLodLevels, by a draw of the same vertices with a simplified index buffer and the triangle list topology, with the same shaders and state. The
    // simplified mesh of a draw is made the first time it is asked for: its triangle strip and its vertices are read back from the GPU, the strip is made a list
    // and meshoptimizer simplifies it to each error of k_GhostLodErrors and orders it for the vertex cache. A draw that is not a strip of 16-bit indices, or that cannot be read, keeps the mesh
    // of the engine (its key is remembered with no mesh, so it is not read again).
    // note: Render thread only (the scope is per thread, so a draw of another thread is never touched), immediate context of the game. The vertex position is
    // read as three floats at the start of the vertex (MeshReader.md sec. 6). The index buffer and the topology of the engine are put back after each draw.
    class GhostLod
    {
    private:
        using DrawIndexedFunction = Engine::Render::DrawCapture::Type::DrawIndexedFunction;
        using GhostLodCounts = Engine::Render::DrawCapture::Type::GhostLodCounts;
        using GhostLodDraw = Engine::Render::DrawCapture::Type::GhostLodDraw;
        using GhostLodKey = Engine::Render::DrawCapture::Type::GhostLodKey;
        using GhostLodKeyHash = Engine::Render::DrawCapture::Type::GhostLodKeyHash;
        using GhostLodLimits = Engine::Render::DrawCapture::Type::GhostLodLimits;
        using GhostLodMesh = Engine::Render::DrawCapture::Type::GhostLodMesh;
        using GhostLodMeshNote = Engine::Render::DrawCapture::Type::GhostLodMeshNote;
        using GhostLodPartInfo = Engine::Render::DrawCapture::Type::GhostLodPartInfo;

    public:
        GhostLod() = default;
        ~GhostLod() = default;

        GhostLod(const GhostLod&) = delete;
        auto operator=(const GhostLod&) -> GhostLod& = delete;

        // Opens and closes the scope of the draws of one ghost object on this thread. Level 0 keeps the mesh of the engine.
        auto Begin(std::uint8_t level) -> void;
        auto End() -> void;

        // The DrawIndexed detour calls it before the original: inside a scope of level 1 or more, draws with the simplified mesh of the level.
        // return: Whether the draw was made here (the original must not run then).
        static auto TryDraw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex, DrawIndexedFunction original) -> bool;

        // Finds or makes the simplified mesh of the draw the engine is about to make (the index buffer and the topology are the ones bound now) and gives its
        // level.
        // return: The mesh of the level, with Count 0 when the level draws nothing, or nothing when the draw keeps the mesh of the engine (level 0, an index buffer
        // that is not 16-bit, a topology that is not a strip, a mesh that could not be made).
        auto ResolveLevel(ID3D11DeviceContext* context, std::uint8_t level, UINT indexCount, UINT startIndex, INT baseVertex) -> std::optional<GhostLodDraw>;

        // Binds the index buffer of the level and the triangle list topology, calls drawIt with the index count, and puts the index buffer and topology of the
        // engine back.
        static auto DrawWith(ID3D11DeviceContext* context, const GhostLodDraw& draw, const std::function<void(UINT)>& drawIt) -> void;

        // return: The triangles and the size of the draw the engine is about to make (the index buffer bound now), or nothing when GhostLod made no mesh of it
        // (it only makes them for the draws it is asked a level above 0 for).
        auto FindPart(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) const -> std::optional<GhostLodPartInfo>;

        // Counts one instanced draw drawn with the mesh of the level.
        auto CountInstanced(std::uint8_t level) -> void;

        // A device other than the one of the meshes lets them go.
        auto OnDevice(ID3D11Device* device) -> void;

        // return: The draws asked and replaced since the last call, and the meshes kept. Forgets the draws.
        auto TakeCounts() -> GhostLodCounts;

        // return: The meshes made since the last call (one note per draw of the engine). Forgets them.
        auto TakeNotes() -> std::vector<GhostLodMeshNote>;

        // return: The draws with a simplified mesh kept, and the ones that could not be simplified.
        auto GetMeshCount() const -> std::uint32_t;
        auto GetFailureCount() const -> std::uint32_t;

        // Lets go of the meshes.
        auto Release() -> void;

        // return: The bytes of the buffer from the offset, read back through a staging buffer, empty when it cannot be read.
        static auto ReadBack(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Buffer* buffer, std::uint32_t offset, std::uint32_t bytes)
            -> std::vector<std::uint8_t>;

        // return: The distance (wu at normal zoom) from which a level has at most MaxPixels of error on screen: its error in k_GhostLodErrors times
        // k_GhostLodReferenceSize and k_GhostLodReferenceFocalPixels over MaxPixels. Infinity for level 0, a level past k_GhostLodLevels or a MaxPixels
        // that is not above 0.
        static auto GetLevelDistance(std::size_t level, const GhostLodLimits& limits) -> float;

        // return: The level of an object at the distance (wu at normal zoom): the highest level whose GetLevelDistance it is at or past, 0 closer than the
        // first.
        static auto ChooseLevel(float distance, const GhostLodLimits& limits) -> std::uint8_t;

        // return: The triangles of a triangle strip as a list, in the winding of the strip (the odd triangles are turned), without the degenerate ones (the
        // strips of the engine are joined by them, with no restart index).
        static auto Unstrip(std::span<const std::uint16_t> strip) -> std::vector<std::uint32_t>;

        // Simplifies a triangle list to each error of k_GhostLodErrors, with the borders and the seams free and small loose pieces dropped, and orders the
        // triangles of each level for the vertex cache.
        // param vertices: The vertices the list indexes, each with its position as three floats at its start, stride bytes apart.
        // param note: Gets the triangles and the error of each level.
        // return: The index list of each level (a level may be empty).
        static auto SimplifyLevels(std::span<const std::uint32_t> list, const std::uint8_t* vertices, std::size_t vertexCount, std::size_t stride,
            GhostLodMeshNote& note) -> std::array<std::vector<std::uint16_t>, k_GhostLodLevels>;

    private:
        std::unordered_map<GhostLodKey, GhostLodMesh, GhostLodKeyHash> m_Meshes{};
        std::vector<GhostLodMeshNote> m_Notes{};
        GhostLodCounts m_Counts{};
        std::uint32_t m_Failures{ 0 };
        // The device the meshes were made on (identity only, never called through).
        ID3D11Device* m_Device{ nullptr };

        // return: Whether the draw was made with the mesh of the level.
        auto Draw(ID3D11DeviceContext* context, std::uint8_t level, UINT indexCount, UINT startIndex, INT baseVertex, DrawIndexedFunction original) -> bool;

        // return: The simplified mesh of the draw, with no level buffer when it could not be made (the note says why).
        auto Build(ID3D11DeviceContext* context, ID3D11Buffer* indexBuffer, UINT indexOffset, UINT indexCount, UINT startIndex, INT baseVertex,
            GhostLodMeshNote& note) -> GhostLodMesh;
    };
}