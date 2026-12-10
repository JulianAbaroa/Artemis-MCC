module Mod.Pose.State;

import std;

namespace Mod::Pose::State
{
    auto PoseQueueStore::TryPush(PoseItem item) -> bool
    {
        {
            const std::lock_guard lock{ m_Mutex };
            if (m_IsClosed) return false;
            if (!item.IsFlush && m_Bytes + item.Bytes > m_MaxBytes) return false;

            m_Bytes += item.Bytes;
            m_Items.push_back(std::move(item));
        }

        m_Condition.notify_one();
        return true;
    }

    auto PoseQueueStore::Pop(std::chrono::milliseconds timeout) -> std::optional<PoseItem>
    {
        std::unique_lock lock{ m_Mutex };
        m_Condition.wait_for(lock, timeout, [this] { return !m_Items.empty() || m_IsClosed; });
        if (m_Items.empty()) return std::nullopt;

        PoseItem item{ std::move(m_Items.front()) };
        m_Items.pop_front();
        m_Bytes -= item.Bytes;
        return item;
    }

    auto PoseQueueStore::Close() -> void
    {
        {
            const std::lock_guard lock{ m_Mutex };
            m_IsClosed = true;
        }

        m_Condition.notify_all();
    }

    auto PoseQueueStore::IsDrained() const -> bool
    {
        const std::lock_guard lock{ m_Mutex };
        return m_IsClosed && m_Items.empty();
    }

    auto PoseQueueStore::GetBytes() const -> std::size_t
    {
        const std::lock_guard lock{ m_Mutex };
        return m_Bytes;
    }
}