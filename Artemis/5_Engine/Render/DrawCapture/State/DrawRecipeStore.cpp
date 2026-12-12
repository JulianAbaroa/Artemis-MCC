module Engine.Render.DrawCapture.State;
import :Recipe;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::GhostPlacement;
    using Engine::Render::DrawCapture::Type::MakeDrawSwitchKey;
    using Engine::Render::DrawCapture::Type::RecipeSwitches;

    using Engine::Render::DrawCapture::Type::k_MaxClones;
}

namespace Engine::Render::DrawCapture::State
{
    auto DrawRecipeStore::SetEmitting(bool isEmitting) -> void
    {
        m_IsEmitting.store(isEmitting, std::memory_order_release);
    }

    auto DrawRecipeStore::IsEmitting() const -> bool
    {
        return m_IsEmitting.load(std::memory_order_relaxed);
    }

    auto DrawRecipeStore::SetHideTarget(bool isHidden) -> void
    {
        m_IsHideTarget.store(isHidden, std::memory_order_release);
    }

    auto DrawRecipeStore::IsHideTarget() const -> bool
    {
        return m_IsHideTarget.load(std::memory_order_relaxed);
    }

    auto DrawRecipeStore::SetCount(std::uint32_t count) -> void
    {
        m_Count.store(std::clamp<std::uint32_t>(count, 1, k_MaxClones), std::memory_order_relaxed);
    }

    auto DrawRecipeStore::GetCount() const -> std::uint32_t
    {
        return m_Count.load(std::memory_order_relaxed);
    }

    auto DrawRecipeStore::SetOffset(const Vec3& offset) -> void
    {
        m_OffsetX.store(offset.X, std::memory_order_relaxed);
        m_OffsetY.store(offset.Y, std::memory_order_relaxed);
        m_OffsetZ.store(offset.Z, std::memory_order_relaxed);
    }

    auto DrawRecipeStore::GetOffset() const -> Vec3
    {
        return Vec3{ .X = m_OffsetX.load(std::memory_order_relaxed), .Y = m_OffsetY.load(std::memory_order_relaxed), .Z = m_OffsetZ.load(std::memory_order_relaxed) };
    }

    auto DrawRecipeStore::SetPlacement(GhostPlacement placement) -> void
    {
        m_Placement.store(placement, std::memory_order_release);
    }

    auto DrawRecipeStore::GetPlacement() const -> GhostPlacement
    {
        return m_Placement.load(std::memory_order_relaxed);
    }

    auto DrawRecipeStore::RequestShaderDump() -> void
    {
        m_IsShaderDumpRequested.store(true, std::memory_order_release);
    }

    auto DrawRecipeStore::TakeShaderDumpRequest() -> bool
    {
        return m_IsShaderDumpRequested.exchange(false, std::memory_order_acq_rel);
    }

    auto DrawRecipeStore::SetMissingHooks(std::uint32_t mask) -> void
    {
        m_MissingHooks.store(mask, std::memory_order_release);
    }

    auto DrawRecipeStore::GetMissingHooks() const -> std::uint32_t
    {
        return m_MissingHooks.load(std::memory_order_acquire);
    }

    auto DrawRecipeStore::SetShapeEnabled(std::uint32_t shape, bool isEnabled) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (isEnabled) m_Switches.ShapesOff.erase(shape);
        else m_Switches.ShapesOff.insert(shape);
        m_SwitchVersion.fetch_add(1, std::memory_order_release);
    }

    auto DrawRecipeStore::SetDrawEnabled(std::uint32_t shape, std::uint32_t draw, bool isEnabled) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (isEnabled) m_Switches.DrawsOff.erase(MakeDrawSwitchKey(shape, draw));
        else m_Switches.DrawsOff.insert(MakeDrawSwitchKey(shape, draw));
        m_SwitchVersion.fetch_add(1, std::memory_order_release);
    }

    auto DrawRecipeStore::SetDrawOldPath(std::uint32_t shape, std::uint32_t draw, bool isOldPath) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (isOldPath) m_Switches.OldPath.insert(MakeDrawSwitchKey(shape, draw));
        else m_Switches.OldPath.erase(MakeDrawSwitchKey(shape, draw));
        m_SwitchVersion.fetch_add(1, std::memory_order_release);
    }

    auto DrawRecipeStore::SetInstanced(bool isInstanced) -> void
    {
        m_IsInstanced.store(isInstanced, std::memory_order_release);
    }

    auto DrawRecipeStore::IsInstanced() const -> bool
    {
        return m_IsInstanced.load(std::memory_order_acquire);
    }

    auto DrawRecipeStore::ClearSwitches() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Switches = RecipeSwitches{};
        m_SwitchVersion.fetch_add(1, std::memory_order_release);
    }

    auto DrawRecipeStore::GetSwitches() const -> RecipeSwitches
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Switches;
    }

    auto DrawRecipeStore::GetSwitchVersion() const -> std::uint64_t
    {
        return m_SwitchVersion.load(std::memory_order_acquire);
    }

    auto DrawRecipeStore::PublishStatus(const DrawRecipeStatus& status) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status = status;
    }

    auto DrawRecipeStore::GetStatus() const -> DrawRecipeStatus
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Status;
    }
}