module Engine.Render.DrawCapture.State;
import :Capture;

import Common.Engine.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;

    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawCaptureStatus;
    using Engine::Render::DrawCapture::Type::RecipeCapture;
}

namespace Engine::Render::DrawCapture::State
{
    auto DrawCaptureStore::Request(std::uint32_t target) -> void
    {
        if (target == k_NoHandle) return;
        m_IsRecipeRequested.store(false, std::memory_order_release);
        m_IsAdditionRequested.store(false, std::memory_order_release);
        m_Request.store(target, std::memory_order_release);
    }

    auto DrawCaptureStore::RequestRecipe(std::uint32_t target) -> void
    {
        if (target == k_NoHandle) return;
        m_IsRecipeRequested.store(true, std::memory_order_release);
        m_IsAdditionRequested.store(false, std::memory_order_release);
        m_Request.store(target, std::memory_order_release);
    }

    auto DrawCaptureStore::RequestRecipeAddition(std::uint32_t target) -> void
    {
        if (target == k_NoHandle) return;
        m_IsRecipeRequested.store(true, std::memory_order_release);
        m_IsAdditionRequested.store(true, std::memory_order_release);
        m_Request.store(target, std::memory_order_release);
    }

    auto DrawCaptureStore::TakeRecipeRequested() -> bool
    {
        return m_IsRecipeRequested.exchange(false, std::memory_order_acq_rel);
    }

    auto DrawCaptureStore::TakeAdditionRequested() -> bool
    {
        return m_IsAdditionRequested.exchange(false, std::memory_order_acq_rel);
    }

    auto DrawCaptureStore::PutRecipeCapture(RecipeCapture&& capture) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_RecipeCapture = std::move(capture);
    }

    auto DrawCaptureStore::TakeRecipeCapture() -> std::optional<RecipeCapture>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::optional<RecipeCapture> taken{ std::move(m_RecipeCapture) };
        m_RecipeCapture.reset();
        return taken;
    }

    auto DrawCaptureStore::TakeRequest() -> std::optional<std::uint32_t>
    {
        const std::uint32_t target{ m_Request.exchange(k_NoHandle, std::memory_order_acq_rel) };
        if (target == k_NoHandle) return std::nullopt;
        return target;
    }

    auto DrawCaptureStore::Cancel() -> void
    {
        m_IsCancelPending.store(true, std::memory_order_release);
    }

    auto DrawCaptureStore::TakeCancel() -> bool
    {
        return m_IsCancelPending.exchange(false, std::memory_order_acq_rel);
    }

    auto DrawCaptureStore::SetRunning(bool isRunning) -> void
    {
        m_IsRunning.store(isRunning, std::memory_order_release);
    }

    auto DrawCaptureStore::IsRunning() const -> bool
    {
        return m_IsRunning.load(std::memory_order_acquire);
    }

    auto DrawCaptureStore::SetMode(DrawCaptureMode mode) -> void
    {
        m_Mode.store(mode, std::memory_order_release);
    }

    auto DrawCaptureStore::GetMode() const -> DrawCaptureMode
    {
        return m_Mode.load(std::memory_order_relaxed);
    }

    auto DrawCaptureStore::PublishStatus(const DrawCaptureStatus& status) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status = status;
    }

    auto DrawCaptureStore::GetStatus() const -> DrawCaptureStatus
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Status;
    }

    auto DrawCaptureStore::GetPass() const -> std::int32_t
    {
        return s_Pass;
    }

    auto DrawCaptureStore::IsOverlay() const -> bool
    {
        return s_IsOverlay;
    }
}