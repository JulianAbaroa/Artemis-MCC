module DevTools.Viewer.Recap.System;
import :Ribbon;

import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using DevTools::Viewer::Recap::Type::RecapStroke;
    using DevTools::Viewer::Recap::Type::RibbonPoint;
    using DevTools::Viewer::Recap::Type::RibbonVertex;

    using DevTools::Viewer::Recap::Type::k_RibbonSides;

    // How many times its half width a corner of the ribbon may reach.
    constexpr float k_MaxMiter{ 2.0f };
    constexpr float k_MinLength{ 1e-3f };
    // A piece of a dashed line longer than this, in pixels, is of a point far out of the screen and is not drawn.
    constexpr float k_MaxDashed{ 8192.0f };
    // Width of the edge that fades, in pixels.
    constexpr float k_SoftEdge{ 1.0f };

    // return: The unit vector to the left of the way from a to b, nothing when they are the same point.
    auto NormalOf(const Vec2& a, const Vec2& b) -> std::optional<Vec2>
    {
        const float x{ b.X - a.X };
        const float y{ b.Y - a.Y };
        const float length{ std::sqrt(x * x + y * y) };
        if (length < k_MinLength) return std::nullopt;

        return Vec2{ -y / length, x / length };
    }

    // return: The direction and reach of the side of the ribbon at a corner between two pieces.
    auto MiterOf(const Vec2& before, const Vec2& after) -> Vec2
    {
        const float x{ before.X + after.X };
        const float y{ before.Y + after.Y };
        const float squared{ x * x + y * y };

        // note: The way turns back on itself: there is no corner to reach.
        if (squared < k_MinLength) return after;

        const float scale{ (std::min)(2.0f / squared, k_MaxMiter / std::sqrt(squared)) };
        return Vec2{ x * scale, y * scale };
    }
}

namespace DevTools::Viewer::Recap::System
{
    auto ThinRibbon(std::span<const RibbonPoint> points, float minDistance) -> std::vector<RibbonPoint>
    {
        std::vector<RibbonPoint> kept{};

        for (std::size_t i{ 0 }; i < points.size(); ++i)
        {
            const bool isLast{ i + 1 == points.size() };
            if (!kept.empty())
            {
                const float x{ points[i].Position.X - kept.back().Position.X };
                const float y{ points[i].Position.Y - kept.back().Position.Y };
                const bool isNear{ x * x + y * y < minDistance * minDistance };

                if (isNear && !isLast) continue;
                if (isNear && kept.size() > 1) kept.pop_back();
            }

            kept.push_back(points[i]);
        }

        return kept;
    }

    auto MakeRibbon(std::span<const RibbonPoint> points, float width) -> std::vector<RibbonVertex>
    {
        if (points.size() < 2) return {};

        std::vector<RibbonVertex> vertices{};
        vertices.reserve(points.size() * k_RibbonSides);

        std::optional<Vec2> before{};
        for (std::size_t i{ 0 }; i < points.size(); ++i)
        {
            const std::optional<Vec2> after{ i + 1 < points.size() ? NormalOf(points[i].Position, points[i + 1].Position) : std::nullopt };
            const Vec2 side{ before && after ? MiterOf(*before, *after) : after.value_or(before.value_or(Vec2{ 0.0f, 1.0f })) };
            const Vec2& at{ points[i].Position };

            const float wide{ width * points[i].Width };
            const float half{ (std::max)(wide, 1.0f) * 0.5f };
            const float core{ (std::max)(half - k_SoftEdge * 0.5f, 0.0f) };
            const float edge{ half + k_SoftEdge * 0.5f };
            const float alpha{ points[i].Strength * std::clamp(wide, 0.0f, 1.0f) };

            vertices.push_back(RibbonVertex{ .Position = { at.X + side.X * edge, at.Y + side.Y * edge }, .Alpha = 0.0f });
            vertices.push_back(RibbonVertex{ .Position = { at.X + side.X * core, at.Y + side.Y * core }, .Alpha = alpha });
            vertices.push_back(RibbonVertex{ .Position = { at.X - side.X * core, at.Y - side.Y * core }, .Alpha = alpha });
            vertices.push_back(RibbonVertex{ .Position = { at.X - side.X * edge, at.Y - side.Y * edge }, .Alpha = 0.0f });

            if (after) before = after;
        }

        return vertices;
    }

    auto MakeDashes(std::span<const Vec2> points, float on, float off) -> std::vector<RecapStroke>
    {
        std::vector<RecapStroke> strokes{};
        if (on <= 0.0f || off <= 0.0f) return strokes;

        bool isOn{ true };
        float left{ on };
        for (std::size_t i{ 1 }; i < points.size(); ++i)
        {
            const Vec2& from{ points[i - 1] };
            const Vec2& to{ points[i] };
            const float length{ std::sqrt((to.X - from.X) * (to.X - from.X) + (to.Y - from.Y) * (to.Y - from.Y)) };
            if (length < k_MinLength || length > k_MaxDashed) continue;

            const auto at = [&from, &to, length](float distance) -> Vec2
            {
                return Vec2{ from.X + (to.X - from.X) * distance / length, from.Y + (to.Y - from.Y) * distance / length };
            };

            float walked{ 0.0f };
            while (length - walked > k_MinLength)
            {
                const float step{ (std::min)(left, length - walked) };
                if (isOn) strokes.push_back(RecapStroke{ .From = at(walked), .To = at(walked + step) });

                walked += step;
                left -= step;
                if (left > k_MinLength) continue;

                isOn = !isOn;
                left = isOn ? on : off;
            }
        }

        return strokes;
    }
}