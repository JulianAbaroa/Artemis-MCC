module Engine.Base.Memory.State;
import :PresentBeat;

import std;

namespace Engine::Base::Memory::State
{
    auto PresentBeatStore::Beat(std::uint32_t threadId) -> void
    {
        m_Thread.store(threadId, std::memory_order_relaxed);
        m_Frame.fetch_add(1, std::memory_order_release);
    }

    auto PresentBeatStore::GetFrame() const -> std::uint64_t
    {
        return m_Frame.load(std::memory_order_acquire);
    }

    auto PresentBeatStore::GetThread() const -> std::uint32_t
    {
        return m_Thread.load(std::memory_order_relaxed);
    }

    auto PresentBeatStore::BeatGame(std::uint32_t threadId) -> void
    {
        m_GameThread.store(threadId, std::memory_order_relaxed);
        m_GameFrame.fetch_add(1, std::memory_order_release);
    }

    auto PresentBeatStore::GetGameFrame() const -> std::uint64_t
    {
        return m_GameFrame.load(std::memory_order_acquire);
    }

    auto PresentBeatStore::GetGameThread() const -> std::uint32_t
    {
        return m_GameThread.load(std::memory_order_relaxed);
    }
}