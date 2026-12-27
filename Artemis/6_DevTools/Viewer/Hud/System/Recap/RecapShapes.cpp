module;

#include "External/imgui/imgui.h"

module DevTools.Viewer.Hud.System;
import :RecapShapes;
import :Canvas;

import Common.Math.Type;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Recap.System;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using DevTools::Viewer::Hud::System::ToImColor;
    using DevTools::Viewer::Recap::System::MakeDashes;
    using DevTools::Viewer::Recap::System::MakeRibbon;
    using DevTools::Viewer::Recap::System::ThinRibbon;
    using DevTools::Viewer::Recap::Type::RecapStroke;
    using DevTools::Viewer::Recap::Type::RibbonPoint;
    using DevTools::Viewer::Recap::Type::RibbonVertex;
    using DevTools::Viewer::Style::Type::Color;

    using DevTools::Viewer::Recap::Type::k_RibbonSides;
    using DevTools::Viewer::Style::Type::k_RecapDark;
    using DevTools::Viewer::Style::Type::k_RecapPanel;

    // Points of a trail nearer than this on the screen are drawn as one.
    constexpr float k_ThinDistance{ 1.5f };

    // The arrow of a player and the hull of a vehicle, with their front along X.
    // note: The points of a filled shape go clockwise on the screen, as ImGui asks: the other way it loses its notch and its border.
    constexpr std::array<Vec2, 4> k_Arrow{ { { 13.0f, 0.0f }, { -9.0f, 9.0f }, { -4.5f, 0.0f }, { -9.0f, -9.0f } } };
    constexpr std::array<Vec2, 5> k_Hull{ { { 19.0f, 0.0f }, { 8.0f, 9.5f }, { -15.0f, 9.5f }, { -15.0f, -9.5f }, { 8.0f, -9.5f } } };
    constexpr float k_MarkerOutline{ 5.0f };
    constexpr float k_MarkerOutlineAlpha{ 0.85f };

    // The flag: its hexagon, its pole and its cloth, and how it stands over its place while it is away.
    constexpr std::array<Vec2, 5> k_Cloth{ { { -4.0f, -9.0f }, { 8.0f, -9.0f }, { 5.0f, -4.5f }, { 8.0f, 0.0f }, { -4.0f, 0.0f } } };
    constexpr float k_HexagonRadius{ 17.0f };
    constexpr float k_HexagonAlpha{ 0.88f };
    constexpr float k_HexagonLine{ 2.4f };
    constexpr float k_PoleLeft{ -5.0f };
    constexpr float k_PoleHalf{ 9.0f };
    constexpr float k_PoleLine{ 2.0f };
    constexpr float k_HomeScale{ 0.85f };
    constexpr float k_AwayScale{ 1.2f };
    constexpr float k_AwayRise{ 34.0f };
    constexpr float k_StemStart{ 10.0f };
    constexpr float k_StemAlpha{ 0.9f };

    // The cross of a death at its start and what is left of it at its end, and the line of each.
    constexpr float k_CrossSize{ 13.0f };
    constexpr float k_CrossEndSize{ 3.0f };
    constexpr float k_CrossShrink{ 0.7f };
    constexpr float k_CrossLine{ 3.6f };
    constexpr float k_CrossEndLine{ 1.6f };
    constexpr float k_CrossOutline{ 3.0f };
    constexpr float k_CrossOutlineAlpha{ 0.6f };
    constexpr float k_CrossFade{ 0.5f };

    constexpr float k_DeathRadius{ 2.1f };
    constexpr float k_DeathAlpha{ 0.95f };
    constexpr float k_DeathRingRadius{ 3.3f };
    constexpr float k_DeathRingAlpha{ 0.6f };

    constexpr float k_DashOn{ 13.0f };
    constexpr float k_DashOff{ 10.0f };
    constexpr float k_DashLine{ 3.5f };

    auto ToPoint(const Vec2& at) -> ImVec2
    {
        return ImVec2{ at.X, at.Y };
    }

    // return: The points of a shape placed there and turned to the direction.
    template <std::size_t Count>
    auto Place(const std::array<Vec2, Count>& shape, const Vec2& at, const Vec2& direction, float scale) -> std::array<ImVec2, Count>
    {
        std::array<ImVec2, Count> placed{};
        for (std::size_t i{ 0 }; i < Count; ++i)
        {
            placed[i] = ImVec2{ at.X + (shape[i].X * direction.X - shape[i].Y * direction.Y) * scale, at.Y + (shape[i].X * direction.Y + shape[i].Y * direction.X) * scale };
        }

        return placed;
    }

    template <std::size_t Count>
    auto DrawOutlined(ImDrawList& drawList, const std::array<ImVec2, Count>& points, ImU32 dark, ImU32 fill, float line) -> void
    {
        drawList.AddPolyline(points.data(), static_cast<int>(Count), dark, ImDrawFlags_Closed, line);
        drawList.AddConcavePolyFilled(points.data(), static_cast<int>(Count), fill);
    }
}

namespace DevTools::Viewer::Hud::System
{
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

    auto DrawMarker(ImDrawList& drawList, const Vec2& at, const Vec2& direction, bool isVehicle, const Color& color, float alpha, float scale) -> void
    {
        const ImU32 dark{ ToImColor(k_RecapDark, k_MarkerOutlineAlpha * alpha) };
        const ImU32 fill{ ToImColor(color, alpha) };

        if (isVehicle) DrawOutlined(drawList, Place(k_Hull, at, direction, scale), dark, fill, k_MarkerOutline * scale);
        else DrawOutlined(drawList, Place(k_Arrow, at, direction, scale), dark, fill, k_MarkerOutline * scale);
    }

    auto DrawFlag(ImDrawList& drawList, const Vec2& at, bool isHome, const Color& color, float scale) -> void
    {
        const float size{ scale * (isHome ? k_HomeScale : k_AwayScale) };
        const Vec2 center{ at.X, isHome ? at.Y : at.Y - k_AwayRise * size };
        const ImU32 line{ ToImColor(color) };

        if (!isHome) drawList.AddLine(ImVec2{ at.X, at.Y - k_StemStart * scale }, ImVec2{ at.X, center.Y + k_HexagonRadius * size }, ToImColor(color, k_StemAlpha), k_PoleLine * scale);

        std::array<ImVec2, 6> hexagon{};
        for (std::size_t i{ 0 }; i < hexagon.size(); ++i)
        {
            const float angle{ (static_cast<float>(i) + 0.5f) * std::numbers::pi_v<float> / 3.0f };
            hexagon[i] = ImVec2{ center.X + std::cos(angle) * k_HexagonRadius * size, center.Y + std::sin(angle) * k_HexagonRadius * size };
        }
        drawList.AddConvexPolyFilled(hexagon.data(), static_cast<int>(hexagon.size()), ToImColor(k_RecapPanel, k_HexagonAlpha));
        drawList.AddPolyline(hexagon.data(), static_cast<int>(hexagon.size()), line, ImDrawFlags_Closed, k_HexagonLine * scale);

        const float pole{ center.X + k_PoleLeft * size };
        drawList.AddLine(ImVec2{ pole, center.Y + k_PoleHalf * size }, ImVec2{ pole, center.Y - k_PoleHalf * size }, line, k_PoleLine * scale);

        const auto cloth{ Place(k_Cloth, center, Vec2{ 1.0f, 0.0f }, size) };
        drawList.AddConcavePolyFilled(cloth.data(), static_cast<int>(cloth.size()), line);
    }

    auto DrawCross(ImDrawList& drawList, const Vec2& at, float age, const Color& color, float scale) -> void
    {
        const float left{ 1.0f - std::clamp(age, 0.0f, 1.0f) };
        const float size{ (k_CrossSize * std::pow(left, k_CrossShrink) + k_CrossEndSize) * scale };
        const float line{ (k_CrossLine * left + k_CrossEndLine) * scale };
        const float alpha{ 1.0f - k_CrossFade * (1.0f - left) };

        const auto stroke = [&drawList, &at, size](ImU32 paint, float width) -> void
        {
            drawList.AddLine(ImVec2{ at.X - size, at.Y - size }, ImVec2{ at.X + size, at.Y + size }, paint, width);
            drawList.AddLine(ImVec2{ at.X - size, at.Y + size }, ImVec2{ at.X + size, at.Y - size }, paint, width);
        };
        stroke(ToImColor(k_RecapDark, k_CrossOutlineAlpha * alpha), line + k_CrossOutline * scale);
        stroke(ToImColor(color, alpha), line);
    }

    auto DrawDeath(ImDrawList& drawList, const Vec2& at, const Color& color, float scale) -> void
    {
        drawList.AddCircleFilled(ToPoint(at), k_DeathRingRadius * scale, ToImColor(k_RecapDark, k_DeathRingAlpha));
        drawList.AddCircleFilled(ToPoint(at), k_DeathRadius * scale, ToImColor(color, k_DeathAlpha));
    }

    auto DrawDashes(ImDrawList& drawList, std::span<const Vec2> points, const Color& color, float alpha, float scale) -> void
    {
        const ImU32 paint{ ToImColor(color, alpha) };
        for (const RecapStroke& stroke : MakeDashes(points, k_DashOn * scale, k_DashOff * scale)) drawList.AddLine(ToPoint(stroke.From), ToPoint(stroke.To), paint, k_DashLine * scale);
    }
}