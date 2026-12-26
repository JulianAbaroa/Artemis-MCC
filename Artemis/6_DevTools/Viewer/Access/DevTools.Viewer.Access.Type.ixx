export module DevTools.Viewer.Access.Type;

import Engine.Base.Audio.State;
import Engine.Base.Film.State;
import Engine.Base.Lifecycle.State;
import Engine.Base.Lifecycle.System;
import Engine.Base.MapVariant.System;
import Engine.Base.MatchSetup.System;
import Engine.Base.Preset.System;
import Engine.Match.State;
import Engine.Match.System;
import Engine.Base.Host.State;
import Engine.Control.Input.State;
import Engine.Render.Window.System;
import Engine.Control.Simulation.State;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Base.Memory.Hook;
import Engine.Base.Pov.State;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.System;
import Engine.Capture.State;
import Engine.Capture.Oracle.State;
import Bridge.Transport.System;
import Engine.Render.DrawCapture.State;
import Engine.Render.State;
import Engine.Render.System;
import std;

namespace
{
    using Engine::Base::Lifecycle::State::LifecycleStore;
    using Engine::Base::Lifecycle::System::LifecycleService;
    using Engine::Base::MatchSetup::System::MatchSetupService;
    using Engine::Base::Preset::System::PresetService;
    using Engine::Match::State::FilmQueueStore;
    using Engine::Match::State::LobbyOpenStore;
    using Engine::Match::State::MapVariantDecodeStore;
    using Engine::Match::State::MatchConfigStore;
    using Engine::Match::State::MatchCycleStore;
    using Engine::Match::System::MapVariantCatalogService;
    using Engine::Match::System::MatchConfigService;
    using Engine::Base::MapVariant::System::MapVariantService;
    using Engine::Base::Host::State::LocalUserStore;
    using Engine::Control::Input::State::VirtualInputStore;
    using Engine::Control::Input::State::PlayerActionStore;
    using Engine::Control::Input::State::PossessRequestStore;
    using Engine::Control::Input::State::PossessionStore;
    using Engine::Control::Input::State::AgentClientStore;
    using Engine::Render::Window::System::InputService;
    using Engine::Control::Simulation::State::BotStore;
    using Engine::Base::Memory::System::GameCameraService;
    using Engine::Base::Memory::Hook::FrameClockReader;
    using Engine::Base::Audio::State::AnnouncerStore;
    using Engine::Base::Film::State::FilmSpeedStore;
    using Engine::Base::Memory::State::OwnCameraStore;
    using Engine::Base::Memory::State::LocalSpawnStore;
    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Base::Pov::State::PovRequestStore;
    using Engine::Base::Pov::State::PovStatusStore;
    using Engine::Base::Puppet::State::PuppetRequestStore;
    using Engine::Base::Puppet::System::RenderProbeService;
    using Engine::Capture::State::CaptureStore;
    using Engine::Capture::Oracle::State::OracleStore;
    using Bridge::Transport::System::BridgeService;
    using Engine::Render::DrawCapture::State::DrawCaptureStore;
    using Engine::Render::DrawCapture::State::EntryInjectionStore;
    using Engine::Render::State::RenderStore;
    using Engine::Render::System::RenderService;
    using Engine::Render::DrawCapture::State::ActorFrameStore;
    using Engine::Render::DrawCapture::State::GhostFrameStore;
    using Engine::Render::DrawCapture::State::GhostLookStore;
}

export namespace DevTools::Viewer::Access::Type
{
    // What the development tools use of the engine: one reference per member of the engine Layers they read or call (DA0226).
    // note: Mod builds it from the Layers of Engine and of Bridge.Transport, so DevTools imports none of them.
    struct EngineAccess
    {
        RenderService& m_RenderService;
        RenderStore& m_RenderStore;

        // The request and the status of the draw capture (TEMPORAL RE-G2a): the Viewer asks, the render thread captures and publishes.
        DrawCaptureStore& m_DrawCaptureStore;

        // The ghosts of the theater (P6): the theater of the Viewer publishes the poses, the engine path draws them (EntryInjectionService).
        GhostFrameStore& m_GhostFrameStore;

        // The looks with a name (AN.1): the Animator tab asks to keep the one of the local player.
        GhostLookStore& m_GhostLookStore;

        // The actors of the Animator (AN.1): its service publishes them, the engine path draws them while the theater has no ghosts.
        ActorFrameStore& m_ActorFrameStore;

        // The request and the status of the render entry injection test (TEMPORAL RE-H1).
        EntryInjectionStore& m_EntryInjectionStore;
        InputService& m_InputService;
        CaptureStore& m_CaptureStore;
        OracleStore& m_OracleStore;
        MemoryReaderService& m_MemoryReaderService;
        GameCameraService& m_GameCameraService;
        FrameClockReader& m_FrameClockReader;
        LocalSpawnStore& m_LocalSpawnStore;

        // The request of the own camera and its status (DA0399).
        OwnCameraStore& m_OwnCameraStore;

        AnnouncerStore& m_AnnouncerStore;

        // The speed asked for the films of the theater (BOT4).
        FilmSpeedStore& m_FilmSpeedStore;

        // The hide requests of the draw capture and the object it works on (TEMPORAL RE-G2a): the Viewer gives the object, the game thread applies the hide.
        PuppetRequestStore& m_PuppetRequestStore;

        // The render probe: the Viewer refreshes the render context at the points of the frame, the draw capture reads the mirror through it.
        RenderProbeService& m_RenderProbeService;
        LifecycleService& m_LifecycleService;
        LifecycleStore& m_LifecycleStore;
        MatchConfigStore& m_MatchConfigStore;
        MatchConfigService& m_MatchConfigService;
        LobbyOpenStore& m_LobbyOpenStore;
        // The film of the theater a tool asked to open (BOT4).
        FilmQueueStore& m_FilmQueueStore;
        MapVariantDecodeStore& m_MapVariantDecodeStore;
        MapVariantCatalogService& m_MapVariantCatalogService;
        MatchCycleStore& m_MatchCycleStore;
        MatchSetupService& m_MatchSetupService;
        PresetService& m_PresetService;
        MapVariantService& m_MapVariantService;
        LocalUserStore& m_LocalUserStore;
        VirtualInputStore& m_VirtualInputStore;
        PlayerActionStore& m_PlayerActionStore;
        BotStore& m_BotStore;
        BridgeService& m_BridgeService;
        PovRequestStore& m_PovRequestStore;
        PovStatusStore& m_PovStatusStore;

        // The bot the Viewer asks to possess and what the client keeps for it (VW.9c.2 B). The Viewer writes the request, the game thread owns the state.
        PossessRequestStore& m_PossessRequestStore;
        PossessionStore& m_PossessionStore;

        // The counters of the agents that play an AgentInput through the client of Artemis (VW.9c.3 C).
        AgentClientStore& m_AgentClientStore;
    };
}