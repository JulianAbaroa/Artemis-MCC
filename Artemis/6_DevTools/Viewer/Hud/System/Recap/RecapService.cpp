module;

#include "External/imgui/imgui.h"

module DevTools.Viewer.Hud.System;
import :Recap;
import :Canvas;

import Common.Engine.Type;
import Common.Math.Type;
import DevTools.Viewer.Geometry.Type;
import DevTools.Viewer.Recap.System;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using DevTools::Viewer::Geometry::Type::Icon;
    using DevTools::Viewer::Geometry::Type::IconContour;
    using DevTools::Viewer::Geometry::Type::IconId;
    using DevTools::Viewer::Geometry::Type::IconOf;
    using DevTools::Viewer::Hud::System::ToImColor;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfTeam;
    using DevTools::Viewer::Recap::System::MakeRecapFrame;
    using DevTools::Viewer::Recap::System::MakeRibbon;
    using DevTools::Viewer::Recap::System::ThinRibbon;
    using DevTools::Viewer::Recap::Type::RecapDot;
    using DevTools::Viewer::Recap::Type::RecapFrame;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapTrail;
    using DevTools::Viewer::Recap::Type::RibbonPoint;
    using DevTools::Viewer::Recap::Type::RibbonVertex;
    using DevTools::Viewer::Recap::Type::TrailPoint;

    using Common::Engine::Type::k_TicksPerSecond;
    using DevTools::Viewer::Style::Type::k_IconOutline;
    using DevTools::Viewer::Style::Type::k_IconOutlineAlpha;
    using DevTools::Viewer::Recap::Type::k_RibbonSides;

    // Height of the frame the sizes in pixels are for.
    constexpr float k_ReferenceHeight{ 1080.0f };

    // Points of a trail nearer than this on the screen are drawn as one.
    constexpr float k_ThinDistance{ 1.5f };

    // The dark ring around a dot and an icon, so they read over any ground.
    constexpr float k_OutlinePixels{ 1.5f };

    // The dot of the carrier, as a factor of the size of the others.
    constexpr float k_CarrierDotFactor{ 1.35f };

    // return: The place on the screen of a point of an icon centered there.
    auto IconPoint(const Vec2& vertex, ImVec2 center, float side) -> ImVec2
    {
        return ImVec2{ center.x + vertex.X * side, center.y - vertex.Y * side };
    }

    auto DrawIcon(ImDrawList& drawList, const Icon& icon, ImVec2 center, float side, float outline, const Color& color, float alpha) -> void
    {
        const ImU32 dark{ ToImColor(k_IconOutline, k_IconOutlineAlpha * alpha) };
        for (const IconContour& contour : icon.Contours)
        {
            for (std::size_t i{ 0 }; i < contour.Count; ++i) drawList.PathLineTo(IconPoint(icon.Vertices[contour.First + i], center, side));
            drawList.PathStroke(dark, ImDrawFlags_Closed, outline * 2.0f);
        }

        const ImU32 fill{ ToImColor(color, alpha) };
        for (std::size_t i{ 0 }; i + 2 < icon.Indices.size(); i += 3)
        {
            drawList.AddTriangleFilled(IconPoint(icon.Vertices[icon.Indices[i]], center, side), IconPoint(icon.Vertices[icon.Indices[i + 1]], center, side),
                IconPoint(icon.Vertices[icon.Indices[i + 2]], center, side), fill);
        }
    }

    // Draws one piece of a trail that is whole in front of the camera.
    auto DrawRibbon(ImDrawList& drawList, std::span<const RibbonPoint> points, float width, ImU32 color) -> void
    {
        const std::vector<RibbonVertex> vertices{ MakeRibbon(ThinRibbon(points, k_ThinDistance), width) };
        if (vertices.empty()) return;

        const std::size_t steps{ vertices.size() / k_RibbonSides - 1 };
        constexpr std::size_t k_Quads{ k_RibbonSides - 1 };
        const ImVec2 uv{ ImGui::GetFontTexUvWhitePixel() };
        const ImVec4 base{ ImGui::ColorConvertU32ToFloat4(color) };

        drawList.PrimReserve(static_cast<int>(steps * k_Quads * 6), static_cast<int>(vertices.size()));

        // note: The indices go first: PrimWriteVtx moves the index the next vertex has.
        const unsigned int first{ drawList._VtxCurrentIdx };
        for (std::size_t step{ 0 }; step < steps; ++step)
        {
            for (std::size_t quad{ 0 }; quad < k_Quads; ++quad)
            {
                const unsigned int corner{ first + static_cast<unsigned int>(step * k_RibbonSides + quad) };
                const unsigned int below{ corner + static_cast<unsigned int>(k_RibbonSides) };

                for (const unsigned int index : { corner, corner + 1, below + 1, corner, below + 1, below }) drawList.PrimWriteIdx(static_cast<ImDrawIdx>(index));
            }
        }

        for (const RibbonVertex& vertex : vertices)
        {
            drawList.PrimWriteVtx(ImVec2{ vertex.Position.X, vertex.Position.Y }, uv, ImGui::ColorConvertFloat4ToU32(ImVec4{ base.x, base.y, base.z, base.w * vertex.Alpha }));
        }
    }
}

namespace DevTools::Viewer::Hud::System
{
    auto RecapService::Draw(const ScenePasses& passes, const std::optional<TheaterFilmTick>& film) const -> void
    {
        if (!passes.DrawScene || !m_SceneService.IsActive()) return;

        const bool isPlayersOn{ m_OptionsStore.IsEnabled(Flag::RecapPlayers) };
        const bool isTrailsOn{ m_OptionsStore.IsEnabled(Flag::RecapTrails) };
        const bool isCarrierOn{ m_OptionsStore.IsEnabled(Flag::RecapCarrier) };
        if (!isPlayersOn && !isTrailsOn && !isCarrierOn) return;

        const std::shared_ptr<const RecapMatch> match{ m_RecapStore.GetMatch() };
        const std::optional<std::uint32_t> tick{ film ? film->Tick : m_SceneService.GetFrameTick() };
        if (!match || !tick || (film && match->Path != film->MatchFile)) return;

        const float height{ m_CameraService.GetViewport().Size.Y };
        if (height <= 0.0f) return;

        const float scale{ height / k_ReferenceHeight };
        const RecapFrame frame{ MakeRecapFrame(*match, *tick, m_OptionsStore.GetScalar(Scalar::RecapTrailSeconds) * k_TicksPerSecond) };
        ImDrawList& drawList{ *ImGui::GetBackgroundDrawList() };

        // note: The layer of the carrier goes over the others. With it off a carrier is one more player.
        for (const bool isCarrier : { false, true })
        {
            for (const RecapTrail& trail : frame.Trails)
            {
                if ((trail.IsCarrier && isCarrierOn) == isCarrier && (isCarrier || isTrailsOn)) this->DrawTrail(drawList, trail, isCarrier, scale);
            }
        }

        for (const bool isCarrier : { false, true })
        {
            for (const RecapDot& dot : frame.Dots)
            {
                if ((dot.Flag && isCarrierOn) == isCarrier && (isCarrier || isPlayersOn)) this->DrawDot(drawList, dot, isCarrier, scale);
            }
        }
    }

    auto RecapService::DrawTrail(ImDrawList& drawList, const RecapTrail& trail, bool isCarrier, float scale) const -> void
    {
        const float width{ m_OptionsStore.GetScalar(isCarrier ? Scalar::RecapCarrierWidth : Scalar::RecapTrailWidth) * scale };
        const float alpha{ m_OptionsStore.GetScalar(isCarrier ? Scalar::RecapCarrierOpacity : Scalar::RecapTrailOpacity) };
        const ImU32 color{ ToImColor(ColorOfTeam(trail.Team), alpha) };

        std::vector<RibbonPoint> points{};
        points.reserve(trail.Points.size());

        for (const TrailPoint& point : trail.Points)
        {
            RibbonPoint projected{ .Strength = point.Strength };
            if (m_CameraService.ToScreen(point.Position, projected.Position))
            {
                points.push_back(projected);
                continue;
            }

            DrawRibbon(drawList, points, width, color);
            points.clear();
        }

        DrawRibbon(drawList, points, width, color);
    }

    auto RecapService::DrawDot(ImDrawList& drawList, const RecapDot& dot, bool isCarrier, float scale) const -> void
    {
        Vec2 pixel{};
        if (!m_CameraService.ToScreen(dot.Position, pixel)) return;

        const float alpha{ m_OptionsStore.GetScalar(isCarrier ? Scalar::RecapCarrierOpacity : Scalar::RecapPlayersOpacity) };
        const float radius{ m_OptionsStore.GetScalar(Scalar::RecapDotSize) * 0.5f * scale * (isCarrier ? k_CarrierDotFactor : 1.0f) };
        const float outline{ k_OutlinePixels * scale };
        const ImVec2 center{ pixel.X, pixel.Y };

        drawList.AddCircleFilled(center, radius + outline, ToImColor(k_IconOutline, k_IconOutlineAlpha * alpha));
        drawList.AddCircleFilled(center, radius, ToImColor(ColorOfTeam(dot.Team), alpha));

        if (!isCarrier) return;

        // The flag stands on the dot, in the color of the team it was taken from.
        const float side{ m_OptionsStore.GetScalar(Scalar::RecapIconSize) * scale };
        DrawIcon(drawList, IconOf(IconId::GrabObjective), ImVec2{ center.x, center.y - radius - outline - side * 0.5f }, side, outline, ColorOfTeam(*dot.Flag), alpha);
    }
}