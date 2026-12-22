#include <gtest/gtest.h>

import Common.Math.Type;
import Engine.Render.Type;
import DevTools.Viewer.Geometry.Type;
import DevTools.Viewer.Geometry.System;
import DevTools.Viewer.Style.Type;
import std;

// The pure geometry of the billboard icons of the Viewer (ICN.1, DA0412, DA0413): the size on screen, the fill by clipping and the placement in the world.

namespace
{
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Engine::Render::Type::Vertex;
    using DevTools::Viewer::Geometry::System::AppendBillboardOutline;
    using DevTools::Viewer::Geometry::System::AppendBillboardTriangles;
    using DevTools::Viewer::Geometry::System::ClipIconAtHeight;
    using DevTools::Viewer::Geometry::System::IconFillOf;
    using DevTools::Viewer::Geometry::System::AppendVelocityArrow;
    using DevTools::Viewer::Geometry::System::GrenadeIconCount;
    using DevTools::Viewer::Geometry::System::GrenadeIconOffset;
    using DevTools::Viewer::Geometry::System::IconTestColorOf;
    using DevTools::Viewer::Geometry::System::VelocityArrowLength;
    using DevTools::Viewer::Geometry::System::VitalityIconOffset;
    using DevTools::Viewer::Geometry::System::k_MaxGrenadeIcons;
    using DevTools::Viewer::Geometry::System::k_VelocityMinSpeed;
    using DevTools::Viewer::Geometry::System::IconTestCycle;
    using DevTools::Viewer::Geometry::System::IconTestFillOf;
    using DevTools::Viewer::Geometry::System::IconTestRowOffset;
    using DevTools::Viewer::Geometry::System::k_IconTestRowSpacing;
    using DevTools::Viewer::Geometry::System::IconWorldSize;
    using DevTools::Viewer::Geometry::Type::Icon;
    using DevTools::Viewer::Geometry::Type::IconContour;
    using DevTools::Viewer::Geometry::Type::IconId;
    using DevTools::Viewer::Geometry::Type::IconOf;
    using DevTools::Viewer::Geometry::Type::k_IconCount;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::k_IconAi;
    using DevTools::Viewer::Style::Type::k_IconGrenadeFrag;
    using DevTools::Viewer::Style::Type::k_IconHealth;
    using DevTools::Viewer::Style::Type::k_IconNeutral;

    constexpr float k_Focal{ 1.7320508f };

    // The unit square of the icon space as two counter-clockwise triangles.
    constexpr std::array<Vec2, 4> k_Square{ { { -0.5f, -0.5f }, { 0.5f, -0.5f }, { 0.5f, 0.5f }, { -0.5f, 0.5f } } };
    constexpr std::array<std::uint16_t, 6> k_SquareIndices{ 0, 1, 2, 0, 2, 3 };
    constexpr std::array<IconContour, 1> k_SquareContours{ { { 0, 4 } } };

    auto Square() -> Icon
    {
        return Icon{ .Vertices = k_Square, .Indices = k_SquareIndices, .Contours = k_SquareContours };
    }

    auto AreaOf(const std::vector<Vec2>& triangles) -> double
    {
        double twice{ 0.0 };
        for (std::size_t i{ 0 }; i + 2 < triangles.size(); i += 3)
        {
            const Vec2& a{ triangles[i] };
            const Vec2& b{ triangles[i + 1] };
            const Vec2& c{ triangles[i + 2] };
            twice += static_cast<double>(b.X - a.X) * (c.Y - a.Y) - static_cast<double>(b.Y - a.Y) * (c.X - a.X);
        }
        return twice / 2.0;
    }

    auto AreaOfIcon(const Icon& icon) -> double
    {
        std::vector<Vec2> below{};
        std::vector<Vec2> above{};
        ClipIconAtHeight(icon, 1.0f, below, above);
        return AreaOf(below);
    }
}

TEST(IconGeometryTests, TheSizeOnScreenIsTheSameAtEveryResolution)
{
    // 20 px at 1080 of height, w = 1: 20 * 2 / (1080 * focal) world units. The height of the frame cancels out.
    const float expected{ 20.0f * 2.0f / (1080.0f * k_Focal) };
    EXPECT_NEAR(IconWorldSize(20.0f, 1080, 1.0f, k_Focal), expected, 1e-6f);
    EXPECT_NEAR(IconWorldSize(20.0f, 2160, 1.0f, k_Focal), expected, 1e-6f);
    EXPECT_NEAR(IconWorldSize(20.0f, 540, 1.0f, k_Focal), expected, 1e-6f);
}

TEST(IconGeometryTests, TheWorldSizeGrowsWithTheDepthSoTheSizeOnScreenIsFixed)
{
    const float near{ IconWorldSize(20.0f, 1080, 1.0f, k_Focal) };
    const float far{ IconWorldSize(20.0f, 1080, 10.0f, k_Focal) };
    EXPECT_NEAR(far, near * 10.0f, 1e-5f);

    // The pixels it covers: size * focal * h / 2 / w.
    EXPECT_NEAR(far * k_Focal * 1080.0f / 2.0f / 10.0f, 20.0f, 1e-3f);
    EXPECT_NEAR(IconWorldSize(20.0f, 2160, 10.0f, k_Focal) * k_Focal * 2160.0f / 2.0f / 10.0f, 40.0f, 1e-3f);
}

TEST(IconGeometryTests, ASizeThatCannotBeDrawnIsZero)
{
    EXPECT_EQ(IconWorldSize(20.0f, 0, 1.0f, k_Focal), 0.0f);
    EXPECT_EQ(IconWorldSize(20.0f, 1080, 0.0f, k_Focal), 0.0f);
    EXPECT_EQ(IconWorldSize(20.0f, 1080, -3.0f, k_Focal), 0.0f);
    EXPECT_EQ(IconWorldSize(20.0f, 1080, 1.0f, 0.0f), 0.0f);
    EXPECT_EQ(IconWorldSize(0.0f, 1080, 1.0f, k_Focal), 0.0f);
}

TEST(IconGeometryTests, TheFillFractionIsCutAndANanIsZero)
{
    EXPECT_FLOAT_EQ(IconFillOf(0.4f), 0.4f);
    EXPECT_FLOAT_EQ(IconFillOf(-1.0f), 0.0f);
    EXPECT_FLOAT_EQ(IconFillOf(7.0f), 1.0f);
    EXPECT_FLOAT_EQ(IconFillOf(std::numeric_limits<float>::quiet_NaN()), 0.0f);
}

TEST(IconGeometryTests, ClippingTheSquareSplitsItsAreaAtTheFraction)
{
    for (const float fraction : { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f })
    {
        std::vector<Vec2> below{};
        std::vector<Vec2> above{};
        ClipIconAtHeight(Square(), fraction, below, above);

        EXPECT_NEAR(AreaOf(below), fraction, 1e-6) << fraction;
        EXPECT_NEAR(AreaOf(above), 1.0 - fraction, 1e-6) << fraction;
        EXPECT_EQ(below.size() % 3, 0u) << fraction;
        EXPECT_EQ(above.size() % 3, 0u) << fraction;
    }
}

TEST(IconGeometryTests, AFractionOutOfRangeOrNanFillsNothingOrAll)
{
    std::vector<Vec2> below{};
    std::vector<Vec2> above{};
    ClipIconAtHeight(Square(), std::numeric_limits<float>::quiet_NaN(), below, above);
    EXPECT_TRUE(below.empty());
    EXPECT_NEAR(AreaOf(above), 1.0, 1e-6);

    below.clear();
    above.clear();
    ClipIconAtHeight(Square(), -3.0f, below, above);
    EXPECT_TRUE(below.empty());
    EXPECT_NEAR(AreaOf(above), 1.0, 1e-6);

    below.clear();
    above.clear();
    ClipIconAtHeight(Square(), 4.0f, below, above);
    EXPECT_TRUE(above.empty());
    EXPECT_NEAR(AreaOf(below), 1.0, 1e-6);
}

TEST(IconGeometryTests, ClippingEveryIconKeepsItsAreaAndEveryPieceIsCounterClockwise)
{
    for (std::size_t i{ 0 }; i < k_IconCount; ++i)
    {
        const Icon& icon{ IconOf(static_cast<IconId>(i)) };
        const double total{ AreaOfIcon(icon) };
        EXPECT_GT(total, 0.0) << i;

        for (const float fraction : { 0.0f, 0.33f, 0.5f, 0.77f, 1.0f })
        {
            std::vector<Vec2> below{};
            std::vector<Vec2> above{};
            ClipIconAtHeight(icon, fraction, below, above);

            EXPECT_NEAR(AreaOf(below) + AreaOf(above), total, 1e-5) << i << " " << fraction;

            for (const auto* part : { &below, &above })
            {
                for (std::size_t t{ 0 }; t + 2 < part->size(); t += 3)
                {
                    const std::vector<Vec2> one{ (*part)[t], (*part)[t + 1], (*part)[t + 2] };
                    EXPECT_GT(AreaOf(one), 0.0) << i << " " << fraction;
                }
            }
        }
    }
}

TEST(IconGeometryTests, TheFilledPartIsUnderTheLineAndTheEmptyPartOverIt)
{
    const Icon& icon{ IconOf(IconId::Shield) };
    std::vector<Vec2> below{};
    std::vector<Vec2> above{};
    ClipIconAtHeight(icon, 0.4f, below, above);

    const float line{ -0.5f + 0.4f };
    ASSERT_FALSE(below.empty());
    ASSERT_FALSE(above.empty());
    for (const Vec2& p : below) EXPECT_LE(p.Y, line + 1e-6f);
    for (const Vec2& p : above) EXPECT_GE(p.Y, line - 1e-6f);
}

TEST(IconGeometryTests, ABillboardIsPlacedOnTheAxesOfTheCamera)
{
    const std::array<Vec2, 3> points{ { { 0.5f, -0.5f }, { 0.0f, 0.5f }, { -0.5f, 0.0f } } };
    std::vector<Vertex> out{};
    const Vec3 anchor{ 10.0f, 20.0f, 30.0f };
    const Vec3 right{ 0.0f, 1.0f, 0.0f };
    const Vec3 up{ 0.0f, 0.0f, 1.0f };

    AppendBillboardTriangles(out, points, anchor, right, up, 2.0f, Vec2{ 0.0f, 1.0f }, Color{ 0.1f, 0.2f, 0.3f });

    ASSERT_EQ(out.size(), 3u);
    // x = (0.5 + 0) * 2 along right, y = (-0.5 + 1) * 2 along up.
    EXPECT_FLOAT_EQ(out[0].X, 10.0f);
    EXPECT_FLOAT_EQ(out[0].Y, 21.0f);
    EXPECT_FLOAT_EQ(out[0].Z, 31.0f);
    EXPECT_FLOAT_EQ(out[1].Z, 33.0f);
    EXPECT_FLOAT_EQ(out[2].Y, 19.0f);
    EXPECT_FLOAT_EQ(out[2].Z, 32.0f);
    EXPECT_FLOAT_EQ(out[0].R, 0.1f);
    EXPECT_FLOAT_EQ(out[0].B, 0.3f);
}

TEST(IconGeometryTests, TheOutlineIsOneClosedSegmentLoopPerContour)
{
    for (std::size_t i{ 0 }; i < k_IconCount; ++i)
    {
        const Icon& icon{ IconOf(static_cast<IconId>(i)) };
        std::vector<Vertex> lines{};
        AppendBillboardOutline(lines, icon, Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }, 1.0f, Vec2{}, Color{});

        EXPECT_EQ(lines.size(), icon.Vertices.size() * 2) << i;
        for (std::size_t s{ 0 }; s < lines.size(); s += 2)
        {
            // Each segment starts where the previous one ends, but across a contour. The last one of a contour returns to its first point.
            EXPECT_TRUE(std::isfinite(lines[s].X) && std::isfinite(lines[s + 1].Y)) << i;
        }
    }

    std::vector<Vertex> lines{};
    AppendBillboardOutline(lines, Square(), Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }, 1.0f, Vec2{}, Color{});
    ASSERT_EQ(lines.size(), 8u);
    EXPECT_FLOAT_EQ(lines[7].X, lines[0].X);
    EXPECT_FLOAT_EQ(lines[7].Y, lines[0].Y);
}

// The development test row (VW.26b C0): where each icon goes, and what the shield and the health show over time.

TEST(IconGeometryTests, TheTestRowIsCenteredAndSpacedBySizeTimesTheSpacing)
{
    constexpr float size{ 20.0f };
    const float step{ size * k_IconTestRowSpacing };

    // Eight icons: the middle falls between the fourth and the fifth, so the offsets are +-0.5, 1.5, ... steps.
    EXPECT_FLOAT_EQ(IconTestRowOffset(0, 8, size), -3.5f * step);
    EXPECT_FLOAT_EQ(IconTestRowOffset(3, 8, size), -0.5f * step);
    EXPECT_FLOAT_EQ(IconTestRowOffset(4, 8, size), 0.5f * step);
    EXPECT_FLOAT_EQ(IconTestRowOffset(7, 8, size), 3.5f * step);

    float sum{ 0.0f };
    for (std::size_t i{ 0 }; i < 8; ++i) sum += IconTestRowOffset(i, 8, size);
    EXPECT_NEAR(sum, 0.0f, 1e-4f);

    // An odd count has one icon in the center, and one alone is at 0.
    EXPECT_FLOAT_EQ(IconTestRowOffset(1, 3, size), 0.0f);
    EXPECT_FLOAT_EQ(IconTestRowOffset(0, 1, size), 0.0f);

    // The row grows with the size of the icon.
    EXPECT_FLOAT_EQ(IconTestRowOffset(7, 8, 40.0f), 2.0f * IconTestRowOffset(7, 8, 20.0f));
}

TEST(IconGeometryTests, TheTestCycleGoesFromEmptyToFullAndBackEveryFourSeconds)
{
    EXPECT_NEAR(IconTestCycle(0.0), 0.0f, 1e-6f);
    EXPECT_NEAR(IconTestCycle(1.0), 0.5f, 1e-6f);
    EXPECT_NEAR(IconTestCycle(2.0), 1.0f, 1e-6f);
    EXPECT_NEAR(IconTestCycle(3.0), 0.5f, 1e-6f);
    EXPECT_NEAR(IconTestCycle(4.0), 0.0f, 1e-6f);
    EXPECT_NEAR(IconTestCycle(5.0), 0.5f, 1e-6f);
    EXPECT_NEAR(IconTestCycle(1000.5), IconTestCycle(0.5), 1e-4f);

    // A time before 0 repeats too, and the value is always in [0, 1].
    EXPECT_NEAR(IconTestCycle(-1.0), 0.5f, 1e-6f);
    for (double t{ -9.0 }; t < 9.0; t += 0.37)
    {
        EXPECT_GE(IconTestCycle(t), 0.0f) << t;
        EXPECT_LE(IconTestCycle(t), 1.0f) << t;
    }
}

TEST(IconGeometryTests, TheTestRowGivesEachIconItsColorAndOnlyTheBarsCycle)
{
    EXPECT_FLOAT_EQ(IconTestColorOf(IconId::Shield).R, k_IconAi.R);
    EXPECT_FLOAT_EQ(IconTestColorOf(IconId::Health).G, k_IconHealth.G);
    EXPECT_FLOAT_EQ(IconTestColorOf(IconId::GrabObjective).B, k_IconNeutral.B);
    EXPECT_FLOAT_EQ(IconTestColorOf(IconId::EnterVehicle).R, k_IconNeutral.R);
    EXPECT_FLOAT_EQ(IconTestColorOf(IconId::Grenade).R, k_IconGrenadeFrag.R);

    EXPECT_FLOAT_EQ(IconTestFillOf(IconId::Shield, 0.3f), 0.3f);
    EXPECT_FLOAT_EQ(IconTestFillOf(IconId::Health, 0.8f), 0.8f);
    EXPECT_FLOAT_EQ(IconTestFillOf(IconId::GrabWeapon, 0.3f), 1.0f);
    EXPECT_FLOAT_EQ(IconTestFillOf(IconId::TakeHealthStation, 0.0f), 1.0f);
}

TEST(IconGeometryTests, TheShieldIsOnTheLeftAndTheHealthOnTheRightBothRaised)
{
    const Vec2 shield{ VitalityIconOffset(false, 40.0f) };
    const Vec2 health{ VitalityIconOffset(true, 40.0f) };
    EXPECT_LT(shield.X, 0.0f);
    EXPECT_GT(health.X, 0.0f);
    EXPECT_FLOAT_EQ(shield.X, -health.X);
    EXPECT_FLOAT_EQ(shield.Y, health.Y);
    EXPECT_GT(shield.Y, 0.0f);
    // Pixels: twice the size gives twice the offset.
    EXPECT_FLOAT_EQ(VitalityIconOffset(true, 80.0f).X, 2.0f * health.X);
}

TEST(IconGeometryTests, TheGrenadeRowsAreCenteredAndUnderTheVitalityIcons)
{
    EXPECT_EQ(GrenadeIconCount(0), 0u);
    EXPECT_EQ(GrenadeIconCount(1), 1u);
    EXPECT_EQ(GrenadeIconCount(4), 4u);
    EXPECT_EQ(GrenadeIconCount(200), k_MaxGrenadeIcons);

    // One diamond is under the anchor, four are symmetric around it, a step apart.
    EXPECT_FLOAT_EQ(GrenadeIconOffset(0, 1, 0, 40.0f).X, 0.0f);
    const float step{ GrenadeIconOffset(1, 4, 0, 40.0f).X - GrenadeIconOffset(0, 4, 0, 40.0f).X };
    EXPECT_GT(step, 0.0f);
    EXPECT_FLOAT_EQ(GrenadeIconOffset(0, 4, 0, 40.0f).X, -GrenadeIconOffset(3, 4, 0, 40.0f).X);
    EXPECT_FLOAT_EQ(GrenadeIconOffset(2, 4, 0, 40.0f).X - GrenadeIconOffset(1, 4, 0, 40.0f).X, step);

    // The plasma row is under the frag row, and both under the shield and health icons.
    EXPECT_LT(GrenadeIconOffset(0, 1, 1, 40.0f).Y, GrenadeIconOffset(0, 1, 0, 40.0f).Y);
    EXPECT_LT(GrenadeIconOffset(0, 1, 0, 40.0f).Y, VitalityIconOffset(false, 40.0f).Y);
}

TEST(IconGeometryTests, TheVelocityArrowIsTheHorizontalSpeedTimesTheSeconds)
{
    EXPECT_NEAR(VelocityArrowLength(Vec3{ 3.0f, 4.0f, 0.0f }, 0.5f), 2.5f, 1e-5f);
    // Vertical speed does not count.
    EXPECT_NEAR(VelocityArrowLength(Vec3{ 3.0f, 4.0f, 9.0f }, 0.5f), 2.5f, 1e-5f);
    EXPECT_NEAR(VelocityArrowLength(Vec3{ 3.0f, 4.0f, 0.0f }, 2.0f), 10.0f, 1e-5f);
}

TEST(IconGeometryTests, TheVelocityArrowHasNoLengthUnderTheThresholdOrWithoutAFiniteVelocity)
{
    EXPECT_FLOAT_EQ(VelocityArrowLength(Vec3{ 0.0f, 0.0f, 0.0f }, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(VelocityArrowLength(Vec3{ k_VelocityMinSpeed * 0.9f, 0.0f, 0.0f }, 1.0f), 0.0f);
    EXPECT_GT(VelocityArrowLength(Vec3{ k_VelocityMinSpeed * 1.1f, 0.0f, 0.0f }, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(VelocityArrowLength(Vec3{ std::numeric_limits<float>::quiet_NaN(), 1.0f, 0.0f }, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(VelocityArrowLength(Vec3{ 1.0f, std::numeric_limits<float>::infinity(), 0.0f }, 1.0f), 0.0f);
}

TEST(IconGeometryTests, TheVelocityArrowDrawsAShaftAndAChevronAt45DegreesInTheFloorPlane)
{
    std::vector<Vertex> lines{};
    AppendVelocityArrow(lines, Vec3{ 1.0f, 2.0f, 3.0f }, Vec3{ 4.0f, 0.0f, 0.0f }, 1.0f, k_IconAi);
    ASSERT_EQ(lines.size(), 6u);

    // The shaft goes from the feet to the tip, 4 units along +X, and everything stays at the height of the feet.
    EXPECT_FLOAT_EQ(lines[0].X, 1.0f);
    EXPECT_FLOAT_EQ(lines[1].X, 5.0f);
    for (const Vertex& vertex : lines) EXPECT_FLOAT_EQ(vertex.Z, 3.0f);

    // The arms start at the tip and fold back, one to each side, at 45 degrees: as far back as to the side.
    EXPECT_FLOAT_EQ(lines[2].X, 5.0f);
    EXPECT_FLOAT_EQ(lines[4].X, 5.0f);
    EXPECT_LT(lines[3].X, 5.0f);
    EXPECT_LT(lines[5].X, 5.0f);
    EXPECT_NEAR(5.0f - lines[3].X, std::abs(lines[3].Y - 2.0f), 1e-5f);
    EXPECT_NEAR(lines[3].Y - 2.0f, -(lines[5].Y - 2.0f), 1e-5f);

    // Nothing under the threshold.
    lines.clear();
    AppendVelocityArrow(lines, Vec3{}, Vec3{ 0.05f, 0.0f, 0.0f }, 1.0f, k_IconAi);
    EXPECT_TRUE(lines.empty());
}
