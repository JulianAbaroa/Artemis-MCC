export module Engine.Render.Layer;

import Services.Layer;
import Engine.Base.Layer;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Engine.Render.DrawCapture.Hook;
import Engine.Render.State;
import Engine.Render.System;
import Engine.Render.Hook;
import Engine.Render.Window.System;
import Engine.Render.Window.Hook;
import std;

export namespace Engine::Render
{
    // The render of the engine: the swap chain, the frame hooks and the window input.
    // note: Owner only: it has no callbacks and installs nothing. The one that composes it connects the lifecycle and installs the hooks.
    class Layer
    {
    private:
        using RenderStore = Engine::Render::State::RenderStore;
        using RenderService = Engine::Render::System::RenderService;
        using SwapChainLocator = Engine::Render::System::SwapChainLocator;
        using PresentDetour = Engine::Render::Hook::PresentDetour;
        using ResizeBuffersDetour = Engine::Render::Hook::ResizeBuffersDetour;
        using ChudDetour = Engine::Render::Hook::ChudDetour;
        using FirstPersonDetour = Engine::Render::Hook::FirstPersonDetour;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawCaptureService = Engine::Render::DrawCapture::System::DrawCaptureService;
        using DrawCloneStore = Engine::Render::DrawCapture::State::DrawCloneStore;
        using DrawCloneService = Engine::Render::DrawCapture::System::DrawCloneService;
        using DrawRecipeStore = Engine::Render::DrawCapture::State::DrawRecipeStore;
        using ShaderBytecodeStore = Engine::Render::DrawCapture::State::ShaderBytecodeStore;
        using DrawRecipeService = Engine::Render::DrawCapture::System::DrawRecipeService;
        using TargetSources = Engine::Render::DrawCapture::Type::TargetSources;
        using DrawContextDetour = Engine::Render::DrawCapture::Hook::DrawContextDetour;
        using GhostFrameStore = Engine::Render::DrawCapture::State::GhostFrameStore;

        using InputService = Engine::Render::Window::System::InputService;
        using GetRawInputDataDetour = Engine::Render::Window::Hook::GetRawInputDataDetour;
        using WndProcDetour = Engine::Render::Window::Hook::WndProcDetour;

    public:
        Layer(Services::Layer& service, Engine::Base::Layer& base) :
            m_InputService(service.m_Log),
            m_RenderService(service.m_Log, m_RenderStore),
            m_SwapChainLocator(service.m_Log),
            m_DrawCaptureService(service.m_Log, m_RenderStore, m_DrawCaptureStore, base.m_PuppetRequestStore, base.m_RenderProbeService, service.m_SettingsStore),
            m_DrawCloneService(service.m_Log, m_RenderStore, m_DrawCaptureStore, m_DrawCloneStore, base.m_PuppetRequestStore, service.m_SettingsStore,
                [&probe = base.m_RenderProbeService](std::uint32_t handle) { return probe.ReadMirrorNodes(handle); },
                TargetSources{
                    .ReadMatrices = [&probe = base.m_RenderProbeService](std::uint32_t handle, auto& output) { return probe.ReadMirrorMatrices(handle, output); },
                    .ReadContext = [&probe = base.m_RenderProbeService, &clock = base.m_FrameClockReader]() { return probe.ReadContextView(clock.ReadOwnContext()); },
                    .ReadMatricesIn = [&probe = base.m_RenderProbeService](const auto& context, std::uint32_t handle, auto& output) { return probe.ReadMirrorMatricesIn(context, handle, output); },
                    .ResolveTag = [&probe = base.m_RenderProbeService](std::uint32_t tag) { return probe.ResolveTag(tag); },
                    .ResolveData = [&probe = base.m_RenderProbeService](std::uint32_t dir) { return probe.ResolveTagData(dir); },
                    .Read = [&probe = base.m_RenderProbeService](std::uintptr_t address, void* destination, std::size_t bytes) { return probe.ReadMemory(address, destination, bytes); } }),
            m_DrawRecipeService(service.m_Log, m_RenderStore, m_DrawCaptureStore, m_DrawCloneStore, m_DrawRecipeStore, m_ShaderBytecodeStore, service.m_SettingsStore,
                base.m_PuppetRequestStore, m_GhostFrameStore,
                TargetSources{
                    .ReadMatrices = [&probe = base.m_RenderProbeService](std::uint32_t handle, auto& output) { return probe.ReadMirrorMatrices(handle, output); },
                    .ReadContext = [&probe = base.m_RenderProbeService, &clock = base.m_FrameClockReader]() { return probe.ReadContextView(clock.ReadOwnContext()); },
                    .ReadMatricesIn = [&probe = base.m_RenderProbeService](const auto& context, std::uint32_t handle, auto& output) { return probe.ReadMirrorMatricesIn(context, handle, output); },
                    .ResolveTag = [&probe = base.m_RenderProbeService](std::uint32_t tag) { return probe.ResolveTag(tag); },
                    .ResolveData = [&probe = base.m_RenderProbeService](std::uint32_t dir) { return probe.ResolveTagData(dir); },
                    .Read = [&probe = base.m_RenderProbeService](std::uintptr_t address, void* destination, std::size_t bytes) { return probe.ReadMemory(address, destination, bytes); } }),
            m_GetRawInputDataDetour(service.m_Log, service.m_SettingsStore),
            m_WndProcDetour(service.m_Log, m_InputService, base.m_LifecycleStore, base.m_LifecycleService),
            m_PresentDetour(service.m_Log, service.m_TelemetryStore, m_RenderStore, m_RenderService, m_SwapChainLocator, m_DrawCaptureService, m_DrawCloneService,
                m_DrawRecipeService),
            m_ResizeBuffersDetour(service.m_Log, m_RenderStore, m_RenderService, m_SwapChainLocator),
            m_ChudDetour(service.m_Log, base.m_AOBService, m_RenderStore, m_RenderService),
            m_FirstPersonDetour(service.m_Log, base.m_AOBService, m_RenderStore, m_RenderService, base.m_CameraOverrideStore),
            m_DrawContextDetour(service.m_Log, m_RenderStore, m_RenderService, m_DrawCaptureStore, m_DrawCaptureService, m_DrawCloneStore, m_DrawCloneService,
                m_DrawRecipeStore, m_DrawRecipeService, m_ShaderBytecodeStore) {}
        ~Layer() = default;

        // Not copyable. Members hold references to each other.
        Layer(const Layer&) = delete;
        auto operator=(const Layer&) -> Layer& = delete;

        // --- State ---
        RenderStore m_RenderStore{};

        // The draw capture of the probe RE-G2a: its request, mode and status.
        DrawCaptureStore m_DrawCaptureStore{};

        // The request and the status of the clone of RE-G2b.
        DrawCloneStore m_DrawCloneStore{};

        // The request and the status of the recipe emission of RE-G2d.B.
        DrawRecipeStore m_DrawRecipeStore{};

        // The copies of the bytecode of the vertex shaders the game creates (IN.1 B).
        ShaderBytecodeStore m_ShaderBytecodeStore{};

        // The ghosts of the theater (P6) the recipe emission draws in place of the copies of the clone.
        GhostFrameStore m_GhostFrameStore{};

        // --- System ---
        InputService m_InputService;
        RenderService m_RenderService;
        SwapChainLocator m_SwapChainLocator;
        DrawCaptureService m_DrawCaptureService;
        DrawCloneService m_DrawCloneService;
        DrawRecipeService m_DrawRecipeService;

        // --- Hook ---
        GetRawInputDataDetour m_GetRawInputDataDetour;
        WndProcDetour m_WndProcDetour;
        PresentDetour m_PresentDetour;
        ResizeBuffersDetour m_ResizeBuffersDetour;
        ChudDetour m_ChudDetour;
        FirstPersonDetour m_FirstPersonDetour;
        DrawContextDetour m_DrawContextDetour;
    };
}