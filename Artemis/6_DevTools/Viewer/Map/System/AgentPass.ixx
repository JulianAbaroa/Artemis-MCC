module;

#include <d3d11.h>
#include <wrl/client.h>

export module DevTools.Viewer.Map.System:AgentPass;

import Common.Log.System;
import Engine.Render.System;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Map.Type;
import std;

export namespace DevTools::Viewer::Map::System
{
    // Draws the marks of the agents that are lines on the floor (VW.26b, DA0411): a ring around the feet of the selected player (layer Agent) and, for each agent the
    // Perception layer shows, an arrow along its horizontal velocity as long as where it will be in a few seconds (the Velocity block, in the color of the AI).
    // Neither is drawn for a biped the game hid for the first person view (the one the POV watches).
    // note: Both start at the biped as the overlay draws it (the interpolation offset, VW.5e). The vertices are rebuilt every frame, they are a few lines.
    class AgentPass
    {
    private:
        using Log = Common::Log::System::Log;

        using GpuPipeline = Engine::Render::System::GpuPipeline;

        using Tick = Bridge::Codec::Tick::Type::Tick;
        using AgentMarkOptions = DevTools::Viewer::Map::Type::AgentMarkOptions;
        using FramePoses = DevTools::Viewer::Interpolation::Type::FramePoses;
        using VertexBatch = DevTools::Viewer::Map::Type::VertexBatch;

    public:
        explicit AgentPass(Log& log) : m_Log(log) {}
        ~AgentPass() = default;

        AgentPass(const AgentPass&) = delete;
        auto operator=(const AgentPass&) -> AgentPass& = delete;

        // param tick: The tick drawn, with the Views and the entities. Null draws nothing.
        // param velocityRows: The rows of Players (and of the ViewTable) that get a velocity arrow: the observation rows, only agents (VW.17a).
        // param hidden: The bipeds the game hid in first person (SceneService::GetHiddenHandles).
        auto Upload(ID3D11Device* device, ID3D11DeviceContext* context, const Tick* tick, const std::vector<std::size_t>& velocityRows,
            const std::unordered_set<std::uint32_t>& hidden, const AgentMarkOptions& options, const FramePoses& poses) -> void;

        auto Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void;

        auto Release() -> void;

    private:
        Log& m_Log;

        VertexBatch m_Ring{};
        VertexBatch m_Velocity{};
        float m_VelocityDim{ 1.0f };
    };
}