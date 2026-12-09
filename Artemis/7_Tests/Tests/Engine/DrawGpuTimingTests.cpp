#include <gtest/gtest.h>

#include <d3d11.h>
#include <wrl/client.h>

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import std;

#pragma comment(lib, "d3d11.lib")

// IN.1 A: the GPU timing of the recipe (the answers of the timestamp queries turned into milliseconds, the window of 60 frames, the ring of frames in flight, the
// frames that are discarded), the grid placement of the ghosts and the cap of 256, and on a software device the timer with its queries.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::State::DrawRecipeStore;
    using Engine::Render::DrawCapture::System::CloneOffset;
    using Engine::Render::DrawCapture::System::ClampCloneCount;
    using Engine::Render::DrawCapture::System::CountAllowedClones;
    using Engine::Render::DrawCapture::System::GhostOffset;
    using Engine::Render::DrawCapture::System::GpuRing;
    using Engine::Render::DrawCapture::System::GpuTimer;
    using Engine::Render::DrawCapture::System::GpuTimingWindow;
    using Engine::Render::DrawCapture::System::GridColumns;
    using Engine::Render::DrawCapture::System::ResolveGpuFrame;
    using Engine::Render::DrawCapture::System::SummarizeRecipeFrames;
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::GhostPlacement;
    using Engine::Render::DrawCapture::Type::GpuFrameKind;
    using Engine::Render::DrawCapture::Type::GpuFrameOutcome;
    using Engine::Render::DrawCapture::Type::GpuFrameStamps;
    using Engine::Render::DrawCapture::Type::GpuFrameTime;
    using Engine::Render::DrawCapture::Type::RecipeFrameCounts;

    using Engine::Render::DrawCapture::Type::k_CloneWindowFrames;
    using Engine::Render::DrawCapture::Type::k_GpuRingFrames;
    using Engine::Render::DrawCapture::Type::k_MaxCloneDraws;
    using Engine::Render::DrawCapture::Type::k_MaxClones;

    auto Used(float frameMs, float recipeMs) -> GpuFrameOutcome
    {
        return GpuFrameOutcome{ .Kind = GpuFrameKind::Used, .Time = GpuFrameTime{ .FrameMs = frameMs, .RecipeMs = recipeMs } };
    }
}

TEST(DrawGpuTimingTests, AFrameIsTheDistanceBetweenThePresentsAndTheRecipeTheSumOfItsEmissions)
{
    // 1000 ticks per second: 1 tick = 1 ms.
    const GpuFrameOutcome outcome{ ResolveGpuFrame(GpuFrameStamps{ .Frequency = 1000, .FrameBegin = 100, .FrameEnd = 117, .Emissions = { { 101, 103 }, { 105, 109 }, { 110, 111 } } }) };
    ASSERT_EQ(outcome.Kind, GpuFrameKind::Used);
    EXPECT_FLOAT_EQ(outcome.Time.FrameMs, 17.0f);
    EXPECT_FLOAT_EQ(outcome.Time.RecipeMs, 7.0f);
}

TEST(DrawGpuTimingTests, AnEmissionWhoseEndIsBeforeItsStartIsIgnored)
{
    const GpuFrameOutcome outcome{ ResolveGpuFrame(GpuFrameStamps{ .Frequency = 1000, .FrameBegin = 0, .FrameEnd = 16, .Emissions = { { 10, 4 }, { 5, 7 } } }) };
    ASSERT_EQ(outcome.Kind, GpuFrameKind::Used);
    EXPECT_FLOAT_EQ(outcome.Time.RecipeMs, 2.0f);
}

TEST(DrawGpuTimingTests, ADisjointFrameAZeroFrequencyAnInvertedFrameAndNoAnswerAreDiscarded)
{
    EXPECT_EQ(ResolveGpuFrame(GpuFrameStamps{ .Frequency = 1000, .IsDisjoint = true, .FrameBegin = 0, .FrameEnd = 16 }).Kind, GpuFrameKind::Disjoint);
    EXPECT_EQ(ResolveGpuFrame(GpuFrameStamps{ .Frequency = 0, .FrameBegin = 0, .FrameEnd = 16 }).Kind, GpuFrameKind::Disjoint);
    EXPECT_EQ(ResolveGpuFrame(GpuFrameStamps{ .Frequency = 1000, .FrameBegin = 20, .FrameEnd = 16 }).Kind, GpuFrameKind::Disjoint);
    EXPECT_EQ(ResolveGpuFrame(std::nullopt).Kind, GpuFrameKind::NoAnswer);
}

TEST(DrawGpuTimingTests, TheWindowAveragesTheUsedFramesAndKeepsTheMaximumAndTheDiscardedOnesDoNotCount)
{
    GpuTimingWindow window{};
    window.Add(Used(10.0f, 1.0f));
    window.Add(Used(20.0f, 3.0f));
    window.Add(GpuFrameOutcome{ .Kind = GpuFrameKind::Disjoint });
    window.Add(GpuFrameOutcome{ .Kind = GpuFrameKind::NoAnswer });
    window.AddNoAnswer(2);

    const auto status{ window.Summarize(10.0f) };
    EXPECT_EQ(status.Samples, 2u);
    EXPECT_FLOAT_EQ(status.RecipeMs, 2.0f);
    EXPECT_FLOAT_EQ(status.RecipeMsMax, 3.0f);
    EXPECT_FLOAT_EQ(status.FrameMs, 15.0f);
    EXPECT_FLOAT_EQ(status.FrameMsMax, 20.0f);
    EXPECT_FLOAT_EQ(status.RecipeMsPerGhost, 0.2f);
    EXPECT_EQ(status.Counts.Used, 2u);
    EXPECT_EQ(status.Counts.Disjoint, 1u);
    EXPECT_EQ(status.Counts.NoAnswer, 3u);
    EXPECT_FLOAT_EQ(window.Summarize(0.0f).RecipeMsPerGhost, 0.0f);
}

TEST(DrawGpuTimingTests, TheWindowKeepsTheLastSixtyFramesOnly)
{
    GpuTimingWindow window{};
    for (std::size_t i{ 0 }; i < k_CloneWindowFrames + 10; ++i) window.Add(Used(static_cast<float>(i), static_cast<float>(i)));

    // The frames 10..69 are in the window: mean 39.5, maximum 69.
    const auto status{ window.Summarize(1.0f) };
    EXPECT_EQ(status.Samples, static_cast<std::uint32_t>(k_CloneWindowFrames));
    EXPECT_FLOAT_EQ(status.RecipeMs, 39.5f);
    EXPECT_FLOAT_EQ(status.RecipeMsMax, 69.0f);
    EXPECT_EQ(status.Counts.Used, static_cast<std::uint32_t>(k_CloneWindowFrames + 10));

    window.Clear();
    EXPECT_EQ(window.Summarize(1.0f).Samples, 0u);
    EXPECT_EQ(window.Summarize(1.0f).Counts.Used, 0u);
}

TEST(DrawGpuTimingTests, TheRingGivesTheSlotsInOrderAndListsTheOnesThatWaitOldestFirst)
{
    GpuRing ring{};
    for (std::size_t i{ 0 }; i < k_GpuRingFrames; ++i)
    {
        EXPECT_EQ(ring.Open(), i);
        EXPECT_EQ(ring.GetPending().size(), i);
        ring.Close(i);
        EXPECT_EQ(ring.GetPending().size(), i + 1);
    }

    EXPECT_EQ(ring.TakeDropped(), 0u);
    EXPECT_EQ(ring.GetPending().size(), k_GpuRingFrames);

    // The answer of the slot 3 arrives: the slot is free, and the next frame takes the slot 0, which is still waiting, so that frame is dropped.
    ring.Release(3);
    EXPECT_EQ(ring.GetPending().size(), k_GpuRingFrames - 1);
    EXPECT_EQ(ring.Open(), 0u);
    EXPECT_EQ(ring.TakeDropped(), 1u);
    EXPECT_EQ(ring.TakeDropped(), 0u);
    ring.Close(0);

    const std::vector<std::size_t> pending{ ring.GetPending() };
    ASSERT_EQ(pending.size(), k_GpuRingFrames - 1);
    EXPECT_EQ(pending.front(), 1u);
    EXPECT_EQ(pending.back(), 0u);

    // A slot that is not open cannot be closed, and one that does not exist is ignored.
    ring.Close(3);
    ring.Release(k_GpuRingFrames + 5);
    EXPECT_EQ(ring.GetPending().size(), k_GpuRingFrames - 1);

    ring.Clear();
    EXPECT_TRUE(ring.GetPending().empty());
    EXPECT_EQ(ring.Open(), 0u);
}

TEST(DrawGpuTimingTests, TheGridHasCeilOfTheSquareRootOfColumns)
{
    EXPECT_EQ(GridColumns(0), 1u);
    EXPECT_EQ(GridColumns(1), 1u);
    EXPECT_EQ(GridColumns(2), 2u);
    EXPECT_EQ(GridColumns(4), 2u);
    EXPECT_EQ(GridColumns(5), 3u);
    EXPECT_EQ(GridColumns(64), 8u);
    EXPECT_EQ(GridColumns(65), 9u);
    EXPECT_EQ(GridColumns(256), 16u);
}

TEST(DrawGpuTimingTests, TheGridPutsGhostIInColumnIModColumnsAndRowIDividedByColumns)
{
    const Vec3 offset{ .X = 2.0f, .Y = 0.0f, .Z = 5.0f };

    // 5 ghosts: 3 columns. Ghost 1 is (1, 0), 2 is (2, 0), 3 is (0, 1), 4 is (1, 1), 5 is (2, 1). The Z of the offset is not used.
    const std::array<std::pair<float, float>, 6> expected{ { { 0.0f, 0.0f }, { 2.0f, 0.0f }, { 4.0f, 0.0f }, { 0.0f, 2.0f }, { 2.0f, 2.0f }, { 4.0f, 2.0f } } };
    for (std::uint32_t i{ 1 }; i <= 5; ++i)
    {
        const Vec3 position{ GhostOffset(offset, i, 5, GhostPlacement::Grid) };
        EXPECT_FLOAT_EQ(position.X, expected[i].first) << i;
        EXPECT_FLOAT_EQ(position.Y, expected[i].second) << i;
        EXPECT_FLOAT_EQ(position.Z, 0.0f) << i;
    }

    // The spacing is the length of the X and Y of the offset, so an offset along Y spaces the grid the same.
    const Vec3 spaced{ GhostOffset(Vec3{ .X = 3.0f, .Y = 4.0f, .Z = 0.0f }, 3, 4, GhostPlacement::Grid) };
    EXPECT_FLOAT_EQ(spaced.X, 5.0f);
    EXPECT_FLOAT_EQ(spaced.Y, 5.0f);

    // The last ghost of 256 is in the last cell of a 16 by 16 grid (cell 256 is row 16, column 0: the cell 0 is the target's).
    const Vec3 last{ GhostOffset(Vec3{ .X = 1.0f, .Y = 0.0f, .Z = 0.0f }, 256, 256, GhostPlacement::Grid) };
    EXPECT_FLOAT_EQ(last.X, 0.0f);
    EXPECT_FLOAT_EQ(last.Y, 16.0f);
}

TEST(DrawGpuTimingTests, TheLineIsTheOffsetOfTheCloneAndThereAreNoTwoGhostsInTheSameCellOfTheGrid)
{
    const Vec3 offset{ .X = 1.5f, .Y = 0.5f, .Z = -2.0f };
    for (std::uint32_t i{ 1 }; i <= 10; ++i)
    {
        const Vec3 line{ GhostOffset(offset, i, 10, GhostPlacement::Line) };
        const Vec3 clone{ CloneOffset(offset, i) };
        EXPECT_FLOAT_EQ(line.X, clone.X);
        EXPECT_FLOAT_EQ(line.Y, clone.Y);
        EXPECT_FLOAT_EQ(line.Z, clone.Z);
    }

    std::set<std::pair<float, float>> cells{};
    for (std::uint32_t i{ 0 }; i <= 256; ++i)
    {
        const Vec3 position{ GhostOffset(Vec3{ .X = 1.0f, .Y = 0.0f, .Z = 0.0f }, i, 256, GhostPlacement::Grid) };
        EXPECT_TRUE(cells.emplace(position.X, position.Y).second) << i;
    }
}

TEST(DrawGpuTimingTests, TheCapIs256GhostsAnd32768DrawsAndAFullRecipeOf256GhostsFits)
{
    EXPECT_EQ(k_MaxClones, 256u);
    EXPECT_EQ(k_MaxCloneDraws, 32768u);
    EXPECT_EQ(ClampCloneCount(1000), 256u);
    EXPECT_EQ(ClampCloneCount(0), 1u);

    // 256 ghosts of a recipe of 81 draws are 20736 draws.
    EXPECT_GE(k_MaxCloneDraws, 256u * 81u);
    EXPECT_EQ(CountAllowedClones(255u * 81u, 256), 256u);
}

TEST(DrawGpuTimingTests, TheGhostsAndTheCpuPerGhostAreTheMeanOverTheFrames)
{
    const std::vector<RecipeFrameCounts> frames{ { .Ghosts = 100, .Microseconds = 1000.0 }, { .Ghosts = 300, .Microseconds = 3000.0 } };
    const DrawRecipeStatus status{ SummarizeRecipeFrames(frames, DrawRecipeStatus{}) };
    EXPECT_FLOAT_EQ(status.GhostsPerFrame, 200.0f);
    EXPECT_FLOAT_EQ(status.MicrosecondsPerGhost, 10.0f);
    EXPECT_FLOAT_EQ(SummarizeRecipeFrames({}, DrawRecipeStatus{}).MicrosecondsPerGhost, 0.0f);
}

TEST(DrawGpuTimingTests, ThePlacementIsALineUntilAskedOtherwise)
{
    DrawRecipeStore store{};
    EXPECT_EQ(store.GetPlacement(), GhostPlacement::Line);
    store.SetPlacement(GhostPlacement::Grid);
    EXPECT_EQ(store.GetPlacement(), GhostPlacement::Grid);
}

TEST(DrawGpuTimingTests, TheTimerOnASoftwareDeviceTimesFramesAndNeverWaits)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
    {
        GTEST_SKIP() << "No software D3D11 device.";
    }

    GpuTimer timer{};

    // Nothing wanted and nothing waiting costs nothing and creates nothing.
    timer.OnFrameBoundary(device.Get(), context.Get(), false);
    timer.BeginEmission(context.Get());
    timer.EndEmission(context.Get());
    EXPECT_EQ(timer.GetStatus(1.0f).Counts.Used + timer.GetStatus(1.0f).Counts.Disjoint + timer.GetStatus(1.0f).Counts.NoAnswer, 0u);

    for (int frame{ 0 }; frame < 40; ++frame)
    {
        timer.OnFrameBoundary(device.Get(), context.Get(), true);
        timer.BeginEmission(context.Get());
        context->Draw(0, 0);
        timer.EndEmission(context.Get());
        context->Flush();
    }

    // Every frame ended is used, disjoint or dropped when the ring wrapped over it: none is lost without being counted, and the timer is available.
    auto status{ timer.GetStatus(1.0f) };
    EXPECT_TRUE(status.IsAvailable);
    EXPECT_GT(status.Counts.Used + status.Counts.Disjoint + status.Counts.NoAnswer, 0u);
    EXPECT_LE(status.Counts.Used + status.Counts.Disjoint + status.Counts.NoAnswer, 39u);
    EXPECT_LE(status.Samples, static_cast<std::uint32_t>(k_CloneWindowFrames));
    EXPECT_GE(status.RecipeMs, 0.0f);
    EXPECT_GE(status.FrameMs, 0.0f);

    // Wanted off: the answers that arrive are taken and the queries go when they never do.
    for (int frame{ 0 }; frame < 20; ++frame)
    {
        timer.OnFrameBoundary(device.Get(), context.Get(), false);
        context->Flush();
    }

    timer.Release();
    status = timer.GetStatus(1.0f);
    EXPECT_EQ(status.Counts.Used + status.Counts.Disjoint + status.Counts.NoAnswer, 0u);
    EXPECT_EQ(status.Samples, 0u);
}