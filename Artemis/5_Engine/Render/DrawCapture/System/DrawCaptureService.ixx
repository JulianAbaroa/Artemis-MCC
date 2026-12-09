module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:Service;

import Common.Log.System;
import Services.Settings.State;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.State;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL RE-G2a (D422): captures the draw calls the engine emits for one object by drawing three frames of the same scene, one with the object, one
    // with it hidden and one with it again, and keeping what the first has and the second does not. Read only: it changes no state of the pipeline, and the
    // only thing it writes into the game is the hide request of the object, which the game thread applies and which is always asked to be undone.
    // Frame A (normal) and frame B (hidden) only sign the draws. Frame C (normal again) reads all the state of each draw and, for the draws that frame B
    // does not have, copies their constant buffers and buffer resources to staging while the draw is being made, because the contents are gone after.
    // note: Render thread only, at Present (OnPresent) and at the draws of the immediate context (OnDraw). The draws of the overlay are not taken.
    class DrawCaptureService
    {
    private:
        using Log = Common::Log::System::Log;

        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using RenderProbeService = Engine::Base::Puppet::System::RenderProbeService;
        using DrawArguments = Engine::Render::DrawCapture::Type::DrawArguments;
        using DrawCaptureFailure = Engine::Render::DrawCapture::Type::DrawCaptureFailure;
        using DrawCaptureProgress = Engine::Render::DrawCapture::Type::DrawCaptureProgress;
        using DrawCaptureResult = Engine::Render::DrawCapture::Type::DrawCaptureResult;
        using SignatureCounts = Engine::Render::DrawCapture::Type::SignatureCounts;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using RenderStore = Engine::Render::State::RenderStore;
        using SettingsStore = Services::Settings::State::SettingsStore;

    public:
        DrawCaptureService(Log& log, RenderStore& renderStore, DrawCaptureStore& drawCaptureStore, PuppetRequestStore& puppetRequestStore,
            RenderProbeService& renderProbeService, SettingsStore& settingsStore) :
            m_Log(log), m_RenderStore(renderStore), m_DrawCaptureStore(drawCaptureStore), m_PuppetRequestStore(puppetRequestStore),
            m_RenderProbeService(renderProbeService), m_SettingsStore(settingsStore) {}
        ~DrawCaptureService() = default;

        DrawCaptureService(const DrawCaptureService&) = delete;
        auto operator=(const DrawCaptureService&) -> DrawCaptureService& = delete;

        // Marks a frame boundary: takes the request and the cancel, moves the capture on, asks the game thread to hide or show the object and sets the mode of
        // the draw hooks for the next frame. At the end of the last frame it writes the file.
        // note: Call it at the start of the Present hook, before the overlay draws.
        auto OnPresent() noexcept -> void;

        // Takes one draw of the immediate context, called by the draw hook before the original runs. Does nothing outside a frame of the capture, for the
        // draws of the overlay, from another thread or for another context.
        // note: A failure while reading cancels the capture. Never throws.
        auto OnDraw(ID3D11DeviceContext* context, const DrawArguments& arguments) noexcept -> void;

        // Stops the capture for good: from now on OnPresent and OnDraw do nothing, so nothing asks for a hide or turns the draw mode on again, and the object is
        // asked to be shown if it was hidden. For the shutdown and the unhook.
        // note: Any thread. The game thread applies the show in its next Update (PuppetService::ReleaseHide waits for it).
        auto Stop() -> void;

        // Lets the capture run again after a Stop, from Idle. For the engine that is created again after an unhook.
        // note: Any thread. The render thread drops the capture that was in progress at its next Present.
        auto Resume() -> void;

    private:
        Log& m_Log;
        RenderStore& m_RenderStore;
        DrawCaptureStore& m_DrawCaptureStore;
        PuppetRequestStore& m_PuppetRequestStore;
        RenderProbeService& m_RenderProbeService;
        SettingsStore& m_SettingsStore;

        DrawCaptureProgress m_Progress{};
        std::uint32_t m_Target{ 0 };
        DrawCaptureResult m_Result{};

        // The signatures frame B has, taken out one by one as the draws of frame C are matched against them.
        SignatureCounts m_FrameBCounts{};
        std::uint32_t m_Position{ 0 };
        Engine::Render::DrawCapture::Type::StagingLedger m_Ledger{};
        std::atomic<bool> m_IsStopped{ false };
        std::atomic<bool> m_IsResetPending{ false };

        // The body of OnPresent, which may throw.
        auto Advance() -> void;

        // Sets up the state the capture just entered.
        auto Enter(Engine::Render::DrawCapture::Type::DrawCaptureState state, DrawCaptureFailure failure) -> void;

        // Writes the file of the finished capture and publishes it.
        auto Finish() -> void;
    };
}