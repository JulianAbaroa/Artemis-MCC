export module DevTools.Viewer.Recap.State;

import DevTools.Viewer.Recap.Type;
import std;

export namespace DevTools::Viewer::Recap::State
{
    // The match the recap draws, none until one is loaded.
    // note: Thread safe. A match that was taken stays valid after another one replaces it.
    class RecapStore
    {
    private:
        using RecapMatch = DevTools::Viewer::Recap::Type::RecapMatch;

    public:
        RecapStore() = default;
        ~RecapStore() = default;

        RecapStore(const RecapStore&) = delete;
        auto operator=(const RecapStore&) -> RecapStore& = delete;

        // param match: Null takes the match away.
        auto SetMatch(std::shared_ptr<const RecapMatch> match) -> void;
        auto GetMatch() const -> std::shared_ptr<const RecapMatch>;

        // Tells how many engines the game has started. A match is of the film it was loaded in, so another start takes it away: it never names nor covers the
        // match that comes next.
        // note: Called at every Present.
        auto ObserveEngineStarts(std::uint64_t starts) -> void;

        // return: The name of the map variant of the match, empty without one.
        auto GetMapVariant() const -> std::string;

    private:
        std::atomic<std::shared_ptr<const RecapMatch>> m_Match{};
        std::atomic<std::uint64_t> m_EngineStarts{ 0 };
    };
}