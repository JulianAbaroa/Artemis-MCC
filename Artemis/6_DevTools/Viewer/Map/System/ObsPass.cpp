module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :ObsPass;

import Common.Log.System;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Engine.Render.Type;
import Engine.Render.System;
import Perception.Details.Type;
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
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::FlagState;
    using Common::Team::Type::Team;
    using Views::View::Type::ObsArrowStyle;
    using Views::View::Type::ObsTargets;
    using Views::View::Type::View;
    using Views::View::System::ObsObjectiveEnd;
    using Views::View::System::ObsTargetsOf;
    using Views::View::System::RivalTeamOf;
    using DevTools::Viewer::Geometry::System::AppendCircle;
    using DevTools::Viewer::Geometry::System::AppendDashes;
    using DevTools::Viewer::Geometry::System::AppendLine;
    using DevTools::Viewer::Geometry::System::AppendPennant;
    using DevTools::Viewer::Geometry::System::k_DashGap;
    using DevTools::Viewer::Geometry::System::k_DashLength;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfTeam;

    using DevTools::Viewer::Map::Type::ShownRowsKeyOf;
    using DevTools::Viewer::Map::Type::VertexBatch;
    using DevTools::Viewer::Map::Type::k_ChestHeight;
    using DevTools::Viewer::Map::Type::k_InitialCapacity;
    using DevTools::Viewer::Map::Type::k_MarkerLift;

    // World units. The pennant of a flag is a short mast with a small triangle: a fixed size in the world whatever the arrow length.
    constexpr float k_PennantMastHeight{ 0.3f };
    // The flat ring around a stand: its radius and the segments of its outline.
    constexpr float k_StandRingRadius{ 0.5f };
    constexpr int k_StandRingSegments{ 24 };
    // The fill of a pennant is translucent: this is its opacity before the dimming of the focus.
    constexpr float k_PennantFillAlpha{ 0.7f };

    auto Offset(const Vec3& p, const Vec3& by, float lift) -> Vec3
    {
        return Vec3{ p.X + by.X, p.Y + by.Y, p.Z + by.Z + lift };
    }

    auto DistanceBetween(const Vec3& a, const Vec3& b) -> float
    {
        const float dx{ b.X - a.X };
        const float dy{ b.Y - a.Y };
        const float dz{ b.Z - a.Z };
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    // Appends a flag: the solid arrow from the chest, ending in the pennant at its tip. Only a flag at home is filled.
    auto AppendFlagTarget(std::vector<Vertex>& lines, std::vector<Vertex>& fill, const Vec3& feet, const Vec3& offset, const Vec3& target, FlagState state,
        const ObsArrowStyle& style, const Color& color) -> void
    {
        const Vec3 chest{ Offset(feet, offset, k_ChestHeight) };
        const Vec3 tip{ ObsObjectiveEnd(chest, Offset(target, Vec3{}, k_MarkerLift), DistanceBetween(feet, target), false, style) };

        AppendLine(lines, chest, tip, color);
        AppendPennant(lines, fill, tip, Vec3{ tip.X - chest.X, tip.Y - chest.Y, tip.Z - chest.Z }, k_PennantMastHeight, state == FlagState::Home, color);
    }

    // Appends a stand: the dashed line on the floor from the feet, ending in the flat ring around the stand (or around the shortened tip).
    auto AppendStandTarget(std::vector<Vertex>& lines, const Vec3& feet, const Vec3& offset, const Vec3& target, const ObsArrowStyle& style,
        const Color& color) -> void
    {
        const Vec3 start{ Offset(feet, offset, k_MarkerLift) };
        const Vec3 tip{ ObsObjectiveEnd(start, Offset(target, Vec3{}, k_MarkerLift), DistanceBetween(feet, target), true, style) };

        AppendDashes(lines, start, tip, color, k_DashLength, k_DashGap);
        AppendCircle(lines, tip, Vec3{ 0.0f, 0.0f, 1.0f }, k_StandRingRadius, k_StandRingSegments, color);
    }

    // Uploads the vertices of a batch. A batch that fails stays empty.
    auto UploadBatch(ID3D11Device* device, ID3D11DeviceContext* context, VertexBatch& batch, Common::Log::System::Log& log) -> void
    {
        if (batch.Scratch.empty()) return;

        const UINT needed{ static_cast<UINT>(batch.Scratch.size()) };

        if (!Engine::Render::System::GrowDynamicVertexBuffer(device, needed, k_InitialCapacity, batch.Buffer, batch.Capacity, "[ObsPass]", log)) return;
        if (!Engine::Render::System::UploadDynamicVertices(context, batch.Buffer.Get(), batch.Scratch, "[ObsPass]", log)) return;

        batch.VertexCount = needed;
    }
}

namespace DevTools::Viewer::Map::System
{
    auto ObsPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context, const Tick* tick, const std::vector<std::size_t>& rows,
        bool isOn, const ObsArrowStyle& style, float dim, const FramePoses& poses) -> void
    {
        if (!device || !context) return;

        // note: The dimming of the focus changes no vertex, so it is kept before the gate.
        m_Dim = dim;

        // note: The block and the style are in the key: a block that is switched off and on again, or another length mode, is uploaded again.
        std::uint32_t seed{ poses.Revision * 4u + (isOn ? 1u : 0u) + (style.IsPolicy ? 2u : 0u) };
        seed = (seed ^ std::bit_cast<std::uint32_t>(style.FlagLength)) * 16777619u;
        seed ^= std::bit_cast<std::uint32_t>(style.PolicyLength);
        const std::uint32_t key{ ShownRowsKeyOf(rows, seed) };
        const std::uint64_t generation{ tick ? tick->Generation : 0 };
        if (m_Gate.IsCurrent(generation, key)) return;

        m_Gate.Mark(generation, key);

        for (VertexBatch& batch : m_Batches)
        {
            batch.Scratch.clear();
            batch.VertexCount = 0;
        }

        if (!tick || !tick->Views || !isOn) return;

        for (const std::size_t row : rows)
        {
            if (row >= tick->Views->size()) continue;

            const View& view{ (*tick->Views)[row] };
            const ObsTargets targets{ ObsTargetsOf(view) };
            if (!targets.HasEnemyFlag && !targets.HasOwnStand && !targets.HasOwnFlag && !targets.HasEnemyStand) continue;

            const Vec3 offset{ poses.OffsetOf(view.Head.BipedHandle) };
            const Vec3& feet{ targets.From };

            const Team rival{ tick->ObjectiveDetails ? RivalTeamOf(*tick->ObjectiveDetails, view.Head.Team) : Team::Neutral };
            const Color& own{ ColorOfTeam(view.Head.Team) };
            const Color& enemy{ ColorOfTeam(rival) };

            std::vector<Vertex>& lines{ m_Batches[k_LineBatch].Scratch };
            std::vector<Vertex>& fill{ m_Batches[k_FillBatch].Scratch };

            if (targets.HasEnemyFlag) AppendFlagTarget(lines, fill, feet, offset, targets.EnemyFlag, targets.EnemyFlagState, style, enemy);
            if (targets.HasOwnStand) AppendStandTarget(lines, feet, offset, targets.OwnStand, style, own);
            if (targets.HasOwnFlag) AppendFlagTarget(lines, fill, feet, offset, targets.OwnFlag, targets.OwnFlagState, style, own);
            if (targets.HasEnemyStand) AppendStandTarget(lines, feet, offset, targets.EnemyStand, style, enemy);
        }

        for (VertexBatch& batch : m_Batches) UploadBatch(device, context, batch, m_Log);
    }

    auto ObsPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context) return;

        const VertexBatch& lines{ m_Batches[k_LineBatch] };
        if (lines.Buffer && lines.VertexCount != 0)
        {
            // note: A dimmed block blends and still tests the depth, so the walls hide it as before.
            if (pipeline.BindLines(context, VertexLayout::Colored, m_Dim < 1.0f ? SurfaceMode::Translucent : SurfaceMode::Opaque, m_Dim))
            {
                Engine::Render::System::DrawVertexBuffer(context, lines.Buffer.Get(), lines.VertexCount, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
            }
        }

        const VertexBatch& fill{ m_Batches[k_FillBatch] };
        if (fill.Buffer && fill.VertexCount != 0)
        {
            if (pipeline.Bind(context, VertexLayout::Colored, SurfaceMode::Translucent, k_PennantFillAlpha * m_Dim))
            {
                Engine::Render::System::DrawVertexBuffer(context, fill.Buffer.Get(), fill.VertexCount, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            }
        }
    }

    auto ObsPass::Release() -> void
    {
        for (VertexBatch& batch : m_Batches)
        {
            batch.Buffer.Reset();
            batch.Capacity = 0;
            batch.VertexCount = 0;
            std::vector<Vertex>().swap(batch.Scratch);
        }

        m_Gate.Reset();
    }
}