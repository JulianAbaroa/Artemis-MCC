export module Engine.Match.System:FilmQueue;

import :FilmFolder;
import :FilmOpen;
import :FilmStall;

import Common.Log.System;
import Services.Settings.State;
import Engine.Base.Film.State;
import Engine.Match.Type;
import Engine.Match.State;
import std;

export namespace Engine::Match::System
{
    // Serves the request of the FilmQueueStore (BOT4). For each film: puts it in the folder of MCC with the FilmFolderService, asks the FilmOpenStore to open
    // it, waits until its .gmatch is closed, and asks to leave it. A film that goes wrong is left too and the next one goes on. One that stood still is tried
    // once more after the others (BOT5).
    // The disk is touched here and never on the thread of MCC.
    // note: Film thread only.
    class FilmQueueService
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using FilmSpeedStore = Engine::Base::Film::State::FilmSpeedStore;
        using SettingsStore = Services::Settings::State::SettingsStore;

        using FilmFolders = Engine::Match::Type::FilmFolder::FilmFolders;
        using FilmJobState = Engine::Match::Type::FilmQueue::FilmJobState;
        using FilmQueueProgress = Engine::Match::Type::FilmQueue::FilmQueueProgress;
        using FilmQueueRequest = Engine::Match::Type::FilmQueue::FilmQueueRequest;
        using FilmQueueStatus = Engine::Match::Type::FilmQueue::FilmQueueStatus;
        using FilmSight = Engine::Match::Type::FilmQueue::FilmSight;
        using FilmOpenStore = Engine::Match::State::FilmOpenStore;
        using FilmQueueStore = Engine::Match::State::FilmQueueStore;
        using LobbyOpenStore = Engine::Match::State::LobbyOpenStore;

    public:
        FilmQueueService(Log& log, SettingsStore& settingsStore, FilmSpeedStore& filmSpeedStore, FilmFolderService& filmFolderService,
            FilmOpenService& filmOpenService, FilmStallService& filmStallService, LobbyOpenStore& lobbyOpenStore, FilmOpenStore& filmOpenStore, FilmQueueStore& filmQueueStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_FilmSpeedStore(filmSpeedStore), m_FilmFolderService(filmFolderService),
            m_FilmStallService(filmStallService), m_LobbyOpenStore(lobbyOpenStore), m_FilmOpenStore(filmOpenStore), m_FilmQueueStore(filmQueueStore),
            m_LookAtFilm([&filmOpenService] { return filmOpenService.LookAtFilm(); }) {}
        ~FilmQueueService() = default;

        FilmQueueService(const FilmQueueService&) = delete;
        auto operator=(const FilmQueueService&) -> FilmQueueService& = delete;

        // Uses these folders and this sight of the game instead of the ones of the user and of MCC. For the tests.
        auto SetWorld(FilmFolders folders, std::function<FilmSight()> lookAtFilm) -> void;

        // Advances the request being served, if there is one.
        auto Update(steady_clock::time_point now) -> void;

        // Reads the request of a tool: its id, "open" or "queue <speed> <limit in seconds>", and the path of each film in UTF-8.
        // param lines: Without spaces at their ends and none of them empty.
        // return: Nothing if it is not a request.
        static auto ParseRequest(std::span<const std::string> lines) -> std::optional<FilmQueueRequest>;

    private:
        Log& m_Log;
        SettingsStore& m_SettingsStore;
        FilmSpeedStore& m_FilmSpeedStore;
        FilmFolderService& m_FilmFolderService;
        FilmStallService& m_FilmStallService;
        LobbyOpenStore& m_LobbyOpenStore;
        FilmOpenStore& m_FilmOpenStore;
        FilmQueueStore& m_FilmQueueStore;

        std::function<FilmSight()> m_LookAtFilm{};
        std::optional<FilmFolders> m_Folders{};
        FilmQueueProgress m_Progress{};

        // There may be copies in the folder of MCC. True at first: a process that ended may have left some.
        bool m_IsCopyLeft{ true };
        steady_clock::time_point m_LastCleaning{};

        // Deletes the copies when no request needs them and no game is open: each one takes the place of a film of the user.
        auto RemoveCopies() -> void;

        // Puts the current film in its place and asks to open it.
        auto Start(const FilmQueueStatus& status, const FilmQueueRequest& request, steady_clock::time_point now) -> void;
        // return: Why no film can be opened now, empty if one can.
        auto FindProblem(const FilmQueueRequest& request) -> std::string;
        auto FollowOpening(const FilmQueueStatus& status, const FilmQueueRequest& request, steady_clock::time_point now) -> void;
        auto FollowFilm(const FilmQueueStatus& status, const FilmQueueRequest& request, steady_clock::time_point now) -> void;
        auto FollowLeaving(const FilmQueueStatus& status, steady_clock::time_point now) -> void;

        // The current film is over. With it still open the next film is put in the folder and MCC is asked to leave this one, so its list has the next one.
        auto Finish(const FilmQueueStatus& status, FilmJobState result, std::string message) -> void;
        // Tells how the film went, or leaves it to be tried again, and goes on to the next one.
        auto Conclude(FilmJobState result, const std::string& message) -> void;
        auto EndQueue() -> void;
    };
}