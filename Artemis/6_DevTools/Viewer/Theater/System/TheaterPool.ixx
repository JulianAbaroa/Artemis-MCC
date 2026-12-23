export module DevTools.Viewer.Theater.System:Pool;

import std;

export namespace DevTools::Viewer::Theater::System
{
    // Asks Windows not to slow this thread down to save power and, when it is urgent, to run it before the ordinary ones (in a machine with processors to spare).
    // note: The threads that make a frame of ghosts are urgent: one of them left waiting for a processor holds the whole frame, longer than one of the game,
    // and together they work a few milliseconds in each. A failure is ignored: the thread works the same, only later.
    auto PrepareThread(bool isUrgent) -> void;

    // A parallel for over a fixed set of threads, to pose the runs of the theater (TL2). The thread that calls Run is one of them.
    // note: Not reentrant, one caller at a time.
    class TheaterPool
    {
    public:
        // param threads: How many threads work, the caller counted: threads - 1 are started, at the first Run that has more than one chunk.
        explicit TheaterPool(std::size_t threads) : m_Threads(threads) {}
        // Stops and joins the helpers. No Run may be in progress, so no helper is inside a work.
        ~TheaterPool() = default;

        TheaterPool(const TheaterPool&) = delete;
        auto operator=(const TheaterPool&) -> TheaterPool& = delete;

        // Calls work(first, last) over [0, count) in parts of at most chunk, on the threads of the pool.
        // return: Only when no thread is inside work. The first exception of any thread is rethrown, and the parts not started by then are skipped.
        auto Run(std::size_t count, std::size_t chunk, const std::function<void(std::size_t first, std::size_t last)>& work) -> void;

    private:
        std::size_t m_Threads{ 1 };

        // The job: written by the caller and read by the helpers under the mutex.
        std::mutex m_Mutex{};
        std::condition_variable_any m_Wake{};
        std::condition_variable m_Done{};
        const std::function<void(std::size_t first, std::size_t last)>* m_Work{ nullptr };
        std::size_t m_Count{ 0 };
        std::size_t m_Chunk{ 1 };
        std::uint64_t m_Job{ 0 };
        // A helper may enter the job only while it is open.
        bool m_IsOpen{ false };
        std::size_t m_Inside{ 0 };
        std::exception_ptr m_Error{};

        // The next part to take, and whether some part failed.
        std::atomic<std::size_t> m_Next{ 0 };
        std::atomic<bool> m_IsBroken{ false };

        // Last member: they are joined before anything they use goes.
        std::vector<std::jthread> m_Helpers{};

        // The loop of a helper: waits for an open job it did not work in yet, works in it and leaves, until it is asked to stop.
        auto Help(std::stop_token stop) -> void;

        // Takes parts of the job until none is left or one failed. Keeps the first exception.
        auto Share(const std::function<void(std::size_t first, std::size_t last)>& work, std::size_t count, std::size_t chunk) -> void;
    };
}