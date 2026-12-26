export module Engine.Match.System:FilmQueue;

import :FilmFolder;

import Common.Log.System;
import Services.Settings.State;
import Engine.Match.Type;
import Engine.Match.State;
import std;

export namespace Engine::Match::System
{
    // Serves the request of the FilmQueueStore (BOT4): puts the film in the folder of MCC with the FilmFolderService and then asks the FilmOpenStore to open
    // it. The disk is touched here and never on the thread of MCC.
    // note: Film thread only.
    class FilmQueueService
    {
    private:
        using Log = Common::Log::System::Log;

        using SettingsStore = Services::Settings::State::SettingsStore;

        using FilmFolders = Engine::Match::Type::FilmFolder::FilmFolders;
        using FilmJobState = Engine::Match::Type::FilmQueue::FilmJobState;
        using FilmOpenStore = Engine::Match::State::FilmOpenStore;
        using FilmQueueStore = Engine::Match::State::FilmQueueStore;
        using LobbyOpenStore = Engine::Match::State::LobbyOpenStore;

    public:
        FilmQueueService(Log& log, SettingsStore& settingsStore, FilmFolderService& filmFolderService, LobbyOpenStore& lobbyOpenStore,
            FilmOpenStore& filmOpenStore, FilmQueueStore& filmQueueStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_FilmFolderService(filmFolderService), m_LobbyOpenStore(lobbyOpenStore),
            m_FilmOpenStore(filmOpenStore), m_FilmQueueStore(filmQueueStore) {}
        ~FilmQueueService() = default;

        FilmQueueService(const FilmQueueService&) = delete;
        auto operator=(const FilmQueueService&) -> FilmQueueService& = delete;

        // Uses these folders instead of the ones of the user. For the tests.
        auto SetFolders(FilmFolders folders) -> void;

        // Advances the request being served, if there is one.
        auto Update() -> void;

    private:
        Log& m_Log;
        SettingsStore& m_SettingsStore;
        FilmFolderService& m_FilmFolderService;
        LobbyOpenStore& m_LobbyOpenStore;
        FilmOpenStore& m_FilmOpenStore;
        FilmQueueStore& m_FilmQueueStore;

        std::optional<FilmFolders> m_Folders{};

        // Puts the film in its place and asks to open it.
        auto Prepare(const std::string& id, const std::filesystem::path& film) -> void;
        auto Fail(std::string message) -> void;
    };
}