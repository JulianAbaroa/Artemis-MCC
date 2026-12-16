module Engine.Render.DrawCapture.State;
import :Injection;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Pose.Type;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PosePart;
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::FarPartLimits;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;
    using Engine::Render::DrawCapture::Type::InjectionPass;

    using Engine::Render::DrawCapture::Type::k_InstanceCellSize;
    using Engine::Render::DrawCapture::Type::k_MaxInstanceCellSize;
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

    auto EntryInjectionStore::SetDroppingFarParts(bool isDroppingFarParts) -> void
    {
        m_IsDroppingFarParts.store(isDroppingFarParts, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsDroppingFarParts() const -> bool
    {
        return m_IsDroppingFarParts.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetFarPartLimit(PosePart part, float distance) -> void
    {
        switch (part)
        {
        case PosePart::OtherChild: m_OtherChildLimit.store(distance, std::memory_order_relaxed); break;
        case PosePart::ArmorAbility: m_ArmorAbilityLimit.store(distance, std::memory_order_relaxed); break;
        case PosePart::UnequippedWeapon: m_UnequippedWeaponLimit.store(distance, std::memory_order_relaxed); break;
        case PosePart::EquippedWeapon: m_EquippedWeaponLimit.store(distance, std::memory_order_relaxed); break;
        case PosePart::Unknown: break;
        }
    }

    auto EntryInjectionStore::GetFarPartLimits() const -> FarPartLimits
    {
        return FarPartLimits{ .OtherChild = m_OtherChildLimit.load(std::memory_order_relaxed), .ArmorAbility = m_ArmorAbilityLimit.load(std::memory_order_relaxed),
            .UnequippedWeapon = m_UnequippedWeaponLimit.load(std::memory_order_relaxed), .EquippedWeapon = m_EquippedWeaponLimit.load(std::memory_order_relaxed) };
    }

    auto EntryInjectionStore::SetHalvingFarGhosts(bool isHalvingFarGhosts) -> void
    {
        m_IsHalvingFarGhosts.store(isHalvingFarGhosts, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsHalvingFarGhosts() const -> bool
    {
        return m_IsHalvingFarGhosts.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetHalfRateDistance(float distance) -> void
    {
        m_HalfRateDistance.store(distance, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetHalfRateDistance() const -> float
    {
        return m_HalfRateDistance.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetUsingGhostLod(bool isUsingGhostLod) -> void
    {
        m_IsUsingGhostLod.store(isUsingGhostLod, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsUsingGhostLod() const -> bool
    {
        return m_IsUsingGhostLod.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetDrawingOneTriangle(bool isDrawingOneTriangle) -> void
    {
        m_IsDrawingOneTriangle.store(isDrawingOneTriangle, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsDrawingOneTriangle() const -> bool
    {
        return m_IsDrawingOneTriangle.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetInstancing(bool isInstancing) -> void
    {
        m_IsInstancing.store(isInstancing, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsInstancing() const -> bool
    {
        return m_IsInstancing.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetInstanceCellSize(float size) -> void
    {
        m_InstanceCellSize.store(std::isfinite(size) ? std::clamp(size, 0.0f, k_MaxInstanceCellSize) : k_InstanceCellSize, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetInstanceCellSize() const -> float
    {
        return m_InstanceCellSize.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetGhostLodLimit(std::size_t level, float distance) -> void
    {
        switch (level)
        {
        case 0:
            m_LodHalfLimit.store(distance, std::memory_order_relaxed);
            break;
        case 1:
            m_LodFifthLimit.store(distance, std::memory_order_relaxed);
            break;
        case 2:
            m_LodTwelfthLimit.store(distance, std::memory_order_relaxed);
            break;
        default:
            break;
        }
    }

    auto EntryInjectionStore::GetGhostLodLimits() const -> GhostLodLimits
    {
        return GhostLodLimits{ .Half = m_LodHalfLimit.load(std::memory_order_relaxed), .Fifth = m_LodFifthLimit.load(std::memory_order_relaxed),
            .Twelfth = m_LodTwelfthLimit.load(std::memory_order_relaxed) };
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