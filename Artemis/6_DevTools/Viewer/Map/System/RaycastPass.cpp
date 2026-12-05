module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :RaycastPass;

import Common.Math.Type;
import Engine.Render.Type;
import Engine.Render.System;
import Perception.Players.Type;
import Views.Raycast.Type;
import Views.View.Type;
import Views.View.System;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Geometry.System;
import DevTools.Viewer.Map.Type;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Engine::Render::Type::Vertex;
    using Engine::Render::Type::VertexLayout;
    using Engine::Render::Type::SurfaceMode;
    using Common::Math::Type::Vec3;
    using Common::Math::Type::k_WorldUp;
    using Bridge::Codec::Tick::Type::Tick;
    using Perception::Players::Type::Player;
    using Views::Raycast::Type::HitKind;
    using Views::Raycast::Type::RaycastHit;
    using Views::Raycast::Type::Raycasts;
    using Views::View::Type::View;
    using Views::View::System::RaycastsOf;
    using DevTools::Viewer::Geometry::System::AppendCircle;
    using DevTools::Viewer::Geometry::System::AppendCross;
    using DevTools::Viewer::Geometry::System::AppendDashes;
    using DevTools::Viewer::Geometry::System::AppendFreeSpace;
    using DevTools::Viewer::Geometry::System::AppendLine;
    using DevTools::Viewer::Geometry::System::AppendProbeBar;
    using DevTools::Viewer::Geometry::System::AppendReticle;
    using DevTools::Viewer::Geometry::System::AppendXMark;
    using DevTools::Viewer::Map::Type::ShownRowsKeyOf;
    using DevTools::Viewer::Map::Type::VertexBatch;
    using DevTools::Viewer::Map::Type::ViewBlocks;
    using DevTools::Viewer::Map::Type::ViewBlocksKeyOf;
    using DevTools::Viewer::Map::Type::ViewDim;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfTeam;

    using Views::Raycast::Type::Constant::k_FirstProbeRay;
    using DevTools::Viewer::Style::Type::k_AimLineWidth;
    using DevTools::Viewer::Style::Type::k_NavigationFillAlpha;
    using DevTools::Viewer::Style::Type::k_NavigationRayAlpha;
    using DevTools::Viewer::Style::Type::k_NavigationRayWidth;
    using DevTools::Viewer::Style::Type::k_ProbeBarWidth;
    using DevTools::Viewer::Style::Type::k_ProbeMissAlpha;
    using DevTools::Viewer::Style::Type::k_ProbeRayAlpha;
    using DevTools::Viewer::Style::Type::k_ProbeRayWidth;
    using DevTools::Viewer::Style::Type::k_ViewAimHit;
    using DevTools::Viewer::Style::Type::k_ViewNavigation;
    using DevTools::Viewer::Style::Type::k_ViewProbes;

    constexpr UINT k_InitialCapacity{ 64 };

    // The rays of the body in the order of the pattern (Data/Views/Rays.xml): 8 horizontal, then the 4 diagonals down and the one straight down (the floor
    // rays), then the one up. The probes follow (k_FirstProbeRay).
    constexpr std::size_t k_HorizontalRayCount{ 8 };
    constexpr std::size_t k_CeilingRay{ 13 };
    static_assert(k_CeilingRay + 1 == k_FirstProbeRay, "The ray up is the last of the body.");

    // World units. The tip of a horizontal ray: a cross for a hit (a point from any side), a flat ring for a miss. The mark on the floor or the ceiling is
    // a ring and a dot. The void mark (a floor ray that found nothing) is an X on the horizontal plane at its tip. The probe bar is as wide as a biped.
    constexpr float k_TipCrossHalfSize{ 0.06f };
    constexpr float k_TipRingRadius{ 0.12f };
    constexpr int k_RingSegments{ 12 };
    constexpr float k_SurfaceMarkRadius{ 0.15f };
    constexpr float k_VoidMarkHalfSize{ 0.12f };
    constexpr float k_ProbeBarHalfWidth{ 0.3f };
    constexpr float k_AimDashLength{ 0.5f };
    constexpr float k_AimDashGap{ 0.3f };
    constexpr float k_AimReticleRadius{ 0.15f };

    // What each batch of vertices is: lines or triangles, the block it belongs to (for the dimming), its opacity and the width of its lines.
    enum Batch : std::size_t
    {
        NavigationLines,
        NavigationFill,
        NavigationMarks,
        ProbeLines,
        ProbeBarsHit,
        ProbeBarsMiss,
        AimLines,
        AimMarks,

        BatchCount
    };

    enum class Block : std::uint8_t
    {
        Navigation,
        Probes,
        AimHit
    };

    struct BatchStyle
    {
        bool IsFill{};
        Block Block{};
        float Alpha{};
        float Width{};
    };

    constexpr std::array<BatchStyle, BatchCount> k_Styles
    { {
        { false, Block::Navigation, k_NavigationRayAlpha, k_NavigationRayWidth },
        { true, Block::Navigation, k_NavigationFillAlpha, 1.0f },
        { false, Block::Navigation, 1.0f, 1.0f },
        { false, Block::Probes, k_ProbeRayAlpha, k_ProbeRayWidth },
        { false, Block::Probes, 1.0f, k_ProbeBarWidth },
        { false, Block::Probes, k_ProbeMissAlpha, k_ProbeBarWidth },
        { false, Block::AimHit, 1.0f, k_AimLineWidth },
        { false, Block::AimHit, 1.0f, 1.0f },
    } };

    // return: The hit point, or the end of the ray at its maximum distance if it hit nothing.
    auto EndpointOf(const RaycastHit& hit) -> Vec3
    {
        if (hit.Hit) return hit.Point;

        return {
            hit.Origin.X + hit.Direction.X * hit.MaxDistance,
            hit.Origin.Y + hit.Direction.Y * hit.MaxDistance,
            hit.Origin.Z + hit.Direction.Z * hit.MaxDistance
        };
    }

    auto Moved(const Vec3& point, const Vec3& offset) -> Vec3
    {
        return { point.X + offset.X, point.Y + offset.Y, point.Z + offset.Z };
    }

    // return: The color of the team of the player that the aim ray hit, else the color of the block. The ray gives the handle of the object it hit, so a hit
    // on a biped of the tick is found by its handle among the players. A hit on any other object (a vehicle, a weapon) has no team here: block color.
    auto AimColorOf(const RaycastHit& hit, const Tick* tick) -> Color
    {
        if (!hit.Hit || hit.Kind != HitKind::Dynamic || !tick || !tick->Players) return k_ViewAimHit;

        for (const Player& player : tick->Players->Rows)
        {
            if (player.BipedHandle == hit.ObjectHandle) return ColorOfTeam(player.Team);
        }

        return k_ViewAimHit;
    }

    // Appends the rays of the body (D403): thin faint lines for the 8 horizontal ones with a point or a ring at their tip, the polygon of free space that
    // joins the tips, and for the rays down and up only a mark where they hit (an X at the tip when a floor ray found nothing, nothing for the ray up).
    auto AppendNavigation(std::array<VertexBatch, BatchCount>& batches, const std::vector<RaycastHit>& hits, const Vec3& originOffset) -> void
    {
        std::vector<Vertex>& lines{ batches[NavigationLines].Scratch };
        std::vector<Vertex>& marks{ batches[NavigationMarks].Scratch };

        std::array<Vec3, k_HorizontalRayCount> tips{};
        const std::size_t horizontal{ (std::min)(hits.size(), k_HorizontalRayCount) };

        for (std::size_t index{ 0 }; index < horizontal; ++index)
        {
            const RaycastHit& hit{ hits[index] };
            const Vec3 end{ EndpointOf(hit) };

            AppendLine(lines, Moved(hit.Origin, originOffset), end, k_ViewNavigation);

            if (hit.Hit) AppendCross(marks, end, k_TipCrossHalfSize, k_ViewNavigation);
            else AppendCircle(marks, end, k_WorldUp, k_TipRingRadius, k_RingSegments, k_ViewNavigation);

            tips[index] = end;
        }

        if (horizontal == k_HorizontalRayCount)
        {
            AppendFreeSpace(marks, batches[NavigationFill].Scratch, Moved(hits[0].Origin, originOffset), tips, k_ViewNavigation);
        }

        for (std::size_t index{ k_HorizontalRayCount }; index <= k_CeilingRay && index < hits.size(); ++index)
        {
            const RaycastHit& hit{ hits[index] };
            const bool isCeiling{ index == k_CeilingRay };

            if (hit.Hit) AppendReticle(marks, hit.Point, k_WorldUp, k_SurfaceMarkRadius, k_RingSegments, k_ViewNavigation);
            else if (!isCeiling) AppendXMark(marks, EndpointOf(hit), k_WorldUp, k_VoidMarkHalfSize, k_ViewNavigation);
        }
    }

    // Appends the probes: a faint ray and, at its tip, a bar across it that is solid when the probe hit and faint when not.
    auto AppendProbes(std::array<VertexBatch, BatchCount>& batches, const std::vector<RaycastHit>& hits, const Vec3& originOffset) -> void
    {
        for (std::size_t index{ k_FirstProbeRay }; index < hits.size(); ++index)
        {
            const RaycastHit& hit{ hits[index] };
            const Vec3 end{ EndpointOf(hit) };

            AppendLine(batches[ProbeLines].Scratch, Moved(hit.Origin, originOffset), end, k_ViewProbes);
            AppendProbeBar(batches[hit.Hit ? ProbeBarsHit : ProbeBarsMiss].Scratch, end, hit.Direction, k_ProbeBarHalfWidth, k_ViewProbes);
        }
    }

    // Appends the aim hit of the agent: a thin dashed line from the eye to where it lands and a reticle there, in the color of the team of the player it
    // hit or of the block. Without a hit the line goes to the maximum distance and there is no reticle.
    auto AppendAim(std::array<VertexBatch, BatchCount>& batches, const RaycastHit& hit, const Tick* tick, const Vec3& originOffset) -> void
    {
        const Color color{ AimColorOf(hit, tick) };
        const Vec3 end{ EndpointOf(hit) };

        AppendDashes(batches[AimLines].Scratch, Moved(hit.Origin, originOffset), end, color, k_AimDashLength, k_AimDashGap);
        if (hit.Hit) AppendReticle(batches[AimMarks].Scratch, end, hit.Direction, k_AimReticleRadius, k_RingSegments, color);
    }
}

namespace DevTools::Viewer::Map::System
{
    auto RaycastPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context,
        const ViewTable* views, const std::vector<std::size_t>& rows, const ViewBlocks& blocks, const ViewDim& dim, const Tick* tick,
        std::uint64_t generation, const FramePoses& poses) -> void
    {
        if (!device || !context) return;

        // note: The dimming of the focus changes no vertex, so it is kept before the gate and the batches stay as they are.
        m_Dim = dim;

        const std::uint32_t key{ ShownRowsKeyOf(rows, poses.Revision * 256u + ViewBlocksKeyOf(blocks)) };
        if (m_Gate.IsCurrent(generation, key)) return;

        m_Gate.Mark(generation, key);

        for (VertexBatch& batch : m_Batches)
        {
            batch.Scratch.clear();
            batch.VertexCount = 0;
        }

        if (!views) return;

        for (const std::size_t row : rows)
        {
            if (row >= views->size() || !(*views)[row].Head.IsComputed) continue;

            const View& view{ (*views)[row] };
            const Raycasts raycasts{ RaycastsOf(view) };
            const Vec3 originOffset{ poses.OffsetOf(view.Head.BipedHandle) };

            if (blocks.AimHit) AppendAim(m_Batches, raycasts.AimHit, tick, originOffset);
            if (blocks.Navigation) AppendNavigation(m_Batches, raycasts.PerceptionHits, originOffset);
            if (blocks.Probes) AppendProbes(m_Batches, raycasts.PerceptionHits, originOffset);
        }

        for (VertexBatch& batch : m_Batches) this->UploadBatch(device, context, batch);
    }

    auto RaycastPass::UploadBatch(ID3D11Device* device, ID3D11DeviceContext* context, VertexBatch& batch) -> void
    {
        if (batch.Scratch.empty()) return;

        const UINT needed{ static_cast<UINT>(batch.Scratch.size()) };

        if (!Engine::Render::System::GrowDynamicVertexBuffer(device, needed, k_InitialCapacity, batch.Buffer, batch.Capacity, "[RaycastPass]", m_Log)) return;
        if (!Engine::Render::System::UploadDynamicVertices(context, batch.Buffer.Get(), batch.Scratch, "[RaycastPass]", m_Log)) return;

        batch.VertexCount = needed;
    }

    auto RaycastPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context) return;

        const auto dimOf = [this](Block block) -> float
        {
            switch (block)
            {
            case Block::Navigation: return m_Dim.Navigation;
            case Block::Probes: return m_Dim.Probes;
            case Block::AimHit:
            default: return m_Dim.AimHit;
            }
        };

        for (std::size_t index{ 0 }; index < BatchCount; ++index)
        {
            const VertexBatch& batch{ m_Batches[index] };
            if (!batch.Buffer || batch.VertexCount == 0) continue;

            const BatchStyle& style{ k_Styles[index] };
            const float alpha{ style.Alpha * dimOf(style.Block) };

            // note: Faint or dimmed lines blend, and still test the depth (they do not write it), so the walls hide them as before.
            if (style.IsFill) pipeline.Bind(context, VertexLayout::Colored, SurfaceMode::Translucent, alpha);
            else pipeline.BindLines(context, VertexLayout::Colored, alpha < 1.0f ? SurfaceMode::Translucent : SurfaceMode::Opaque, alpha, style.Width);

            Engine::Render::System::DrawVertexBuffer(context, batch.Buffer.Get(), batch.VertexCount,
                style.IsFill ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        }
    }

    auto RaycastPass::Release() -> void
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