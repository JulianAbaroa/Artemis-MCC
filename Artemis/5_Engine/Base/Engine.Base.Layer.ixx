export module Engine.Base.Layer;

import Services.Layer;
import Engine.Base.Lifecycle.State;
import Engine.Base.Lifecycle.System;
import Engine.Base.Lifecycle.Hook;
import Engine.Base.Host.State;
import Engine.Base.Host.System;
import Engine.Base.Host.Hook;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Base.Memory.Hook;
import Engine.Base.MapVariant.State;
import Engine.Base.MapVariant.System;
import Engine.Base.MatchSetup.State;
import Engine.Base.MatchSetup.System;
import Engine.Base.Preset.State;
import Engine.Base.Preset.System;
import Engine.Base.Pov.State;
import Engine.Base.Pov.System;
import Engine.Base.Audio.State;
import Engine.Base.Audio.System;
import Engine.Base.Film.State;
import Engine.Base.Film.System;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.System;

export namespace Engine::Base
{
    // The base of the engine: lifecycle of the game, host (MCC) local users and session checks, signature search and memory reads, and the
    // gametype presets (DA0264), map variants and the match setup that applies them with the bots (DA0286), the POV of the view of user 0 (DA0340) and the volume of the announcer (RE.1).
    // note: Owner only: it has no callbacks and installs nothing. The one that composes it connects the lifecycle and installs the hooks.
    class Layer
    {
    private:
        using LifecycleStore = Engine::Base::Lifecycle::State::LifecycleStore;
        using LifecycleService = Engine::Base::Lifecycle::System::LifecycleService;
        using EngineInitializeDetour = Engine::Base::Lifecycle::Hook::EngineInitializeDetour;
        using DestroySubsystemsDetour = Engine::Base::Lifecycle::Hook::DestroySubsystemsDetour;
        using OpenMapDetour = Engine::Base::Lifecycle::Hook::OpenMapDetour;

        using LocalUserStore = Engine::Base::Host::State::LocalUserStore;
        using HostService = Engine::Base::Host::System::HostService;
        using LocalUserGetPlayerDetour = Engine::Base::Host::Hook::LocalUserGetPlayerDetour;
        using LocalUserGetProfileDetour = Engine::Base::Host::Hook::LocalUserGetProfileDetour;
        using LocalUserGetGamepadMappingDetour = Engine::Base::Host::Hook::LocalUserGetGamepadMappingDetour;
        using CanAcceptAnyJoinRequestDetour = Engine::Base::Host::Hook::CanAcceptAnyJoinRequestDetour;
        using SessionJoinCheckPatch = Engine::Base::Host::Hook::SessionJoinCheckPatch;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using PresentBeatStore = Engine::Base::Memory::State::PresentBeatStore;
        using CameraOverrideStore = Engine::Base::Memory::State::CameraOverrideStore;
        using OwnCameraStore = Engine::Base::Memory::State::OwnCameraStore;
        using OwnCameraService = Engine::Base::Memory::System::OwnCameraService;
        using RequestWatchService = Engine::Base::Memory::System::RequestWatchService;
        using LocalSpawnStore = Engine::Base::Memory::State::LocalSpawnStore;
        using ObserverCameraDetour = Engine::Base::Memory::Hook::ObserverCameraDetour;
        using PlayerSpawnDetour = Engine::Base::Memory::Hook::PlayerSpawnDetour;
        using FrameClockReader = Engine::Base::Memory::Hook::FrameClockReader;

        using MapVariantStore = Engine::Base::MapVariant::State::MapVariantStore;
        using MatchSetupStore = Engine::Base::MatchSetup::State::MatchSetupStore;
        using PresetStore = Engine::Base::Preset::State::PresetStore;
        using MapVariantService = Engine::Base::MapVariant::System::MapVariantService;
        using MapVariantDecodeService = Engine::Base::MapVariant::System::MapVariantDecodeService;
        using MatchSetupService = Engine::Base::MatchSetup::System::MatchSetupService;
        using PresetService = Engine::Base::Preset::System::PresetService;

        using PovRequestStore = Engine::Base::Pov::State::PovRequestStore;
        using PovStatusStore = Engine::Base::Pov::State::PovStatusStore;
        using PovService = Engine::Base::Pov::System::PovService;

        using AnnouncerStore = Engine::Base::Audio::State::AnnouncerStore;
        using AnnouncerService = Engine::Base::Audio::System::AnnouncerService;

        using FilmSpeedStore = Engine::Base::Film::State::FilmSpeedStore;
        using FilmSpeedService = Engine::Base::Film::System::FilmSpeedService;

        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using RenderProbeService = Engine::Base::Puppet::System::RenderProbeService;
        using PuppetService = Engine::Base::Puppet::System::PuppetService;

    public:
        explicit Layer(Services::Layer& service) :
            m_LifecycleService(service.m_Log, m_LifecycleStore),
            m_AOBService(service.m_Log),
            m_HostService(service.m_Log, m_AOBService),
            m_GameCameraService(m_MemoryReaderService, m_CameraOverrideStore),
            m_PresetService(service.m_Log, service.m_SettingsStore, m_PresetStore),
            m_MapVariantService(service.m_Log, m_MapVariantStore),
            m_MapVariantDecodeService(service.m_Log, m_AOBService),
            m_MatchSetupService(service.m_Log, m_LifecycleStore, m_MatchSetupStore, m_PresetService, m_MapVariantService),
            m_PovService(service.m_Log, m_AOBService, m_PovRequestStore, m_PovStatusStore),
            m_OwnCameraService(service.m_Log, m_AOBService, m_MemoryReaderService, m_OwnCameraStore),
            m_RequestWatchService(service.m_Log, m_PresentBeatStore, m_OwnCameraStore.GetLife(), m_PovRequestStore.GetLife(), m_CameraOverrideStore.GetLife()),
            m_AnnouncerService(service.m_Log, m_AOBService, m_LifecycleStore, m_AnnouncerStore),
            m_FilmSpeedService(service.m_Log, m_AOBService, m_MemoryReaderService, m_LifecycleStore, m_FilmSpeedStore),
            m_PuppetService(service.m_Log, m_AOBService, m_LifecycleStore, m_PuppetRequestStore),
            m_EngineInitializeDetour(service.m_Log, m_AOBService, m_LifecycleStore, m_LifecycleService),
            m_DestroySubsystemsDetour(service.m_Log, m_AOBService, m_LifecycleStore, m_LifecycleService),
            m_OpenMapDetour(service.m_Log, m_AOBService, m_LifecycleService),
            m_LocalUserGetPlayerDetour(service.m_Log, m_HostService, m_LocalUserStore),
            m_LocalUserGetProfileDetour(service.m_Log, m_HostService, m_LocalUserStore),
            m_LocalUserGetGamepadMappingDetour(service.m_Log, m_HostService, m_LocalUserStore),
            m_CanAcceptAnyJoinRequestDetour(service.m_Log, m_AOBService, m_LocalUserStore),
            m_SessionJoinCheckPatch(service.m_Log, m_AOBService, m_LocalUserStore),
            m_ObserverCameraDetour(service.m_Log, m_AOBService, m_CameraOverrideStore),
            m_PlayerSpawnDetour(service.m_Log, m_AOBService, m_LocalSpawnStore),
            m_FrameClockReader(m_MemoryReaderService, m_AOBService),
            m_RenderProbeService(service.m_Log, m_MemoryReaderService, m_AOBService) {}
        ~Layer() = default;

        // Not copyable. Members hold references to each other.
        Layer(const Layer&) = delete;
        auto operator=(const Layer&) -> Layer& = delete;

        // --- State ---
        LifecycleStore m_LifecycleStore{};
        LocalUserStore m_LocalUserStore{};
        PresetStore m_PresetStore{};
        MapVariantStore m_MapVariantStore{};
        MatchSetupStore m_MatchSetupStore{};
        PresentBeatStore m_PresentBeatStore{};
        CameraOverrideStore m_CameraOverrideStore{ m_PresentBeatStore };
        LocalSpawnStore m_LocalSpawnStore{};
        OwnCameraStore m_OwnCameraStore{ m_PresentBeatStore };
        PovRequestStore m_PovRequestStore{ m_PresentBeatStore };
        PovStatusStore m_PovStatusStore{};
        AnnouncerStore m_AnnouncerStore{};
        FilmSpeedStore m_FilmSpeedStore{};
        PuppetRequestStore m_PuppetRequestStore{};

        // --- System ---
        LifecycleService m_LifecycleService;
        AOBService m_AOBService;
        HostService m_HostService;
        MemoryReaderService m_MemoryReaderService{};
        GameCameraService m_GameCameraService;
        PresetService m_PresetService;
        MapVariantService m_MapVariantService;
        MapVariantDecodeService m_MapVariantDecodeService;
        MatchSetupService m_MatchSetupService;
        PovService m_PovService;
        OwnCameraService m_OwnCameraService;
        RequestWatchService m_RequestWatchService;
        AnnouncerService m_AnnouncerService;
        FilmSpeedService m_FilmSpeedService;
        PuppetService m_PuppetService;

        // --- Hook ---
        EngineInitializeDetour m_EngineInitializeDetour;
        DestroySubsystemsDetour m_DestroySubsystemsDetour;
        OpenMapDetour m_OpenMapDetour;
        LocalUserGetPlayerDetour m_LocalUserGetPlayerDetour;
        LocalUserGetProfileDetour m_LocalUserGetProfileDetour;
        LocalUserGetGamepadMappingDetour m_LocalUserGetGamepadMappingDetour;
        CanAcceptAnyJoinRequestDetour m_CanAcceptAnyJoinRequestDetour;
        SessionJoinCheckPatch m_SessionJoinCheckPatch;
        ObserverCameraDetour m_ObserverCameraDetour;
        PlayerSpawnDetour m_PlayerSpawnDetour;
        FrameClockReader m_FrameClockReader;
        RenderProbeService m_RenderProbeService;
    };
}