module Engine.Render.DrawCapture.System;
import :Decision;

import std;

namespace
{
    using Engine::Render::DrawCapture::Type::DrawBrief;
    using Engine::Render::DrawCapture::Type::DrawCaptureFailure;
    using Engine::Render::DrawCapture::Type::DrawCaptureHide;
    using Engine::Render::DrawCapture::Type::DrawCaptureInput;
    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawCaptureProgress;
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawCaptureState;
    using Engine::Render::DrawCapture::Type::DrawCaptureStep;
    using Engine::Render::DrawCapture::Type::DrawCaptureSummary;
    using Engine::Render::DrawCapture::Type::DrawSignature;
    using Engine::Render::DrawCapture::Type::PassKind;
    using Engine::Render::DrawCapture::Type::SignatureCounts;
    using Engine::Render::DrawCapture::Type::StageDecision;

    using Engine::Render::DrawCapture::Type::k_ApplyTimeoutFrames;
    using Engine::Render::DrawCapture::Type::k_MaxDraws;
    using Engine::Render::DrawCapture::Type::k_MaxStagedBytes;
    using Engine::Render::DrawCapture::Type::k_MaxStagedDraws;
    using Engine::Render::DrawCapture::Type::k_NoPassMark;
    using Engine::Render::DrawCapture::Type::k_SettleFrames;

    constexpr std::uint32_t k_PassKindShift{ 12 };
    constexpr std::int32_t k_PassNumberMask{ (1 << k_PassKindShift) - 1 };

    // return: The step of a state that waits for the game thread to apply a hide state and then lets k_SettleFrames boundaries pass before the next state.
    auto WaitForApply(const DrawCaptureProgress& progress, bool isApplied, DrawCaptureState next) -> DrawCaptureStep
    {
        DrawCaptureStep step{ .Next = progress };
        ++step.Next.Waited;
        if (isApplied) ++step.Next.Settled;

        if (step.Next.Settled >= k_SettleFrames)
        {
            step.Next = DrawCaptureProgress{ .State = next, .IsHideAsked = progress.IsHideAsked };
        }
        else if (step.Next.Waited > k_ApplyTimeoutFrames)
        {
            step.Next = DrawCaptureProgress{ .State = DrawCaptureState::Failed };
            step.Hide = progress.IsHideAsked ? DrawCaptureHide::Show : DrawCaptureHide::None;
            step.Failure = DrawCaptureFailure::Timeout;
        }

        return step;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto EncodePassMark(PassKind kind, std::int32_t number) -> std::int32_t
    {
        return (static_cast<std::int32_t>(kind) << k_PassKindShift) | (number & k_PassNumberMask);
    }

    auto DecodePassKind(std::int32_t mark) -> PassKind
    {
        return static_cast<PassKind>(mark >> k_PassKindShift);
    }

    auto DescribePassMark(std::int32_t mark) -> std::string
    {
        const PassKind kind{ DecodePassKind(mark) };
        switch (kind)
        {
        case PassKind::Depth: return std::format("depth {:#x}", mark & k_PassNumberMask);
        case PassKind::Opaque: return "opaque";
        case PassKind::Transparent: return "transparent";
        case PassKind::None: break;
        }

        return "none";
    }

    auto CountSignatures(const std::vector<DrawBrief>& frame) -> SignatureCounts
    {
        SignatureCounts counts{};
        for (const DrawBrief& draw : frame) ++counts[draw.Signature];
        return counts;
    }

    auto ConsumeSignature(SignatureCounts& counts, const DrawSignature& signature) -> bool
    {
        const auto found{ counts.find(signature) };
        if (found == counts.end() || found->second == 0) return false;

        --found->second;
        return true;
    }

    auto FindDifference(const std::vector<DrawBrief>& a, const std::vector<DrawBrief>& b) -> std::vector<std::size_t>
    {
        SignatureCounts counts{ CountSignatures(b) };

        std::vector<std::size_t> difference{};
        for (std::size_t i{ 0 }; i < a.size(); ++i)
        {
            if (!ConsumeSignature(counts, a[i].Signature)) difference.push_back(i);
        }

        return difference;
    }

    auto IsCaptureRunning(DrawCaptureState state) -> bool
    {
        return state != DrawCaptureState::Idle && state != DrawCaptureState::Done && state != DrawCaptureState::Failed;
    }

    auto DecideStaging(std::int32_t pass, std::uint32_t stagedDraws, std::uint64_t stagedBytes) -> StageDecision
    {
        if (pass == k_NoPassMark) return StageDecision::SkipUnmarked;
        return stagedDraws >= k_MaxStagedDraws || stagedBytes >= k_MaxStagedBytes ? StageDecision::SkipByCap : StageDecision::Stage;
    }

    auto CanKeepDraw(std::size_t kept) -> bool
    {
        return kept < k_MaxDraws;
    }

    auto ChooseCaptureMode(DrawCaptureState state) -> DrawCaptureMode
    {
        switch (state)
        {
        case DrawCaptureState::FrameA:
        case DrawCaptureState::FrameB: return DrawCaptureMode::Signatures;
        case DrawCaptureState::FrameC: return DrawCaptureMode::Full;
        default: break;
        }

        return DrawCaptureMode::None;
    }

    auto AdvanceDrawCapture(const DrawCaptureProgress& progress, const DrawCaptureInput& input) -> DrawCaptureStep
    {
        DrawCaptureStep step{ .Next = progress };

        if (!IsCaptureRunning(progress.State))
        {
            if (!input.IsRequested) return step;

            if (!input.IsHideAvailable)
            {
                step.Next = DrawCaptureProgress{ .State = DrawCaptureState::Failed };
                step.Failure = DrawCaptureFailure::HideUnavailable;
                return step;
            }

            step.Next = DrawCaptureProgress{ .State = DrawCaptureState::FrameA };
            return step;
        }

        if (input.IsCancelled || input.IsHideFaulted || input.IsTargetLost)
        {
            step.Next = DrawCaptureProgress{ .State = DrawCaptureState::Failed };
            step.Hide = progress.IsHideAsked ? DrawCaptureHide::Show : DrawCaptureHide::None;
            step.Failure = input.IsCancelled ? DrawCaptureFailure::Cancelled : input.IsHideFaulted ? DrawCaptureFailure::HideFault : DrawCaptureFailure::TargetLost;
            return step;
        }

        switch (progress.State)
        {
        case DrawCaptureState::FrameA:
            step.Next = DrawCaptureProgress{ .State = DrawCaptureState::Hiding, .IsHideAsked = true };
            step.Hide = DrawCaptureHide::Hide;
            return step;
        case DrawCaptureState::Hiding: return WaitForApply(progress, input.IsHideApplied, DrawCaptureState::FrameB);
        case DrawCaptureState::FrameB:
            step.Next = DrawCaptureProgress{ .State = DrawCaptureState::Showing };
            step.Hide = DrawCaptureHide::Show;
            return step;
        case DrawCaptureState::Showing: return WaitForApply(progress, input.IsShowApplied, DrawCaptureState::FrameC);
        default: break;
        }

        step.Next = DrawCaptureProgress{ .State = DrawCaptureState::Done };
        return step;
    }

    auto SummarizeCapture(const DrawCaptureResult& result) -> DrawCaptureSummary
    {
        DrawCaptureSummary summary{ .DrawsA = static_cast<std::uint32_t>(result.FrameA.size()), .DrawsB = static_cast<std::uint32_t>(result.FrameB.size()),
            .DrawsC = static_cast<std::uint32_t>(result.FrameC.size()) };

        for (const DrawBrief& draw : result.FrameA) ++summary.ByPass[draw.Pass].FrameA;
        for (const DrawBrief& draw : result.FrameB) ++summary.ByPass[draw.Pass].FrameB;
        for (const auto& draw : result.FrameC)
        {
            ++summary.ByPass[draw.Brief.Pass].FrameC;
            if (draw.IsDifference)
            {
                ++summary.DifferenceCB;
                ++summary.ByPass[draw.Brief.Pass].DifferenceCB;
            }
        }

        for (const std::size_t position : FindDifference(result.FrameA, result.FrameB))
        {
            ++summary.DifferenceAB;
            ++summary.ByPass[result.FrameA[position].Pass].DifferenceAB;
        }

        return summary;
    }

    auto DescribeCaptureState(DrawCaptureState state) -> std::string_view
    {
        switch (state)
        {
        case DrawCaptureState::Idle: return "idle";
        case DrawCaptureState::FrameA: return "frame A";
        case DrawCaptureState::Hiding: return "hiding";
        case DrawCaptureState::FrameB: return "frame B";
        case DrawCaptureState::Showing: return "showing";
        case DrawCaptureState::FrameC: return "frame C";
        case DrawCaptureState::Done: return "done";
        case DrawCaptureState::Failed: return "failed";
        }

        return "unknown";
    }

    auto DescribeCaptureFailure(DrawCaptureFailure failure) -> std::string_view
    {
        switch (failure)
        {
        case DrawCaptureFailure::None: return "none";
        case DrawCaptureFailure::HideUnavailable: return "object_hide not found";
        case DrawCaptureFailure::TargetLost: return "target lost (map change)";
        case DrawCaptureFailure::Cancelled: return "cancelled";
        case DrawCaptureFailure::Timeout: return "the game thread did not apply the hide in time";
        case DrawCaptureFailure::HideFault: return "object_hide faulted";
        }

        return "unknown";
    }
}