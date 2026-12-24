export module Tests.Support.SolidView;

import Common.Math.Type;
import Common.Math.System;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Common::Math::System::Cross;
    using Common::Math::System::Dot;
    using Common::Math::System::Normalize;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
}

export namespace Tests::Support::SolidView
{
    struct Color
    {
        std::uint8_t Red{};
        std::uint8_t Green{};
        std::uint8_t Blue{};
    };

    // Where a drawing is seen from: the way of the viewer and what is up, and the place in the middle. Without perspective.
    struct View
    {
        Vec3 Toward{ 1.0f, 0.0f, 0.0f };
        Vec3 Up{ 0.0f, 0.0f, 1.0f };
        Vec3 Middle{};

        // World units from the bottom to the top.
        float Shown{ 0.9f };
        std::size_t Width{};
        std::size_t Height{};
    };

    // return: The way of the viewer that goes around the model from the front (0) to its left (90 degrees).
    auto TowardAt(double degrees) -> Vec3
    {
        const double angle{ degrees * std::numbers::pi / 180.0 };
        return Vec3{ static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)), 0.0f };
    }

    // Draws triangles shaded by how they face the light, over the background and the floor, drawn at twice the size and made smaller to have soft edges.
    // param places: The corners, and colors: one per triangle.
    // param isFloorShown: Draws the line of the floor (height 0) and its marks every quarter of a world unit, for a view from the side.
    // return: Rows from the top, three bytes per pixel.
    auto DrawSolid(const View& view, std::span<const Vec3> places, std::span<const std::array<std::uint32_t, 3>> triangles, std::span<const Color> colors,
        bool isFloorShown) -> std::vector<std::uint8_t>
    {
        constexpr std::size_t k_Finer{ 2 };
        constexpr Color k_Background{ 250, 250, 248 };
        constexpr Color k_Floor{ 170, 170, 164 };
        constexpr float k_Mark{ 0.25f };
        constexpr float k_Dark{ 0.35f };

        const std::size_t width{ view.Width * k_Finer };
        const std::size_t height{ view.Height * k_Finer };
        const float scale{ static_cast<float>(height) / view.Shown };
        const Vec3 right{ Normalize(Cross(view.Up, view.Toward)) };
        const Vec3 light{ Normalize(Vec3{ view.Toward.X + (0.5f * view.Up.X) - (0.4f * right.X), view.Toward.Y + (0.5f * view.Up.Y) - (0.4f * right.Y),
            view.Toward.Z + (0.5f * view.Up.Z) - (0.4f * right.Z) }) };

        std::vector<Color> pixels(width * height, k_Background);
        if (isFloorShown)
        {
            const auto row{ static_cast<std::ptrdiff_t>((static_cast<float>(height) / 2.0f) + (view.Middle.Z * scale)) };
            const float across{ Dot(view.Middle, right) };
            for (std::size_t column{ 0 }; column < width; ++column)
            {
                const float along{ ((static_cast<float>(column) - (static_cast<float>(width) / 2.0f)) / scale) + across };
                const bool isMark{ std::abs(along - (std::round(along / k_Mark) * k_Mark)) * scale < static_cast<float>(k_Finer) / 2.0f };
                const std::ptrdiff_t deep{ static_cast<std::ptrdiff_t>(isMark ? k_Finer * 6 : k_Finer) };
                for (std::ptrdiff_t down{ 0 }; down < deep; ++down)
                {
                    if (row + down >= 0 && row + down < static_cast<std::ptrdiff_t>(height)) pixels[(static_cast<std::size_t>(row + down) * width) + column] = k_Floor;
                }
            }
        }

        // Each corner as columns, rows and how near it is.
        std::vector<Vec3> corners{};
        corners.reserve(places.size());
        for (const Vec3& place : places)
        {
            const Vec3 away{ Subtract(place, view.Middle) };
            corners.push_back(Vec3{ (static_cast<float>(width) / 2.0f) + (Dot(away, right) * scale), (static_cast<float>(height) / 2.0f) - (Dot(away, view.Up) * scale),
                Dot(away, view.Toward) });
        }

        std::vector<float> nearest(width * height, -std::numeric_limits<float>::infinity());
        for (std::size_t index{ 0 }; index < triangles.size(); ++index)
        {
            const auto& [first, second, third]{ triangles[index] };
            const Vec3& a{ corners[first] };
            const Vec3& b{ corners[second] };
            const Vec3& c{ corners[third] };
            const float area{ ((b.X - a.X) * (c.Y - a.Y)) - ((b.Y - a.Y) * (c.X - a.X)) };
            if (std::abs(area) < 1e-6f) continue;

            // Both sides are drawn: the sheets of the armor are open.
            const Vec3 normal{ Normalize(Cross(Subtract(places[second], places[first]), Subtract(places[third], places[first]))) };
            const float facing{ Dot(normal, view.Toward) < 0.0f ? -Dot(normal, light) : Dot(normal, light) };
            const float shade{ k_Dark + ((1.0f - k_Dark) * (std::max)(facing, 0.0f)) };
            const Color& base{ colors[index] };
            const Color shaded{ static_cast<std::uint8_t>(static_cast<float>(base.Red) * shade), static_cast<std::uint8_t>(static_cast<float>(base.Green) * shade),
                static_cast<std::uint8_t>(static_cast<float>(base.Blue) * shade) };

            const auto from = [](float value) -> std::size_t { return static_cast<std::size_t>((std::max)(std::floor(value), 0.0f)); };
            const auto to = [](float value, std::size_t limit) -> std::size_t { return static_cast<std::size_t>(std::clamp(std::ceil(value) + 1.0f, 0.0f, static_cast<float>(limit))); };
            for (std::size_t row{ from((std::min)({ a.Y, b.Y, c.Y })) }; row < to((std::max)({ a.Y, b.Y, c.Y }), height); ++row)
            {
                for (std::size_t column{ from((std::min)({ a.X, b.X, c.X })) }; column < to((std::max)({ a.X, b.X, c.X }), width); ++column)
                {
                    const float x{ static_cast<float>(column) + 0.5f };
                    const float y{ static_cast<float>(row) + 0.5f };
                    const float shareB{ (((x - a.X) * (c.Y - a.Y)) - ((y - a.Y) * (c.X - a.X))) / area };
                    const float shareC{ (((b.X - a.X) * (y - a.Y)) - ((b.Y - a.Y) * (x - a.X))) / area };
                    if (shareB < 0.0f || shareC < 0.0f || shareB + shareC > 1.0f) continue;

                    const float near{ a.Z + (shareB * (b.Z - a.Z)) + (shareC * (c.Z - a.Z)) };
                    float& before{ nearest[(row * width) + column] };
                    if (near <= before) continue;
                    before = near;
                    pixels[(row * width) + column] = shaded;
                }
            }
        }

        std::vector<std::uint8_t> image{};
        image.reserve(view.Width * view.Height * 3);
        for (std::size_t row{ 0 }; row < view.Height; ++row)
        {
            for (std::size_t column{ 0 }; column < view.Width; ++column)
            {
                std::array<std::uint32_t, 3> sum{};
                for (std::size_t part{ 0 }; part < k_Finer * k_Finer; ++part)
                {
                    const Color& pixel{ pixels[(((row * k_Finer) + (part / k_Finer)) * width) + (column * k_Finer) + (part % k_Finer)] };
                    sum[0] += pixel.Red;
                    sum[1] += pixel.Green;
                    sum[2] += pixel.Blue;
                }
                for (const std::uint32_t channel : sum) image.push_back(static_cast<std::uint8_t>(channel / (k_Finer * k_Finer)));
            }
        }
        return image;
    }
}