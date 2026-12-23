export module DevTools.Viewer.Director.State:Tracks;

import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using DevTools::Viewer::Director::Type::k_TrackUsers;
}

export namespace DevTools::Viewer::Director::State
{
    // The tracks of the ghosts (TV4 D2): the runs that are loaded, the heads of the map, the tracks each user asked for in order, and the ones the reader read. Only
    // the tracks that somebody wants are kept.
    // note: Thread-safe. The render thread asks and looks, the AI thread gives the heads, the reader takes the jobs. One short mutex. Nothing here reads a file.
    class TrackStore
    {
    private:
        using TheaterLibrary = DevTools::Viewer::Theater::Type::TheaterLibrary;
        using MapHeads = DevTools::Viewer::Director::Type::MapHeads;
        using SubjectKey = DevTools::Viewer::Director::Type::SubjectKey;
        using SubjectTrack = DevTools::Viewer::Director::Type::SubjectTrack;
        using TrackEntry = DevTools::Viewer::Director::Type::TrackEntry;
        using TrackJob = DevTools::Viewer::Director::Type::TrackJob;
        using TrackResult = DevTools::Viewer::Director::Type::TrackResult;
        using TrackStatus = DevTools::Viewer::Director::Type::TrackStatus;
        using TrackPhase = DevTools::Viewer::Director::Type::TrackPhase;
        using TrackUser = DevTools::Viewer::Director::Type::TrackUser;

    public:
        TrackStore() = default;
        ~TrackStore() = default;

        TrackStore(const TrackStore&) = delete;
        auto operator=(const TrackStore&) -> TrackStore& = delete;

        // Sets the runs that are loaded, null for none, and forgets every track and what was wanted.
        auto SetRuns(std::shared_ptr<const TheaterLibrary> runs) -> void;

        // Sets the heads of the map that is loaded, null while they are not known. A run waits for the ones of its own map, because its bipeds have another definition in each one.
        auto SetHeads(std::shared_ptr<const MapHeads> heads) -> void;

        // Says which tracks the user wants now, the first one first. The ones it wanted before and nobody else does are forgotten, also the one that is being read.
        // The same keys again change nothing, so it may be called every frame.
        // note: The ones of the first user of TrackUser are read before the ones of the next. A track takes from half a MB to one, whoever asks for many counts them.
        auto Want(TrackUser user, std::span<const SubjectKey> keys) -> void;

        // return: The track of a ghost, null while it is not read (or never will be).
        auto Find(const SubjectKey& key) const -> std::shared_ptr<const SubjectTrack>;

        // return: Whether the heads of the map are known.
        auto HasHeads() const -> bool;

        // return: The map the heads are of, 0 before they are known. The runs of another map cannot be read.
        auto GetMapId() const -> std::uint32_t;

        // return: Where the track is, none when nobody wants it. One of a run of another map is Failed: it does not come while the map is this one.
        auto GetPhase(const SubjectKey& key) const -> std::optional<TrackPhase>;

        // return: The tracks the user wants.
        auto GetStatus(TrackUser user) const -> TrackStatus;

        // Waits for a track to read and hands it with every other wanted one that is in the same blocks (the other agents of its match).
        // return: None when the stop was asked.
        auto Take(std::stop_token stop) -> std::optional<TrackJob>;

        // return: Whether some track of the job is still wanted, of the same load. The reader asks before each block.
        auto IsWanted(const TrackJob& job) const -> bool;

        // Gives back what the reader made: one result per run of the job, in its order. The ones that are not wanted any more are dropped, and a run with no
        // result failed.
        // param milliseconds: What reading the job took, for the panel.
        auto Complete(const TrackJob& job, std::vector<TrackResult> results, float milliseconds) -> void;

    private:
        mutable std::mutex m_Mutex{};
        std::condition_variable_any m_Wake{};
        std::shared_ptr<const TheaterLibrary> m_Runs{};
        std::shared_ptr<const MapHeads> m_Heads{};
        // What each user wants, and the tracks of all of them with no repeats.
        std::array<std::vector<SubjectKey>, k_TrackUsers> m_Wanted{};
        std::vector<TrackEntry> m_Entries{};
        float m_Milliseconds{ 0.0f };

        // The runs of the loads before and the tracks that are not wanted, until the reader lets go of them: freeing megabytes is not for the render thread.
        std::vector<std::shared_ptr<const void>> m_Retired{};

        // return: Whether the entry waits for the reader and the heads of its map are here.
        auto IsReadable(const TrackEntry& entry) const -> bool;
    };
}