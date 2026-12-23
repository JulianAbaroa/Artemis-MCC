export module DevTools.Viewer.Theater.State:Window;

import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Theater::State
{
    // The work of the windows of the theater (TL1): which blocks of the .gpose each run waits for, the queue the workers take them from (the blocks a run cannot play
    // without first, then the ones needed soonest), and what they decoded, until the player puts it into the window of its run. A block is decoded once for all the runs that wait for it at that
    // moment.
    // note: Thread-safe. The thread of the player asks and drains, the workers take and give back. One short mutex. Nothing here reads a file.
    class TheaterWindowStore
    {
    private:
        using RunBlock = Blam::Runtime::Theater::Type::Run::RunBlock;
        using RunShare = Blam::Runtime::Theater::Type::Run::RunShare;
        using WindowArrival = DevTools::Viewer::Theater::Type::WindowArrival;
        using WindowEntry = DevTools::Viewer::Theater::Type::WindowEntry;
        using WindowJob = DevTools::Viewer::Theater::Type::WindowJob;
        using WindowStats = DevTools::Viewer::Theater::Type::WindowStats;
        using WindowWait = DevTools::Viewer::Theater::Type::WindowWait;

    public:
        TheaterWindowStore() = default;
        ~TheaterWindowStore() = default;

        TheaterWindowStore(const TheaterWindowStore&) = delete;
        auto operator=(const TheaterWindowStore&) -> TheaterWindowStore& = delete;

        // Forgets every wait, job and arrival (a new load, an unload). Workers wake up, and what they give back for the old load is dropped.
        // return: The generation of the new load.
        auto Reset() -> std::uint64_t;

        // Says what a run waits for now, instead of what it waited for before: the blocks it cannot play without, and those it reads ahead. A block a worker is
        // already decoding for the run is kept as it is, and one that already arrived for it and was not drained yet is not asked again. A call of another generation is ignored.
        // param dues: By block of prefetch, in how many seconds of the clock the run needs it. One left out is needed now.
        auto Want(std::uint64_t generation, std::size_t run, std::span<const RunBlock> required, std::span<const RunBlock> prefetch, std::span<const double> dues = {})
            -> void;

        // Waits for a block to decode, the ones some run cannot play without first and then the one read ahead that is needed soonest, and hands it with the runs that
        // wait for it.
        // param isHelper: A worker that only works in a rush (SetRush).
        // return: None when the stop was asked.
        auto Take(std::stop_token stop, bool isHelper = false) -> std::optional<WindowJob>;

        // Says whether the clock waits after a jump: then the helpers work too. One that has a block finishes it.
        auto SetRush(bool isRush) -> void;

        // Gives back what a worker decoded: one share per run of the job, in its order (a block that failed is a share with its Error). Of another generation: dropped.
        auto Complete(const WindowJob& job, std::vector<RunShare> shares) -> void;

        // Moves arrivals of the generation to out until it holds limit of them. Makes room in out for limit, moved or not.
        auto Drain(std::uint64_t generation, std::vector<WindowArrival>& out, std::size_t limit) -> void;

        auto GetStats() const -> WindowStats;

    private:
        mutable std::mutex m_Mutex{};
        std::condition_variable_any m_Wake{};
        std::uint64_t m_Generation{ 0 };
        bool m_IsRush{ false };
        std::map<std::uint64_t, WindowEntry> m_Entries{};
        std::deque<std::uint64_t> m_Required{};
        // The blocks read ahead, by when they are needed (WindowEntry::Due) and key.
        std::set<std::pair<double, std::uint64_t>> m_Prefetch{};
        // The keys of the blocks each run waits for (queued or in a worker), by run.
        std::vector<std::vector<std::uint64_t>> m_Outstanding{};
        // The keys of the blocks that wait in the inbox for each run, by run: one per arrival.
        std::vector<std::vector<std::uint64_t>> m_Arrived{};
        std::deque<WindowArrival> m_Inbox{};
        std::uint64_t m_Decoded{ 0 };

        // Drops from the queue of the required the blocks that are not waiting there any more, so its front is a block to take.
        auto CleanRequired() -> void;

        // Puts a block where its runs say it goes: in the queue of the required, among those read ahead by when it is needed, or in none (no run waits, or a worker
        // has it).
        auto Queue(std::uint64_t key, WindowEntry& entry) -> void;
    };
}