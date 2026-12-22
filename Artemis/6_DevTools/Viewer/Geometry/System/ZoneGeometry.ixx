export module DevTools.Viewer.Geometry.System;

import Common.Math.Type;
import Common.ZoneShape.Type;
import Engine.Render.Type;
import DevTools.Viewer.Geometry.Type;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Engine::Render::Type::Vertex;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Geometry::Type::Icon;
    using DevTools::Viewer::Geometry::Type::IconId;
    using DevTools::Viewer::Style::Type::k_IconAi;
    using DevTools::Viewer::Style::Type::k_IconGrenadeFrag;
    using DevTools::Viewer::Style::Type::k_IconHealth;
    using DevTools::Viewer::Style::Type::k_IconNeutral;
    using Common::ZoneShape::Type::ZoneShape;
    using DevTools::Viewer::Style::Type::Color;
}

export namespace DevTools::Viewer::Geometry::System
{
    // World units. The dashes and the gaps of a dashed arrow, and of the dashed lines drawn with AppendDashes by the passes that want the same look.
    inline constexpr float k_DashLength{ 0.6f };
    inline constexpr float k_DashGap{ 0.4f };

    // Appends the triangles of a zone as a closed solid. The zone is a cylinder or a box.
    // param forward: With up, defines the orientation of the zone.
    // param zone: Zones of another kind add nothing.
    auto AppendSolid(std::vector<Vertex>& out, const Vec3& position,
        const Vec3& forward, const Vec3& up, const ZoneShape& zone,
        const Color& color) -> void;

    // Appends one line segment (two vertices of a line list).
    auto AppendLine(std::vector<Vertex>& out, const Vec3& from, const Vec3& to, const Color& color) -> void;

    // Appends an arrow with a head at the tip. A dashed arrow is drawn as separate segments.
    // note: Draws nothing for a zero length arrow.
    auto AppendArrow(std::vector<Vertex>& out, const Vec3& from, const Vec3& to, const Color& color, bool dashed) -> void;

    // Appends the outline of a circle in the plane perpendicular to the normal, as a closed line loop.
    auto AppendCircle(std::vector<Vertex>& out, const Vec3& center, const Vec3& normal, float radius,
        int segments, const Color& color) -> void;

    // Appends a three-axis cross, the marker of a point.
    auto AppendCross(std::vector<Vertex>& out, const Vec3& center, float halfSize, const Color& color) -> void;

    // Appends the dashes of a line as separate segments, each dashLength long with gapLength between them. The last one is cut at the end.
    // note: Draws nothing for a zero length line.
    auto AppendDashes(std::vector<Vertex>& out, const Vec3& from, const Vec3& to, const Color& color, float dashLength, float gapLength) -> void;

    // Appends the pennant of a flag (DA0409): a vertical mast of mastHeight over base and, at its top, a triangle that flies to the side. Its outline is lines
    // (the mast and the three edges, 8 vertices) and, when isFilled, its fill is triangles (both faces, 6 vertices). The triangle has its vertices at the top of
    // the mast, half a mast below it, and a tip 0.6 mastHeight to the side and a quarter of a mast below the top.
    // param direction: The way the arrow arrives. The pennant flies to its left, horizontally, so it is seen from the front. A vertical or zero direction flies to +Y.
    auto AppendPennant(std::vector<Vertex>& lines, std::vector<Vertex>& fill, const Vec3& base, const Vec3& direction, float mastHeight, bool isFilled,
        const Color& color) -> void;

    // Appends the free space polygon of a ring of rays (DA0403): its border as lines (tip i to tip i + 1, closed) and its fill as triangles from the origin
    // to each pair of tips, in the plane of the rays. The tips must be in order around the origin. Fewer than 3 tips add nothing.
    auto AppendFreeSpace(std::vector<Vertex>& border, std::vector<Vertex>& fill, const Vec3& origin, std::span<const Vec3> tips,
        const Color& color) -> void;

    // Appends the bar of a probe: a horizontal segment centered on the tip of its ray, perpendicular to the ray, halfWidth to each side. A ray along the
    // vertical has no horizontal side and adds nothing.
    auto AppendProbeBar(std::vector<Vertex>& out, const Vec3& center, const Vec3& direction, float halfWidth, const Color& color) -> void;

    // Appends the tip of a ray (DA0403), the same for every ray of the View layer but the probes: a cross of halfSize where it hit (hit point = at), or a flat
    // empty ring of the radius in the horizontal plane at its end (at) when it hit nothing. Never both.
    auto AppendRayTip(std::vector<Vertex>& out, const Vec3& at, bool isHit, float halfSize, float radius, int segments, const Color& color) -> void;

    // Appends the triangles of one band of the surface of a cone, between the circles at the slant lengths of band / bandCount and (band + 1) / bandCount of
    // slantLength. The bands together are the lateral surface, so each one can be drawn with its own opacity. A band out of range adds nothing.
    // param halfAngle: Radians.
    auto AppendConeBand(std::vector<Vertex>& out, const Vec3& apex, const Vec3& axis, float halfAngle, float slantLength,
        int segments, int band, int bandCount, const Color& color) -> void;

    // return: The opacity of a band of the cone surface: from nearAlpha at the apex to farAlpha at the far end, taken at the middle of the band.
    constexpr auto ConeBandAlpha(int band, int bandCount, float nearAlpha, float farAlpha) -> float
    {
        if (bandCount < 1) return nearAlpha;

        const float t{ (static_cast<float>(band) + 0.5f) / static_cast<float>(bandCount) };
        return nearAlpha + (farAlpha - nearAlpha) * t;
    }

    // return: The side in world units of a billboard icon that measures sizePx pixels at 1080 of target height (ScaledLineWidth scales it with the real height),
    // at the depth w of its anchor in the view. A point at depth w measures focalY * targetHeight / 2 / w pixels per world unit, so the size does not change
    // with the resolution and the icon keeps its size on screen at any distance. Zero for a target without height, or a focal term, size or depth that is not positive.
    auto IconWorldSize(float sizePx, std::uint32_t targetHeight, float depth, float focalY) -> float;

    // return: The fraction a filled icon shows, from 0 to 1. A fraction that is not a number is 0 (as ObserveBatch reads a NaN), and one out of range is cut.
    constexpr auto IconFillOf(float fraction) -> float
    {
        if (!(fraction > 0.0f)) return 0.0f;

        return fraction > 1.0f ? 1.0f : fraction;
    }

    // The test row of icons (a development option): its icons are this many sides apart, center to center, and the fill of the shield and the health goes
    // 0 -> 1 -> 0 in this many seconds.
    inline constexpr float k_IconTestRowSpacing{ 1.25f };
    inline constexpr double k_IconTestCyclePeriod{ 4.0 };

    // return: The offset in pixels, to the right of the center of the row, of icon index of count, which are sizePx * k_IconTestRowSpacing apart. The row is centered.
    constexpr auto IconTestRowOffset(std::size_t index, std::size_t count, float sizePx) -> float
    {
        return (static_cast<float>(index) - (static_cast<float>(count) - 1.0f) * 0.5f) * sizePx * k_IconTestRowSpacing;
    }

    // return: The fill of the cycle at a time: a triangle wave from 0 at 0 s to 1 at half of k_IconTestCyclePeriod and back to 0, repeating. Any time, negative too.
    auto IconTestCycle(double seconds) -> float;

    // return: The color the Viewer gives the icon: the shield the color of the AI, the health green, the rest (the kinds of interaction) bone.
    constexpr auto IconTestColorOf(IconId id) -> Color
    {
        if (id == IconId::Shield) return k_IconAi;
        if (id == IconId::Health) return k_IconHealth;
        if (id == IconId::Grenade) return k_IconGrenadeFrag;

        return k_IconNeutral;
    }

    // return: The fill of an icon of the test row: the cycle for the shield and the health, full for the rest.
    constexpr auto IconTestFillOf(IconId id, float cycle) -> float
    {
        return id == IconId::Shield || id == IconId::Health ? cycle : 1.0f;
    }

    // The icons over the head of an agent (VW.26b, DA0411). The shield goes this many sides to the left of the anchor and the health the same to the right, both
    // this many sides above it (so the bottom of an icon, whatever its size on screen, is clear of the head).
    inline constexpr float k_VitalityIconSpacing{ 0.6f };
    inline constexpr float k_VitalityIconRaise{ 1.0f };
    // The grenades under them: each diamond is this fraction of the icon size, the diamonds of a row are this many of their sides apart and the rows too.
    inline constexpr float k_GrenadeIconScale{ 0.3f };
    inline constexpr float k_GrenadeIconSpacing{ 1.25f };
    // The most grenades drawn of one type, whatever the agent carries.
    inline constexpr std::size_t k_MaxGrenadeIcons{ 8 };

    // return: The offset in pixels, from the anchor (x to the right, y up), of the shield (false) or the health (true) icon over an agent.
    constexpr auto VitalityIconOffset(bool isHealth, float sizePx) -> Vec2
    {
        return Vec2{ (isHealth ? 1.0f : -1.0f) * k_VitalityIconSpacing * sizePx, k_VitalityIconRaise * sizePx };
    }

    // return: How many diamonds are drawn for the grenades an agent carries: all up to k_MaxGrenadeIcons.
    constexpr auto GrenadeIconCount(std::uint8_t grenades) -> std::size_t
    {
        return (std::min)(static_cast<std::size_t>(grenades), k_MaxGrenadeIcons);
    }

    // return: The offset in pixels, from the anchor, of the diamond number index of a row of count, in the row of its type (0 the frags, 1 the plasmas). Each row is
    // centered under the shield and health icons, and the second one is under the first. sizePx is the size of the shield and health icons, not of the diamond.
    constexpr auto GrenadeIconOffset(std::size_t index, std::size_t count, std::size_t row, float sizePx) -> Vec2
    {
        const float side{ sizePx * k_GrenadeIconScale };
        const float x{ (static_cast<float>(index) - (static_cast<float>(count) - 1.0f) * 0.5f) * side * k_GrenadeIconSpacing };
        const float y{ (k_VitalityIconRaise - 0.5f) * sizePx - side * (0.7f + k_GrenadeIconSpacing * static_cast<float>(row)) };
        return Vec2{ x, y };
    }

    // The velocity arrow of an agent (VW.26b): nothing under this horizontal speed (world units per second), and the chevron of the tip has arms this long (at most
    // the length of the arrow) at 45 degrees from the shaft.
    inline constexpr float k_VelocityMinSpeed{ 0.1f };
    inline constexpr float k_VelocityChevronLength{ 0.3f };

    // return: The length in world units of the velocity arrow: the horizontal speed (z ignored) times the seconds, 0 under k_VelocityMinSpeed or for a velocity that
    // is not finite.
    auto VelocityArrowLength(const Vec3& velocity, float seconds) -> float;

    // Appends the velocity arrow as a line list (6 vertices): the shaft from from along the horizontal velocity, and the two arms of a chevron at its tip, folded back
    // at 45 degrees in the horizontal plane. Nothing when VelocityArrowLength is 0.
    auto AppendVelocityArrow(std::vector<Vertex>& out, const Vec3& from, const Vec3& velocity, float seconds, const Color& color) -> void;

    // Cuts the triangles of an icon by the horizontal line y = -0.5 + fill, in the space of the icon (bottom to top): below gets the triangles under the line and
    // above the ones over it, both as triangle lists counter-clockwise. A triangle across the line is cut in two. Both areas add up to the area of the icon.
    // param fraction: Taken through IconFillOf. 0 puts the whole icon above and 1 puts it below.
    // note: Appends to both lists, it does not clear them.
    auto ClipIconAtHeight(const Icon& icon, float fraction, std::vector<Vec2>& below, std::vector<Vec2>& above) -> void;

    // Appends the points of a triangle list of an icon as vertices of a billboard: anchor + right * (x + offset.X) * size + up * (y + offset.Y) * size.
    // param right, up: The axes of the camera, so the icon faces it.
    // param size: The side of the icon in world units (IconWorldSize). offset is in sides, not in pixels.
    auto AppendBillboardTriangles(std::vector<Vertex>& out, std::span<const Vec2> points, const Vec3& anchor, const Vec3& right, const Vec3& up, float size,
        const Vec2& offset, const Color& color) -> void;

    // Appends the contours of an icon as the segments of a line list (each one closed), placed like AppendBillboardTriangles.
    auto AppendBillboardOutline(std::vector<Vertex>& out, const Icon& icon, const Vec3& anchor, const Vec3& right, const Vec3& up, float size,
        const Vec2& offset, const Color& color) -> void;

    // Appends the wire outline of a cone: a circle at its far end and some lines from the apex to it.
    // param slantLength: Length of each line from the apex, so the circle sits at slantLength * cos(halfAngle) along the axis.
    // param halfAngle: Radians.
    auto AppendCone(std::vector<Vertex>& out, const Vec3& apex, const Vec3& axis, float halfAngle, float slantLength,
        int lines, const Color& color) -> void;
}