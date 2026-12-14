module Engine.Render.DrawCapture.State;
import :Injection;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::InjectionPass;
    using Engine::Render::DrawCapture::Type::InjectionSlot;
    using Engine::Render::DrawCapture::Type::InjectionSource;

    using Engine::Render::DrawCapture::Type::k_MaxInjectedEntries;
}

namespace Engine::Render::DrawCapture::State
{
    auto EntryInjectionStore::SetInjecting(bool isInjecting) -> void
    {
        m_IsInjecting.store(isInjecting, std::memory_order_release);
    }

    auto EntryInjectionStore::IsInjecting() const -> bool
    {
        return m_IsInjecting.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetCount(std::uint32_t count) -> void
    {
        m_Count.store(std::clamp(count, 1u, k_MaxInjectedEntries), std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetCount() const -> std::uint32_t
    {
        return m_Count.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetSpacing(float spacing) -> void
    {
        m_Spacing.store(spacing, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetSpacing() const -> float
    {
        return m_Spacing.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetSlot(InjectionSlot slot) -> void
    {
        m_Slot.store(slot, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetSlot() const -> InjectionSlot
    {
        return m_Slot.load(std::memory_order_relaxed);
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

    auto EntryInjectionStore::SetSourceIndex(std::int32_t index) -> void
    {
        m_SourceIndex.store(index, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetSourceIndex() const -> std::int32_t
    {
        return m_SourceIndex.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetGroupRadius(float radius) -> void
    {
        m_GroupRadius.store((std::max)(radius, 0.0f), std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetGroupRadius() const -> float
    {
        return m_GroupRadius.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetCulling(bool isCulling) -> void
    {
        m_IsCulling.store(isCulling, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsCulling() const -> bool
    {
        return m_IsCulling.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetHolding(bool isHolding) -> void
    {
        m_IsHolding.store(isHolding, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsHolding() const -> bool
    {
        return m_IsHolding.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetSource(InjectionSource source) -> void
    {
        m_Source.store(source, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetSource() const -> InjectionSource
    {
        return m_Source.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::RequestTemplateReset() -> void
    {
        m_IsTemplateResetRequested.store(true, std::memory_order_release);
    }

    auto EntryInjectionStore::TakeTemplateResetRequest() -> bool
    {
        return m_IsTemplateResetRequested.exchange(false, std::memory_order_acq_rel);
    }

    auto EntryInjectionStore::SetFakeObjectTest(bool isOn) -> void
    {
        m_IsFakeObjectTest.store(isOn, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsFakeObjectTest() const -> bool
    {
        return m_IsFakeObjectTest.load(std::memory_order_relaxed);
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