module;

#include <d3d11.h>
#include <wrl/client.h>

module Engine.Render.State;
import :OverlayProbeStore;
import std;

namespace
{
    using Engine::Render::Type::ProbeDescriptions;
    using Engine::Render::Type::ProbeFrameNotes;
    using Engine::Render::Type::ProbePhase;
    using Engine::Render::Type::ProbeTextures;

    using Engine::Render::Type::k_ProbePassCount;
}

namespace Engine::Render::State
{
    auto OverlayProbeStore::Request() -> void
    {
        ProbePhase expected{ ProbePhase::Idle };
        m_Phase.compare_exchange_strong(expected, ProbePhase::Requested, std::memory_order_acq_rel);
    }

    auto OverlayProbeStore::IsPending() const -> bool
    {
        return m_Phase.load(std::memory_order_acquire) != ProbePhase::Idle;
    }

    auto OverlayProbeStore::GetPhase() const -> ProbePhase
    {
        return m_Phase.load(std::memory_order_acquire);
    }

    auto OverlayProbeStore::SetPhase(ProbePhase phase) -> void
    {
        m_Phase.store(phase, std::memory_order_release);
    }

    auto OverlayProbeStore::SetHooksInstalled(std::uint32_t count) -> void
    {
        m_HooksInstalled.store(count, std::memory_order_relaxed);
    }

    auto OverlayProbeStore::GetHooksInstalled() const -> std::uint32_t
    {
        return m_HooksInstalled.load(std::memory_order_relaxed);
    }

    auto OverlayProbeStore::SetContextText(std::string text) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_TextMutex };
        m_ContextText = std::move(text);
    }

    auto OverlayProbeStore::GetContextText() const -> std::string
    {
        const std::lock_guard<std::mutex> lock{ m_TextMutex };
        return m_ContextText;
    }

    auto OverlayProbeStore::IsSceneTaken() const -> bool
    {
        return m_IsSceneTaken.load(std::memory_order_acquire);
    }

    auto OverlayProbeStore::MarkSceneTaken() -> void
    {
        m_IsSceneTaken.store(true, std::memory_order_release);
    }

    auto OverlayProbeStore::CountCall(std::size_t pass) -> std::uint32_t
    {
        if (pass >= k_ProbePassCount) return 0;

        return m_Calls[pass].fetch_add(1, std::memory_order_relaxed);
    }

    auto OverlayProbeStore::GetCalls(std::size_t pass) const -> std::uint32_t
    {
        return pass < k_ProbePassCount ? m_Calls[pass].load(std::memory_order_relaxed) : 0;
    }

    auto OverlayProbeStore::TakePoint(std::size_t pass) -> bool
    {
        if (pass >= k_ProbePassCount) return false;

        bool expected{ false };
        return m_IsTaken[pass].compare_exchange_strong(expected, true, std::memory_order_acq_rel);
    }

    auto OverlayProbeStore::ResetFrame() -> void
    {
        m_IsSceneTaken.store(false, std::memory_order_release);

        for (std::size_t i{ 0 }; i < k_ProbePassCount; ++i)
        {
            m_Calls[i].store(0, std::memory_order_relaxed);
            m_IsTaken[i].store(false, std::memory_order_relaxed);
        }

        m_Notes = {};
    }

    auto OverlayProbeStore::Release() -> void
    {
        m_Textures = {};
        m_Descriptions = {};
        m_Notes = {};
    }

    auto OverlayProbeStore::GetDescriptions() -> ProbeDescriptions&
    {
        return m_Descriptions;
    }

    auto OverlayProbeStore::GetTextures() -> ProbeTextures&
    {
        return m_Textures;
    }

    auto OverlayProbeStore::GetNotes() -> ProbeFrameNotes&
    {
        return m_Notes;
    }
}