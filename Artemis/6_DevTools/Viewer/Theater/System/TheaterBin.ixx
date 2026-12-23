export module DevTools.Viewer.Theater.System:Bin;

import Blam.Layout.Pose.Type;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // Where the decoded blocks of poses go when nobody holds them any more (TL2 start): a thread of its own frees them, so the one that lets the last share go (the
    // player, at a seek hundreds of them) does not. It counts the bytes of every block alive, those waiting to be freed too.
    // note: Thread-safe. A block may outlive whoever made it: each holds the bin until it is let go.
    class TheaterBin
    {
    private:
        using PoseBlock = Blam::Layout::Pose::Type::PoseBlock;

    public:
        TheaterBin();
        // Frees what waits and joins the thread. Never on that thread: nothing it frees holds the bin.
        ~TheaterBin() = default;

        TheaterBin(const TheaterBin&) = delete;
        auto operator=(const TheaterBin&) -> TheaterBin& = delete;

        // return: The block, to share. The last share to go leaves it in the bin.
        static auto Hold(const std::shared_ptr<TheaterBin>& bin, PoseBlock&& poses) -> std::shared_ptr<const PoseBlock>;

        // return: The bytes of the blocks alive: held by someone or waiting to be freed.
        auto Bytes() const -> std::uint64_t;

        // Waits while the blocks alive and these bytes more are over the budget and some of them wait to be freed. It ends always: the bin frees without waiting for anyone.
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

        std::atomic<std::uint64_t> m_Bytes{ 0 };
        std::mutex m_Mutex{};
        std::condition_variable_any m_Wake{};
        std::condition_variable_any m_Freed{};
        // The blocks to free, and how many are not freed yet (the one being freed counts).
        Held* m_First{ nullptr };
        std::size_t m_Waiting{ 0 };
        // Last member: it is joined before anything it uses goes.
        std::jthread m_Thread{};

        // Leaves a block to be freed. It never fails.
        auto Drop(Held* held) noexcept -> void;

        // The loop of the thread: frees what is dropped. Asked to stop, it frees what is left first.
        auto Empty(std::stop_token stop) -> void;
    };
}