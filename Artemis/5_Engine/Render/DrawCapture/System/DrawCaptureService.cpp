module;

#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :Service;
import :Decision;
import :Reader;
import :Shadow;
import :Segments;
import :Dump;
import :RecipeDecision;
import :RecipeObjects;

import Common.Engine.Type;
import Common.Time.System;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Time::System::LocalNow;

    using std::chrono::duration_cast;
    using std::chrono::microseconds;
    using std::chrono::steady_clock;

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
    using Engine::Render::DrawCapture::Type::BufferInfo;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::ShadowCopyKey;
    using Engine::Render::DrawCapture::Type::WriteState;
    using Engine::Render::DrawCapture::Type::StageDecision;
    using Engine::Render::DrawCapture::Type::RecipeCapture;
    using Engine::Render::DrawCapture::Type::RecipeDraw;
    using Engine::Render::DrawCapture::Type::RecipeExclusion;
    using Engine::Render::DrawCapture::Type::StagingLedger;

    // Folder inside the Artemis folder of LOCALAPPDATA and prefix of the file name.
    constexpr std::string_view k_CaptureFolder{ "Captures" };
    constexpr std::string_view k_FilePrefix{ "REG2a_" };

    // return: The index of the cost of the frame the capture is in, or none outside frames A, B and C.
    auto CostIndex(DrawCaptureState state) -> std::optional<std::size_t>
    {
        switch (state)
        {
        case DrawCaptureState::FrameA: return 0;
        case DrawCaptureState::FrameB: return 1;
        case DrawCaptureState::FrameC: return 2;
        default: return std::nullopt;
        }
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto DrawCaptureService::OnDraw(ID3D11DeviceContext* context, const DrawArguments& arguments) noexcept -> void
    {
        if (!this->IsOwnCall(context)) return;

        try
        {
            const DrawCaptureMode mode{ m_DrawCaptureStore.GetMode() };
            const std::int32_t pass{ m_DrawCaptureStore.GetPass() };

            // note: Frames A and B read the same state as frame C (RE-G2d.A) and keep it next to the signatures, in the same order.
            if (mode == DrawCaptureMode::Signatures)
            {
                const bool isFrameA{ m_Progress.State == DrawCaptureState::FrameA };
                std::vector<DrawBrief>& frame{ isFrameA ? m_Result.FrameA : m_Result.FrameB };
                std::vector<DrawRecord>& records{ isFrameA ? m_Result.StateA : m_Result.StateB };
                std::uint32_t& dropped{ isFrameA ? m_Result.DroppedA : m_Result.DroppedB };
                if (!CanKeepDraw(frame.size()))
                {
                    ++dropped;
                    return;
                }

                const steady_clock::time_point start{ steady_clock::now() };
                DrawRecord record{ .Position = static_cast<std::uint32_t>(frame.size()) };
                ReadDrawState(context, arguments, pass, record, m_Result.States);
                AnnotateConstants(record, m_Shadows);
                this->AddReadCost(start);

                frame.push_back(record.Brief);
                records.push_back(std::move(record));
                return;
            }

            if (mode != DrawCaptureMode::Full) return;

            const std::uint32_t position{ m_Position++ };
            if (!CanKeepDraw(m_Result.FrameC.size()))
            {
                ++m_Result.DroppedC;
                return;
            }

            const steady_clock::time_point start{ steady_clock::now() };
            DrawRecord record{ .Position = position };
            ReadDrawState(context, arguments, pass, record, m_Result.States);
            AnnotateConstants(record, m_Shadows);
            this->AddReadCost(start);

            record.IsDifference = !ConsumeSignature(m_FrameBCounts, record.Brief.Signature);
            if (record.IsDifference)
            {
                this->KeepShadowCopies(record);

                // The state the recipe emits with, read now because it is the state of this draw (a draw that cannot be in the recipe is not read).
                if (m_IsRecipe && ExcludeRecipeDraw(record) == RecipeExclusion::None && CanKeepRecipeDraw(m_RecipeDraws.size()))
                {
                    Microsoft::WRL::ComPtr<ID3D11DeviceContext1> context1{};
                    context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()));
                    m_RecipeDraws.emplace(record.Position, CaptureRecipeDraw(context, context1.Get(), arguments, record));
                }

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

    auto DrawCaptureService::IsOwnCall(ID3D11DeviceContext* context) const -> bool
    {
        if (m_IsStopped.load(std::memory_order_acquire) || m_DrawCaptureStore.IsOverlay()) return false;
        return context == m_RenderStore.GetContext() && GetCurrentThreadId() == m_RenderStore.GetPresentThread();
    }

    auto DrawCaptureService::AddReadCost(steady_clock::time_point start) -> void
    {
        const std::optional<std::size_t> index{ CostIndex(m_Progress.State) };
        if (!index) return;

        m_Result.Cost[*index].ReadMicroseconds += static_cast<std::uint64_t>(duration_cast<microseconds>(steady_clock::now() - start).count());
        ++m_Result.Cost[*index].Draws;
    }

    auto DrawCaptureService::KeepShadowCopies(const DrawRecord& record) -> void
    {
        for (const auto* constants : { &record.VertexConstants, &record.PixelConstants })
        {
            for (const auto& binding : *constants)
            {
                if (binding.Buffer == 0 || binding.State != WriteState::Hashed) continue;

                const auto found{ m_Shadows.find(binding.Buffer) };
                if (found != m_Shadows.end() && found->second.Hash == binding.Hash) m_Result.Copies.try_emplace(ShadowCopyKey{ binding.Buffer, binding.Hash }, found->second.Bytes);
            }
        }
    }

    auto DrawCaptureService::FindBufferInfo(ID3D11Resource* resource) -> BufferInfo
    {
        const std::uint64_t key{ reinterpret_cast<std::uint64_t>(resource) };
        const auto found{ m_BufferInfos.find(key) };
        if (found != m_BufferInfos.end()) return found->second;

        BufferInfo info{};
        D3D11_RESOURCE_DIMENSION dimension{ D3D11_RESOURCE_DIMENSION_UNKNOWN };
        resource->GetType(&dimension);
        if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER)
        {
            D3D11_BUFFER_DESC desc{};
            static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
            info = BufferInfo{ .ByteWidth = desc.ByteWidth, .BindFlags = desc.BindFlags, .IsShadowed = IsShadowedBuffer(desc.BindFlags) };
        }

        m_BufferInfos[key] = info;
        return info;
    }

    auto DrawCaptureService::OnMap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource, D3D11_MAP mapType, HRESULT result, void* mapped) noexcept -> void
    {
        if (!this->IsOwnCall(context) || m_DrawCaptureStore.GetMode() == DrawCaptureMode::None) return;
        if (resource == nullptr || subresource != 0 || FAILED(result) || mapped == nullptr) return;
        if (mapType == D3D11_MAP_READ) return;

        try
        {
            const steady_clock::time_point start{ steady_clock::now() };
            const BufferInfo info{ this->FindBufferInfo(resource) };
            if (info.IsShadowed)
            {
                BeginShadowMap(m_Shadows, reinterpret_cast<std::uint64_t>(resource), info.ByteWidth, info.BindFlags, ClassifyShadowMap(static_cast<std::uint32_t>(mapType)), mapped);
            }

            this->AddShadowCost(start);
        }
        catch (...)
        {
            this->FailShadow("Following a Map failed.");
        }
    }

    auto DrawCaptureService::OnUnmap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource) noexcept -> void
    {
        if (!this->IsOwnCall(context) || m_DrawCaptureStore.GetMode() == DrawCaptureMode::None) return;
        if (resource == nullptr || subresource != 0) return;

        try
        {
            const steady_clock::time_point start{ steady_clock::now() };
            EndShadowMap(m_Shadows, reinterpret_cast<std::uint64_t>(resource));
            this->AddShadowCost(start);
        }
        catch (...)
        {
            this->FailShadow("Following an Unmap failed.");
        }
    }

    auto DrawCaptureService::OnUpdateSubresource(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
        const void* srcData, bool isNoOverwrite) noexcept -> void
    {
        if (!this->IsOwnCall(context) || m_DrawCaptureStore.GetMode() == DrawCaptureMode::None) return;
        if (resource == nullptr || dstSubresource != 0) return;

        try
        {
            const steady_clock::time_point start{ steady_clock::now() };
            const BufferInfo info{ this->FindBufferInfo(resource) };
            if (info.IsShadowed)
            {
                RecordShadowUpdate(m_Shadows, reinterpret_cast<std::uint64_t>(resource), info.ByteWidth, info.BindFlags, dstBox != nullptr || isNoOverwrite, srcData);
            }

            this->AddShadowCost(start);
        }
        catch (...)
        {
            this->FailShadow("Following an UpdateSubresource failed.");
        }
    }

    auto DrawCaptureService::AddShadowCost(steady_clock::time_point start) -> void
    {
        const std::optional<std::size_t> index{ CostIndex(m_Progress.State) };
        if (!index) return;

        m_Result.Cost[*index].ShadowMicroseconds += static_cast<std::uint64_t>(duration_cast<microseconds>(steady_clock::now() - start).count());
        ++m_Result.Cost[*index].ShadowCalls;
    }

    auto DrawCaptureService::FailShadow(std::string_view what) -> void
    {
        m_DrawCaptureStore.SetMode(DrawCaptureMode::None);
        m_DrawCaptureStore.Cancel();
        m_Log.Message("[DrawCaptureService] ERROR: {} The capture is cancelled.", what);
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
            m_Shadows = {};
            m_BufferInfos = {};
            m_IsRecipe = false;
            m_IsAddition = false;
            m_RecipeDraws.clear();
        }

        const std::optional<std::uint32_t> requested{ m_DrawCaptureStore.TakeRequest() };
        const bool isRecipe{ requested.has_value() && m_DrawCaptureStore.TakeRecipeRequested() };
        const bool isAddition{ requested.has_value() && m_DrawCaptureStore.TakeAdditionRequested() };
        const bool isRunning{ IsCaptureRunning(m_Progress.State) };
        if (requested && !isRunning)
        {
            m_Target = *requested;
            m_IsRecipe = isRecipe;
            m_IsAddition = isRecipe && isAddition;
        }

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
            m_Shadows = {};
            m_BufferInfos = {};
            m_RecipeDraws.clear();
            break;
        case DrawCaptureState::FrameB:
            m_Result.FrameB.clear();
            m_Result.StateB.clear();
            m_Result.DroppedB = 0;
            m_Result.Cost[1] = {};
            ResetShadowCounts(m_Shadows);
            break;
        case DrawCaptureState::FrameC:
        {
            m_FrameBCounts = CountSignatures(m_Result.FrameB);
            m_Position = 0;
            ResetShadowCounts(m_Shadows);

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
        if (state == DrawCaptureState::Failed)
        {
            m_Result = DrawCaptureResult{};
            m_Shadows = {};
            m_BufferInfos = {};
            m_RecipeDraws.clear();
        }
    }

    auto DrawCaptureService::PublishRecipe() -> void
    {
        RecipeCapture capture{ .Target = m_Target, .Analysis = std::move(m_Result.Analysis), .Copies = std::move(m_Result.Copies), .IsAddition = m_IsAddition };
        for (DrawRecord& record : m_Result.FrameC)
        {
            if (!record.IsDifference) continue;

            const auto found{ m_RecipeDraws.find(record.Position) };
            capture.Draws.push_back(found != m_RecipeDraws.end() ? std::move(found->second) : RecipeDraw{});
            capture.Records.push_back(std::move(record));
        }

        m_DrawCaptureStore.PutRecipeCapture(std::move(capture));
    }

    auto DrawCaptureService::Finish() -> void
    {
        const DrawCaptureSummary summary{ SummarizeCapture(m_Result) };
        m_Result.Writes = SnapshotWrites(m_Shadows);
        AnalyzeCapture(m_Result);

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
        if (m_IsRecipe) this->PublishRecipe();
        m_IsRecipe = false;
        m_IsAddition = false;
        m_RecipeDraws.clear();
        m_Result = DrawCaptureResult{};
        m_Ledger = StagingLedger{};
        m_Shadows = {};
        m_BufferInfos = {};
    }
}