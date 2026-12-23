module Engine.Base.Memory.State;
import :OwnCamera;

import std;

namespace
{
    using Engine::Base::Memory::Type::OwnCamera::k_NotRead;
    using Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;
    using Engine::Base::Memory::Type::OwnCamera::OwnCameraStatus;
    using Engine::Base::Memory::Type::Store::RequestStamp;

    constexpr std::uint8_t k_RequestNone{ 0 };
    constexpr std::uint8_t k_RequestFly{ 1 };
    constexpr std::uint8_t k_RequestStatic{ 2 };

    auto NowNanoseconds() -> std::int64_t
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}

namespace Engine::Base::Memory::State
{
    auto OwnCameraStore::Publish(bool isActive, OwnCameraMode mode) -> void
    {
        const std::uint8_t request{ !isActive ? k_RequestNone : mode == OwnCameraMode::Fly ? k_RequestFly : k_RequestStatic };

        const RequestStamp stamp{ m_Life.MakeStamp(NowNanoseconds()) };

        m_Request.store(request, std::memory_order_relaxed);
        m_StampFrame.store(stamp.Frame, std::memory_order_relaxed);
        m_StampNanoseconds.store(stamp.Nanoseconds, std::memory_order_release);
        m_Life.Renew(stamp);
    }

    auto OwnCameraStore::Read() const -> std::optional<OwnCameraMode>
    {
        const std::int64_t now{ NowNanoseconds() };
        const std::int64_t stalled{ m_Life.BeginRead(now) };

        // The time first: the request and the frame are at least as new as it.
        const std::int64_t nanoseconds{ m_StampNanoseconds.load(std::memory_order_acquire) };
        const RequestStamp stamp{ .Nanoseconds = nanoseconds, .Frame = m_StampFrame.load(std::memory_order_relaxed) };
        const std::uint8_t request{ m_Request.load(std::memory_order_relaxed) };

        if (!m_Life.IsAlive(request != k_RequestNone, stamp, now, stalled)) return std::nullopt;

        return request == k_RequestFly ? OwnCameraMode::Fly : OwnCameraMode::Static;
    }

    auto OwnCameraStore::GetLife() -> RequestLifeStore&
    {
        return m_Life;
    }

    auto OwnCameraStore::SetApplied(bool isOn, std::uint32_t type, std::uint32_t mode) -> void
    {
        m_IsOn.store(isOn, std::memory_order_relaxed);
        m_Type.store(type, std::memory_order_relaxed);
        m_Mode.store(mode, std::memory_order_relaxed);
    }

    auto OwnCameraStore::CountReclaim() -> void
    {
        m_Reclaims.fetch_add(1, std::memory_order_relaxed);
    }

    auto OwnCameraStore::CountFault() -> void
    {
        m_Faults.fetch_add(1, std::memory_order_relaxed);
    }

    auto OwnCameraStore::GetStatus() const -> OwnCameraStatus
    {
        return OwnCameraStatus{ .IsOn = m_IsOn.load(std::memory_order_relaxed), .Type = m_Type.load(std::memory_order_relaxed),
            .Mode = m_Mode.load(std::memory_order_relaxed), .Reclaims = m_Reclaims.load(std::memory_order_relaxed), .Faults = m_Faults.load(std::memory_order_relaxed) };
    }

    auto OwnCameraStore::Reset() -> void
    {
        m_IsOn.store(false, std::memory_order_relaxed);
        m_Type.store(k_NotRead, std::memory_order_relaxed);
        m_Mode.store(k_NotRead, std::memory_order_relaxed);
        m_Reclaims.store(0, std::memory_order_relaxed);
        m_Faults.store(0, std::memory_order_relaxed);
    }
}