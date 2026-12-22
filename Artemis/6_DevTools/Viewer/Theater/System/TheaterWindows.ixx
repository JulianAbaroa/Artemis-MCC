export module DevTools.Viewer.Theater.System:Windows;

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
        using TheaterLibrary = DevTools::Viewer::Theater::Type::TheaterLibrary;
        using WindowStats = DevTools::Viewer::Theater::Type::WindowStats;
        using TheaterWindowStore = DevTools::Viewer::Theater::State::TheaterWindowStore;

    public:
        // param store: The work of the workers. Others may not use it while the windows do.
        // param workers: How many threads decode blocks (WorkerCount).
        TheaterWindows(TheaterWindowStore& store, std::size_t workers) : m_Store(store), m_Workers(workers) {}
        ~TheaterWindows();

        TheaterWindows(const TheaterWindows&) = delete;
        auto operator=(const TheaterWindows&) -> TheaterWindows& = delete;

        // Starts the windows of a load: one empty window per run and the workers. What was there goes (End).
        auto Begin(std::shared_ptr<const TheaterLibrary> library) -> void;

        // Stops the workers and gives the memory of the windows back on a thread of its own, so the player does not wait for the free of gigabytes. No-op when nothing began.
        auto End() -> void;

        // Works out the blocks each run needs at its seconds (none for a run with no time: not started, or ended) and what it holds: drops the blocks it does not need,
        // asks the store for the ones it lacks. Required ones go first, so a block a run reads ahead comes after what another run cannot play without.
        // param seconds: By run, the seconds of its clock. None: not started or over.
        auto Plan(std::span<const std::optional<double>> seconds, PlayDirection direction) -> void;

        // Puts into the windows what the workers decoded, for at most the budget of time (the rest waits for the next call). What no run needs any more is dropped.
        auto Adopt(std::chrono::microseconds budget) -> void;

        // return: The window of a run, to give InstantAt. Its instants are good until the next Plan, Adopt or End.
        auto Window(std::size_t run) const -> const RunRecording&;

        // return: The bytes the windows take (WindowBytes of each).
        auto Bytes() const -> std::uint64_t;

        auto GetStats() const -> WindowStats;

        // return: Why blocks could not be read since the last call, each message once.
        auto TakeErrors() -> std::vector<std::string>;

    private:
        TheaterWindowStore& m_Store;
        std::size_t m_Workers{ 2 };

        std::shared_ptr<const TheaterLibrary> m_Library{};
        std::uint64_t m_Generation{ 0 };
        std::vector<RunRecording> m_Windows{};
        // The blocks each run needs now, and the bytes of its window.
        std::vector<std::vector<RunBlock>> m_Keep{};
        std::vector<std::uint64_t> m_RunBytes{};
        std::uint64_t m_Bytes{ 0 };
        std::vector<std::string> m_Errors{};
        std::vector<std::jthread> m_Threads{};
        // The retired loads that are still being freed.
        std::vector<std::future<void>> m_Retired{};

        // The loop of a worker: takes a block, reads and decodes it, shares it out to the runs that wait for it and gives it back, until it is asked to stop.
        auto Work(std::stop_token stop, std::shared_ptr<const TheaterLibrary> library) -> void;

        // Sets the bytes of a window in the total.
        auto Recount(std::size_t run) -> void;
    };
}