export module DevTools.Viewer.Recap.State;

import DevTools.Viewer.Recap.Type;
import std;

export namespace DevTools::Viewer::Recap::State
{
    // The match the recap draws, none until one is loaded, and the files there are to load.
    // note: Thread safe. A match that was taken stays valid after another one replaces it.
    class RecapStore
    {
    private:
        using RecapFile = DevTools::Viewer::Recap::Type::RecapFile;
        using RecapMatch = DevTools::Viewer::Recap::Type::RecapMatch;
        using RecapStatus = DevTools::Viewer::Recap::Type::RecapStatus;

    public:
        RecapStore() = default;
        ~RecapStore() = default;

        RecapStore(const RecapStore&) = delete;
        auto operator=(const RecapStore&) -> RecapStore& = delete;

        // param match: Null takes the match away.
        // param engineStarts: The engine starts when the match was asked for (GetEngineStarts).
        // return: Whether it was taken. It is not when another engine has started since: it was asked for another film.
        auto SetMatch(std::shared_ptr<const RecapMatch> match, std::uint64_t engineStarts) -> bool;
        auto GetMatch() const -> std::shared_ptr<const RecapMatch>;

        // Tells how many engines the game has started. A match is of the film it was loaded in, so another start takes it away: it never names nor covers the
        // match that comes next.
        // note: Called at every Present.
        auto ObserveEngineStarts(std::uint64_t starts) -> void;
        auto GetEngineStarts() const -> std::uint64_t;

        // return: The name of the map variant of the match, empty without one.
        auto GetMapVariant() const -> std::string;

        // Takes the turn to read. One reading at a time.
        // return: Whether nobody had it. Who gets it ends it with EndRead.
        auto BeginRead() -> bool;

        // param isProblem: Whether the message says what went wrong.
        auto EndRead(std::string message, bool isProblem) -> void;

        auto SetFiles(std::vector<RecapFile> files) -> void;
        auto CopyStatus() const -> RecapStatus;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const RecapMatch> m_Match{};
        std::uint64_t m_EngineStarts{ 0 };
        RecapStatus m_Status{};
    };
}