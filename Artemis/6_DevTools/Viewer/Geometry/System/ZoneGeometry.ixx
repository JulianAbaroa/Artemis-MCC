export module DevTools.Viewer.Geometry.System;

import Common.Math.Type;
import Common.ZoneShape.Type;
import Engine.Render.Type;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Engine::Render::Type::Vertex;
    using Common::Math::Type::Vec3;
    using Common::ZoneShape::Type::ZoneShape;
    using DevTools::Viewer::Style::Type::Color;
}

export namespace DevTools::Viewer::Geometry::System
{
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

    // Appends the free space polygon of a ring of rays (D403): its border as lines (tip i to tip i + 1, closed) and its fill as triangles from the origin
    // to each pair of tips, in the plane of the rays. The tips must be in order around the origin. Fewer than 3 tips add nothing.
    auto AppendFreeSpace(std::vector<Vertex>& border, std::vector<Vertex>& fill, const Vec3& origin, std::span<const Vec3> tips,
        const Color& color) -> void;

    // Appends the bar of a probe: a horizontal segment centered on the tip of its ray, perpendicular to the ray, halfWidth to each side. A ray along the
    // vertical has no horizontal side and adds nothing.
    auto AppendProbeBar(std::vector<Vertex>& out, const Vec3& center, const Vec3& direction, float halfWidth, const Color& color) -> void;

    // Appends the mark of a ray that found nothing: an X of two diagonals in the plane perpendicular to the axis, halfSize from the center to each corner.
    auto AppendXMark(std::vector<Vertex>& out, const Vec3& center, const Vec3& axis, float halfSize, const Color& color) -> void;

    // Appends a reticle: a ring of the radius in the plane perpendicular to the normal and a small cross at its center.
    auto AppendReticle(std::vector<Vertex>& out, const Vec3& center, const Vec3& normal, float radius, int segments, const Color& color) -> void;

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

    // Appends the wire outline of a cone: a circle at its far end and some lines from the apex to it.
    // param slantLength: Length of each line from the apex, so the circle sits at slantLength * cos(halfAngle) along the axis.
    // param halfAngle: Radians.
    auto AppendCone(std::vector<Vertex>& out, const Vec3& apex, const Vec3& axis, float halfAngle, float slantLength,
        int lines, const Color& color) -> void;
}