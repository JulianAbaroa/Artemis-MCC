export module Engine.Match.Type:FilmQueue;

import std;

export namespace Engine::Match::Type::FilmQueue
{
    enum class FilmJobState : std::uint8_t
    {
        Waiting,
        // Copying it to the folder of MCC.
        Preparing,
        Opening,
        Playing,
        Failed
    };

    // A film of the request and how it went.
    struct FilmJob
    {
        std::filesystem::path Film{};
        FilmJobState State{ FilmJobState::Waiting };
        std::string Message{};
    };

    struct FilmQueueStatus
    {
        std::string Id{};
        bool IsWorking{ false };
        std::vector<FilmJob> Jobs{};
    };
}