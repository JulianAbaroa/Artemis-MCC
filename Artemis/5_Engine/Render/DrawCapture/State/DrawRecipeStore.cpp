module Engine.Render.DrawCapture.State;
import :Recipe;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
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

    auto DrawRecipeStore::SetMissingHooks(std::uint32_t mask) -> void
    {
        m_MissingHooks.store(mask, std::memory_order_release);
    }

    auto DrawRecipeStore::GetMissingHooks() const -> std::uint32_t
    {
        return m_MissingHooks.load(std::memory_order_acquire);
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