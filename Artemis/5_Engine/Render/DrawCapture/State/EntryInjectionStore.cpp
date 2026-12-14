module Engine.Render.DrawCapture.State;
import :Injection;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::InjectionPass;
}

namespace Engine::Render::DrawCapture::State
{
    auto EntryInjectionStore::SetDrawingGhosts(bool isDrawingGhosts) -> void
    {
        m_IsDrawingGhosts.store(isDrawingGhosts, std::memory_order_release);
    }

    auto EntryInjectionStore::IsDrawingGhosts() const -> bool
    {
        return m_IsDrawingGhosts.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetPass(InjectionPass pass, bool isEnabled) -> void
    {
        const auto bit{ static_cast<std::uint8_t>(pass) };

        if (isEnabled) m_Passes.fetch_or(bit, std::memory_order_relaxed);
        else m_Passes.fetch_and(static_cast<std::uint8_t>(~bit), std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsPassEnabled(InjectionPass pass) const -> bool
    {
        return (m_Passes.load(std::memory_order_relaxed) & static_cast<std::uint8_t>(pass)) != 0;
    }

    auto EntryInjectionStore::SetCulling(bool isCulling) -> void
    {
        m_IsCulling.store(isCulling, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsCulling() const -> bool
    {
        return m_IsCulling.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetSharingPalette(bool isSharingPalette) -> void
    {
        m_IsSharingPalette.store(isSharingPalette, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsSharingPalette() const -> bool
    {
        return m_IsSharingPalette.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetLoggingTimings(bool isLoggingTimings) -> void
    {
        m_IsLoggingTimings.store(isLoggingTimings, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsLoggingTimings() const -> bool
    {
        return m_IsLoggingTimings.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::RequestTemplateReset() -> void
    {
        m_IsTemplateResetRequested.store(true, std::memory_order_release);
    }

    auto EntryInjectionStore::TakeTemplateResetRequest() -> bool
    {
        return m_IsTemplateResetRequested.exchange(false, std::memory_order_acq_rel);
    }

    auto EntryInjectionStore::RequestEntryLog() -> void
    {
        m_IsEntryLogRequested.store(true, std::memory_order_release);
    }

    auto EntryInjectionStore::TakeEntryLogRequest() -> bool
    {
        return m_IsEntryLogRequested.exchange(false, std::memory_order_acq_rel);
    }

    auto EntryInjectionStore::RequestReset() -> void
    {
        m_IsResetRequested.store(true, std::memory_order_release);
    }

    auto EntryInjectionStore::TakeResetRequest() -> bool
    {
        return m_IsResetRequested.exchange(false, std::memory_order_acq_rel);
    }

    auto EntryInjectionStore::PublishStatus(const EntryInjectionStatus& status) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status = status;
    }

    auto EntryInjectionStore::GetStatus() const -> EntryInjectionStatus
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Status;
    }
}