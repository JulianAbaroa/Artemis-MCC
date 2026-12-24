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
        using PassListDetour = Engine::Render::Hook::PassListDetour;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawCaptureService = Engine::Render::DrawCapture::System::DrawCaptureService;
        using TargetSources = Engine::Render::DrawCapture::Type::TargetSources;
        using DrawContextDetour = Engine::Render::DrawCapture::Hook::DrawContextDetour;
        using GhostFrameStore = Engine::Render::DrawCapture::State::GhostFrameStore;
        using ActorFrameStore = Engine::Render::DrawCapture::State::ActorFrameStore;
        using GhostLookStore = Engine::Render::DrawCapture::State::GhostLookStore;
        using EntryInjectionStore = Engine::Render::DrawCapture::State::EntryInjectionStore;
        using EntryInjectionService = Engine::Render::DrawCapture::System::EntryInjectionService;

        using InputService = Engine::Render::Window::System::InputService;
        using GetRawInputDataDetour = Engine::Render::Window::Hook::GetRawInputDataDetour;
        using WndProcDetour = Engine::Render::Window::Hook::WndProcDetour;

    public:
        Layer(Services::Layer& service, Engine::Base::Layer& base) :
            m_InputService(service.m_Log),
            m_RenderService(service.m_Log, m_RenderStore, base.m_PresentBeatStore),
            m_SwapChainLocator(service.m_Log),
            m_DrawCaptureService(service.m_Log, m_RenderStore, m_DrawCaptureStore, base.m_PuppetRequestStore, base.m_RenderProbeService, service.m_SettingsStore),
            m_EntryInjectionService(service.m_Log, base.m_AOBService, base.m_GameCameraService, m_EntryInjectionStore, m_GhostFrameStore,
                m_LookStore, m_ActorFrameStore, service.m_SettingsStore, m_RenderStore, Layer::MakeTargetSources(base)),

            m_GetRawInputDataDetour(service.m_Log, service.m_SettingsStore),
            m_WndProcDetour(service.m_Log, m_InputService, base.m_LifecycleStore, base.m_LifecycleService),
            m_PresentDetour(service.m_Log, service.m_TelemetryStore, m_RenderStore, m_RenderService, m_SwapChainLocator, m_DrawCaptureService),
            m_ResizeBuffersDetour(service.m_Log, m_RenderStore, m_RenderService, m_SwapChainLocator),
            m_ChudDetour(service.m_Log, base.m_AOBService, m_RenderStore, m_RenderService),
            m_FirstPersonDetour(service.m_Log, base.m_AOBService, m_RenderStore, m_RenderService, base.m_CameraOverrideStore),
            m_PassListDetour(service.m_Log, base.m_AOBService, m_RenderStore, m_RenderService, m_DrawCaptureStore, m_EntryInjectionService),
            m_DrawContextDetour(service.m_Log, m_RenderStore, m_RenderService, m_DrawCaptureStore, m_DrawCaptureService) {}
        ~Layer() = default;

        // return: The reads of the tags and the memory of the game through the probe of the base, which the theater of the injection uses.
        static auto MakeTargetSources(Engine::Base::Layer& base) -> TargetSources
        {
            return TargetSources{
                .ResolveTag = [&probe = base.m_RenderProbeService](std::uint32_t tag) { return probe.ResolveTag(tag); },
                .ResolveData = [&probe = base.m_RenderProbeService](std::uint32_t dir) { return probe.ResolveTagData(dir); },
                .Read = [&probe = base.m_RenderProbeService](std::uintptr_t address, void* destination, std::size_t bytes) { return probe.ReadMemory(address, destination, bytes); } };
        }

        // Not copyable. Members hold references to each other.
        Layer(const Layer&) = delete;
        auto operator=(const Layer&) -> Layer& = delete;

        // --- State ---
        RenderStore m_RenderStore{};

        // The draw capture of the probe RE-G2a: its request, mode and status.
        DrawCaptureStore m_DrawCaptureStore{};

        // The ghosts of the theater (P6), which the injection draws as objects of the engine.
        GhostFrameStore m_GhostFrameStore{};

        // The looks with a name the ghosts can ask for (AN.1).
        GhostLookStore m_LookStore{};

        // The actors of the Animator (AN.1), drawn while the theater has no ghosts.
        ActorFrameStore m_ActorFrameStore{};

        // The request and the status of the render entry injection test (TEMPORAL RE-H1).
        EntryInjectionStore m_EntryInjectionStore{};

        // --- System ---
        InputService m_InputService;
        RenderService m_RenderService;
        SwapChainLocator m_SwapChainLocator;
        DrawCaptureService m_DrawCaptureService;
        EntryInjectionService m_EntryInjectionService;

        // --- Hook ---
        GetRawInputDataDetour m_GetRawInputDataDetour;
        WndProcDetour m_WndProcDetour;
        PresentDetour m_PresentDetour;
        ResizeBuffersDetour m_ResizeBuffersDetour;
        ChudDetour m_ChudDetour;
        FirstPersonDetour m_FirstPersonDetour;
        PassListDetour m_PassListDetour;
        DrawContextDetour m_DrawContextDetour;
    };
}