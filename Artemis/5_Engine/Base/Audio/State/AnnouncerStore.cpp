module Engine.Base.Audio.State;
import :Announcer;

import Engine.Base.Audio.Type;
import std;

namespace
{
    using Engine::Base::Audio::Type::k_AnnouncerDefaultGain;

    auto ClampGain(float gain) -> float
    {
        if (!std::isfinite(gain)) return k_AnnouncerDefaultGain;
        return std::clamp(gain, 0.0f, 1.0f);
    }
}

namespace Engine::Base::Audio::State
{
    auto AnnouncerStore::SetViewerGain(float gain) -> void
    {
        m_ViewerGain.store(ClampGain(gain), std::memory_order_relaxed);
    }

    auto AnnouncerStore::GetViewerGain() const -> float
    {
        return m_ViewerGain.load(std::memory_order_relaxed);
    }

    auto AnnouncerStore::SetBenchGain(float gain) -> void
    {
        m_BenchGain.store(ClampGain(gain), std::memory_order_relaxed);
        m_IsBenchSet.store(true, std::memory_order_release);
    }

    auto AnnouncerStore::ClearBenchGain() -> void
    {
        m_IsBenchSet.store(false, std::memory_order_release);
    }

    auto AnnouncerStore::IsBenchGainSet() const -> bool
    {
        return m_IsBenchSet.load(std::memory_order_acquire);
    }

    auto AnnouncerStore::GetRequestedGain() const -> float
    {
        if (this->IsBenchGainSet()) return m_BenchGain.load(std::memory_order_relaxed);
        return this->GetViewerGain();
    }

    auto AnnouncerStore::CountCall() -> void
    {
        m_CallCount.fetch_add(1, std::memory_order_relaxed);
    }

    auto AnnouncerStore::CountReset() -> void
    {
        m_ResetCount.fetch_add(1, std::memory_order_relaxed);
    }

    auto AnnouncerStore::GetCallCount() const -> std::uint32_t
    {
        return m_CallCount.load(std::memory_order_relaxed);
    }

    auto AnnouncerStore::GetResetCount() const -> std::uint32_t
    {
        return m_ResetCount.load(std::memory_order_relaxed);
    }

    auto AnnouncerStore::ResetCounts() -> void
    {
        m_CallCount.store(0, std::memory_order_relaxed);
        m_ResetCount.store(0, std::memory_order_relaxed);
    }
}