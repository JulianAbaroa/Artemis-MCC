export module Engine.Match.State:FilmQueue;

import Engine.Match.Type;
import std;

export namespace Engine::Match::State
{
    // The film a tool asks to open and how it goes (BOT4). Without a request nothing is opened: MCC started by hand is never navigated.
    // note: Thread-safe. The bench writes the request and reads the status, the film thread serves it.
    class FilmQueueStore
    {
    private:
        using FilmJobState = Engine::Match::Type::FilmQueue::FilmJobState;
        using FilmQueueStatus = Engine::Match::Type::FilmQueue::FilmQueueStatus;

    public:
        FilmQueueStore() = default;
        ~FilmQueueStore() = default;

        FilmQueueStore(const FilmQueueStore&) = delete;
        auto operator=(const FilmQueueStore&) -> FilmQueueStore& = delete;

        // Asks for a film.
        // param id: Name the tool gives to the request, to find it in the status.
        // return: False if another request is being served. It goes on.
        auto Request(std::string id, std::filesystem::path film) -> bool;

        // return: Whether a request is being served.
        auto IsWorking() const -> bool;

        auto GetStatus() const -> FilmQueueStatus;

        // Tells how the film being served goes. Playing and Failed end the request. Does nothing without one.
        // return: Whether the status changed.
        auto SetProgress(FilmJobState state, std::string message) -> bool;

    private:
        mutable std::mutex m_Mutex{};
        FilmQueueStatus m_Status{};
    };
}