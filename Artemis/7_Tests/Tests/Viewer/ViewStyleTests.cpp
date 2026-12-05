#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Team.Type;
import Engine.Render.Type;
import DevTools.Viewer.Geometry.System;
import DevTools.Viewer.Style.Type;
import std;

// The pure geometry of the style of the View blocks (D403): the free space polygon, the bar of a probe, the bands of the cone and the marks. They only fill
// vertex lists, so the shapes are checked without a device.

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::Type::Vertex;
    using DevTools::Viewer::Geometry::System::AppendConeBand;
    using DevTools::Viewer::Geometry::System::AppendDashes;
    using DevTools::Viewer::Geometry::System::AppendFreeSpace;
    using DevTools::Viewer::Geometry::System::AppendProbeBar;
    using DevTools::Viewer::Geometry::System::AppendReticle;
    using DevTools::Viewer::Geometry::System::AppendXMark;
    using DevTools::Viewer::Geometry::System::ConeBandAlpha;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfTeam;
    using DevTools::Viewer::Style::Type::k_TeamBlue;
    using DevTools::Viewer::Style::Type::k_TeamRed;
    using DevTools::Viewer::Style::Type::k_ViewAimHit;
    using DevTools::Viewer::Style::Type::k_ViewNavigation;
    using DevTools::Viewer::Style::Type::k_ViewProbes;
    using DevTools::Viewer::Style::Type::k_ViewSight;

    constexpr Color k_Color{ 0.1f, 0.2f, 0.3f };

    auto Position(const Vertex& vertex) -> Vec3
    {
        return Vec3{ vertex.X, vertex.Y, vertex.Z };
    }

    auto Distance(const Vec3& a, const Vec3& b) -> float
    {
        return std::sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y) + (a.Z - b.Z) * (a.Z - b.Z));
    }

    // return: The angle in degrees between two vertices seen from the apex.
    auto AngleAt(const Vec3& apex, const Vec3& a, const Vec3& b) -> float
    {
        const Vec3 u{ a.X - apex.X, a.Y - apex.Y, a.Z - apex.Z };
        const Vec3 v{ b.X - apex.X, b.Y - apex.Y, b.Z - apex.Z };
        const float dot{ u.X * v.X + u.Y * v.Y + u.Z * v.Z };
        const float cosine{ dot / (Distance(Vec3{}, u) * Distance(Vec3{}, v)) };
        return std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 180.0f / std::numbers::pi_v<float>;
    }
}

TEST(ViewStyleTests, EightTipsGiveAnEightSidedBorderAndEightTrianglesFromTheOrigin)
{
    const Vec3 origin{ 1.0f, 2.0f, 3.0f };
    std::array<Vec3, 8> tips{};

    for (std::size_t index{ 0 }; index < tips.size(); ++index)
    {
        const float angle{ static_cast<float>(index) * std::numbers::pi_v<float> / 4.0f };
        tips[index] = Vec3{ origin.X + 5.0f * std::cos(angle), origin.Y + 5.0f * std::sin(angle), origin.Z };
    }

    std::vector<Vertex> border{};
    std::vector<Vertex> fill{};
    AppendFreeSpace(border, fill, origin, tips, k_Color);

    // The border is a closed loop: 8 segments of 2 vertices, each one from a tip to the next and the last back to the first.
    ASSERT_EQ(border.size(), 16u);
    for (std::size_t index{ 0 }; index < 8; ++index)
    {
        EXPECT_EQ(Distance(Position(border[index * 2]), tips[index]), 0.0f) << index;
        EXPECT_EQ(Distance(Position(border[index * 2 + 1]), tips[(index + 1) % 8]), 0.0f) << index;
    }

    // The fill is 8 triangles that start at the origin and use two neighboring tips, all in the plane of the rays.
    ASSERT_EQ(fill.size(), 24u);
    for (std::size_t index{ 0 }; index < 8; ++index)
    {
        EXPECT_EQ(Distance(Position(fill[index * 3]), origin), 0.0f) << index;
        EXPECT_EQ(Distance(Position(fill[index * 3 + 1]), tips[index]), 0.0f) << index;
        EXPECT_EQ(Distance(Position(fill[index * 3 + 2]), tips[(index + 1) % 8]), 0.0f) << index;
        EXPECT_EQ(fill[index * 3 + 1].Z, origin.Z);
    }

    // Colors are the one given.
    EXPECT_EQ(border[0].R, k_Color.R);
    EXPECT_EQ(fill[5].B, k_Color.B);
}

TEST(ViewStyleTests, FewerThanThreeTipsAddNothing)
{
    std::vector<Vertex> border{};
    std::vector<Vertex> fill{};
    const std::array<Vec3, 2> tips{ Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f } };

    AppendFreeSpace(border, fill, Vec3{}, tips, k_Color);

    EXPECT_TRUE(border.empty());
    EXPECT_TRUE(fill.empty());
}

TEST(ViewStyleTests, TheProbeBarIsCenteredOnTheTipHorizontalAndAcrossTheRay)
{
    std::vector<Vertex> out{};
    const Vec3 center{ 4.0f, 1.0f, 0.9f };

    // A ray along +X, level: the bar goes along Y.
    AppendProbeBar(out, center, Vec3{ 1.0f, 0.0f, 0.0f }, 0.3f, k_Color);
    ASSERT_EQ(out.size(), 2u);

    const Vec3 a{ Position(out[0]) };
    const Vec3 b{ Position(out[1]) };
    EXPECT_NEAR(Distance(a, b), 0.6f, 1.0e-5f);
    EXPECT_NEAR((a.X + b.X) * 0.5f, center.X, 1.0e-5f);
    EXPECT_NEAR((a.Y + b.Y) * 0.5f, center.Y, 1.0e-5f);
    EXPECT_NEAR((a.Z + b.Z) * 0.5f, center.Z, 1.0e-5f);
    EXPECT_NEAR(a.Z, b.Z, 1.0e-6f);
    EXPECT_NEAR(a.X, b.X, 1.0e-6f);

    // A ray along a diagonal: the bar is still horizontal and perpendicular to the ray.
    out.clear();
    const Vec3 diagonal{ 0.6f, 0.8f, 0.0f };
    AppendProbeBar(out, center, diagonal, 0.5f, k_Color);
    ASSERT_EQ(out.size(), 2u);

    const Vec3 along{ Position(out[1]).X - Position(out[0]).X, Position(out[1]).Y - Position(out[0]).Y, Position(out[1]).Z - Position(out[0]).Z };
    EXPECT_NEAR(along.X * diagonal.X + along.Y * diagonal.Y, 0.0f, 1.0e-5f);
    EXPECT_NEAR(along.Z, 0.0f, 1.0e-6f);

    // A vertical ray has no horizontal side.
    out.clear();
    AppendProbeBar(out, center, Vec3{ 0.0f, 0.0f, 1.0f }, 0.3f, k_Color);
    EXPECT_TRUE(out.empty());
}

TEST(ViewStyleTests, TheBandsOfTheConeFormItsLateralSurfaceAndTheirOpacityFallsWithTheDistance)
{
    const Vec3 apex{ 10.0f, -4.0f, 2.0f };
    const Vec3 axis{ 0.0f, 1.0f, 0.0f };
    const float halfAngle{ 30.0f * std::numbers::pi_v<float> / 180.0f };
    constexpr float k_Slant{ 20.0f };
    constexpr int k_Bands{ 4 };
    constexpr int k_Segments{ 12 };

    for (int band{ 0 }; band < k_Bands; ++band)
    {
        std::vector<Vertex> out{};
        AppendConeBand(out, apex, axis, halfAngle, k_Slant, k_Segments, band, k_Bands, k_ViewSight);

        // Two triangles per segment.
        ASSERT_EQ(out.size(), static_cast<std::size_t>(k_Segments) * 6u) << band;

        const float nearSlant{ k_Slant * static_cast<float>(band) / k_Bands };
        const float farSlant{ k_Slant * static_cast<float>(band + 1) / k_Bands };

        for (const Vertex& vertex : out)
        {
            // Every vertex is on the surface: at a slant length of the band and at the half angle from the axis (the apex of the first band is the exception).
            const float distance{ Distance(apex, Position(vertex)) };
            EXPECT_GE(distance, nearSlant - 1.0e-3f) << band;
            EXPECT_LE(distance, farSlant + 1.0e-3f) << band;

            if (distance > 1.0e-3f)
            {
                const Vec3 onAxis{ apex.X + axis.X, apex.Y + axis.Y, apex.Z + axis.Z };
                EXPECT_NEAR(AngleAt(apex, onAxis, Position(vertex)), 30.0f, 1.0e-2f) << band;
            }
        }
    }

    // Out of range: nothing.
    std::vector<Vertex> none{};
    AppendConeBand(none, apex, axis, halfAngle, k_Slant, k_Segments, k_Bands, k_Bands, k_ViewSight);
    AppendConeBand(none, apex, axis, halfAngle, k_Slant, k_Segments, -1, k_Bands, k_ViewSight);
    AppendConeBand(none, apex, axis, halfAngle, k_Slant, 2, 0, k_Bands, k_ViewSight);
    EXPECT_TRUE(none.empty());

    // The opacity goes from the near value to the far one, at the middle of each band, never up.
    float previous{ 2.0f };
    for (int band{ 0 }; band < k_Bands; ++band)
    {
        const float alpha{ ConeBandAlpha(band, k_Bands, 0.4f, 0.0f) };
        EXPECT_LT(alpha, previous);
        EXPECT_LE(alpha, 0.4f);
        EXPECT_GE(alpha, 0.0f);
        previous = alpha;
    }

    EXPECT_NEAR(ConeBandAlpha(0, 4, 0.4f, 0.0f), 0.35f, 1.0e-6f);
    EXPECT_NEAR(ConeBandAlpha(3, 4, 0.4f, 0.0f), 0.05f, 1.0e-6f);
    EXPECT_EQ(ConeBandAlpha(2, 0, 0.4f, 0.0f), 0.4f);
}

TEST(ViewStyleTests, DashesAreSeparateSegmentsOfTheLengthWithGapsAndTheLastOneIsCut)
{
    std::vector<Vertex> out{};
    AppendDashes(out, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 2.0f, 0.0f, 0.0f }, k_Color, 0.5f, 0.3f);

    // Dashes start at 0, 0.8 and 1.6 (this one is cut at 2).
    ASSERT_EQ(out.size(), 6u);
    EXPECT_NEAR(Position(out[0]).X, 0.0f, 1.0e-6f);
    EXPECT_NEAR(Position(out[1]).X, 0.5f, 1.0e-6f);
    EXPECT_NEAR(Position(out[2]).X, 0.8f, 1.0e-6f);
    EXPECT_NEAR(Position(out[5]).X, 2.0f, 1.0e-6f);

    out.clear();
    AppendDashes(out, Vec3{}, Vec3{}, k_Color, 0.5f, 0.3f);
    AppendDashes(out, Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, k_Color, 0.0f, 0.3f);
    EXPECT_TRUE(out.empty());
}

TEST(ViewStyleTests, TheMarksSitWhereTheyAreAskedAndTheXFaceTheAxis)
{
    const Vec3 center{ 3.0f, 3.0f, 0.0f };

    std::vector<Vertex> cross{};
    AppendXMark(cross, center, Vec3{ 0.0f, 0.0f, 1.0f }, 0.1f, k_Color);
    ASSERT_EQ(cross.size(), 4u);

    // An X around a vertical axis lies on the horizontal plane, centered, with its corners at 0.1 on each side.
    for (const Vertex& vertex : cross) EXPECT_NEAR(vertex.Z, 0.0f, 1.0e-6f);
    EXPECT_NEAR((cross[0].X + cross[1].X) * 0.5f, center.X, 1.0e-5f);
    EXPECT_NEAR(Distance(Position(cross[0]), Position(cross[1])), 0.1f * 2.0f * std::numbers::sqrt2_v<float>, 1.0e-5f);

    // The reticle is a ring (12 segments) and a cross (3 segments): 15 segments.
    std::vector<Vertex> reticle{};
    AppendReticle(reticle, center, Vec3{ 1.0f, 0.0f, 0.0f }, 0.2f, 12, k_Color);
    EXPECT_EQ(reticle.size(), (12u + 3u) * 2u);

    for (std::size_t index{ 0 }; index < 24; ++index) EXPECT_NEAR(Distance(Position(reticle[index]), center), 0.2f, 1.0e-4f);
}

TEST(ViewStyleTests, TheColorsOfTheBlocksAreFarFromTheRedAndBlueOfTheTeams)
{
    const auto distance = [](const Color& a, const Color& b) -> float
    {
        return std::sqrt((a.R - b.R) * (a.R - b.R) + (a.G - b.G) * (a.G - b.G) + (a.B - b.B) * (a.B - b.B));
    };

    for (const Color& block : { k_ViewNavigation, k_ViewSight, k_ViewAimHit, k_ViewProbes })
    {
        EXPECT_GT(distance(block, k_TeamRed), 0.4f);
        EXPECT_GT(distance(block, k_TeamBlue), 0.4f);
    }

    // The aim hit takes the color of the team of what it hits.
    EXPECT_EQ(ColorOfTeam(Common::Team::Type::Team::Red).R, k_TeamRed.R);
}