export module DevTools.Viewer.Theater.System:Bin;

import Blam.Layout.Pose.Type;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // Where the decoded blocks of poses go when nobody holds them any more (TL2 start): a thread of its own frees them, so the one that lets the last share go (the
    // player, at a seek hundreds of them) does not. It counts the bytes of every block alive, those waiting to be freed too.
    // note: Thread-safe. A block may outlive the bin: then whoever lets it go frees it.
    class TheaterBin
    {
    private:
        using PoseBlock = Blam::Layout::Pose::Type::PoseBlock;

    public:
        TheaterBin();
        // Frees what waits and joins the thread.
        ~TheaterBin() = default;

        TheaterBin(const TheaterBin&) = delete;
        auto operator=(const TheaterBin&) -> TheaterBin& = delete;

        // return: The block, to share. The last share to go leaves it in the bin.
        auto Hold(PoseBlock&& poses) -> std::shared_ptr<const PoseBlock>;

        // Lets these shares go on the thread of the bin.
        auto Leave(std::vector<std::shared_ptr<const void>> shares) -> void;

        // return: The bytes of the blocks alive: held by someone or waiting to be freed.
        auto Bytes() const -> std::uint64_t;

        // Waits while the blocks alive and these bytes more are over the budget and something waits to be freed. It ends always: the bin frees without waiting for anyone.
        // param budget: 0 is no limit.
        auto WaitForRoom(std::stop_token stop, std::uint64_t bytes, std::uint64_t budget) -> void;

    private:
        // A block with its place in the list of the bin, so letting it go asks for no memory.
        struct Held
        {
            PoseBlock Poses{};
            std::uint64_t Bytes{ 0 };
            Held* Next{ nullptr };
        };

        // What the bin, its thread and every block share, so the thread may let the last share of a block go.
        struct State
        {
            std::atomic<std::uint64_t> Bytes{ 0 };
            std::mutex Mutex{};
            std::condition_variable_any Wake{};
            std::condition_variable_any Freed{};
            // The blocks and the shares to free, and how many are not freed yet (the ones being freed count).
            Held* First{ nullptr };
            std::vector<std::shared_ptr<const void>> Shares{};
            std::size_t Waiting{ 0 };
            // The thread takes what is left. Once it ended, whoever lets a block go frees it.
            bool IsOpen{ true };
        };

        std::shared_ptr<State> m_State{ std::make_shared<State>() };
        // Last member: it is joined before anything it uses goes.
        std::jthread m_Thread{};

        // Leaves a block to be freed. It never fails.
        static auto Drop(State& state, Held* held) noexcept -> void;

        static auto Free(State& state, Held* held) -> void;

        // The loop of the thread: frees what is left in the bin. Asked to stop, it frees what waits first.
        static auto Empty(State& state, std::stop_token stop) -> void;
    };
}