#include <gtest/gtest.h>

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

// R3 GPU (GR0), the occlusion of the ghosts by depth: the levels of the grid of tiles, the game depth of a distance and which spheres are behind every tile
// they cover, built from a grid made by hand (no device).

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::System::GhostOcclusion;
    using Engine::Render::DrawCapture::Type::GhostOcclusionCounts;
    using Engine::Render::DrawCapture::Type::GhostOcclusionGrid;

    constexpr std::uint32_t k_TilesWide{ 120 };
    constexpr std::uint32_t k_TilesHigh{ 68 };

    // A camera at the origin that looks along +X, with +Y to its right and +Z up, a field of view of about 69 degrees and the depth row of the game.
    auto MakeCamera() -> GameCamera
    {
        const float focal{ 1.0f / std::tan(0.6f) };
        return GameCamera{ .Right = Vec3{ .Y = 1.0f }, .Up = Vec3{ .Z = 1.0f }, .Forward = Vec3{ .X = 1.0f }, .M00 = focal * (9.0f / 16.0f), .M11 = focal,
            .M22 = 0.0f, .M32 = 0.0625f };
    }

    // A grid of 1920 by 1080 pixels in tiles of 16 with every tile at the depth given, its levels built.
    auto MakeGrid(float depth, std::uint32_t width = k_TilesWide, std::uint32_t height = k_TilesHigh) -> GhostOcclusionGrid
    {
        GhostOcclusionGrid grid{ .ViewportWidth = 1920.0f, .ViewportHeight = 1080.0f, .Widths = { width }, .Heights = { height },
            .Levels = { std::vector<float>(static_cast<std::size_t>(width) * height, depth) } };
        GhostOcclusion::BuildLevels(grid);
        return grid;
    }

    // Sets the tiles of level 0 that the test says to the depth given, then builds the levels again.
    auto PaintTiles(GhostOcclusionGrid& grid, float depth, const std::function<bool(std::uint32_t, std::uint32_t)>& isPainted) -> void
    {
        grid.Levels.resize(1);
        grid.Widths.resize(1);
        grid.Heights.resize(1);
        for (std::uint32_t y{ 0 }; y < grid.Heights[0]; ++y)
        {
            for (std::uint32_t x{ 0 }; x < grid.Widths[0]; ++x)
            {
                if (isPainted(x, y)) grid.Levels[0][static_cast<std::size_t>(y) * grid.Widths[0] + x] = depth;
            }
        }
        GhostOcclusion::BuildLevels(grid);
    }
}

TEST(GhostOcclusionTests, TheLevelsKeepTheFarthestDepthDownToOneValue)
{
    // An odd grid halves with its last row and column taken once, and its last level holds the smallest value of all (reversed Z: the farthest).
    GhostOcclusionGrid grid{ .Widths = { 5 }, .Heights = { 3 }, .Levels = { std::vector<float>(15, 1.0f) } };
    grid.Levels[0][2 * 5 + 4] = 0.25f;
    GhostOcclusion::BuildLevels(grid);
    EXPECT_EQ(grid.Widths, (std::vector<std::uint32_t>{ 5, 3, 2, 1 }));
    EXPECT_EQ(grid.Heights, (std::vector<std::uint32_t>{ 3, 2, 1, 1 }));
    ASSERT_EQ(grid.Levels.size(), 4u);
    EXPECT_EQ(grid.Levels[1][1 * 3 + 2], 0.25f);
    EXPECT_EQ(grid.Levels[1][0], 1.0f);
    EXPECT_EQ(grid.Levels.back().front(), 0.25f);

    // Built again from level 0, the grid gives the same levels.
    GhostOcclusionGrid again{ grid };
    again.Levels.resize(1);
    again.Widths.resize(1);
    again.Heights.resize(1);
    GhostOcclusion::BuildLevels(again);
    EXPECT_EQ(again.Levels, grid.Levels);
}

TEST(GhostOcclusionTests, TheGameDepthIsReversed)
{
    const GameCamera camera{ MakeCamera() };
    EXPECT_FLOAT_EQ(GhostOcclusion::ToGameDepth(camera, 1.0f), 0.0625f);
    EXPECT_FLOAT_EQ(GhostOcclusion::ToGameDepth(camera, 10.0f), 0.00625f);
    EXPECT_GT(GhostOcclusion::ToGameDepth(camera, 1.0f), GhostOcclusion::ToGameDepth(camera, 10.0f));
}

TEST(GhostOcclusionTests, ASphereBehindAWallIsHiddenAndOneInFrontIsNot)
{
    const GameCamera camera{ MakeCamera() };
    const GhostOcclusionGrid wall{ MakeGrid(GhostOcclusion::ToGameDepth(camera, 5.0f)) };

    EXPECT_TRUE(GhostOcclusion::IsOccluded(wall, camera, Vec3{ .X = 10.0f }, 0.5f));
    EXPECT_FALSE(GhostOcclusion::IsOccluded(wall, camera, Vec3{ .X = 3.0f }, 0.5f));
    // A sphere through the wall has its nearest point in front of it.
    EXPECT_FALSE(GhostOcclusion::IsOccluded(wall, camera, Vec3{ .X = 5.2f }, 0.5f));
}

TEST(GhostOcclusionTests, NothingHidesASphereThatCannotBeTested)
{
    const GameCamera camera{ MakeCamera() };
    const GhostOcclusionGrid wall{ MakeGrid(GhostOcclusion::ToGameDepth(camera, 5.0f)) };

    // The sky (depth 0) hides nothing, and neither does an empty grid.
    EXPECT_FALSE(GhostOcclusion::IsOccluded(MakeGrid(0.0f), camera, Vec3{ .X = 10.0f }, 0.5f));
    EXPECT_FALSE(GhostOcclusion::IsOccluded(GhostOcclusionGrid{}, camera, Vec3{ .X = 10.0f }, 0.5f));
    // A sphere that reaches the camera, one behind it and one with no radius.
    EXPECT_FALSE(GhostOcclusion::IsOccluded(wall, camera, Vec3{ .X = 0.3f }, 0.5f));
    EXPECT_FALSE(GhostOcclusion::IsOccluded(wall, camera, Vec3{ .X = -10.0f }, 0.5f));
    EXPECT_FALSE(GhostOcclusion::IsOccluded(wall, camera, Vec3{ .X = 10.0f }, 0.0f));
    // A camera with no depth row.
    GameCamera flat{ camera };
    flat.M32 = 0.0f;
    EXPECT_FALSE(GhostOcclusion::IsOccluded(wall, flat, Vec3{ .X = 10.0f }, 0.5f));
}

TEST(GhostOcclusionTests, OnlyTheTilesUnderTheSphereDecide)
{
    const GameCamera camera{ MakeCamera() };
    const float wallDepth{ GhostOcclusion::ToGameDepth(camera, 5.0f) };

    // A wall on the left half of the screen and sky on the right: the left of the camera is -Y.
    GhostOcclusionGrid left{ MakeGrid(wallDepth) };
    PaintTiles(left, 0.0f, [](std::uint32_t x, std::uint32_t) { return x >= k_TilesWide / 2; });
    EXPECT_TRUE(GhostOcclusion::IsOccluded(left, camera, Vec3{ .X = 20.0f, .Y = -6.0f }, 0.5f));
    EXPECT_FALSE(GhostOcclusion::IsOccluded(left, camera, Vec3{ .X = 20.0f, .Y = 6.0f }, 0.5f));
    EXPECT_FALSE(GhostOcclusion::IsOccluded(left, camera, Vec3{ .X = 20.0f }, 0.5f));

    // A wall on the top half and sky below: the rows of the grid grow down while +Z goes up.
    GhostOcclusionGrid top{ MakeGrid(wallDepth) };
    PaintTiles(top, 0.0f, [](std::uint32_t, std::uint32_t y) { return y >= k_TilesHigh / 2; });
    EXPECT_TRUE(GhostOcclusion::IsOccluded(top, camera, Vec3{ .X = 20.0f, .Z = 5.0f }, 0.5f));
    EXPECT_FALSE(GhostOcclusion::IsOccluded(top, camera, Vec3{ .X = 20.0f, .Z = -5.0f }, 0.5f));

    // One open tile right next to the sphere is enough to keep it, since the rectangle grows by one tile.
    GhostOcclusionGrid hole{ MakeGrid(wallDepth) };
    PaintTiles(hole, 0.0f, [](std::uint32_t x, std::uint32_t y) { return x == k_TilesWide / 2 + 2 && y == k_TilesHigh / 2; });
    EXPECT_FALSE(GhostOcclusion::IsOccluded(hole, camera, Vec3{ .X = 20.0f }, 0.5f));
    EXPECT_TRUE(GhostOcclusion::IsOccluded(hole, camera, Vec3{ .X = 20.0f, .Y = -6.0f }, 0.5f));
}

TEST(GhostOcclusionTests, TheCountsAreTakenOnce)
{
    GhostOcclusion occlusion{};
    occlusion.CountTest(true);
    occlusion.CountTest(false);
    occlusion.CountTest(true);

    const GhostOcclusionCounts counts{ occlusion.TakeCounts() };
    EXPECT_EQ(counts.TestedObjects, 3u);
    EXPECT_EQ(counts.OccludedObjects, 2u);
    EXPECT_EQ(occlusion.TakeCounts().TestedObjects, 0u);

    // With no grid yet nothing is used.
    EXPECT_EQ(occlusion.UseGrid(1, std::nullopt), nullptr);
}