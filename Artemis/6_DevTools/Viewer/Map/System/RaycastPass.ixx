module;

#include <d3d11.h>
#include <wrl/client.h>

export module DevTools.Viewer.Map.System:RaycastPass;

import Common.Log.System;
import Engine.Render.System;
import Views.View.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Map.Type;
import std;

export namespace DevTools::Viewer::Map::System
{
    // Draws the raycasts of the aim and the perception of each shown View as lines. Colors depend on what each ray hit.
    class RaycastPass
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using Log = Common::Log::System::Log;

        using GpuPipeline = Engine::Render::System::GpuPipeline;

        using ViewTable = Views::View::Type::ViewTable;
        using ViewBlocks = DevTools::Viewer::Map::Type::ViewBlocks;
        using ViewDim = DevTools::Viewer::Map::Type::ViewDim;
        using VertexBatch = DevTools::Viewer::Map::Type::VertexBatch;
        using Tick = Bridge::Codec::Tick::Type::Tick;
        using FramePoses = DevTools::Viewer::Interpolation::Type::FramePoses;

    public:
        explicit RaycastPass(Log& log) : m_Log(log) {}
        ~RaycastPass() = default;

        RaycastPass(const RaycastPass&) = delete;
        auto operator=(const RaycastPass&) -> RaycastPass& = delete;

        // Rebuilds the vertices when the generation, the rows, the blocks or the poses change.
        // param views: The Views of the tick. Null draws nothing.
        // param blocks: Which rays are drawn: the 14 of the body (Navigation), the two probes (Probes) and the aim hit (AimHit).
        // param dim: The opacity factor of each block (the focus dims the others). It only changes the draw, not the vertices.
        // param tick: Where the player that the aim ray hit is found (for its team color). Null: the color of the block.
        // param rows: The rows of the Views drawn (VW.17a). A row whose View is not computed draws nothing.
        // param poses: The poses of the frame (VW.5e). The rays of each View start from its origin moved by the offset of its biped and end where the
        // scene hit.
        auto Upload(ID3D11Device* device, ID3D11DeviceContext* context,
            const ViewTable* views, const std::vector<std::size_t>& rows, const ViewBlocks& blocks, const ViewDim& dim, const Tick* tick,
            std::uint64_t generation, const FramePoses& poses) -> void;

        auto Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void;

        auto Release() -> void;

    private:
        Log& m_Log;

        // One batch per kind of what is drawn (lines and triangles of each block, with their own opacity and width): see the Batch table of the .cpp.
        static constexpr std::size_t k_BatchCount{ 8 };
        std::array<VertexBatch, k_BatchCount> m_Batches{};
        ViewDim m_Dim{};

        Engine::Render::System::UploadGate m_Gate{};

        // Uploads the vertices of a batch. A batch that fails stays empty and is logged.
        auto UploadBatch(ID3D11Device* device, ID3D11DeviceContext* context, VertexBatch& batch) -> void;
    };
}