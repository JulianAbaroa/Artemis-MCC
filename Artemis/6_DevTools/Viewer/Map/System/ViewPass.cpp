module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :ViewPass;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Render.Type;
import Engine.Render.System;
import Perception.Entities.Type;
import Perception.Players.Type;
import Views.Raycast.Type;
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
    using Common::Math::Type::k_WorldUp;
    using Bridge::Codec::Tick::Type::Tick;
    using Perception::Players::Type::Player;
    using Views::View::Type::View;
    using Views::View::Type::ViewChannel;
    using Views::View::Type::ViewInteraction;
    using Views::View::Type::ViewMode;
    using Views::View::Type::ViewOther;
    using Views::View::Type::ViewRelation;
    using Views::View::System::AimDirectionOf;
    using Views::View::System::InteractionMarkOf;
    using Views::View::System::ViewPositionOf;
    using DevTools::Viewer::Geometry::System::AppendArrow;
    using DevTools::Viewer::Geometry::System::AppendCircle;
    using DevTools::Viewer::Geometry::System::AppendCone;
    using DevTools::Viewer::Geometry::System::AppendConeBand;
    using DevTools::Viewer::Geometry::System::ConeBandAlpha;
    using DevTools::Viewer::Geometry::System::AppendCross;
    using DevTools::Viewer::Geometry::System::AppendLine;
    using DevTools::Viewer::Interpolation::Type::FramePoses;
    using DevTools::Viewer::Map::Type::ShownRowsKeyOf;
    using DevTools::Viewer::Map::Type::VertexBatch;
    using DevTools::Viewer::Map::Type::ViewBlocks;
    using DevTools::Viewer::Map::Type::ViewDim;
    using DevTools::Viewer::Map::Type::ViewBlocksKeyOf;
    using DevTools::Viewer::Style::Type::Color;

    using Common::Engine::Type::k_NoHandle;
    using Views::Raycast::Type::Sight::k_SightHalfAngle;
    using Views::Raycast::Type::Sight::k_SightRange;
    using DevTools::Viewer::Map::Type::k_ChestHeight;
    using DevTools::Viewer::Map::Type::k_InitialCapacity;
    using DevTools::Viewer::Map::Type::k_MarkerLift;
    using DevTools::Viewer::Style::Type::k_ViewAlly;
    using DevTools::Viewer::Style::Type::k_ViewAllyDim;
    using DevTools::Viewer::Style::Type::k_SightEdgeAlpha;
    using DevTools::Viewer::Style::Type::k_SightFillFarAlpha;
    using DevTools::Viewer::Style::Type::k_SightFillNearAlpha;
    using DevTools::Viewer::Style::Type::k_ViewSight;
    using DevTools::Viewer::Style::Type::k_ViewEnemy;
    using DevTools::Viewer::Style::Type::k_ViewHidden;
    using DevTools::Viewer::Style::Type::k_ViewInteraction;
    using DevTools::Viewer::Style::Type::k_ViewNone;
    using DevTools::Viewer::Style::Type::k_ViewRadar;
    using DevTools::Viewer::Style::Type::k_ViewSound;

    // The surface of the cone of sight is drawn in bands of this many (one opacity each, from k_SightFillNearAlpha to k_SightFillFarAlpha), and its edge has
    // the four extreme lines and the circle at the far end.
    constexpr int k_SightBandCount{ 5 };
    constexpr int k_SightSegments{ 24 };
    constexpr int k_SightEdgeLines{ 4 };

    // World units. The marker is a small cross at the middle of a biped (k_MarkerLift) and a ring at its feet.
    constexpr float k_MarkerHalfSize{ 0.25f };
    constexpr float k_RingRadius{ 0.35f };
    constexpr float k_InteractionRingRadius{ 0.4f };
    constexpr int k_RingSegments{ 16 };
    constexpr float k_ElevationArrow{ 1.5f };

    // Sounds: the arrow is k_SoundMinLength long and grows up to k_SoundMaxLength with the intensity (clamped to 0..1).
    constexpr float k_SoundMinLength{ 2.0f };
    constexpr float k_SoundMaxLength{ 10.0f };

    auto Raised(const Vec3& p, float lift) -> Vec3
    {
        return Vec3{ p.X, p.Y, p.Z + lift };
    }

    auto ColorOfRelation(ViewRelation relation) -> Color
    {
        switch (relation)
        {
        case ViewRelation::Enemy: return k_ViewEnemy;
        case ViewRelation::Ally:  return k_ViewAlly;
        default:                  return k_ViewNone;
        }
    }

    auto HasChannel(const ViewOther& other, ViewChannel channel) -> bool
    {
        return (other.Channels & static_cast<std::uint8_t>(channel)) != 0;
    }

    // Marker of a player: a cross at its middle and a ring at its feet.
    auto AppendMarker(std::vector<Vertex>& vertices, const Vec3& feet, const Color& color) -> void
    {
        AppendCross(vertices, Raised(feet, k_MarkerLift), k_MarkerHalfSize, color);
        AppendCircle(vertices, feet, k_WorldUp, k_RingRadius, k_RingSegments, color);
    }

    // note: An enemy never has the Hud channel, so a Hud row without Seen is an ally.
    auto AppendOther(std::vector<Vertex>& vertices, const View& view, const ViewOther& other, const Vec3& eye) -> void
    {
        if (other.Relation == ViewRelation::Self || other.Channels == 0 || !other.IsAlive) return;

        const bool isSeen{ HasChannel(other, ViewChannel::Seen) };
        const bool isRadar{ HasChannel(other, ViewChannel::Radar) };
        const bool isHud{ HasChannel(other, ViewChannel::Hud) };

        const Color color{ ColorOfRelation(other.Relation) };

        // note: The View has no head position of another player, so the line ends at its Position (the feet).
        if (isSeen)
        {
            if (view.Head.HasBody) AppendLine(vertices, eye, other.Position, color);
            AppendMarker(vertices, other.Position, color);
        }
        else if (isHud)
        {
            AppendMarker(vertices, other.Position, other.Relation == ViewRelation::Ally ? k_ViewAllyDim : color);
        }

        if (isRadar)
        {
            AppendCircle(vertices, other.Position, k_WorldUp, k_RingRadius, k_RingSegments, k_ViewRadar);

            if (other.Elevation != 0)
            {
                const float length{ k_ElevationArrow * static_cast<float>(other.Elevation) };
                AppendArrow(vertices, other.Position, Raised(other.Position, length), k_ViewRadar, false);
            }
        }
    }

    auto AppendSound(std::vector<Vertex>& vertices, const Vec3& eye, const Vec3& direction, float intensity) -> void
    {
        const float fraction{ std::clamp(intensity, 0.0f, 1.0f) };
        const float length{ k_SoundMinLength + (k_SoundMaxLength - k_SoundMinLength) * fraction };
        const float magnitude{ std::sqrt(direction.X * direction.X + direction.Y * direction.Y + direction.Z * direction.Z) };
        if (magnitude < 1e-6f) return;

        const float scale{ length / magnitude };
        AppendArrow(vertices, eye, Vec3{ eye.X + direction.X * scale, eye.Y + direction.Y * scale, eye.Z + direction.Z * scale },
            k_ViewSound, false);
    }

    // The interaction of an agent (DA0410): a thin line from its chest to the entity of its target and a small ring around that entity. Nothing without a target
    // placed in the tick (the label is the Hud's). The target is moved by the interpolation offset of its own handle, like the objects the overlay draws.
    auto AppendInteraction(std::vector<Vertex>& vertices, const View& view, const Tick& tick, const FramePoses& poses, const Vec3& bodyOffset) -> void
    {
        const ViewInteraction& interaction{ view.Interaction };
        const auto* target{ tick.Entities && interaction.TargetHandle != k_NoHandle ? tick.Entities->Find(interaction.TargetHandle) : nullptr };
        if (!InteractionMarkOf(interaction, target != nullptr).HasTarget) return;

        const Vec3 targetOffset{ poses.OffsetOf(interaction.TargetHandle) };
        const Vec3 chest{ view.Self.Feet.X + bodyOffset.X, view.Self.Feet.Y + bodyOffset.Y, view.Self.Feet.Z + bodyOffset.Z + k_ChestHeight };
        const Vec3 at{ target->WorldOrigin.X + targetOffset.X, target->WorldOrigin.Y + targetOffset.Y, target->WorldOrigin.Z + targetOffset.Z + k_MarkerLift };

        AppendLine(vertices, chest, at, k_ViewInteraction);
        AppendCircle(vertices, at, k_WorldUp, k_InteractionRingRadius, k_RingSegments, k_ViewInteraction);
    }

    // The players that the watched one does not have in any channel, in grey, placed from the Tick.
    auto AppendHidden(std::vector<Vertex>& vertices, const View& view, const Tick& tick) -> void
    {
        if (!tick.Players || !tick.Entities) return;

        const std::size_t rows{ (std::min)(tick.Players->Rows.size(), view.Others.size()) };

        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            const Player& player{ tick.Players->Rows[row] };
            const ViewOther& other{ view.Others[row] };

            if (other.Relation == ViewRelation::Self || row == view.Head.PlayerRow) continue;
            if (other.Channels != 0 || !player.IsAlive()) continue;

            const auto* biped{ tick.Entities->Find(player.BipedHandle) };
            if (!biped) continue;

            AppendMarker(vertices, biped->WorldOrigin, k_ViewHidden);
        }
    }
}

namespace
{
    // What each batch of vertices is. The first k_SightBandCount are the bands of the cone surface (each with its own opacity), then the edge of the cone
    // and the blocks that are lines as they were.
    enum Batch : std::size_t
    {
        SightBand0,
        SightEdge = SightBand0 + k_SightBandCount,
        Seen,
        Unknown,
        Sounds,
        Interaction,

        BatchCount
    };

    // Appends the blocks the pass draws for one View. The eye offset moves what starts from the eye of its biped.
    auto AppendView(std::array<VertexBatch, BatchCount>& batches, const View& view, const ViewBlocks& blocks, const Tick* tick, const Vec3& eyeOffset,
        const FramePoses& poses) -> void
    {
        const Vec3 plainEye{ ViewPositionOf(view) };
        const Vec3 eye{ plainEye.X + eyeOffset.X, plainEye.Y + eyeOffset.Y, plainEye.Z + eyeOffset.Z };

        // note: The Full mode has no cone: it sees every living player without one. The cone is its translucent surface in bands that fade with the
        // distance, and its edge (the four extreme lines and the circle at the far end).
        if (blocks.Sight && view.Head.HasBody && view.Head.Mode == ViewMode::HumanLike)
        {
            const float halfAngle{ static_cast<float>(k_SightHalfAngle * std::numbers::pi / 180.0) };
            const Vec3 axis{ AimDirectionOf(view) };

            for (int band{ 0 }; band < k_SightBandCount; ++band)
            {
                AppendConeBand(batches[SightBand0 + band].Scratch, eye, axis, halfAngle, k_SightRange, k_SightSegments, band, k_SightBandCount, k_ViewSight);
            }

            AppendCone(batches[SightEdge].Scratch, eye, axis, halfAngle, k_SightRange, k_SightEdgeLines, k_ViewSight);
        }

        if (blocks.Seen)
        {
            for (const ViewOther& other : view.Others)
            {
                AppendOther(batches[Seen].Scratch, view, other, eye);
            }
        }

        if (blocks.Unknown && tick) AppendHidden(batches[Unknown].Scratch, view, *tick);

        if (blocks.Interaction && tick) AppendInteraction(batches[Interaction].Scratch, view, *tick, poses, eyeOffset);

        for (std::size_t index{ 0 }; blocks.Sounds && index < view.SoundCount && index < view.Sounds.size(); ++index)
        {
            AppendSound(batches[Sounds].Scratch, eye, view.Sounds[index].Direction, view.Sounds[index].Intensity);
        }
    }

    // return: The opacity factor of the block a batch belongs to.
    auto DimOf(std::size_t batch, const ViewDim& dim) -> float
    {
        if (batch < SightEdge + 1) return dim.Sight;
        if (batch == Seen) return dim.Seen;
        if (batch == Unknown) return dim.Unknown;

        if (batch == Interaction) return dim.Interaction;

        return dim.Sounds;
    }
}

namespace DevTools::Viewer::Map::System
{
    auto ViewPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context,
        const ViewTable* views, const std::vector<std::size_t>& rows, const ViewBlocks& blocks, const ViewDim& dim, const Tick* tick, std::uint64_t generation,
        const FramePoses& poses) -> void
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
            AppendView(m_Batches, view, blocks, tick, poses.OffsetOf(view.Head.BipedHandle), poses);
        }

        for (VertexBatch& batch : m_Batches) this->UploadBatch(device, context, batch);
    }

    auto ViewPass::UploadBatch(ID3D11Device* device, ID3D11DeviceContext* context, VertexBatch& batch) -> void
    {
        if (batch.Scratch.empty()) return;

        const UINT needed{ static_cast<UINT>(batch.Scratch.size()) };

        if (!Engine::Render::System::GrowDynamicVertexBuffer(device, needed, k_InitialCapacity, batch.Buffer, batch.Capacity, "[ViewPass]", m_Log)) return;
        if (!Engine::Render::System::UploadDynamicVertices(context, batch.Buffer.Get(), batch.Scratch, "[ViewPass]", m_Log)) return;

        batch.VertexCount = needed;
    }

    auto ViewPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context) return;

        for (std::size_t index{ 0 }; index < BatchCount; ++index)
        {
            const VertexBatch& batch{ m_Batches[index] };
            if (!batch.Buffer || batch.VertexCount == 0) continue;

            const bool isBand{ index < k_SightBandCount };
            const float dim{ DimOf(index, m_Dim) };

            // note: The surface of the cone fades with the distance (one opacity per band) and the edge is half opaque. What the other blocks draw is as
            // it was (opaque lines) unless the focus dims it: then it blends, and it still tests the depth, so the walls hide it as before.
            float base{ 1.0f };
            if (isBand) base = ConeBandAlpha(static_cast<int>(index), k_SightBandCount, k_SightFillNearAlpha, k_SightFillFarAlpha);
            else if (index == SightEdge) base = k_SightEdgeAlpha;

            const float alpha{ base * dim };

            const bool isBound{ isBand ? pipeline.Bind(context, VertexLayout::Colored, SurfaceMode::Translucent, alpha)
                : pipeline.BindLines(context, VertexLayout::Colored, alpha < 1.0f ? SurfaceMode::Translucent : SurfaceMode::Opaque, alpha) };
            if (!isBound) continue;

            Engine::Render::System::DrawVertexBuffer(context, batch.Buffer.Get(), batch.VertexCount,
                isBand ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        }
    }

    auto ViewPass::Release() -> void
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