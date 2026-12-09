module;

#include <windows.h>
#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :Service;
import :Decision;
import :Reader;
import :Dump;

import Common.Engine.Type;
import Common.Time.System;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Time::System::LocalNow;

    using Engine::Base::Puppet::Type::NodeTranslations;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawBrief;
    using Engine::Render::DrawCapture::Type::DrawCaptureFailure;
    using Engine::Render::DrawCapture::Type::DrawCaptureHide;
    using Engine::Render::DrawCapture::Type::DrawCaptureInput;
    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawCaptureState;
    using Engine::Render::DrawCapture::Type::DrawCaptureStatus;
    using Engine::Render::DrawCapture::Type::DrawCaptureStep;
    using Engine::Render::DrawCapture::Type::DrawCaptureSummary;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::StageDecision;
    using Engine::Render::DrawCapture::Type::StagingLedger;

    // Folder inside the Artemis folder of LOCALAPPDATA and prefix of the file name.
    constexpr std::string_view k_CaptureFolder{ "Captures" };
    constexpr std::string_view k_FilePrefix{ "REG2a_" };
}

namespace Engine::Render::DrawCapture::System
{
    auto DrawCaptureService::OnDraw(ID3D11DeviceContext* context, const DrawArguments& arguments) noexcept -> void
    {
        if (m_IsStopped.load(std::memory_order_acquire) || m_DrawCaptureStore.IsOverlay()) return;
        if (context != m_RenderStore.GetContext() || GetCurrentThreadId() != m_RenderStore.GetPresentThread()) return;

        try
        {
            const DrawCaptureMode mode{ m_DrawCaptureStore.GetMode() };
            const std::int32_t pass{ m_DrawCaptureStore.GetPass() };

            if (mode == DrawCaptureMode::Signatures)
            {
                const bool isFrameA{ m_Progress.State == DrawCaptureState::FrameA };
                std::vector<DrawBrief>& frame{ isFrameA ? m_Result.FrameA : m_Result.FrameB };
                std::uint32_t& dropped{ isFrameA ? m_Result.DroppedA : m_Result.DroppedB };
                if (!CanKeepDraw(frame.size()))
                {
                    ++dropped;
                    return;
                }

                frame.push_back(DrawBrief{ .Signature = ReadDrawSignature(context, arguments), .Pass = pass });
                return;
            }

            if (mode != DrawCaptureMode::Full) return;

            const std::uint32_t position{ m_Position++ };
            if (!CanKeepDraw(m_Result.FrameC.size()))
            {
                ++m_Result.DroppedC;
                return;
            }

            DrawRecord record{ .Position = position };
            ReadDrawState(context, arguments, pass, record, m_Result.States);
            record.IsDifference = !ConsumeSignature(m_FrameBCounts, record.Brief.Signature);
            if (record.IsDifference)
            {
                const StageDecision decision{ DecideStaging(pass, m_Result.StagedDraws, m_Ledger.Bytes) };
                if (decision == StageDecision::Stage)
                {
                    StageDrawBuffers(context, record, m_Ledger);
                    ++m_Result.StagedDraws;
                    m_Result.StagedBytes = m_Ledger.Bytes;
                }
                else if (decision == StageDecision::SkipUnmarked) ++m_Result.SkippedUnmarked;
                else ++m_Result.SkippedByCap;
            }

            m_Result.FrameC.push_back(std::move(record));
        }
        catch (...)
        {
            m_DrawCaptureStore.SetMode(DrawCaptureMode::None);
            m_DrawCaptureStore.Cancel();
            m_Log.Message("[DrawCaptureService] ERROR: Reading the state of a draw failed, the capture is cancelled.");
        }
    }

    auto DrawCaptureService::OnPresent() noexcept -> void
    {
        try
        {
            this->Advance();
        }
        catch (...)
        {
            // The capture is cancelled and the object is asked to be shown again at once, so it cannot stay hidden.
            m_DrawCaptureStore.SetMode(DrawCaptureMode::None);
            m_DrawCaptureStore.Cancel();

            ObjectHide request{ m_PuppetRequestStore.GetHideRequest() };
            if (request.IsHidden)
            {
                request.IsHidden = false;
                m_PuppetRequestStore.SetHideRequest(request);
            }

            try
            {
                m_Log.Message("[DrawCaptureService] ERROR: The frame boundary of the capture failed, the capture is cancelled.");
            }
            catch (...)
            {
            }
        }
    }

    auto DrawCaptureService::Advance() -> void
    {
        if (m_IsStopped.load(std::memory_order_acquire)) return;

        if (m_IsResetPending.exchange(false, std::memory_order_acq_rel))
        {
            m_Progress = DrawCaptureProgress{};
            m_Result = DrawCaptureResult{};
            m_Ledger = StagingLedger{};
        }

        const std::optional<std::uint32_t> requested{ m_DrawCaptureStore.TakeRequest() };
        const bool isRunning{ IsCaptureRunning(m_Progress.State) };
        if (requested && !isRunning) m_Target = *requested;

        const ObjectHide request{ m_PuppetRequestStore.GetHideRequest() };
        const ObjectHide applied{ m_PuppetRequestStore.GetHideApplied() };

        // note: Frame A has not asked for anything yet, so there is nothing to lose before it ends.
        const DrawCaptureInput input{ .IsRequested = requested.has_value() && !isRunning, .IsCancelled = m_DrawCaptureStore.TakeCancel(),
            .IsHideAvailable = m_PuppetRequestStore.IsHideAvailable(), .IsHideFaulted = isRunning && !m_PuppetRequestStore.IsHideAvailable(),
            .IsTargetLost = isRunning && m_Progress.State != DrawCaptureState::FrameA && request.Handle != m_Target,
            .IsHideApplied = applied == ObjectHide{ .Handle = m_Target, .IsHidden = true }, .IsShowApplied = applied == ObjectHide{ .Handle = m_Target, .IsHidden = false } };

        const DrawCaptureStep step{ AdvanceDrawCapture(m_Progress, input) };
        const DrawCaptureState previous{ m_Progress.State };
        m_Progress = step.Next;

        if (step.Hide != DrawCaptureHide::None && !m_IsStopped.load(std::memory_order_acquire))
        {
            m_PuppetRequestStore.SetHideRequest(ObjectHide{ .Handle = m_Target, .IsHidden = step.Hide == DrawCaptureHide::Hide });
        }

        if (m_Progress.State != previous) this->Enter(m_Progress.State, step.Failure);
        if (!m_IsStopped.load(std::memory_order_acquire)) m_DrawCaptureStore.SetMode(ChooseCaptureMode(m_Progress.State));
        m_DrawCaptureStore.SetRunning(IsCaptureRunning(m_Progress.State));
    }

    auto DrawCaptureService::Stop() -> void
    {
        m_IsStopped.store(true, std::memory_order_release);
        m_IsResetPending.store(true, std::memory_order_release);
        m_DrawCaptureStore.SetMode(DrawCaptureMode::None);

        ObjectHide request{ m_PuppetRequestStore.GetHideRequest() };
        if (!request.IsHidden) return;

        request.IsHidden = false;
        m_PuppetRequestStore.SetHideRequest(request);
    }

    auto DrawCaptureService::Resume() -> void
    {
        m_IsStopped.store(false, std::memory_order_release);
    }

    auto DrawCaptureService::Enter(DrawCaptureState state, DrawCaptureFailure failure) -> void
    {
        switch (state)
        {
        case DrawCaptureState::FrameA:
            m_Result = DrawCaptureResult{ .Target = m_Target };
            m_Ledger = StagingLedger{};
            break;
        case DrawCaptureState::FrameB:
            m_Result.FrameB.clear();
            m_Result.DroppedB = 0;
            break;
        case DrawCaptureState::FrameC:
        {
            m_FrameBCounts = CountSignatures(m_Result.FrameB);
            m_Position = 0;

            const NodeTranslations nodes{ m_RenderProbeService.ReadMirrorNodes(m_Target) };
            m_Result.HasSourceNodes = nodes.IsRead;
            m_Result.SourceNodes = nodes.Nodes;
            m_Result.SourceFirst = nodes.First;
            m_Result.SourceHead = nodes.Head;
            break;
        }
        case DrawCaptureState::Done:
            this->Finish();
            return;
        case DrawCaptureState::Failed:
            m_Log.Message("[DrawCaptureService] ERROR: The draw capture failed: {}.", DescribeCaptureFailure(failure));
            break;
        default:
            break;
        }

        m_DrawCaptureStore.PublishStatus(DrawCaptureStatus{ .State = state, .Failure = failure, .DrawsA = static_cast<std::uint32_t>(m_Result.FrameA.size()),
            .DrawsB = static_cast<std::uint32_t>(m_Result.FrameB.size()), .DrawsC = static_cast<std::uint32_t>(m_Result.FrameC.size()) });

        // The frames of a capture that failed are of no use and can be large.
        if (state == DrawCaptureState::Failed) m_Result = DrawCaptureResult{};
    }

    auto DrawCaptureService::Finish() -> void
    {
        const DrawCaptureSummary summary{ SummarizeCapture(m_Result) };

        std::string path{};
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty())
        {
            m_Log.Message("[DrawCaptureService] ERROR: There is no Artemis folder in LOCALAPPDATA, the capture file is not written.");
        }
        else
        {
            const std::filesystem::path folder{ std::filesystem::path(storage) / k_CaptureFolder };
            std::error_code error{};
            std::filesystem::create_directories(folder, error);

            const std::filesystem::path file{ folder / std::format("{}{:%Y%m%d_%H%M%S}.txt", k_FilePrefix, LocalNow()) };
            std::ofstream stream{ file, std::ios::binary | std::ios::trunc };
            const std::string text{ BuildCaptureText(m_Result) };
            if (!error && stream && stream.write(text.data(), static_cast<std::streamsize>(text.size()))) path = file.string();
            else m_Log.Message("[DrawCaptureService] ERROR: The capture file {} could not be written.", file.string());
        }

        m_Log.Message("[DrawCaptureService] INFO: Captured {} draws in frame A, {} in B, {} in C. Difference {} (A - B) and {} (C - B). File: {}.", summary.DrawsA,
            summary.DrawsB, summary.DrawsC, summary.DifferenceAB, summary.DifferenceCB, path.empty() ? "none" : path);

        m_DrawCaptureStore.PublishStatus(DrawCaptureStatus{ .State = DrawCaptureState::Done, .DrawsA = summary.DrawsA, .DrawsB = summary.DrawsB,
            .DrawsC = summary.DrawsC, .Difference = summary.DifferenceAB, .Path = path });
        m_Result = DrawCaptureResult{};
        m_Ledger = StagingLedger{};
    }
}