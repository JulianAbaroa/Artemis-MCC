module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :IconPass;

import Common.Engine.Type;
import Common.Log.System;
import Common.Math.Type;
import Common.Math.System;
import Engine.Render.Type;
import Engine.Render.System;
import Blam.Runtime.Interaction.Type;
import Perception.Entities.Type;
import Views.View.Type;
import Views.View.System;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Format.System;
import DevTools.Viewer.Geometry.Type;
import DevTools.Viewer.Geometry.System;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Map.Type;
import DevTools.Viewer.Roster.System;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Engine::Render::Type::SurfaceMode;
    using Engine::Render::Type::Vertex;
    using Engine::Render::Type::VertexLayout;
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Bridge::Codec::Tick::Type::Tick;
    using Views::View::Type::InteractionMark;
    using DevTools::Viewer::Camera::Type::CameraFrame;
    using DevTools::Viewer::Interpolation::Type::FramePoses;
    using Views::View::Type::View;
    using Views::View::System::InteractionMarkOf;
    using Views::View::System::ViewPositionOf;
    using Views::View::Type::ViewSelf;
    using DevTools::Viewer::Roster::System::IsAgentMarkShown;
    using DevTools::Viewer::Format::System::InteractionFormater;
    using DevTools::Viewer::Geometry::System::AppendBillboardOutline;
    using DevTools::Viewer::Geometry::System::AppendBillboardTriangles;
    using DevTools::Viewer::Geometry::System::ClipIconAtHeight;
    using DevTools::Viewer::Geometry::System::GrenadeIconCount;
    using DevTools::Viewer::Geometry::System::GrenadeIconOffset;
    using DevTools::Viewer::Geometry::System::IconTestColorOf;
    using DevTools::Viewer::Geometry::System::IconTestCycle;
    using DevTools::Viewer::Geometry::System::IconTestFillOf;
    using DevTools::Viewer::Geometry::System::IconTestRowOffset;
    using DevTools::Viewer::Geometry::System::IconWorldSize;
    using DevTools::Viewer::Geometry::System::VitalityIconOffset;
    using DevTools::Viewer::Geometry::System::k_GrenadeIconScale;
    using DevTools::Viewer::Geometry::Type::Icon;
    using DevTools::Viewer::Geometry::Type::IconId;
    using DevTools::Viewer::Geometry::Type::IconOf;
    using DevTools::Viewer::Geometry::Type::k_IconCount;
    using DevTools::Viewer::Map::Type::AgentIconOptions;
    using DevTools::Viewer::Map::Type::IconGroup;
    using DevTools::Viewer::Map::Type::IconInstance;
    using DevTools::Viewer::Map::Type::VertexBatch;
    using DevTools::Viewer::Map::Type::k_InitialCapacity;
    using DevTools::Viewer::Map::Type::k_MarkerLift;
    using DevTools::Viewer::Style::Type::k_IconAi;
    using DevTools::Viewer::Style::Type::k_IconEmpty;
    using DevTools::Viewer::Style::Type::k_IconGrenadeFrag;
    using DevTools::Viewer::Style::Type::k_IconGrenadePlasma;
    using DevTools::Viewer::Style::Type::k_IconHealth;
    using DevTools::Viewer::Style::Type::k_IconEmptyAlpha;
    using DevTools::Viewer::Style::Type::k_IconNeutral;
    using DevTools::Viewer::Style::Type::k_IconOutline;
    using DevTools::Viewer::Style::Type::k_IconOutlineAlpha;
    using DevTools::Viewer::Style::Type::k_IconOutlineWidth;

    // World units. The icon of an interaction floats over the bounding sphere of the entity of its target, and over the eye of the agent when there is
    // no target.
    constexpr float k_TargetIconLift{ 0.15f };
    constexpr float k_HeadIconLift{ 0.4f };
    // World units in front of the camera of the test row.
    constexpr float k_IconTestRowDistance{ 3.0f };

    // return: The point over the head of an agent that its icons hang from: the top of the bounding sphere of its biped (moved by the interpolation offset)
    // plus a small margin, else over its eye.
    auto HeadAnchorOf(const View& view, const Tick& tick, const FramePoses& poses) -> Vec3
    {
        const Vec3 offset{ poses.OffsetOf(view.Head.BipedHandle) };
        const auto* biped{ tick.Entities && view.Head.BipedHandle != k_NoHandle ? tick.Entities->Find(view.Head.BipedHandle) : nullptr };
        if (biped)
        {
            const float top{ biped->BoundingCenter.Z + biped->BoundingRadius + k_TargetIconLift };
            return Vec3{ biped->BoundingCenter.X + offset.X, biped->BoundingCenter.Y + offset.Y, top + offset.Z };
        }

        const Vec3 head{ ViewPositionOf(view) };
        return Vec3{ head.X + offset.X, head.Y + offset.Y, head.Z + offset.Z + k_HeadIconLift };
    }

    // return: The group of the opacity factor, taking a free one (or a new one) when no group has it yet.
    auto GroupFor(std::vector<IconGroup>& groups, float alpha) -> IconGroup&
    {
        for (IconGroup& group : groups)
        {
            if (group.IsUsed && group.Alpha == alpha) return group;
        }

        for (IconGroup& group : groups)
        {
            if (!group.IsUsed)
            {
                group.IsUsed = true;
                group.Alpha = alpha;
                return group;
            }
        }

        IconGroup& group{ groups.emplace_back() };
        group.IsUsed = true;
        group.Alpha = alpha;
        return group;
    }

    // Uploads the vertices of a batch. A batch that fails stays empty.
    auto UploadBatch(ID3D11Device* device, ID3D11DeviceContext* context, VertexBatch& batch, Common::Log::System::Log& log) -> void
    {
        if (batch.Scratch.empty()) return;

        const UINT needed{ static_cast<UINT>(batch.Scratch.size()) };

        if (!Engine::Render::System::GrowDynamicVertexBuffer(device, needed, k_InitialCapacity, batch.Buffer, batch.Capacity, "[IconPass]", log)) return;
        if (!Engine::Render::System::UploadDynamicVertices(context, batch.Buffer.Get(), batch.Scratch, "[IconPass]", log)) return;

        batch.VertexCount = needed;
    }

    auto DrawBatch(ID3D11DeviceContext* context, const VertexBatch& batch, D3D11_PRIMITIVE_TOPOLOGY topology) -> void
    {
        Engine::Render::System::DrawVertexBuffer(context, batch.Buffer.Get(), batch.VertexCount, topology);
    }
}

namespace DevTools::Viewer::Map::System
{
    auto AppendInteractionIcons(std::vector<IconInstance>& out, const Tick& tick, const std::vector<std::size_t>& rows, const FramePoses& poses,
        float sizePx, float alpha) -> void
    {
        if (!tick.Views) return;

        for (const std::size_t row : rows)
        {
            if (row >= tick.Views->size()) continue;

            const View& view{ (*tick.Views)[row] };
            const auto* target{ tick.Entities && view.Interaction.TargetHandle != k_NoHandle ? tick.Entities->Find(view.Interaction.TargetHandle) : nullptr };
            const InteractionMark mark{ InteractionMarkOf(view.Interaction, target != nullptr) };
            if (!mark.HasLabel) continue;

            const auto icon{ InteractionFormater::InteractionKindIcon(view.Interaction.Kind) };
            if (!icon) continue;

            Vec3 anchor{};
            if (mark.HasTarget)
            {
                const Vec3 offset{ poses.OffsetOf(view.Interaction.TargetHandle) };
                // note: Over the bounding sphere of the target, not over its origin: inside the object its own collision mesh (drawn in depth) hides the icon.
                const float top{ target->BoundingCenter.Z + target->BoundingRadius + k_TargetIconLift };
                anchor = Vec3{ target->BoundingCenter.X + offset.X, target->BoundingCenter.Y + offset.Y, top + offset.Z };
            }
            else
            {
                anchor = HeadAnchorOf(view, tick, poses);
            }

            out.push_back(IconInstance{ .Icon = *icon, .Anchor = anchor, .SizePx = sizePx, .Fill = k_IconNeutral, .FillFraction = 1.0f, .Alpha = alpha });
        }
    }

    auto AppendAgentIcons(std::vector<IconInstance>& out, const Tick& tick, const std::vector<std::size_t>& agentRows, const std::unordered_set<std::uint32_t>& hidden,
        const FramePoses& poses, const AgentIconOptions& options) -> void
    {
        if (!tick.Views || (!options.IsVitalityOn && !options.IsGrenadesOn)) return;

        const float grenadeSize{ options.SizePx * k_GrenadeIconScale };

        for (const std::size_t row : agentRows)
        {
            if (row >= tick.Views->size()) continue;

            const View& view{ (*tick.Views)[row] };
            if (!view.Head.IsComputed || !view.Head.HasBody) continue;
            if (!IsAgentMarkShown(view.Head.BipedHandle, options.Selected, options.IsSelectedOnly, hidden.contains(view.Head.BipedHandle))) continue;

            const Vec3 anchor{ HeadAnchorOf(view, tick, poses) };

            if (options.IsVitalityOn)
            {
                out.push_back(IconInstance{ .Icon = IconId::Shield, .Anchor = anchor, .SizePx = options.SizePx, .OffsetPx = VitalityIconOffset(false, options.SizePx),
                    .Fill = k_IconAi, .FillFraction = view.Self.Shield, .Alpha = options.VitalityDim });
                out.push_back(IconInstance{ .Icon = IconId::Health, .Anchor = anchor, .SizePx = options.SizePx, .OffsetPx = VitalityIconOffset(true, options.SizePx),
                    .Fill = k_IconHealth, .FillFraction = view.Self.Vitality, .Alpha = options.VitalityDim });
            }

            if (!options.IsGrenadesOn) continue;

            const std::array<std::pair<std::uint8_t, const DevTools::Viewer::Style::Type::Color*>, 2> types{ { { view.Self.FragGrenades, &k_IconGrenadeFrag },
                { view.Self.PlasmaGrenades, &k_IconGrenadePlasma } } };

            for (std::size_t type{ 0 }; type < types.size(); ++type)
            {
                const std::size_t count{ GrenadeIconCount(types[type].first) };

                for (std::size_t i{ 0 }; i < count; ++i)
                {
                    out.push_back(IconInstance{ .Icon = IconId::Grenade, .Anchor = anchor, .SizePx = grenadeSize,
                        .OffsetPx = GrenadeIconOffset(i, count, type, options.SizePx), .Fill = *types[type].second, .FillFraction = 1.0f, .Alpha = 1.0f });
                }
            }
        }
    }

    auto AppendIconTestRow(std::vector<IconInstance>& out, const CameraFrame& camera, double seconds, float sizePx) -> void
    {
        const Vec3 anchor{ camera.Eye.X + camera.Forward.X * k_IconTestRowDistance, camera.Eye.Y + camera.Forward.Y * k_IconTestRowDistance,
            camera.Eye.Z + camera.Forward.Z * k_IconTestRowDistance };
        const float cycle{ IconTestCycle(seconds) };

        for (std::size_t i{ 0 }; i < k_IconCount; ++i)
        {
            const IconId id{ static_cast<IconId>(i) };
            out.push_back(IconInstance{ .Icon = id, .Anchor = anchor, .SizePx = sizePx, .OffsetPx = Vec2{ IconTestRowOffset(i, k_IconCount, sizePx), 0.0f },
                .Fill = IconTestColorOf(id), .FillFraction = IconTestFillOf(id, cycle), .Alpha = 1.0f });
        }
    }

    auto IconPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context, std::span<const IconInstance> instances, const CameraFrame& camera,
        std::uint32_t targetHeight) -> void
    {
        if (!device || !context) return;

        for (IconGroup& group : m_Groups)
        {
            group.IsUsed = false;

            for (VertexBatch* batch : { &group.Outline, &group.Empty, &group.Full })
            {
                batch->Scratch.clear();
                batch->VertexCount = 0;
            }
        }

        std::vector<Vec2> below{};
        std::vector<Vec2> above{};

        for (const IconInstance& instance : instances)
        {
            if (!(instance.Alpha > 0.0f)) continue;

            const Vec3 toAnchor{ instance.Anchor.X - camera.Eye.X, instance.Anchor.Y - camera.Eye.Y, instance.Anchor.Z - camera.Eye.Z };
            const float size{ IconWorldSize(instance.SizePx, targetHeight, Common::Math::System::Dot(camera.Forward, toAnchor), camera.FocalY) };
            if (size <= 0.0f) continue;

            const Vec2 offset{ instance.OffsetPx.X / instance.SizePx, instance.OffsetPx.Y / instance.SizePx };
            const Icon& icon{ IconOf(instance.Icon) };
            IconGroup& group{ GroupFor(m_Groups, instance.Alpha) };

            below.clear();
            above.clear();
            ClipIconAtHeight(icon, instance.FillFraction, below, above);

            AppendBillboardOutline(group.Outline.Scratch, icon, instance.Anchor, camera.Right, camera.Up, size, offset, k_IconOutline);
            AppendBillboardTriangles(group.Empty.Scratch, above, instance.Anchor, camera.Right, camera.Up, size, offset, k_IconEmpty);
            AppendBillboardTriangles(group.Full.Scratch, below, instance.Anchor, camera.Right, camera.Up, size, offset, instance.Fill);
        }

        for (IconGroup& group : m_Groups)
        {
            if (!group.IsUsed) continue;

            UploadBatch(device, context, group.Outline, m_Log);
            UploadBatch(device, context, group.Empty, m_Log);
            UploadBatch(device, context, group.Full, m_Log);
        }
    }

    auto IconPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context) return;

        // note: Everything is Translucent, which tests the depth and writes none, so the icons are hidden by the walls and the layers of one icon do not
        // hide each other. The order is the outline, the unfilled part and the filled part.
        for (const IconGroup& group : m_Groups)
        {
            if (!group.IsUsed) continue;

            if (group.Outline.Buffer && group.Outline.VertexCount != 0)
            {
                if (pipeline.BindLines(context, VertexLayout::Colored, SurfaceMode::Translucent, k_IconOutlineAlpha * group.Alpha, k_IconOutlineWidth))
                {
                    DrawBatch(context, group.Outline, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
                }
            }

            if (group.Empty.Buffer && group.Empty.VertexCount != 0)
            {
                if (pipeline.Bind(context, VertexLayout::Colored, SurfaceMode::Translucent, k_IconEmptyAlpha * group.Alpha))
                {
                    DrawBatch(context, group.Empty, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                }
            }

            if (group.Full.Buffer && group.Full.VertexCount != 0)
            {
                if (pipeline.Bind(context, VertexLayout::Colored, SurfaceMode::Translucent, group.Alpha))
                {
                    DrawBatch(context, group.Full, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                }
            }
        }
    }

    auto IconPass::Release() -> void
    {
        m_Groups.clear();
    }
}