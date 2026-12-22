module;

#include <d3d11.h>
#include <wrl/client.h>

export module DevTools.Viewer.Map.System:ViewPass;

import Common.Log.System;
import Common.Math.Type;
import Engine.Render.System;
import Views.View.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Map.Type;
import std;

export namespace DevTools::Viewer::Map::System
{
    // Draws the View of the watched player as lines: the cone of sight, a line to each player it sees, markers for the allies it always
    // knows, the two flags, the radar points and the sounds. Colors depend on the relation to the watched player.
    // note: Everything comes from the View, except the grey markers of the players that the View does not contain: they come from the Tick,
    // to compare by eye with what the game shows, and are used for nothing else.
    class ViewPass
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using Log = Common::Log::System::Log;

        using GpuPipeline = Engine::Render::System::GpuPipeline;

        using Vec3 = Common::Math::Type::Vec3;
        using Tick = Bridge::Codec::Tick::Type::Tick;
        using ViewTable = Views::View::Type::ViewTable;
        using FramePoses = DevTools::Viewer::Interpolation::Type::FramePoses;
        using ViewBlocks = DevTools::Viewer::Map::Type::ViewBlocks;
        using ViewDim = DevTools::Viewer::Map::Type::ViewDim;
        using VertexBatch = DevTools::Viewer::Map::Type::VertexBatch;

    public:
        explicit ViewPass(Log& log) : m_Log(log) {}
        ~ViewPass() = default;

        ViewPass(const ViewPass&) = delete;
        auto operator=(const ViewPass&) -> ViewPass& = delete;

        // Rebuilds the vertices when the generation, the rows, the blocks or the poses change.
        // param views: The Views of the tick. Null draws nothing.
        // param rows: The rows of the Views drawn, each one as one View (VW.17a). A row whose View is not computed draws nothing.
        // param blocks: What is drawn of each View: the cone (Sight), the lines and markers of the players it sees (Seen), the grey ones it does not know
        // (Unknown), the sounds (Sounds) and the interaction of each agent (Interaction, DA0410).
        // param dim: The opacity factor of each block (the focus dims the others). It only changes the draw, not the vertices.
        // param tick: Where the players outside each View are placed. Null draws no grey markers.
        // param poses: The poses of the frame (VW.5e). The cone, the lines to the players a View sees and its sound arrows start from its eye moved by
        // the offset of its biped. What the View sees (players, flags, radar) stays where the scene shows it.
        auto Upload(ID3D11Device* device, ID3D11DeviceContext* context,
            const ViewTable* views, const std::vector<std::size_t>& rows, const ViewBlocks& blocks, const ViewDim& dim, const Tick* tick,
            std::uint64_t generation, const FramePoses& poses) -> void;

        auto Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void;

        auto Release() -> void;

    private:
        Log& m_Log;

        // One batch per kind of what is drawn: the five bands of the surface of the cone, its edge, and one for each other block (see the Batch enum of the .cpp).
        static constexpr std::size_t k_BatchCount{ 10 };
        std::array<VertexBatch, k_BatchCount> m_Batches{};
        ViewDim m_Dim{};

        Engine::Render::System::UploadGate m_Gate{};

        // Uploads the vertices of a batch. A batch that fails stays empty and is logged.
        auto UploadBatch(ID3D11Device* device, ID3D11DeviceContext* context, VertexBatch& batch) -> void;
    };
}