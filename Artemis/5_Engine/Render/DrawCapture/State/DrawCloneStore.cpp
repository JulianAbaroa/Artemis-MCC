module Engine.Render.DrawCapture.State;
import :Clone;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::DrawCloneStatus;

    using Engine::Render::DrawCapture::Type::k_MaxClones;
}

namespace Engine::Render::DrawCapture::State
{
    auto DrawCloneStore::SetEnabled(bool isEnabled) -> void
    {
        m_IsEnabled.store(isEnabled, std::memory_order_release);
    }

    auto DrawCloneStore::IsEnabled() const -> bool
    {
        return m_IsEnabled.load(std::memory_order_relaxed);
    }

    auto DrawCloneStore::SetCount(std::uint32_t count) -> void
    {
        m_Count.store(std::clamp<std::uint32_t>(count, 1, k_MaxClones), std::memory_order_relaxed);
    }

    auto DrawCloneStore::GetCount() const -> std::uint32_t
    {
        return m_Count.load(std::memory_order_relaxed);
    }

    auto DrawCloneStore::SetOffset(const Vec3& offset) -> void
    {
        m_OffsetX.store(offset.X, std::memory_order_relaxed);
        m_OffsetY.store(offset.Y, std::memory_order_relaxed);
        m_OffsetZ.store(offset.Z, std::memory_order_relaxed);
    }

    auto DrawCloneStore::GetOffset() const -> Vec3
    {
        return Vec3{ .X = m_OffsetX.load(std::memory_order_relaxed), .Y = m_OffsetY.load(std::memory_order_relaxed), .Z = m_OffsetZ.load(std::memory_order_relaxed) };
    }

    auto DrawCloneStore::PublishStatus(const DrawCloneStatus& status) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status = status;
    }

    auto DrawCloneStore::GetStatus() const -> DrawCloneStatus
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Status;
    }
}