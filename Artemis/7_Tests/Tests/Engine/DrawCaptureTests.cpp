#include <gtest/gtest.h>

#include <d3d11.h>
#include <wrl/client.h>

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Common.Engine.Type;
import std;

#pragma comment(lib, "d3d11.lib")

// The draw capture of the probe RE-G2a (DA0422): the pure decisions (signature, difference of frames, pass marks, the states of the capture and the guaranteed
// show), the store, the text of the file and the reader of the pipeline state on a software device. The hooks and the hide of the object have no test without MCC.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Common::Engine::Type::k_NoHandle;
    using Engine::Render::DrawCapture::State::DrawCaptureStore;
    using Engine::Render::DrawCapture::System::AdvanceDrawCapture;
    using Engine::Render::DrawCapture::System::BuildCaptureText;
    using Engine::Render::DrawCapture::System::CanKeepDraw;
    using Engine::Render::DrawCapture::System::ChooseCaptureMode;
    using Engine::Render::DrawCapture::System::ConsumeSignature;
    using Engine::Render::DrawCapture::System::DecideStaging;
    using Engine::Render::DrawCapture::System::CountSignatures;
    using Engine::Render::DrawCapture::System::DescribeCaptureFailure;
    using Engine::Render::DrawCapture::System::DescribeCaptureState;
    using Engine::Render::DrawCapture::System::DescribePassMark;
    using Engine::Render::DrawCapture::System::EncodePassMark;
    using Engine::Render::DrawCapture::System::FindDifference;
    using Engine::Render::DrawCapture::System::IsCaptureRunning;
    using Engine::Render::DrawCapture::System::ReadDrawSignature;
    using Engine::Render::DrawCapture::System::ReadDrawState;
    using Engine::Render::DrawCapture::System::StageDrawBuffers;
    using Engine::Render::DrawCapture::System::SummarizeCapture;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawBrief;
    using Engine::Render::DrawCapture::Type::DrawCaptureFailure;
    using Engine::Render::DrawCapture::Type::DrawCaptureHide;
    using Engine::Render::DrawCapture::Type::DrawCaptureInput;
    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawCaptureProgress;
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawCaptureState;
    using Engine::Render::DrawCapture::Type::DrawCaptureStatus;
    using Engine::Render::DrawCapture::Type::DrawCaptureStep;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSignature;
    using Engine::Render::DrawCapture::Type::PassKind;
    using Engine::Render::DrawCapture::Type::StageDecision;
    using Engine::Render::DrawCapture::Type::StagedKind;
    using Engine::Render::DrawCapture::Type::StagingLedger;
    using Engine::Render::DrawCapture::Type::StateDescriptions;
    using Engine::Render::DrawCapture::Type::k_ApplyTimeoutFrames;
    using Engine::Render::DrawCapture::Type::k_MaxDraws;
    using Engine::Render::DrawCapture::Type::k_MaxStagedBytes;
    using Engine::Render::DrawCapture::Type::k_MaxStagedDraws;
    using Engine::Render::DrawCapture::Type::k_NoPassMark;
    using Engine::Render::DrawCapture::Type::k_SettleFrames;
    using Engine::Render::DrawCapture::Type::k_StagedResourceBytes;

    constexpr std::uint32_t k_Target{ 0x10005 };

    auto MakeSignature(std::uint64_t vertexShader, std::uint32_t count = 36) -> DrawSignature
    {
        return DrawSignature{ .VertexShader = vertexShader, .PixelShader = 0x20, .InputLayout = 0x30, .VertexBuffer = 0x40, .IndexBuffer = 0x50, .IndexFormat = 57,
            .Kind = DrawKind::DrawIndexed, .Count = count, .InstanceCount = 1, .Start = 0, .BaseVertex = 0 };
    }

    auto Brief(std::uint64_t vertexShader, std::int32_t pass = k_NoPassMark) -> DrawBrief
    {
        return DrawBrief{ .Signature = MakeSignature(vertexShader), .Pass = pass };
    }

    // Runs the machine over frame boundaries, applying what it asks as the game thread would.
    struct CaptureRun
    {
        DrawCaptureProgress Progress{};
        bool IsHidden{ false };
        bool IsShown{ false };
        bool IsHideAsked{ false };
        std::vector<DrawCaptureState> States{};
        DrawCaptureFailure Failure{ DrawCaptureFailure::None };
        std::uint32_t HidesAsked{ 0 };
        std::uint32_t ShowsAsked{ 0 };

        auto Step(const DrawCaptureInput& input) -> DrawCaptureStep
        {
            const DrawCaptureStep step{ AdvanceDrawCapture(Progress, input) };
            Progress = step.Next;
            if (step.Hide == DrawCaptureHide::Hide) ++HidesAsked;
            if (step.Hide == DrawCaptureHide::Show) ++ShowsAsked;
            if (step.Failure != DrawCaptureFailure::None) Failure = step.Failure;
            if (States.empty() || States.back() != Progress.State) States.push_back(Progress.State);
            return step;
        }
    };
}

TEST(DrawCaptureTests, TwoSignaturesAreEqualOnlyWhenEveryFieldIs)
{
    const DrawSignature base{ MakeSignature(0x10) };
    EXPECT_EQ(base, MakeSignature(0x10));

    DrawSignature other{ base };
    other.VertexShader = 0x11;
    EXPECT_NE(base, other);

    other = base;
    other.PixelShader = 1;
    EXPECT_NE(base, other);

    other = base;
    other.InputLayout = 1;
    EXPECT_NE(base, other);

    other = base;
    other.VertexBuffer = 1;
    EXPECT_NE(base, other);

    other = base;
    other.IndexBuffer = 1;
    EXPECT_NE(base, other);

    other = base;
    other.IndexFormat = 42;
    EXPECT_NE(base, other);

    other = base;
    other.Count = 37;
    EXPECT_NE(base, other);

    other = base;
    other.InstanceCount = 2;
    EXPECT_NE(base, other);

    other = base;
    other.Start = 3;
    EXPECT_NE(base, other);

    other = base;
    other.BaseVertex = -1;
    EXPECT_NE(base, other);

    other = base;
    other.Kind = DrawKind::Draw;
    EXPECT_NE(base, other);
}

TEST(DrawCaptureTests, TheDifferenceCountsRepeatedDrawsAndKeepsTheOrder)
{
    const std::vector<DrawBrief> a{ Brief(1), Brief(1), Brief(2), Brief(3), Brief(1) };
    const std::vector<DrawBrief> b{ Brief(1), Brief(2), Brief(1) };

    // Three draws of 1 against two: the last one is the difference. 3 is not in b.
    EXPECT_EQ(FindDifference(a, b), (std::vector<std::size_t>{ 3, 4 }));
    EXPECT_TRUE(FindDifference(a, a).empty());
    EXPECT_TRUE(FindDifference({}, b).empty());
    EXPECT_EQ(FindDifference(b, {}).size(), 3u);
}

TEST(DrawCaptureTests, ASignatureIsConsumedOnceForEachDrawOfTheOtherFrame)
{
    auto counts{ CountSignatures({ Brief(1), Brief(1), Brief(2) }) };
    EXPECT_EQ(counts.size(), 2u);

    EXPECT_TRUE(ConsumeSignature(counts, MakeSignature(1)));
    EXPECT_TRUE(ConsumeSignature(counts, MakeSignature(1)));
    EXPECT_FALSE(ConsumeSignature(counts, MakeSignature(1)));
    EXPECT_TRUE(ConsumeSignature(counts, MakeSignature(2)));
    EXPECT_FALSE(ConsumeSignature(counts, MakeSignature(2)));
    EXPECT_FALSE(ConsumeSignature(counts, MakeSignature(9)));
}

TEST(DrawCaptureTests, AFrameKeepsNoMoreDrawsThanTheCap)
{
    EXPECT_TRUE(CanKeepDraw(0));
    EXPECT_TRUE(CanKeepDraw(k_MaxDraws - 1));
    EXPECT_FALSE(CanKeepDraw(k_MaxDraws));
    EXPECT_FALSE(CanKeepDraw(k_MaxDraws + 5));
    EXPECT_EQ(k_MaxDraws, 20000u);
}

TEST(DrawCaptureTests, OnlyTheDrawsInsideAPassAreStagedAndOnlyUnderTheCaps)
{
    const std::int32_t pass{ EncodePassMark(PassKind::Opaque, 0) };

    EXPECT_EQ(DecideStaging(pass, 0, 0), StageDecision::Stage);
    EXPECT_EQ(DecideStaging(pass, k_MaxStagedDraws - 1, k_MaxStagedBytes - 1), StageDecision::Stage);
    EXPECT_EQ(DecideStaging(pass, k_MaxStagedDraws, 0), StageDecision::SkipByCap);
    EXPECT_EQ(DecideStaging(pass, 0, k_MaxStagedBytes), StageDecision::SkipByCap);
    EXPECT_EQ(DecideStaging(k_NoPassMark, 0, 0), StageDecision::SkipUnmarked);
    EXPECT_EQ(DecideStaging(k_NoPassMark, k_MaxStagedDraws, k_MaxStagedBytes), StageDecision::SkipUnmarked);
    EXPECT_EQ(k_MaxStagedBytes, 16ull * 1024 * 1024);
    EXPECT_EQ(k_MaxStagedDraws, 512u);
}

TEST(DrawCaptureTests, AFaultOfTheHideFunctionFailsARunningCaptureWithItsOwnReasonAndShowsAgain)
{
    const DrawCaptureProgress progress{ .State = DrawCaptureState::Hiding, .IsHideAsked = true };
    const DrawCaptureStep step{ AdvanceDrawCapture(progress, DrawCaptureInput{ .IsHideFaulted = true, .IsTargetLost = true }) };

    EXPECT_EQ(step.Next.State, DrawCaptureState::Failed);
    EXPECT_EQ(step.Failure, DrawCaptureFailure::HideFault);
    EXPECT_EQ(step.Hide, DrawCaptureHide::Show);
    EXPECT_NE(DescribeCaptureFailure(DrawCaptureFailure::HideFault), DescribeCaptureFailure(DrawCaptureFailure::TargetLost));
}

TEST(DrawCaptureTests, ThePassMarkKeepsTheKindAndTheNumberAndNamesThem)
{
    const std::int32_t depth{ EncodePassMark(PassKind::Depth, 0xB) };
    const std::int32_t zero{ EncodePassMark(PassKind::Depth, 0) };
    const std::int32_t opaque{ EncodePassMark(PassKind::Opaque, 0) };
    const std::int32_t transparent{ EncodePassMark(PassKind::Transparent, 0) };

    EXPECT_EQ(std::set<std::int32_t>({ k_NoPassMark, depth, zero, opaque, transparent }).size(), 5u);
    EXPECT_EQ(DescribePassMark(depth), "depth 0xb");
    EXPECT_EQ(DescribePassMark(zero), "depth 0x0");
    EXPECT_EQ(DescribePassMark(opaque), "opaque");
    EXPECT_EQ(DescribePassMark(transparent), "transparent");
    EXPECT_EQ(DescribePassMark(k_NoPassMark), "none");
}

TEST(DrawCaptureTests, NestedPassesRestoreTheOuterMarkAndEachThreadHasItsOwn)
{
    const DrawCaptureStore store{};
    const std::int32_t outer{ EncodePassMark(PassKind::Opaque, 0) };
    const std::int32_t inner{ EncodePassMark(PassKind::Depth, 0xB) };

    EXPECT_EQ(store.GetPass(), k_NoPassMark);
    {
        const DrawCaptureStore::PassScope outerScope{ outer };
        EXPECT_EQ(store.GetPass(), outer);
        {
            const DrawCaptureStore::PassScope innerScope{ inner };
            EXPECT_EQ(store.GetPass(), inner);

            std::int32_t seenByOtherThread{ outer };
            std::thread{ [&] { seenByOtherThread = store.GetPass(); } }.join();
            EXPECT_EQ(seenByOtherThread, k_NoPassMark);
        }
        EXPECT_EQ(store.GetPass(), outer);
    }
    EXPECT_EQ(store.GetPass(), k_NoPassMark);
}

TEST(DrawCaptureTests, TheOverlayMarkNestsAndIsOnlyOfTheThreadThatSetIt)
{
    const DrawCaptureStore store{};
    EXPECT_FALSE(store.IsOverlay());
    {
        const DrawCaptureStore::OverlayScope outer{};
        EXPECT_TRUE(store.IsOverlay());
        {
            const DrawCaptureStore::OverlayScope inner{};
            EXPECT_TRUE(store.IsOverlay());
        }
        EXPECT_TRUE(store.IsOverlay());

        bool seenByOtherThread{ true };
        std::thread{ [&] { seenByOtherThread = store.IsOverlay(); } }.join();
        EXPECT_FALSE(seenByOtherThread);
    }
    EXPECT_FALSE(store.IsOverlay());
}

TEST(DrawCaptureTests, TheStoreTakesTheRequestOnceAndIgnoresNoHandle)
{
    DrawCaptureStore store{};
    EXPECT_FALSE(store.TakeRequest().has_value());

    store.Request(k_NoHandle);
    EXPECT_FALSE(store.TakeRequest().has_value());

    store.Request(k_Target);
    EXPECT_EQ(store.TakeRequest(), std::optional<std::uint32_t>{ k_Target });
    EXPECT_FALSE(store.TakeRequest().has_value());

    EXPECT_FALSE(store.TakeCancel());
    store.Cancel();
    EXPECT_TRUE(store.TakeCancel());
    EXPECT_FALSE(store.TakeCancel());

    EXPECT_EQ(store.GetMode(), DrawCaptureMode::None);
    store.SetMode(DrawCaptureMode::Full);
    EXPECT_EQ(store.GetMode(), DrawCaptureMode::Full);

    store.PublishStatus(DrawCaptureStatus{ .State = DrawCaptureState::Done, .DrawsA = 4, .Difference = 2, .Path = "x.txt" });
    EXPECT_EQ(store.GetStatus().DrawsA, 4u);
    EXPECT_EQ(store.GetStatus().Path, "x.txt");
}

TEST(DrawCaptureTests, OnlyTheFramesAAndBSignAndOnlyFrameCReadsEverything)
{
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::Idle), DrawCaptureMode::None);
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::FrameA), DrawCaptureMode::Signatures);
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::Hiding), DrawCaptureMode::None);
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::FrameB), DrawCaptureMode::Signatures);
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::Showing), DrawCaptureMode::None);
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::FrameC), DrawCaptureMode::Full);
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::Done), DrawCaptureMode::None);
    EXPECT_EQ(ChooseCaptureMode(DrawCaptureState::Failed), DrawCaptureMode::None);
}

TEST(DrawCaptureTests, ACaptureGoesThroughEveryStateHidesOnceAndShowsOnce)
{
    CaptureRun run{};
    run.Step(DrawCaptureInput{ .IsRequested = true, .IsHideAvailable = true });
    EXPECT_EQ(run.Progress.State, DrawCaptureState::FrameA);

    // End of frame A: the hide is asked.
    const DrawCaptureStep hide{ run.Step(DrawCaptureInput{ .IsHideAvailable = true }) };
    EXPECT_EQ(hide.Hide, DrawCaptureHide::Hide);
    EXPECT_EQ(run.Progress.State, DrawCaptureState::Hiding);

    // The game thread has not applied it for two boundaries, then it does, and the capture lets k_SettleFrames boundaries pass.
    run.Step(DrawCaptureInput{});
    run.Step(DrawCaptureInput{});
    for (std::uint32_t i{ 0 }; i + 1 < k_SettleFrames; ++i)
    {
        run.Step(DrawCaptureInput{ .IsHideApplied = true });
        EXPECT_EQ(run.Progress.State, DrawCaptureState::Hiding);
    }
    run.Step(DrawCaptureInput{ .IsHideApplied = true });
    EXPECT_EQ(run.Progress.State, DrawCaptureState::FrameB);

    const DrawCaptureStep show{ run.Step(DrawCaptureInput{ .IsHideApplied = true }) };
    EXPECT_EQ(show.Hide, DrawCaptureHide::Show);
    EXPECT_EQ(run.Progress.State, DrawCaptureState::Showing);

    for (std::uint32_t i{ 0 }; i < k_SettleFrames; ++i) run.Step(DrawCaptureInput{ .IsShowApplied = true });
    EXPECT_EQ(run.Progress.State, DrawCaptureState::FrameC);

    run.Step(DrawCaptureInput{ .IsShowApplied = true });
    EXPECT_EQ(run.Progress.State, DrawCaptureState::Done);
    EXPECT_EQ(run.HidesAsked, 1u);
    EXPECT_EQ(run.ShowsAsked, 1u);
    EXPECT_EQ(run.Failure, DrawCaptureFailure::None);

    const std::vector<DrawCaptureState> expected{ DrawCaptureState::FrameA, DrawCaptureState::Hiding, DrawCaptureState::FrameB, DrawCaptureState::Showing,
        DrawCaptureState::FrameC, DrawCaptureState::Done };
    EXPECT_EQ(run.States, expected);

    // Done stays Done until a new request, which starts again.
    run.Step(DrawCaptureInput{});
    EXPECT_EQ(run.Progress.State, DrawCaptureState::Done);
    run.Step(DrawCaptureInput{ .IsRequested = true, .IsHideAvailable = true });
    EXPECT_EQ(run.Progress.State, DrawCaptureState::FrameA);
}

TEST(DrawCaptureTests, WithoutTheHideFunctionTheCaptureIsRefusedAndAsksForNothing)
{
    CaptureRun run{};
    const DrawCaptureStep step{ run.Step(DrawCaptureInput{ .IsRequested = true, .IsHideAvailable = false }) };

    EXPECT_EQ(run.Progress.State, DrawCaptureState::Failed);
    EXPECT_EQ(step.Failure, DrawCaptureFailure::HideUnavailable);
    EXPECT_EQ(step.Hide, DrawCaptureHide::None);
    EXPECT_FALSE(IsCaptureRunning(run.Progress.State));
}

TEST(DrawCaptureTests, EveryWayToFailAfterTheHideWasAskedShowsTheObjectAgain)
{
    // Cancel, a lost target and the wait that never ends, from each state where the hide may be pending.
    for (const DrawCaptureState state : { DrawCaptureState::Hiding, DrawCaptureState::FrameB })
    {
        const DrawCaptureProgress progress{ .State = state, .IsHideAsked = true };

        const DrawCaptureStep cancelled{ AdvanceDrawCapture(progress, DrawCaptureInput{ .IsCancelled = true }) };
        EXPECT_EQ(cancelled.Next.State, DrawCaptureState::Failed);
        EXPECT_EQ(cancelled.Hide, DrawCaptureHide::Show);
        EXPECT_EQ(cancelled.Failure, DrawCaptureFailure::Cancelled);

        const DrawCaptureStep lost{ AdvanceDrawCapture(progress, DrawCaptureInput{ .IsTargetLost = true }) };
        EXPECT_EQ(lost.Next.State, DrawCaptureState::Failed);
        EXPECT_EQ(lost.Hide, DrawCaptureHide::Show);
        EXPECT_EQ(lost.Failure, DrawCaptureFailure::TargetLost);
    }

    DrawCaptureProgress waiting{ .State = DrawCaptureState::Hiding, .IsHideAsked = true };
    DrawCaptureStep step{};
    for (std::uint32_t i{ 0 }; i <= k_ApplyTimeoutFrames && waiting.State == DrawCaptureState::Hiding; ++i)
    {
        step = AdvanceDrawCapture(waiting, DrawCaptureInput{});
        waiting = step.Next;
    }

    EXPECT_EQ(waiting.State, DrawCaptureState::Failed);
    EXPECT_EQ(step.Hide, DrawCaptureHide::Show);
    EXPECT_EQ(step.Failure, DrawCaptureFailure::Timeout);
}

TEST(DrawCaptureTests, ACancelBeforeTheHideIsAskedAsksForNothingAndAnIdleMachineIgnoresIt)
{
    const DrawCaptureStep early{ AdvanceDrawCapture(DrawCaptureProgress{ .State = DrawCaptureState::FrameA }, DrawCaptureInput{ .IsCancelled = true }) };
    EXPECT_EQ(early.Next.State, DrawCaptureState::Failed);
    EXPECT_EQ(early.Hide, DrawCaptureHide::None);

    const DrawCaptureStep idle{ AdvanceDrawCapture(DrawCaptureProgress{}, DrawCaptureInput{ .IsCancelled = true, .IsTargetLost = true }) };
    EXPECT_EQ(idle.Next.State, DrawCaptureState::Idle);
    EXPECT_EQ(idle.Failure, DrawCaptureFailure::None);
}

TEST(DrawCaptureTests, EveryStateAndFailureHasAName)
{
    std::set<std::string_view> names{};
    for (const DrawCaptureState state : { DrawCaptureState::Idle, DrawCaptureState::FrameA, DrawCaptureState::Hiding, DrawCaptureState::FrameB, DrawCaptureState::Showing,
        DrawCaptureState::FrameC, DrawCaptureState::Done, DrawCaptureState::Failed })
    {
        names.insert(DescribeCaptureState(state));
    }
    EXPECT_EQ(names.size(), 8u);

    names.clear();
    for (const DrawCaptureFailure failure : { DrawCaptureFailure::None, DrawCaptureFailure::HideUnavailable, DrawCaptureFailure::TargetLost,
        DrawCaptureFailure::Cancelled, DrawCaptureFailure::Timeout })
    {
        names.insert(DescribeCaptureFailure(failure));
    }
    EXPECT_EQ(names.size(), 5u);
}

TEST(DrawCaptureTests, TheSummaryCountsTheDrawsOfEachFrameByPassAndBothDifferences)
{
    const std::int32_t depth{ EncodePassMark(PassKind::Depth, 0) };
    const std::int32_t opaque{ EncodePassMark(PassKind::Opaque, 0) };

    DrawCaptureResult result{};
    result.FrameA = { Brief(1, depth), Brief(2, opaque), Brief(3, opaque) };
    result.FrameB = { Brief(1, depth), Brief(2, opaque) };
    result.FrameC.push_back(DrawRecord{ .Brief = Brief(1, depth), .Position = 0 });
    result.FrameC.push_back(DrawRecord{ .Brief = Brief(3, opaque), .Position = 1, .IsDifference = true });

    const auto summary{ SummarizeCapture(result) };
    EXPECT_EQ(summary.DrawsA, 3u);
    EXPECT_EQ(summary.DrawsB, 2u);
    EXPECT_EQ(summary.DrawsC, 2u);
    EXPECT_EQ(summary.DifferenceAB, 1u);
    EXPECT_EQ(summary.DifferenceCB, 1u);
    EXPECT_EQ(summary.ByPass.at(opaque).FrameA, 2u);
    EXPECT_EQ(summary.ByPass.at(opaque).DifferenceAB, 1u);
    EXPECT_EQ(summary.ByPass.at(opaque).DifferenceCB, 1u);
    EXPECT_EQ(summary.ByPass.at(depth).DifferenceAB, 0u);
    EXPECT_EQ(summary.ByPass.at(depth).FrameC, 1u);
}

TEST(DrawCaptureTests, TheFileHasTheSummaryTheListTheStatesAndTheHexOfTheDifference)
{
    DrawCaptureResult result{ .Target = k_Target, .HasSourceNodes = true, .SourceNodes = 12 };
    result.SourceFirst = { 1.5f, 2.5f, 3.5f };
    result.SourceHead = { 4.0f, 5.0f, 6.0f };
    result.FrameA = { Brief(1), Brief(2) };
    result.FrameB = { Brief(1) };
    result.States[0x99] = "rasterizer: fill 3";

    DrawRecord same{ .Brief = Brief(1), .Position = 0 };
    DrawRecord different{ .Brief = Brief(2, EncodePassMark(PassKind::Transparent, 0)), .Position = 1, .IsDifference = true };
    different.VertexConstants[2] = { .Buffer = 0xC0DE, .ByteWidth = 32 };
    different.Staged.push_back({ .Kind = StagedKind::VertexConstant, .Slot = 2, .Buffer = 0xC0DE, .Size = 32, .Bytes = std::vector<std::uint8_t>{ 0x00, 0xAB, 0xFF } });
    result.FrameC = { same, different };

    const std::string text{ BuildCaptureText(result) };
    EXPECT_NE(text.find("draws A 2"), std::string::npos);
    EXPECT_NE(text.find("difference A - B 1 draws, C - B 1 draws"), std::string::npos);
    EXPECT_NE(text.find("source nodes in the mirror: 12 nodes, translation of node 0 (1.5, 2.5, 3.5), of node 11 (4, 5, 6)"), std::string::npos);
    EXPECT_NE(text.find("    1 * pass transparent:"), std::string::npos);
    EXPECT_NE(text.find("    0   pass none:"), std::string::npos);
    EXPECT_NE(text.find("0x99 rasterizer: fill 3"), std::string::npos);
    EXPECT_NE(text.find("vs cb2: 0xc0de, 32 bytes"), std::string::npos);
    EXPECT_NE(text.find("staged vs constant buffer slot 2: 0xc0de, size 32, copied 3"), std::string::npos);
    EXPECT_NE(text.find("00000: 00 ab ff"), std::string::npos);
    EXPECT_NE(text.find("not captured: indirect and auto draws"), std::string::npos);
    EXPECT_NE(text.find("third party overlay"), std::string::npos);
    EXPECT_NE(text.find("staging: 0 draws staged"), std::string::npos);

    // The draw that is not in the difference is listed but not dumped.
    EXPECT_EQ(text.find("draw 0 pass"), std::string::npos);
    EXPECT_NE(text.find("draw 1 pass transparent"), std::string::npos);
}

TEST(DrawCaptureTests, TheReaderGivesTheBoundStateAndReleasesEveryReference)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
    {
        GTEST_SKIP() << "No software D3D11 device.";
    }

    std::vector<std::uint8_t> pattern(8192);
    for (std::size_t i{ 0 }; i < pattern.size(); ++i) pattern[i] = static_cast<std::uint8_t>(i % 251);
    const D3D11_SUBRESOURCE_DATA data{ .pSysMem = pattern.data() };

    ComPtr<ID3D11Buffer> constants{};
    const D3D11_BUFFER_DESC constantsDesc{ .ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER };
    ASSERT_TRUE(SUCCEEDED(device->CreateBuffer(&constantsDesc, &data, constants.GetAddressOf())));

    ComPtr<ID3D11Buffer> vertices{};
    const D3D11_BUFFER_DESC vertexDesc{ .ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER };
    ASSERT_TRUE(SUCCEEDED(device->CreateBuffer(&vertexDesc, &data, vertices.GetAddressOf())));

    ComPtr<ID3D11Buffer> indices{};
    const D3D11_BUFFER_DESC indexDesc{ .ByteWidth = 128, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_INDEX_BUFFER };
    ASSERT_TRUE(SUCCEEDED(device->CreateBuffer(&indexDesc, &data, indices.GetAddressOf())));

    ComPtr<ID3D11Buffer> table{};
    const D3D11_BUFFER_DESC tableDesc{ .ByteWidth = 8192, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE };
    ASSERT_TRUE(SUCCEEDED(device->CreateBuffer(&tableDesc, &data, table.GetAddressOf())));

    ComPtr<ID3D11ShaderResourceView> tableView{};
    D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{ .Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER };
    viewDesc.Buffer.FirstElement = 4;
    viewDesc.Buffer.NumElements = 100;
    ASSERT_TRUE(SUCCEEDED(device->CreateShaderResourceView(table.Get(), &viewDesc, tableView.GetAddressOf())));

    ComPtr<ID3D11Texture2D> texture{};
    const D3D11_TEXTURE2D_DESC textureDesc{ .Width = 16, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET };
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&textureDesc, nullptr, texture.GetAddressOf())));
    ComPtr<ID3D11RenderTargetView> target{};
    ASSERT_TRUE(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf())));

    ComPtr<ID3D11RasterizerState> rasterizer{};
    const D3D11_RASTERIZER_DESC rasterizerDesc{ .FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE };
    ASSERT_TRUE(SUCCEEDED(device->CreateRasterizerState(&rasterizerDesc, rasterizer.GetAddressOf())));

    ID3D11Buffer* vertexBuffers[1]{ vertices.Get() };
    const UINT stride{ 32 };
    const UINT offset{ 16 };
    context->IASetVertexBuffers(0, 1, vertexBuffers, &stride, &offset);
    context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 4);
    ID3D11Buffer* constantBuffers[1]{ constants.Get() };
    context->VSSetConstantBuffers(0, 1, constantBuffers);
    context->PSSetConstantBuffers(3, 1, constantBuffers);
    ID3D11ShaderResourceView* views[1]{ tableView.Get() };
    context->VSSetShaderResources(2, 1, views);
    ID3D11RenderTargetView* targets[1]{ target.Get() };
    context->OMSetRenderTargets(1, targets, nullptr);
    context->RSSetState(rasterizer.Get());

    // The counts of references before: a Get that is not released leaves one more.
    const auto countReferences = [](IUnknown* object)
    {
        object->AddRef();
        return object->Release();
    };
    const std::array<ULONG, 6> before{ countReferences(constants.Get()), countReferences(vertices.Get()), countReferences(indices.Get()),
        countReferences(tableView.Get()), countReferences(target.Get()), countReferences(rasterizer.Get()) };

    const DrawArguments arguments{ .Kind = DrawKind::DrawIndexed, .Count = 6, .Start = 2, .BaseVertex = -3 };
    const DrawSignature signature{ ReadDrawSignature(context.Get(), arguments) };
    EXPECT_EQ(signature.VertexBuffer, reinterpret_cast<std::uint64_t>(vertices.Get()));
    EXPECT_EQ(signature.IndexBuffer, reinterpret_cast<std::uint64_t>(indices.Get()));
    EXPECT_EQ(signature.IndexFormat, static_cast<std::uint32_t>(DXGI_FORMAT_R16_UINT));
    EXPECT_EQ(signature.VertexShader, 0u);
    EXPECT_EQ(signature.Count, 6u);
    EXPECT_EQ(signature.BaseVertex, -3);

    DrawRecord record{};
    StateDescriptions states{};
    const std::int32_t pass{ EncodePassMark(PassKind::Opaque, 0) };
    ReadDrawState(context.Get(), arguments, pass, record, states);

    EXPECT_EQ(record.Brief.Signature, signature);
    EXPECT_EQ(record.Brief.Pass, pass);
    EXPECT_EQ(record.VertexBuffers[0].Stride, 32u);
    EXPECT_EQ(record.VertexBuffers[0].Offset, 16u);
    EXPECT_EQ(record.VertexBuffers[0].ByteWidth, 256u);
    EXPECT_EQ(record.VertexBuffers[1].Buffer, 0u);
    EXPECT_EQ(record.IndexBuffer.Offset, 4u);
    EXPECT_EQ(record.IndexBuffer.ByteWidth, 128u);
    EXPECT_EQ(record.VertexConstants[0].Buffer, reinterpret_cast<std::uint64_t>(constants.Get()));
    EXPECT_EQ(record.VertexConstants[0].ByteWidth, 64u);
    EXPECT_EQ(record.PixelConstants[3].ByteWidth, 64u);
    EXPECT_EQ(record.PixelConstants[0].Buffer, 0u);
    EXPECT_TRUE(record.VertexResources[2].IsBuffer);
    EXPECT_EQ(record.VertexResources[2].ByteWidth, 8192u);
    EXPECT_EQ(record.VertexResources[2].FirstElement, 4u);
    EXPECT_EQ(record.VertexResources[2].NumElements, 100u);
    EXPECT_EQ(record.VertexResources[2].Resource, reinterpret_cast<std::uint64_t>(table.Get()));
    EXPECT_EQ(record.Targets[0].Width, 16u);
    EXPECT_EQ(record.Targets[0].Height, 8u);
    EXPECT_EQ(record.Targets[0].Format, static_cast<std::uint32_t>(DXGI_FORMAT_R8G8B8A8_UNORM));
    EXPECT_EQ(record.RasterizerState, reinterpret_cast<std::uint64_t>(rasterizer.Get()));
    ASSERT_TRUE(states.contains(reinterpret_cast<std::uint64_t>(rasterizer.Get())));
    EXPECT_NE(states.at(reinterpret_cast<std::uint64_t>(rasterizer.Get())).find("rasterizer: fill 3 cull 3"), std::string::npos);

    // RE-G2d.A: the buffers (vertex, index, constant, the one of the view) are described once each by their pointer, with their usage and bind flags.
    for (const ID3D11Buffer* buffer : { constants.Get(), vertices.Get(), indices.Get(), table.Get() })
    {
        ASSERT_TRUE(states.contains(reinterpret_cast<std::uint64_t>(buffer)));
        EXPECT_NE(states.at(reinterpret_cast<std::uint64_t>(buffer)).find("buffer: usage 0 cpu access 0x0 bind"), std::string::npos);
    }

    EXPECT_NE(states.at(reinterpret_cast<std::uint64_t>(constants.Get())).find("bytes 64"), std::string::npos);
    EXPECT_EQ(states.size(), 5u);

    EXPECT_FALSE(record.IsPredicated);
    StagingLedger ledger{};
    StageDrawBuffers(context.Get(), record, ledger);
    ASSERT_EQ(record.Staged.size(), 3u);
    EXPECT_EQ(record.Staged[0].Kind, StagedKind::VertexConstant);
    EXPECT_EQ(record.Staged[0].Slot, 0u);
    EXPECT_EQ(record.Staged[0].Bytes, std::vector<std::uint8_t>(pattern.begin(), pattern.begin() + 64));
    EXPECT_EQ(record.Staged[1].Kind, StagedKind::PixelConstant);
    EXPECT_EQ(record.Staged[1].Slot, 3u);
    EXPECT_EQ(record.Staged[2].Kind, StagedKind::VertexResource);
    EXPECT_EQ(record.Staged[2].Slot, 2u);
    EXPECT_EQ(record.Staged[2].Size, 8192u);
    EXPECT_EQ(record.Staged[2].Bytes, std::vector<std::uint8_t>(pattern.begin(), pattern.begin() + k_StagedResourceBytes));

    const std::array<ULONG, 6> after{ countReferences(constants.Get()), countReferences(vertices.Get()), countReferences(indices.Get()),
        countReferences(tableView.Get()), countReferences(target.Get()), countReferences(rasterizer.Get()) };
    EXPECT_EQ(after, before);

    EXPECT_EQ(ledger.Bytes, 64u + k_StagedResourceBytes);

    // The same buffers with the same bytes at another draw, with a predicate set: kept once, the copies do not use the predicate and it is put back.
    ComPtr<ID3D11Predicate> predicate{};
    const D3D11_QUERY_DESC queryDesc{ .Query = D3D11_QUERY_OCCLUSION_PREDICATE };
    ASSERT_TRUE(SUCCEEDED(device->CreatePredicate(&queryDesc, predicate.GetAddressOf())));
    context->SetPredication(predicate.Get(), TRUE);

    DrawRecord second{ .Position = 7 };
    ReadDrawState(context.Get(), arguments, pass, second, states);
    EXPECT_TRUE(second.IsPredicated);
    StageDrawBuffers(context.Get(), second, ledger);
    ASSERT_EQ(second.Staged.size(), 3u);
    for (const auto& staged : second.Staged)
    {
        EXPECT_TRUE(staged.IsRepeat);
        EXPECT_EQ(staged.RepeatOf, 0u);
        EXPECT_TRUE(staged.Bytes.empty());
    }
    EXPECT_EQ(ledger.Bytes, 64u + k_StagedResourceBytes);

    ComPtr<ID3D11Predicate> stillPredicate{};
    BOOL stillValue{ FALSE };
    context->GetPredication(stillPredicate.GetAddressOf(), &stillValue);
    EXPECT_EQ(stillPredicate.Get(), predicate.Get());
    EXPECT_EQ(stillValue, TRUE);
    context->SetPredication(nullptr, FALSE);

    // The capture changed nothing the game bound.
    ComPtr<ID3D11Buffer> stillBound{};
    context->VSGetConstantBuffers(0, 1, stillBound.GetAddressOf());
    EXPECT_EQ(stillBound.Get(), constants.Get());
}