export module DevTools.Viewer.Theater.System:Windows;
import :Bin;

import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // return: The most the decoded poses of the runs may take: k_PoseBudgetFraction of the physical memory. 0 when the memory cannot be asked (no limit).
    auto PoseBudgetBytes() -> std::uint64_t;

    // return: How many workers decode blocks: a quarter of the cores of the machine, at least 2 (the game keeps running).
    auto WorkerCount() -> std::size_t;

    // return: How many more help them while the clock waits after a jump: as many again, on a machine with processors to spare.
    auto HelperCount() -> std::size_t;

    // The poses of the runs in memory (TL1): a window for each run, the blocks around its clock, decoded once by a few workers and put in by the thread of the player. The blocks a
    // run does not need any more are dropped and what it will need is read ahead (NeededBlocks). Nothing here ever waits for a read: a window that does not hold the
    // block of a clock position makes InstantAt answer Pending, and the player waits.
    // note: Everything but the workers is for the thread of the player (TheaterService). The workers only talk to the store of the windows.
    class TheaterWindows
    {
    private:
        using PlayDirection = Blam::Runtime::Theater::Type::Run::PlayDirection;
        using RunBlock = Blam::Runtime::Theater::Type::Run::RunBlock;
        using RunRecording = Blam::Runtime::Theater::Type::Run::RunRecording;
        using PoseBlock = Blam::Layout::Pose::Type::PoseBlock;
        using TheaterLibrary = DevTools::Viewer::Theater::Type::TheaterLibrary;
        using WindowStats = DevTools::Viewer::Theater::Type::WindowStats;
        using WindowWish = DevTools::Viewer::Theater::Type::WindowWish;
        using TheaterWindowStore = DevTools::Viewer::Theater::State::TheaterWindowStore;

    public:
        // param store: The work of the workers. Others may not use it while the windows do.
        // param workers: How many threads decode blocks (WorkerCount).
        // param budget: The bytes the decoded blocks may take, those that wait to be freed too (PoseBudgetBytes). Over it nothing is read ahead, and a block a run cannot
        // play without is decoded once the blocks waiting are freed. 0: no limit.
        // param helpers: How many threads more decode in a rush (HelperCount).
        TheaterWindows(TheaterWindowStore& store, std::size_t workers, std::uint64_t budget = 0, std::size_t helpers = 0) : m_Store(store), m_Workers(workers),
            m_Helpers(helpers), m_Budget(budget)
        {
        }
        ~TheaterWindows();

        TheaterWindows(const TheaterWindows&) = delete;
        auto operator=(const TheaterWindows&) -> TheaterWindows& = delete;

        // Starts the windows of a load: one empty window per run and the workers. What was there goes (End).
        auto Begin(std::shared_ptr<const TheaterLibrary> library) -> void;

        // Stops the workers and gives the memory of the windows back on a thread of its own, so the player does not wait for the free of gigabytes. No-op when nothing began.
        auto End() -> void;

        // Works out the blocks each run needs at its seconds (none for a run with no time: not started, or ended) and what it holds: drops the blocks it does not need,
        // asks the store for the ones it lacks. Required ones go first, so a block a run reads ahead comes after what another run cannot play without, and
        // those read ahead go by when their run needs them.
        // A block another run holds is not decoded again: the run takes its share of it here, up to k_SharesPerPlan times in a call (the rest is asked).
        // param seconds: By run, the seconds of its clock. Negative: it starts in that time, so what it begins with is read ahead. None: it starts later, or it is over.
        // param leadSeconds: How far ahead of the end of its block a run reads the next, so a fast clock does not reach it first (NeededBlocks).
        // param next: By run, its seconds (as in seconds) at the place the clock jumps to in nextIn seconds of its time: the start, near the end of the loop. What it needs there
        // is read ahead. Empty: it does not jump.
        auto Plan(std::span<const std::optional<double>> seconds, PlayDirection direction, double leadSeconds = 0.0, std::span<const std::optional<double>> next = {},
            double nextIn = 0.0) -> void;

        // Puts into the windows what the workers decoded, for at most the budget of time (the rest waits for the next call). What no run needs any more is dropped.
        auto Adopt(std::chrono::microseconds budget) -> void;

        // return: Whether the last Plan left something out for room that is free now: another one would ask for it.
        auto IsPlanStale() const -> bool;

        // Says whether the clock waits after a jump: then the helpers decode too.
        auto SetRush(bool isRush) -> void;

        // return: Whether every block the last Plan asked to be read ahead, and that some run needs within these seconds of the clock, arrived. One that could not be read
        // arrived too: it is a hole. False while what the last Plan left out may still get its room.
        auto HasAhead(double seconds) const -> bool;

        // return: The window of a run, to give InstantAt. Its instants are good until the next Plan, Adopt or End.
        auto Window(std::size_t run) const -> const RunRecording&;

        // return: The bytes the windows take: the lists of each (WindowBytes) and each block they share once (BlockBytes).
        auto Bytes() const -> std::uint64_t;

        // return: The bytes in memory: the lists of the windows and every decoded block alive, the ones on their way to a window or waiting to be freed too.
        auto HeldBytes() const -> std::uint64_t;

        auto GetStats() const -> WindowStats;

        // return: Why blocks could not be read since the last call, each message once.
        auto TakeErrors() -> std::vector<std::string>;

    private:
        // A block some window holds: where it is from, how many windows hold it and its bytes.
        struct SharedBlock
        {
            RunBlock Where{};
            std::shared_ptr<const PoseBlock> Poses{};
            std::size_t Holders{ 0 };
            std::uint64_t Bytes{ 0 };
        };

        TheaterWindowStore& m_Store;
        std::size_t m_Workers{ 2 };
        std::size_t m_Helpers{ 0 };
        std::uint64_t m_Budget{ 0 };
        TheaterBin m_Bin{};
        // The last Plan left something out while the bin still had blocks to free: in how many seconds of the clock the first of it is needed.
        std::optional<double> m_CutDue{};

        std::shared_ptr<const TheaterLibrary> m_Library{};
        std::uint64_t m_Generation{ 0 };
        std::vector<RunRecording> m_Windows{};
        // The blocks each run needs now, the bytes of the lists of its window and the shared blocks it holds.
        std::vector<std::vector<RunBlock>> m_Keep{};
        // The blocks each run asked to read ahead in the last Plan, and in how many seconds of the clock it needs them.
        std::vector<std::vector<std::pair<RunBlock, double>>> m_Ahead{};
        std::vector<std::uint64_t> m_RunBytes{};
        std::vector<std::vector<const PoseBlock*>> m_RunBlocks{};
        // The blocks the windows hold, and by file and block the last one decoded of each, to share it with a run that lacks it.
        std::map<const PoseBlock*, SharedBlock> m_Shared{};
        std::map<std::pair<std::size_t, std::size_t>, const PoseBlock*> m_Latest{};
        std::uint64_t m_Bytes{ 0 };
        std::vector<std::string> m_Errors{};
        std::vector<std::jthread> m_Threads{};
        // The retired loads that are still being freed.
        std::vector<std::future<void>> m_Retired{};

        // The loop of a worker: takes a block, reads and decodes it, shares it out to the runs that wait for it and gives it back, until it is asked to stop.
        auto Work(std::stop_token stop, std::shared_ptr<const TheaterLibrary> library, bool isHelper) -> void;

        // Leaves out of the wishes the blocks read ahead that do not fit in the budget with what is in memory and what the runs cannot play without. The ones needed
        // soonest stay.
        auto FitBudget(std::vector<WindowWish>& wishes) -> void;

        // return: Whether what the runs need now and at the start of the loop (Plan) fits in the budget, all of it together.
        auto IsLoopFitting(std::span<const std::optional<double>> seconds, PlayDirection direction, double leadSeconds,
            std::span<const std::optional<double>> next) const -> bool;

        // Sets the bytes of a window and of the blocks it takes or drops in the total.
        auto Recount(std::size_t run) -> void;

        // Puts into the window of a run its share of a block another window holds.
        // return: Whether some window held it.
        auto Share(std::size_t run, const RunBlock& block) -> bool;
    };
}