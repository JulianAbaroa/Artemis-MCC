module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :AgentPass;

import Common.Engine.Type;
import Common.Log.System;
import Common.Math.Type;
import Engine.Render.Type;
import Engine.Render.System;
import Perception.Entities.Type;
import Views.View.Type;
import Views.View.System;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Geometry.System;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Map.Type;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Engine::Render::Type::SurfaceMode;
    using Engine::Render::Type::Vertex;
    using Engine::Render::Type::VertexLayout;
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Common::Math::Type::k_WorldUp;
    using Bridge::Codec::Tick::Type::Tick;
    using Views::View::Type::View;
    using Views::View::System::ObservedPlayerOf;
    using DevTools::Viewer::Geometry::System::AppendCircle;
    using DevTools::Viewer::Geometry::System::AppendVelocityArrow;
    using DevTools::Viewer::Interpolation::Type::FramePoses;
    using DevTools::Viewer::Map::Type::AgentMarkOptions;
    using DevTools::Viewer::Map::Type::VertexBatch;
    using DevTools::Viewer::Map::Type::k_InitialCapacity;
    using DevTools::Viewer::Map::Type::k_MarkerLift;
    using DevTools::Viewer::Style::Type::k_IconAi;
    using DevTools::Viewer::Style::Type::k_Selected;

    // World units. The ring of the selected player is about the width of a biped on the floor.
    constexpr float k_AgentRingRadius{ 0.6f };
    constexpr int k_AgentRingSegments{ 32 };

    // Uploads the vertices of a batch. A batch that fails stays empty.
    auto UploadBatch(ID3D11Device* device, ID3D11DeviceContext* context, VertexBatch& batch, Common::Log::System::Log& log) -> void
    {
        if (batch.Scratch.empty()) return;

        const UINT needed{ static_cast<UINT>(batch.Scratch.size()) };

        if (!Engine::Render::System::GrowDynamicVertexBuffer(device, needed, k_InitialCapacity, batch.Buffer, batch.Capacity, "[AgentPass]", log)) return;
        if (!Engine::Render::System::UploadDynamicVertices(context, batch.Buffer.Get(), batch.Scratch, "[AgentPass]", log)) return;

        batch.VertexCount = needed;
    }
}

namespace DevTools::Viewer::Map::System
{
    auto AgentPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context, const Tick* tick, const std::vector<std::size_t>& velocityRows,
        const std::unordered_set<std::uint32_t>& hidden, const AgentMarkOptions& options, const FramePoses& poses) -> void
    {
        if (!device || !context) return;

        m_VelocityDim = options.VelocityDim;

        for (VertexBatch* batch : { &m_Ring, &m_Velocity })
        {
            batch->Scratch.clear();
            batch->VertexCount = 0;
        }

        if (!tick) return;

        // note: The ring is for a selected biped that is a player's and is in the tick. The one the POV watches has the camera in its head: no ring.
        if (options.IsRingOn && options.Selected != k_NoHandle && !hidden.contains(options.Selected) && tick->Players && tick->Entities
            && ObservedPlayerOf(*tick->Players, options.Selected) != k_NoHandle)
        {
            const auto* biped{ tick->Entities->Find(options.Selected) };
            if (biped)
            {
                const Vec3 offset{ poses.OffsetOf(options.Selected) };
                const Vec3 at{ biped->WorldOrigin.X + offset.X, biped->WorldOrigin.Y + offset.Y, biped->WorldOrigin.Z + offset.Z + k_MarkerLift };
                AppendCircle(m_Ring.Scratch, at, k_WorldUp, k_AgentRingRadius, k_AgentRingSegments, k_Selected);
            }
        }

        if (options.IsVelocityOn && tick->Views)
        {
            for (const std::size_t row : velocityRows)
            {
                if (row >= tick->Views->size()) continue;

                const View& view{ (*tick->Views)[row] };
                if (!view.Head.IsComputed || !view.Head.HasBody || hidden.contains(view.Head.BipedHandle)) continue;

                const Vec3 offset{ poses.OffsetOf(view.Head.BipedHandle) };
                const Vec3 from{ view.Self.Feet.X + offset.X, view.Self.Feet.Y + offset.Y, view.Self.Feet.Z + offset.Z + k_MarkerLift };
                AppendVelocityArrow(m_Velocity.Scratch, from, Vec3{ view.Self.LinearVelocity.X, view.Self.LinearVelocity.Y, view.Self.LinearVelocity.Z },
                    options.VelocitySeconds, k_IconAi);
            }
        }

        UploadBatch(device, context, m_Ring, m_Log);
        UploadBatch(device, context, m_Velocity, m_Log);
    }

    auto AgentPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context) return;

        if (m_Ring.Buffer && m_Ring.VertexCount != 0)
        {
            if (pipeline.BindLines(context, VertexLayout::Colored, SurfaceMode::Opaque))
            {
                Engine::Render::System::DrawVertexBuffer(context, m_Ring.Buffer.Get(), m_Ring.VertexCount, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
            }
        }

        if (m_Velocity.Buffer && m_Velocity.VertexCount != 0)
        {
            // note: A dimmed block blends and still tests the depth, so the walls hide it as before.
            if (pipeline.BindLines(context, VertexLayout::Colored, m_VelocityDim < 1.0f ? SurfaceMode::Translucent : SurfaceMode::Opaque, m_VelocityDim))
            {
                Engine::Render::System::DrawVertexBuffer(context, m_Velocity.Buffer.Get(), m_Velocity.VertexCount, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
            }
        }
    }

    auto AgentPass::Release() -> void
    {
        for (VertexBatch* batch : { &m_Ring, &m_Velocity })
        {
            batch->Buffer.Reset();
            batch->Capacity = 0;
            batch->VertexCount = 0;
            std::vector<Vertex>().swap(batch->Scratch);
        }
    }
}