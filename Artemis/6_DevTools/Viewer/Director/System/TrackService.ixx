export module DevTools.Viewer.Director.System:Reader;

import Common.Log.System;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import std;

export namespace DevTools::Viewer::Director::System
{
    // Reads the tracks of a job from the .gpose files, a block at a time.
    // param isWanted: Asked before each block. False stops the read.
    // return: One result per run of the job, in its order, nothing when it was stopped. A block that cannot be read is a hole in the tracks, and a run with no
    // sample at all has no track but the reason, as when something throws.
    auto ReadTracks(const Director::Type::TrackJob& job, const std::function<bool()>& isWanted) -> std::optional<std::vector<Director::Type::TrackResult>>;

    // Reads the tracks the director wants on a thread of its own (TV4 D2), so neither the game nor the theater waits for the disk.
    // note: OnFrame is for the render thread at Present: it only hands the runs that are loaded over to the store. The thread starts with the first load, and it
    // stops between two blocks when nobody wants what it reads, with another load and at the end.
    class TrackService
    {
    private:
        using Log = Common::Log::System::Log;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;
        using TrackStore = DevTools::Viewer::Director::State::TrackStore;

    public:
        TrackService(Log& log, const TheaterStore& theaterStore, TrackStore& trackStore) : m_Log(log), m_TheaterStore(theaterStore), m_TrackStore(trackStore) {}
        ~TrackService() = default;

        TrackService(const TrackService&) = delete;
        auto operator=(const TrackService&) -> TrackService& = delete;

        auto OnFrame() noexcept -> void;

    private:
        Log& m_Log;
        const TheaterStore& m_TheaterStore;
        TrackStore& m_TrackStore;

        // Render thread only: the load the store has, and whether a failure of OnFrame was logged.
        std::uint64_t m_Load{ 0 };
        bool m_IsFailed{ false };

        // Last member: joined before anything it uses goes.
        std::jthread m_Reader{};

        // The loop of the reader, until it is asked to stop. Nothing it does ends the thread, and so the game, with an exception.
        auto Read(std::stop_token stop) noexcept -> void;

        // Waits for a job, reads it and gives it back, also when reading it failed.
        // return: False when the stop was asked.
        auto ReadNext(std::stop_token stop) -> bool;
    };
}