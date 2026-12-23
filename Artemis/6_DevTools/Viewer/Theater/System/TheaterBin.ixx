export module DevTools.Viewer.Theater.System:Bin;

import Blam.Layout.Pose.Type;
import DevTools.Viewer.Theater.Type;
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
        using HeldPoses = DevTools::Viewer::Theater::Type::HeldPoses;
        using BinState = DevTools::Viewer::Theater::Type::BinState;

    public:
        TheaterBin() = default;
        // Frees what waits and joins the thread.
        ~TheaterBin() = default;

        TheaterBin(const TheaterBin&) = delete;
        auto operator=(const TheaterBin&) -> TheaterBin& = delete;

        // Starts the thread, once. Before, whoever lets a block go frees it.
        auto Start() -> void;

        // return: The block, to share. The last share to go leaves it in the bin.
        auto Hold(PoseBlock&& poses) -> std::shared_ptr<const PoseBlock>;

        // Lets these shares go on the thread of the bin.
        // param bytes: What they take themselves, without the blocks they hold.
        auto Leave(std::vector<std::shared_ptr<const void>> shares, std::uint64_t bytes = 0) -> void;

        // Says that some thread is about to let blocks go: until what it returns goes, they count as waiting to be freed.
        auto Expect() -> std::shared_ptr<const void>;

        // return: Whether something waits to be freed.
        auto IsBusy() const -> bool;

        // return: The bytes of the blocks alive, held by someone or waiting to be freed, and of the shares left here.
        auto Bytes() const -> std::uint64_t;

        // Waits while the blocks alive and these bytes more are over the budget and something waits to be freed. It ends always: the bin frees without waiting for anyone.
        // param budget: 0 is no limit.
        auto WaitForRoom(std::stop_token stop, std::uint64_t bytes, std::uint64_t budget) -> void;

    private:
        std::shared_ptr<BinState> m_State{ std::make_shared<BinState>() };
        // Last member: it is joined before anything it uses goes.
        std::jthread m_Thread{};

        // Leaves a block to be freed. It never fails.
        static auto Drop(BinState& state, HeldPoses* held) noexcept -> void;

        static auto Free(BinState& state, HeldPoses* held) -> void;

        // Takes from what waits, and wakes up who waits for room.
        static auto Count(BinState& state, std::size_t freed) -> void;

        // The loop of the thread: frees what is left in the bin. Asked to stop, it frees what waits first.
        static auto Empty(BinState& state, std::stop_token stop) -> void;
    };
}