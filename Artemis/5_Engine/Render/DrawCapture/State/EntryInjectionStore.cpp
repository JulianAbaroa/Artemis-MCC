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
    using Engine::Render::DrawCapture::Type::GhostBoxDrawn;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;

    using Engine::Render::DrawCapture::Type::k_GhostLodMaxPixels;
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

    auto EntryInjectionStore::SetInstancing(bool isInstancing) -> void
    {
        m_IsInstancing.store(isInstancing, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsInstancing() const -> bool
    {
        return m_IsInstancing.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetOneBoneSkinning(bool isOneBoneSkinning) -> void
    {
        m_IsOneBoneSkinning.store(isOneBoneSkinning, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsOneBoneSkinning() const -> bool
    {
        return m_IsOneBoneSkinning.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetSkippingUnseenGhosts(bool isSkippingUnseenGhosts) -> void
    {
        m_IsSkippingUnseenGhosts.store(isSkippingUnseenGhosts, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsSkippingUnseenGhosts() const -> bool
    {
        return m_IsSkippingUnseenGhosts.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetOccludingGhosts(bool isOccludingGhosts) -> void
    {
        m_IsOccludingGhosts.store(isOccludingGhosts, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsOccludingGhosts() const -> bool
    {
        return m_IsOccludingGhosts.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetCullingGhostParts(bool isCullingGhostParts) -> void
    {
        m_IsCullingGhostParts.store(isCullingGhostParts, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsCullingGhostParts() const -> bool
    {
        return m_IsCullingGhostParts.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetCopyingGhostPalettes(bool isCopyingGhostPalettes) -> void
    {
        m_IsCopyingGhostPalettes.store(isCopyingGhostPalettes, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsCopyingGhostPalettes() const -> bool
    {
        return m_IsCopyingGhostPalettes.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetSkinningGhostPalettes(bool isSkinningGhostPalettes) -> void
    {
        m_IsSkinningGhostPalettes.store(isSkinningGhostPalettes, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::IsSkinningGhostPalettes() const -> bool
    {
        return m_IsSkinningGhostPalettes.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetInstanceCellSize(float size) -> void
    {
        m_InstanceCellSize.store(std::isfinite(size) ? std::clamp(size, 0.0f, k_MaxInstanceCellSize) : k_InstanceCellSize, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetInstanceCellSize() const -> float
    {
        return m_InstanceCellSize.load(std::memory_order_relaxed);
    }

    auto EntryInjectionStore::SetGhostLodMaxPixels(float pixels) -> void
    {
        m_LodMaxPixels.store(std::isfinite(pixels) ? std::clamp(pixels, 0.0f, k_GhostLodMaxPixels) : GhostLodLimits{}.MaxPixels, std::memory_order_relaxed);
    }

    auto EntryInjectionStore::GetGhostLodLimits() const -> GhostLodLimits
    {
        return GhostLodLimits{ .MaxPixels = m_LodMaxPixels.load(std::memory_order_relaxed) };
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

    auto EntryInjectionStore::SetShowingPartBoxes(bool isShowing) -> void
    {
        m_IsShowingPartBoxes.store(isShowing, std::memory_order_release);
        if (!isShowing) this->PublishPartBoxes({});
    }

    auto EntryInjectionStore::IsShowingPartBoxes() const -> bool
    {
        return m_IsShowingPartBoxes.load(std::memory_order_acquire);
    }

    auto EntryInjectionStore::PublishPartBoxes(std::vector<GhostBoxDrawn> boxes) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_PartBoxes = std::move(boxes);
    }

    auto EntryInjectionStore::GetPartBoxes() const -> std::vector<GhostBoxDrawn>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_PartBoxes;
    }

    auto EntryInjectionStore::RequestVertexDump() -> void
    {
        m_IsVertexDumpRequested.store(true, std::memory_order_release);
    }

    auto EntryInjectionStore::TakeVertexDumpRequest() -> bool
    {
        return m_IsVertexDumpRequested.exchange(false, std::memory_order_acq_rel);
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