module Engine.Base.Puppet.State;
import :Request;

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Engine::Base::Puppet::Type::PuppetWritePoint;
    using Engine::Base::Puppet::Type::RenderSlotMode;
    using Engine::Base::Puppet::Type::k_OffsetDefault;
    using Engine::Base::Puppet::Type::k_OffsetMax;
    using Engine::Base::Puppet::Type::k_OffsetMin;
}

namespace Engine::Base::Puppet::State
{
    auto PuppetRequestStore::AddSpawns(std::uint32_t count) -> void
    {
        m_PendingSpawns.fetch_add(count, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::TakeSpawns() -> std::uint32_t
    {
        return m_PendingSpawns.exchange(0, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::RequestSpawnUntilFail() -> void
    {
        m_IsSpawnUntilFailPending.store(true, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::TakeSpawnUntilFail() -> bool
    {
        return m_IsSpawnUntilFailPending.exchange(false, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::RequestDeleteAll() -> void
    {
        m_IsDeleteAllPending.store(true, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::TakeDeleteAll() -> bool
    {
        return m_IsDeleteAllPending.exchange(false, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetOffset(float offset) -> void
    {
        m_Offset.store(std::isfinite(offset) ? std::clamp(offset, k_OffsetMin, k_OffsetMax) : k_OffsetDefault, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::GetOffset() const -> float
    {
        return m_Offset.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetPhysicsOff(bool isOff) -> void
    {
        m_IsPhysicsOff.store(isOff, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::IsPhysicsOff() const -> bool
    {
        return m_IsPhysicsOff.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetMatrixWrite(bool isOn) -> void
    {
        m_IsMatrixWrite.store(isOn, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::IsMatrixWrite() const -> bool
    {
        return m_IsMatrixWrite.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetRenderSlotMode(RenderSlotMode mode) -> void
    {
        m_RenderSlotMode.store(mode, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::GetRenderSlotMode() const -> RenderSlotMode
    {
        return m_RenderSlotMode.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetNoWeapon(bool isOn) -> void
    {
        m_IsNoWeapon.store(isOn, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::IsNoWeapon() const -> bool
    {
        return m_IsNoWeapon.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetCopyAppearance(bool isOn) -> void
    {
        m_IsCopyAppearance.store(isOn, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::IsCopyAppearance() const -> bool
    {
        return m_IsCopyAppearance.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetWritePoint(PuppetWritePoint point) -> void
    {
        m_WritePoint.store(point, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::GetWritePoint() const -> PuppetWritePoint
    {
        return m_WritePoint.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetFreezeUpdate(bool isOn) -> void
    {
        m_IsFreezeUpdate.store(isOn, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::IsFreezeUpdate() const -> bool
    {
        return m_IsFreezeUpdate.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetSourceBiped(std::uint32_t bipedHandle) -> void
    {
        m_SourceBiped.store(bipedHandle, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::GetSourceBiped() const -> std::uint32_t
    {
        return m_SourceBiped.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::Cleanup() -> void
    {
        m_PendingSpawns.store(0, std::memory_order_relaxed);
        m_IsDeleteAllPending.store(false, std::memory_order_relaxed);
        m_IsSpawnUntilFailPending.store(false, std::memory_order_relaxed);
        m_SourceBiped.store(k_NoHandle, std::memory_order_relaxed);
    }
}