export module Mod.Pose.State;

import Mod.Pose.Type;
import std;

export namespace Mod::Pose::State
{
    // The frames the AI thread quantized and the writer thread has not written yet, bounded in bytes.
    // note: One producer (the AI thread) and one consumer (the writer thread). The producer never waits: a frame that does not fit is refused.
    class PoseQueueStore
    {
    private:
        using PoseItem = Mod::Pose::Type::PoseItem;

    public:
        explicit PoseQueueStore(std::size_t maxBytes) : m_MaxBytes(maxBytes) {}
        ~PoseQueueStore() = default;

        PoseQueueStore(const PoseQueueStore&) = delete;
        auto operator=(const PoseQueueStore&) -> PoseQueueStore& = delete;

        // return: False when the frame does not fit in the bytes of the queue, or the queue is closed. A flush order always fits.
        auto TryPush(PoseItem item) -> bool;

        // return: The oldest item, waiting up to the timeout for one, or nothing (timeout, or the queue is closed and empty).
        auto Pop(std::chrono::milliseconds timeout) -> std::optional<PoseItem>;

        // Refuses new items. The ones already in are still popped.
        auto Close() -> void;

        // return: Whether the queue is closed and has nothing left.
        auto IsDrained() const -> bool;

        // return: Estimated bytes of the items in the queue.
        auto GetBytes() const -> std::size_t;

    private:
        std::size_t m_MaxBytes{};
        mutable std::mutex m_Mutex{};
        std::condition_variable m_Condition{};
        std::deque<PoseItem> m_Items{};
        std::size_t m_Bytes{};
        bool m_IsClosed{ false };
    };
}