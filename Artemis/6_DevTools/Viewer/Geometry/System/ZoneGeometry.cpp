module DevTools.Viewer.Geometry.System;

import Common.Math.Type;
import Common.Math.System;
import std;

namespace
{
    namespace VecMath = Common::Math::System;

    using Engine::Render::Type::Vertex;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Geometry::Type::Icon;
    using Engine::Render::Type::ScaledLineWidth;
    using DevTools::Viewer::Style::Type::Color;
    using Common::ZoneShape::Type::ZoneShape;
    using Common::ZoneShape::Type::ZoneShapeKind;

    using Common::Math::Type::k_TwoPi;

    constexpr int k_CylinderSegments{ 24 };
    constexpr float k_HeadLength{ 0.45f };
    constexpr float k_HeadWidth{ 0.2f };
    constexpr float k_Minimum{ 1e-5f };
    // Twice the area under which a piece cut from an icon triangle is a sliver and is dropped.
    constexpr float k_MinimumPieceArea{ 1e-9f };

    // return: The part of a triangle on one side of the line y = height, as a convex polygon (Sutherland-Hodgman). Empty when nothing is left.
    auto ClipTriangle(const std::array<Vec2, 3>& triangle, float height, bool isBelow) -> std::vector<Vec2>
    {
        const auto isInside = [&](const Vec2& p) { return isBelow ? p.Y <= height : p.Y >= height; };
        const auto crossing = [&](const Vec2& a, const Vec2& b)
        {
            const float t{ (height - a.Y) / (b.Y - a.Y) };
            return Vec2{ a.X + (b.X - a.X) * t, height };
        };

        std::vector<Vec2> polygon{};
        for (std::size_t i{ 0 }; i < 3; ++i)
        {
            const Vec2& current{ triangle[i] };
            const Vec2& previous{ triangle[(i + 2) % 3] };

            if (isInside(current))
            {
                if (!isInside(previous)) polygon.push_back(crossing(previous, current));
                polygon.push_back(current);
            }
            else if (isInside(previous))
            {
                polygon.push_back(crossing(previous, current));
            }
        }

        return polygon;
    }

    // Appends a convex polygon as a fan of triangles, without the ones that have no area.
    auto AppendFan(std::vector<Vec2>& out, const std::vector<Vec2>& polygon) -> void
    {
        for (std::size_t i{ 1 }; i + 1 < polygon.size(); ++i)
        {
            const Vec2& a{ polygon[0] };
            const Vec2& b{ polygon[i] };
            const Vec2& c{ polygon[i + 1] };
            const float twiceArea{ (b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X) };
            if (twiceArea <= k_MinimumPieceArea) continue;

            out.push_back(a);
            out.push_back(b);
            out.push_back(c);
        }
    }

    auto BillboardPoint(const Vec2& p, const Vec3& anchor, const Vec3& right, const Vec3& up, float size, const Vec2& offset, const Color& color) -> Vertex
    {
        const float x{ (p.X + offset.X) * size };
        const float y{ (p.Y + offset.Y) * size };
        return Vertex{ anchor.X + right.X * x + up.X * y, anchor.Y + right.Y * x + up.Y * y, anchor.Z + right.Z * x + up.Z * y, color.R, color.G, color.B };
    }

    struct Basis
    {
        Vec3 Right{};
        Vec3 Forward{};
        Vec3 Up{};
    };

    // Builds an orthonormal basis. The up direction is corrected so it is perpendicular to forward.
    auto MakeBasis(const Vec3& forward, const Vec3& up) -> Basis
    {
        Basis basis{};
        basis.Forward = VecMath::Normalize(forward);
        basis.Up = VecMath::Normalize(up);
        basis.Right = VecMath::Normalize(VecMath::Cross(basis.Forward, basis.Up));
        basis.Up = VecMath::Normalize(VecMath::Cross(basis.Right, basis.Forward));
        return basis;
    }

    // Converts offsets along the basis axes, measured from the center, to a world position.
    auto ToWorld(const Vec3& center, const Basis& basis,
        float right, float forward, float up) -> Vec3
    {
        return Vec3{
            center.X + basis.Right.X * right + basis.Forward.X * forward + basis.Up.X * up,
            center.Y + basis.Right.Y * right + basis.Forward.Y * forward + basis.Up.Y * up,
            center.Z + basis.Right.Z * right + basis.Forward.Z * forward + basis.Up.Z * up };
    }

    auto MakeVertex(const Vec3& position, const Color& color) -> Vertex
    {
        return Vertex{ position.X, position.Y, position.Z, color.R, color.G, color.B };
    }

    // return: A basis whose Right and Up are perpendicular to the axis, whatever its direction.
    auto BasisAround(const Vec3& axis) -> Basis
    {
        const bool isVertical{ std::fabs(VecMath::Normalize(axis).Z) > 0.99f };
        return MakeBasis(axis, isVertical ? Vec3{ 1.0f, 0.0f, 0.0f } : Vec3{ 0.0f, 0.0f, 1.0f });
    }

    auto AppendHead(std::vector<Vertex>& out, const Vec3& tip, const Vec3& direction, const Color& color) -> void
    {
        const Basis basis{ BasisAround(direction) };
        const Vec3 baseCenter{ VecMath::Subtract(tip, VecMath::Scale(direction, k_HeadLength)) };

        for (const Vec3& side : { basis.Right, basis.Up })
        {
            const Vec3 offset{ VecMath::Scale(side, k_HeadWidth) };

            out.push_back(MakeVertex(tip, color));
            out.push_back(MakeVertex(VecMath::Add(baseCenter, offset), color));
            out.push_back(MakeVertex(tip, color));
            out.push_back(MakeVertex(VecMath::Subtract(baseCenter, offset), color));
        }
    }
}

namespace DevTools::Viewer::Geometry::System
{
    auto AppendLine(std::vector<Vertex>& out, const Vec3& from, const Vec3& to, const Color& color) -> void
    {
        out.push_back(MakeVertex(from, color));
        out.push_back(MakeVertex(to, color));
    }

    auto AppendDashes(std::vector<Vertex>& out, const Vec3& from, const Vec3& to, const Color& color, float dashLength, float gapLength) -> void
    {
        const Vec3 delta{ VecMath::Subtract(to, from) };
        const float length{ VecMath::Length(delta) };
        if (length < k_Minimum || dashLength <= 0.0f) return;

        const Vec3 direction{ VecMath::Scale(delta, 1.0f / length) };

        for (float at{ 0.0f }; at < length; at += dashLength + (std::max)(gapLength, 0.0f))
        {
            const float end{ (std::min)(at + dashLength, length) };
            AppendLine(out, VecMath::Add(from, VecMath::Scale(direction, at)), VecMath::Add(from, VecMath::Scale(direction, end)), color);
        }
    }

    auto AppendFreeSpace(std::vector<Vertex>& border, std::vector<Vertex>& fill, const Vec3& origin, std::span<const Vec3> tips,
        const Color& color) -> void
    {
        if (tips.size() < 3) return;

        for (std::size_t index{ 0 }; index < tips.size(); ++index)
        {
            const Vec3& tip{ tips[index] };
            const Vec3& next{ tips[(index + 1) % tips.size()] };

            AppendLine(border, tip, next, color);

            fill.push_back(MakeVertex(origin, color));
            fill.push_back(MakeVertex(tip, color));
            fill.push_back(MakeVertex(next, color));
        }
    }

    auto AppendPennant(std::vector<Vertex>& lines, std::vector<Vertex>& fill, const Vec3& base, const Vec3& direction, float mastHeight, bool isFilled,
        const Color& color) -> void
    {
        const float horizontal{ std::sqrt(direction.X * direction.X + direction.Y * direction.Y) };
        const Vec3 side{ horizontal < k_Minimum ? Vec3{ 0.0f, 1.0f, 0.0f } : Vec3{ -direction.Y / horizontal, direction.X / horizontal, 0.0f } };

        const Vec3 top{ base.X, base.Y, base.Z + mastHeight };
        const Vec3 middle{ top.X, top.Y, top.Z - 0.5f * mastHeight };
        const Vec3 tip{ top.X + side.X * 0.6f * mastHeight, top.Y + side.Y * 0.6f * mastHeight, top.Z - 0.25f * mastHeight };

        AppendLine(lines, base, top, color);
        AppendLine(lines, top, middle, color);
        AppendLine(lines, middle, tip, color);
        AppendLine(lines, tip, top, color);

        if (!isFilled) return;

        for (const Vec3& point : { top, middle, tip, top, tip, middle }) fill.push_back(MakeVertex(point, color));
    }

    auto AppendProbeBar(std::vector<Vertex>& out, const Vec3& center, const Vec3& direction, float halfWidth, const Color& color) -> void
    {
        const Vec3 side{ VecMath::Cross(VecMath::Normalize(direction), Vec3{ 0.0f, 0.0f, 1.0f }) };
        if (VecMath::Length(side) < k_Minimum) return;

        const Vec3 offset{ VecMath::Scale(VecMath::Normalize(side), halfWidth) };
        AppendLine(out, VecMath::Subtract(center, offset), VecMath::Add(center, offset), color);
    }

    auto AppendRayTip(std::vector<Vertex>& out, const Vec3& at, bool isHit, float halfSize, float radius, int segments, const Color& color) -> void
    {
        if (isHit) AppendCross(out, at, halfSize, color);
        else AppendCircle(out, at, Vec3{ 0.0f, 0.0f, 1.0f }, radius, segments, color);
    }

    auto AppendConeBand(std::vector<Vertex>& out, const Vec3& apex, const Vec3& axis, float halfAngle, float slantLength,
        int segments, int band, int bandCount, const Color& color) -> void
    {
        if (segments < 3 || bandCount < 1 || band < 0 || band >= bandCount) return;

        const Basis basis{ BasisAround(axis) };
        const float nearSlant{ slantLength * static_cast<float>(band) / static_cast<float>(bandCount) };
        const float farSlant{ slantLength * static_cast<float>(band + 1) / static_cast<float>(bandCount) };

        const auto pointAt = [&](float slant, int index) -> Vec3
        {
            const float angle{ k_TwoPi * static_cast<float>(index) / static_cast<float>(segments) };
            const float radius{ slant * std::sin(halfAngle) };
            return ToWorld(apex, basis, radius * std::cos(angle), slant * std::cos(halfAngle), radius * std::sin(angle));
        };

        for (int index{ 0 }; index < segments; ++index)
        {
            const Vec3 nearA{ pointAt(nearSlant, index) };
            const Vec3 nearB{ pointAt(nearSlant, index + 1) };
            const Vec3 farA{ pointAt(farSlant, index) };
            const Vec3 farB{ pointAt(farSlant, index + 1) };

            for (const Vec3& point : { nearA, farA, farB, nearA, farB, nearB }) out.push_back(MakeVertex(point, color));
        }
    }

    auto AppendArrow(std::vector<Vertex>& out, const Vec3& from, const Vec3& to, const Color& color, bool dashed) -> void
    {
        const Vec3 delta{ VecMath::Subtract(to, from) };
        const float length{ VecMath::Length(delta) };
        if (length < k_Minimum) return;

        const Vec3 direction{ VecMath::Scale(delta, 1.0f / length) };

        if (!dashed)
        {
            AppendLine(out, from, to, color);
        }
        else
        {
            AppendDashes(out, from, to, color, k_DashLength, k_DashGap);
        }

        AppendHead(out, to, direction, color);
    }

    auto AppendCircle(std::vector<Vertex>& out, const Vec3& center, const Vec3& normal, float radius,
        int segments, const Color& color) -> void
    {
        if (segments < 3) return;

        const Basis basis{ BasisAround(normal) };
        const auto pointAt = [&](int index) -> Vec3
        {
            const float angle{ k_TwoPi * static_cast<float>(index) / static_cast<float>(segments) };
            return ToWorld(center, basis, radius * std::cos(angle), 0.0f, radius * std::sin(angle));
        };

        for (int index{ 0 }; index < segments; ++index)
        {
            AppendLine(out, pointAt(index), pointAt(index + 1), color);
        }
    }

    auto AppendCross(std::vector<Vertex>& out, const Vec3& center, float halfSize, const Color& color) -> void
    {
        AppendLine(out, Vec3{ center.X - halfSize, center.Y, center.Z }, Vec3{ center.X + halfSize, center.Y, center.Z }, color);
        AppendLine(out, Vec3{ center.X, center.Y - halfSize, center.Z }, Vec3{ center.X, center.Y + halfSize, center.Z }, color);
        AppendLine(out, Vec3{ center.X, center.Y, center.Z - halfSize }, Vec3{ center.X, center.Y, center.Z + halfSize }, color);
    }

    auto AppendCone(std::vector<Vertex>& out, const Vec3& apex, const Vec3& axis, float halfAngle, float slantLength,
        int lines, const Color& color) -> void
    {
        if (lines < 1) return;

        const Basis basis{ BasisAround(axis) };
        const float along{ slantLength * std::cos(halfAngle) };
        const float radius{ slantLength * std::sin(halfAngle) };
        const Vec3 center{ ToWorld(apex, basis, 0.0f, along, 0.0f) };

        AppendCircle(out, center, axis, radius, k_CylinderSegments, color);

        for (int index{ 0 }; index < lines; ++index)
        {
            const float angle{ k_TwoPi * static_cast<float>(index) / static_cast<float>(lines) };
            AppendLine(out, apex, ToWorld(apex, basis, radius * std::cos(angle), along, radius * std::sin(angle)), color);
        }
    }

    auto AppendSolid(std::vector<Vertex>& out, const Vec3& position,
        const Vec3& forward, const Vec3& up, const ZoneShape& zone,
        const Color& color) -> void
    {
        const Basis basis = MakeBasis(forward, up);

        const float top = zone.Top;
        const float bottom = -zone.Bottom;

        auto world = [&](float right, float forwardOffset, float upOffset)
        {
            return ToWorld(position, basis, right, forwardOffset, upOffset);
        };

        auto push = [&](const Vec3& point)
        {
            out.push_back(MakeVertex(point, color));
        };

        if (zone.Kind == ZoneShapeKind::Cylinder)
        {
            const float radius = zone.Radius;

            for (int i = 0; i < k_CylinderSegments; ++i)
            {
                const float angle0 = (static_cast<float>(i) / k_CylinderSegments) * k_TwoPi;
                const float angle1 = (static_cast<float>(i + 1) / k_CylinderSegments) * k_TwoPi;

                const float x0 = std::cos(angle0) * radius, y0 = std::sin(angle0) * radius;
                const float x1 = std::cos(angle1) * radius, y1 = std::sin(angle1) * radius;

                const Vec3 bottomLeft = world(x0, y0, bottom);
                const Vec3 bottomRight = world(x1, y1, bottom);
                const Vec3 topLeft = world(x0, y0, top);
                const Vec3 topRight = world(x1, y1, top);

                push(bottomLeft); push(bottomRight); push(topRight);
                push(bottomLeft); push(topRight); push(topLeft);

                push(world(0.0f, 0.0f, top)); push(topLeft); push(topRight);

                push(world(0.0f, 0.0f, bottom)); push(bottomRight); push(bottomLeft);
            }
        }
        else if (zone.Kind == ZoneShapeKind::Box)
        {
            const float halfWidth = zone.Radius * 0.5f;
            const float halfLength = zone.Length * 0.5f;

            const std::array<Vec3, 8> corner = {
                world(-halfWidth, -halfLength, bottom), world(halfWidth, -halfLength, bottom),
                world(halfWidth, halfLength, bottom), world(-halfWidth, halfLength, bottom),
                world(-halfWidth, -halfLength, top), world(halfWidth, -halfLength, top),
                world(halfWidth, halfLength, top), world(-halfWidth, halfLength, top)
            };

            auto quad = [&](int a, int b, int c, int d)
            {
                push(corner[a]); push(corner[b]); push(corner[c]);
                push(corner[a]); push(corner[c]); push(corner[d]);
            };

            quad(0, 1, 2, 3);
            quad(4, 5, 6, 7);
            quad(0, 1, 5, 4);
            quad(2, 3, 7, 6);
            quad(1, 2, 6, 5);
            quad(3, 0, 4, 7);
        }
    }

    auto IconTestCycle(double seconds) -> float
    {
        double phase{ std::fmod(seconds, k_IconTestCyclePeriod) / k_IconTestCyclePeriod };
        if (phase < 0.0) phase += 1.0;

        return static_cast<float>(phase < 0.5 ? phase * 2.0 : 2.0 - phase * 2.0);
    }

    auto IconWorldSize(float sizePx, std::uint32_t targetHeight, float depth, float focalY) -> float
    {
        if (targetHeight == 0 || !(focalY > 0.0f) || !(depth > 0.0f) || !(sizePx > 0.0f)) return 0.0f;

        return ScaledLineWidth(sizePx, targetHeight) * depth / (focalY * 0.5f * static_cast<float>(targetHeight));
    }

    auto ClipIconAtHeight(const Icon& icon, float fraction, std::vector<Vec2>& below, std::vector<Vec2>& above) -> void
    {
        const float fill{ IconFillOf(fraction) };
        const float height{ -0.5f + fill };

        for (std::size_t i{ 0 }; i + 2 < icon.Indices.size(); i += 3)
        {
            const std::array<Vec2, 3> triangle{ icon.Vertices[icon.Indices[i]], icon.Vertices[icon.Indices[i + 1]], icon.Vertices[icon.Indices[i + 2]] };

            // note: At the ends nothing is cut, so a full or an empty icon keeps its triangles as they are.
            if (fill <= 0.0f)
            {
                above.insert(above.end(), triangle.begin(), triangle.end());
                continue;
            }

            if (fill >= 1.0f)
            {
                below.insert(below.end(), triangle.begin(), triangle.end());
                continue;
            }

            AppendFan(below, ClipTriangle(triangle, height, true));
            AppendFan(above, ClipTriangle(triangle, height, false));
        }
    }

    auto AppendBillboardTriangles(std::vector<Vertex>& out, std::span<const Vec2> points, const Vec3& anchor, const Vec3& right, const Vec3& up, float size,
        const Vec2& offset, const Color& color) -> void
    {
        for (const Vec2& p : points) out.push_back(BillboardPoint(p, anchor, right, up, size, offset, color));
    }

    auto AppendBillboardOutline(std::vector<Vertex>& out, const Icon& icon, const Vec3& anchor, const Vec3& right, const Vec3& up, float size,
        const Vec2& offset, const Color& color) -> void
    {
        for (const auto& contour : icon.Contours)
        {
            for (std::size_t i{ 0 }; i < contour.Count; ++i)
            {
                const Vec2& a{ icon.Vertices[contour.First + i] };
                const Vec2& b{ icon.Vertices[contour.First + (i + 1) % contour.Count] };
                out.push_back(BillboardPoint(a, anchor, right, up, size, offset, color));
                out.push_back(BillboardPoint(b, anchor, right, up, size, offset, color));
            }
        }
    }

    auto VelocityArrowLength(const Vec3& velocity, float seconds) -> float
    {
        if (!std::isfinite(velocity.X) || !std::isfinite(velocity.Y)) return 0.0f;

        const float speed{ std::hypot(velocity.X, velocity.Y) };
        return speed < k_VelocityMinSpeed ? 0.0f : speed * seconds;
    }

    auto AppendVelocityArrow(std::vector<Vertex>& out, const Vec3& from, const Vec3& velocity, float seconds, const Color& color) -> void
    {
        const float length{ VelocityArrowLength(velocity, seconds) };
        if (!(length > 0.0f)) return;

        const float speed{ std::hypot(velocity.X, velocity.Y) };
        const float dx{ velocity.X / speed };
        const float dy{ velocity.Y / speed };
        const Vec3 tip{ from.X + dx * length, from.Y + dy * length, from.Z };

        // note: The arms go back from the tip: (back + side) and (back - side) over the square root of two are at 45 degrees to the shaft.
        const float arm{ (std::min)(k_VelocityChevronLength, length) * 0.70710678f };
        const Vec3 left{ tip.X + (-dx - dy) * arm, tip.Y + (-dy + dx) * arm, tip.Z };
        const Vec3 right{ tip.X + (-dx + dy) * arm, tip.Y + (-dy - dx) * arm, tip.Z };

        AppendLine(out, from, tip, color);
        AppendLine(out, tip, left, color);
        AppendLine(out, tip, right, color);
    }
}