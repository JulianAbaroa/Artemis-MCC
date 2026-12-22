module;

#include <d3d11.h>
#include <wrl/client.h>

export module DevTools.Viewer.Map.System:ObsPass;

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
    // Draws, for each Artemis agent, the four targets its policy receives in its observation (VW.17, DA0409), in the color of the team that owns each one. The
    // same View row and the same conditions as ObserveBatch (ObsTargetsOf). A flag is a solid arrow from the chest of the agent that ends in a pennant (filled
    // when the flag is home, only its outline otherwise). A stand is a dashed line on the floor from its feet that ends in a flat ring.
    // note: The arrows start at the biped as the overlay draws it (the interpolation offset, VW.5e). They end where the View sees the target or, shortened by
    // the length style, along its direction (ObsObjectiveEnd).
    class ObsPass
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using Log = Common::Log::System::Log;

        using GpuPipeline = Engine::Render::System::GpuPipeline;

        using Tick = Bridge::Codec::Tick::Type::Tick;
        using ObsArrowStyle = Views::View::Type::ObsArrowStyle;
        using FramePoses = DevTools::Viewer::Interpolation::Type::FramePoses;
        using VertexBatch = DevTools::Viewer::Map::Type::VertexBatch;

    public:
        explicit ObsPass(Log& log) : m_Log(log) {}
        ~ObsPass() = default;

        ObsPass(const ObsPass&) = delete;
        auto operator=(const ObsPass&) -> ObsPass& = delete;

        // Rebuilds the vertices when the generation, the Objectives block or the poses of the frame change.
        // param tick: The tick drawn, with the Views. Null draws nothing.
        // param rows: The rows of Players (and of the ViewTable) drawn, only agents (VW.17a). A row whose View is not computed draws nothing.
        // param isOn: The Objectives block of the Perception layer is on. Off draws nothing.
        // param style: How long each arrow is (Normalized or Policy). It is part of the gate of the upload.
        // param dim: The opacity factor of the block (the focus dims it, k_ViewDimFactor). It only changes the draw, not the vertices.
        auto Upload(ID3D11Device* device, ID3D11DeviceContext* context, const Tick* tick, const std::vector<std::size_t>& rows,
            bool isOn, const ObsArrowStyle& style, float dim, const FramePoses& poses) -> void;

        auto Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void;

        auto Release() -> void;

    private:
        Log& m_Log;

        // The lines (arrows, mast and outline of the pennants, dashes, rings) and the triangles of the filled pennants.
        static constexpr std::size_t k_LineBatch{ 0 };
        static constexpr std::size_t k_FillBatch{ 1 };
        std::array<VertexBatch, 2> m_Batches{};
        float m_Dim{ 1.0f };

        Engine::Render::System::UploadGate m_Gate{};
    };
}