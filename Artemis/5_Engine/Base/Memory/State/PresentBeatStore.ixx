export module Engine.Base.Memory.State:PresentBeat;

import std;

export namespace Engine::Base::Memory::State
{
    // Counts the frames of Present that are not of a resize or a shutdown, so a request that is not repeated can be told apart: a slow Present (no new frame)
    // or a Viewer that stopped asking (frames without a request).
    // note: Written by the thread of Present, read by any thread. Lock free and without allocations.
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

    private:
        std::atomic<std::uint64_t> m_Frame{ 0 };
        std::atomic<std::uint32_t> m_Thread{ 0 };
    };
}