module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :ObsPass;

import Common.Math.Type;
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
    using Common::Team::Type::Team;
    using Views::View::Type::ObsTargets;
    using Views::View::Type::View;
    using Views::View::System::ObsArrowEnd;
    using Views::View::System::ObsTargetsOf;
    using Views::View::System::RivalTeamOf;
    using DevTools::Viewer::Geometry::System::AppendArrow;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfTeam;

    using DevTools::Viewer::Map::Type::ShownRowsKeyOf;
    using DevTools::Viewer::Map::Type::k_InitialCapacity;
    using DevTools::Viewer::Map::Type::k_MarkerLift;

    auto Raised(const Vec3& p) -> Vec3
    {
        return Vec3{ p.X, p.Y, p.Z + k_MarkerLift };
    }

    // Appends the arrow to one target: a solid line for a flag, a dashed one for a stand.
    auto AppendTarget(std::vector<Vertex>& out, const Vec3& from, const Vec3& target, float arrowLength, const Color& color, bool isStand) -> void
    {
        AppendArrow(out, from, ObsArrowEnd(from, Raised(target), arrowLength), color, isStand);
    }
}

namespace DevTools::Viewer::Map::System
{
    auto ObsPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context, const Tick* tick, const std::vector<std::size_t>& rows,
        bool isOn, float arrowLength, float dim, const FramePoses& poses) -> void
    {
        if (!device || !context) return;

        // note: The dimming of the focus changes no vertex, so it is kept before the gate.
        m_Dim = dim;

        // note: The block is in the key: a block that is switched off and on again is uploaded again.
        const std::uint32_t key{ ShownRowsKeyOf(rows, (poses.Revision * 2u + (isOn ? 1u : 0u)) ^ std::bit_cast<std::uint32_t>(arrowLength)) };
        const std::uint64_t generation{ tick ? tick->Generation : 0 };
        if (m_Gate.IsCurrent(generation, key)) return;

        m_Gate.Mark(generation, key);
        m_VertexCount = 0;

        if (!tick || !tick->Views || !isOn) return;

        std::vector<Vertex> vertices{};

        for (const std::size_t row : rows)
        {
            if (row >= tick->Views->size()) continue;

            const View& view{ (*tick->Views)[row] };
            const ObsTargets targets{ ObsTargetsOf(view) };
            if (!targets.HasEnemyFlag && !targets.HasOwnStand && !targets.HasOwnFlag && !targets.HasEnemyStand) continue;

            const Vec3 offset{ poses.OffsetOf(view.Head.BipedHandle) };
            const Vec3 from{ Raised(Vec3{ targets.From.X + offset.X, targets.From.Y + offset.Y, targets.From.Z + offset.Z }) };

            const Team rival{ tick->ObjectiveDetails ? RivalTeamOf(*tick->ObjectiveDetails, view.Head.Team) : Team::Neutral };
            const Color& own{ ColorOfTeam(view.Head.Team) };
            const Color& enemy{ ColorOfTeam(rival) };

            if (targets.HasEnemyFlag) AppendTarget(vertices, from, targets.EnemyFlag, arrowLength, enemy, false);
            if (targets.HasOwnStand) AppendTarget(vertices, from, targets.OwnStand, arrowLength, own, true);
            if (targets.HasOwnFlag) AppendTarget(vertices, from, targets.OwnFlag, arrowLength, own, false);
            if (targets.HasEnemyStand) AppendTarget(vertices, from, targets.EnemyStand, arrowLength, enemy, true);
        }

        if (vertices.empty()) return;

        const UINT needed{ static_cast<UINT>(vertices.size()) };

        if (!Engine::Render::System::GrowDynamicVertexBuffer(device, needed,
            k_InitialCapacity, m_VertexBuffer, m_Capacity, "[ObsPass]", m_Log))
        {
            return;
        }

        if (!Engine::Render::System::UploadDynamicVertices(context, m_VertexBuffer.Get(),
            vertices, "[ObsPass]", m_Log))
        {
            return;
        }

        m_VertexCount = needed;
    }

    auto ObsPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context || !m_VertexBuffer || m_VertexCount == 0) return;

        // note: A dimmed block blends and still tests the depth, so the walls hide it as before.
        pipeline.BindLines(context, VertexLayout::Colored, m_Dim < 1.0f ? SurfaceMode::Translucent : SurfaceMode::Opaque, m_Dim);

        Engine::Render::System::DrawVertexBuffer(context, m_VertexBuffer.Get(),
            m_VertexCount, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    }

    auto ObsPass::Release() -> void
    {
        m_VertexBuffer.Reset();
        m_Capacity = 0;
        m_VertexCount = 0;

        m_Gate.Reset();
    }
}