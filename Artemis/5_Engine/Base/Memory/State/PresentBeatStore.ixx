export module Engine.Base.Memory.State:PresentBeat;

import std;

export namespace Engine::Base::Memory::State
{
    // Counts the frames of Present that are not of a resize or a shutdown, so a request that is not repeated can be told apart: a slow Present (no new frame)
    // or a Viewer that stopped asking (frames without a request). It counts the frames of the game too, so an MCC that stands still can be told from a pause (BOT5).
    // note: Written by the thread of Present and by the one of the game, each its own part, and read by any thread. Lock free and without allocations.
    class PresentBeatStore
    {
    public:
        PresentBeatStore() = default;
        ~PresentBeatStore() = default;

        PresentBeatStore(const PresentBeatStore&) = delete;
        auto operator=(const PresentBeatStore&) -> PresentBeatStore& = delete;

        // Begins a frame.
        // param threadId: The thread of Present.
        // note: Called before the frame handlers, and not for a Present of a resize or a shutdown, so that one is not a silent Viewer.
        auto Beat(std::uint32_t threadId) -> void;

        // return: The number of the frame in progress, 0 before the first one.
        auto GetFrame() const -> std::uint64_t;

        // return: The thread of the last frame, 0 before the first one.
        auto GetThread() const -> std::uint32_t;

        // Counts a frame of the game, also one without ticks.
        // param threadId: The thread of the game.
        auto BeatGame(std::uint32_t threadId) -> void;

        // return: How many frames the game made, and the thread of the last one. 0 before the first one.
        auto GetGameFrame() const -> std::uint64_t;
        auto GetGameThread() const -> std::uint32_t;

    private:
        std::atomic<std::uint64_t> m_Frame{ 0 };
        std::atomic<std::uint32_t> m_Thread{ 0 };
        std::atomic<std::uint64_t> m_GameFrame{ 0 };
        std::atomic<std::uint32_t> m_GameThread{ 0 };
    };
}