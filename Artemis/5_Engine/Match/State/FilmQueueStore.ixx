export module Engine.Match.State:FilmQueue;

import Engine.Match.Type;
import std;

export namespace Engine::Match::State
{
    // The films a tool asks to open or to record, and how each one goes (BOT4). Without a request nothing is opened: MCC started by hand is never navigated.
    // note: Thread-safe. The bench and the UI write the request and read the status, the film thread serves it and the writer of the matches tells what it saved.
    class FilmQueueStore
    {
    private:
        using FilmJobState = Engine::Match::Type::FilmQueue::FilmJobState;
        using FilmQueueRequest = Engine::Match::Type::FilmQueue::FilmQueueRequest;
        using FilmQueueStatus = Engine::Match::Type::FilmQueue::FilmQueueStatus;
        using SavedMatch = Engine::Match::Type::FilmQueue::SavedMatch;

    public:
        FilmQueueStore() = default;
        ~FilmQueueStore() = default;

        FilmQueueStore(const FilmQueueStore&) = delete;
        auto operator=(const FilmQueueStore&) -> FilmQueueStore& = delete;

        // Asks for the films.
        // return: False if another request is being served, which goes on, or without films.
        auto Request(FilmQueueRequest request) -> bool;

        // The film being played is left and the rest are not opened. Does nothing without a request.
        auto Cancel() -> void;

        // return: Whether a request is being served.
        auto IsWorking() const -> bool;

        // return: The last request, served or not.
        auto GetRequest() const -> FilmQueueRequest;
        auto GetStatus() const -> FilmQueueStatus;

        // Tells how the current film goes. Does nothing without a request.
        // return: Whether the status changed.
        auto SetProgress(FilmJobState state, std::string message) -> bool;
        auto SetMatch(std::filesystem::path file) -> void;

        // Tells the .gpose of the current film. Does nothing without a request, nor before the film is asked to MCC: that one is of a film
        // the user opened. Any thread.
        auto SetPoses(std::filesystem::path file) -> void;

        // Leaves the current film to be tried again after all the others, with its .gmatch and its .gpose forgotten. Only once for each film.
        // param message: How it went.
        // return: False if it is not tried again: it already was, or the request was cancelled.
        auto Retry(std::string message) -> bool;

        // return: The film that comes after the current one: the next one that waits, and then the ones that are tried again. Nothing after the last one.
        static auto FindNext(const FilmQueueStatus& status) -> std::optional<std::size_t>;

        // Goes on to the next film, or ends the request after the last one or if it was cancelled: then the rest are marked as Cancelled, and the ones that were
        // going to be tried again as Failed.
        auto Advance() -> void;

        // Tells that a .gmatch was closed. Kept only while a request is being served.
        auto AddSavedMatch(SavedMatch match) -> void;

        // return: The last one that was closed since the last call, if any.
        auto TakeSavedMatch() -> std::optional<SavedMatch>;

    private:
        mutable std::mutex m_Mutex{};
        FilmQueueRequest m_Request{};
        FilmQueueStatus m_Status{};
        std::optional<SavedMatch> m_SavedMatch{};
    };
}