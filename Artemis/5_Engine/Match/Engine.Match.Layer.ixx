export module Engine.Match.Layer;

import Services.Layer;
import Engine.Base.Layer;
import Engine.Match.State;
import Engine.Match.System;
import Engine.Match.Hook;

export namespace Engine::Match
{
    // The match of the engine: the configuration of the next match and the cycle of the game that the bridge reads.
    // note: Owner only: it has no callbacks and installs nothing. The one that composes it connects the lifecycle and installs the hooks.
    class Layer
    {
    private:
        using FilmOpenStore = Engine::Match::State::FilmOpenStore;
        using FilmQueueStore = Engine::Match::State::FilmQueueStore;
        using LobbyOpenStore = Engine::Match::State::LobbyOpenStore;
        using MatchConfigStore = Engine::Match::State::MatchConfigStore;
        using MatchCycleStore = Engine::Match::State::MatchCycleStore;
        using FilmFolderService = Engine::Match::System::FilmFolderService;
        using FilmOpenService = Engine::Match::System::FilmOpenService;
        using FilmProbeService = Engine::Match::System::FilmProbeService;
        using FilmQueueService = Engine::Match::System::FilmQueueService;
        using FilmStallService = Engine::Match::System::FilmStallService;
        using HostLookService = Engine::Match::System::HostLookService;
        using LobbyOpenService = Engine::Match::System::LobbyOpenService;
        using LobbyProbeService = Engine::Match::System::LobbyProbeService;
        using MapVariantCatalogService = Engine::Match::System::MapVariantCatalogService;
        using MapVariantDecodeStore = Engine::Match::State::MapVariantDecodeStore;
        using MatchConfigService = Engine::Match::System::MatchConfigService;
        using EngineInterfaceDetour = Engine::Match::Hook::EngineInterfaceDetour;
        using FilmProbeDetour = Engine::Match::Hook::FilmProbeDetour;
        using LifecycleUpdateDetour = Engine::Match::Hook::LifecycleUpdateDetour;
        using LobbyProbeDetour = Engine::Match::Hook::LobbyProbeDetour;

    public:
        Layer(Services::Layer& service, Engine::Base::Layer& base) :
            m_LobbyProbeService(service.m_SettingsStore, base.m_MemoryReaderService),
            m_FilmProbeService(base.m_MemoryReaderService, m_LobbyProbeService),
            m_LobbyOpenService(service.m_Log, base.m_AOBService, base.m_MemoryReaderService, m_LobbyProbeService, m_FilmProbeService,
                m_LobbyOpenStore, m_MatchConfigStore, m_MatchCycleStore),
            m_FilmOpenService(service.m_Log, base.m_AOBService, base.m_MemoryReaderService, m_LobbyProbeService, m_FilmProbeService, m_LobbyOpenStore,
                m_FilmOpenStore),
            m_FilmFolderService(service.m_Log),
            m_HostLookService(base.m_MemoryReaderService),
            m_FilmStallService(service.m_Log, base.m_PresentBeatStore, m_HostLookService),
            m_FilmQueueService(service.m_Log, service.m_SettingsStore, base.m_FilmSpeedStore, m_FilmFolderService, m_FilmOpenService, m_FilmStallService,
                m_LobbyOpenStore, m_FilmOpenStore, m_FilmQueueStore),
            m_MapVariantCatalogService(service.m_Log),
            m_MatchConfigService(service.m_Log, service.m_SettingsStore, m_MatchConfigStore),
            m_EngineInterfaceDetour(service.m_Log, base.m_AOBService, base.m_MemoryReaderService, m_MatchCycleStore, m_MatchConfigService,
                base.m_MatchSetupService),
            m_LobbyProbeDetour(service.m_Log, base.m_AOBService, m_LobbyProbeService),
            m_FilmProbeDetour(service.m_Log, base.m_AOBService, m_LobbyProbeService, m_FilmProbeService),
            m_LifecycleUpdateDetour(service.m_Log, base.m_AOBService, base.m_MapVariantDecodeService, m_MapVariantDecodeStore,
                m_MatchConfigStore, m_MatchCycleStore, m_LobbyOpenService, m_FilmOpenService, m_LobbyProbeDetour,
                m_FilmProbeDetour) {}
        ~Layer() = default;

        // Not copyable. Members hold references to each other.
        Layer(const Layer&) = delete;
        auto operator=(const Layer&) -> Layer& = delete;

        // --- State ---
        FilmOpenStore m_FilmOpenStore{};
        FilmQueueStore m_FilmQueueStore{};
        LobbyOpenStore m_LobbyOpenStore{};
        MapVariantDecodeStore m_MapVariantDecodeStore{};
        MatchConfigStore m_MatchConfigStore{};
        MatchCycleStore m_MatchCycleStore{};

        // --- System ---
        LobbyProbeService m_LobbyProbeService;
        FilmProbeService m_FilmProbeService;
        LobbyOpenService m_LobbyOpenService;
        FilmOpenService m_FilmOpenService;
        FilmFolderService m_FilmFolderService;
        HostLookService m_HostLookService;
        FilmStallService m_FilmStallService;
        FilmQueueService m_FilmQueueService;
        MapVariantCatalogService m_MapVariantCatalogService;
        MatchConfigService m_MatchConfigService;

        // --- Hook ---
        EngineInterfaceDetour m_EngineInterfaceDetour;
        LobbyProbeDetour m_LobbyProbeDetour;
        FilmProbeDetour m_FilmProbeDetour;
        LifecycleUpdateDetour m_LifecycleUpdateDetour;
    };
}