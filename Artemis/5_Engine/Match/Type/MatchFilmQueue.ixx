export module Engine.Match.Type:FilmQueue;

import std;

export namespace Engine::Match::Type::FilmQueue
{
    // Time a film may play when the request does not say it, and the most it may ask for.
    inline constexpr std::chrono::seconds k_DefaultFilmLimit{ 3600 };
    inline constexpr std::chrono::seconds k_MaxFilmLimit{ 21600 };

    inline constexpr std::size_t k_MaxQueueFilms{ 500 };

    enum class FilmJobState : std::uint8_t
    {
        Waiting,
        // Copying it to the folder of MCC.
        Preparing,
        Opening,
        // The end of a film that was only asked to be opened.
        Playing,
        // Over, and MCC is on its way back to its menus.
        Leaving,
        // Its .gmatch is whole.
        Saved,
        // MCC closed it at its first frame.
        Closed,
        // MCC does not have it in its list.
        NotListed,
        Failed,
        Cancelled
    };

    // What a tool asks for: to open one film, or to record the .gmatch of each film of a list.
    struct FilmQueueRequest
    {
        std::string Id{};
        std::vector<std::filesystem::path> Films{};
        bool IsRecording{ false };
        // Speed of the films while the queue runs, 0 to leave the one that is set.
        float Speed{ 0.0f };
        std::chrono::seconds Limit{ k_DefaultFilmLimit };
    };

    // A film of the request and how it goes.
    struct FilmJob
    {
        std::filesystem::path Film{};
        FilmJobState State{ FilmJobState::Waiting };
        std::string Message{};
        // The .gmatch, also when it is not whole.
        std::filesystem::path Match{};
        // The .gpose, known since the film starts and whole once it is over, unless the disk failed (the log says it).
        // Empty when the poses of the films are not recorded and in a film that was only asked to be opened.
        std::filesystem::path Poses{};
        // How the first try went, for a film that is tried again. Empty in the first one.
        std::string FirstTry{};
    };

    struct FilmQueueStatus
    {
        // Tells a request from the one before.
        std::uint64_t Number{ 0 };
        std::string Id{};
        bool IsWorking{ false };
        bool IsCancelled{ false };
        std::size_t Current{ 0 };
        std::vector<FilmJob> Jobs{};
    };

    // A .gmatch that was just closed.
    struct SavedMatch
    {
        std::filesystem::path File{};
        bool IsComplete{ false };
        // Why the recording ended.
        std::string Reason{};
    };

    // What is seen of the game while a film plays.
    struct FilmSight
    {
        std::int32_t LoaderPhase{ 0 };
        std::int32_t GameMode{ 0 };
        std::int32_t EndCode{ 0 };
        // Nothing without the known Reach.
        std::optional<std::int32_t> Frame{};
    };

    // Where the film thread is with the current film.
    struct FilmQueueProgress
    {
        std::uint64_t Number{ 0 };

        // Name of the copy that is open, and the one of the next film, made before this one is left.
        std::string Name{};
        std::optional<std::expected<std::string, std::string>> NextName{};

        // The film is in the game since StartTime. Its frame, and when it last changed.
        std::chrono::steady_clock::time_point StartTime{};
        std::int32_t Frame{ 0 };
        std::chrono::steady_clock::time_point FrameTime{};
        // Since when the film is not in the game any more, and whether two looks in a row said so. From there on whatever MCC runs is not the film.
        std::optional<std::chrono::steady_clock::time_point> GoneSince{};
        bool IsGone{ false };

        // Since when the next film waits for MCC to close the last one.
        std::optional<std::chrono::steady_clock::time_point> ClosingSince{};

        // How the film ended, told once MCC is back in its menus.
        FilmJobState Result{ FilmJobState::Failed };
        std::string Message{};
        bool IsLeaveAsked{ false };
        // It failed because it stood still, so it is tried again.
        bool IsStill{ false };

        // Speed the queue set, and the one that was set before, to put it back. Only if the queue changed it.
        float Speed{ 0.0f };
        std::optional<float> SpeedBefore{};
    };
}