module Engine.Render.DrawCapture.State;
import :Ghost;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostFrame;

    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
}

namespace Engine::Render::DrawCapture::State
{
    auto GhostFrameStore::SetActive(bool isActive) -> void
    {
        m_IsActive.store(isActive, std::memory_order_release);
    }

    auto GhostFrameStore::IsActive() const -> bool
    {
        return m_IsActive.load(std::memory_order_acquire);
    }

    auto GhostFrameStore::SetDrawnByEntries(bool isDrawnByEntries) -> void
    {
        m_IsDrawnByEntries.store(isDrawnByEntries, std::memory_order_release);
    }

    auto GhostFrameStore::IsDrawnByEntries() const -> bool
    {
        return m_IsDrawnByEntries.load(std::memory_order_acquire);
    }

    auto GhostFrameStore::Publish(GhostFrame frame) -> void
    {
        if (frame.Ghosts.size() > k_MaxGhosts) frame.Ghosts.resize(k_MaxGhosts);

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        frame.Version = m_NextVersion++;
        m_Frame = std::move(frame);
    }

    auto GhostFrameStore::CopyIfNewer(std::uint64_t seen, GhostFrame& output) const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (m_Frame.Version == seen) return false;

        output = m_Frame;
        return true;
    }

    auto GhostFrameStore::Clear() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Frame = GhostFrame{ .Version = m_NextVersion++ };
    }
}