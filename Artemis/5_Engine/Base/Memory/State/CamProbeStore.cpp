module Engine.Base.Memory.State;
import :CamProbe;

import std;

namespace Engine::Base::Memory::State
{
    auto CamProbeStore::SetOwnCameraOn(bool isOn) -> void
    {
        m_IsOwnCameraOn.store(isOn, std::memory_order_relaxed);
    }

    auto CamProbeStore::IsOwnCameraOn() const -> bool
    {
        return m_IsOwnCameraOn.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::SetMode(CamProbeMode mode) -> void
    {
        m_Mode.store(mode, std::memory_order_relaxed);
    }

    auto CamProbeStore::GetMode() const -> CamProbeMode
    {
        return m_Mode.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::SetNoClipOn(bool isOn) -> void
    {
        m_IsNoClipOn.store(isOn, std::memory_order_relaxed);
    }

    auto CamProbeStore::IsNoClipOn() const -> bool
    {
        return m_IsNoClipOn.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::SetAnchorDropped(bool isDropped) -> void
    {
        m_IsAnchorDropped.store(isDropped, std::memory_order_relaxed);
    }

    auto CamProbeStore::IsAnchorDropped() const -> bool
    {
        return m_IsAnchorDropped.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::SetObserver(std::uintptr_t observer) -> void
    {
        m_Observer.store(observer, std::memory_order_relaxed);
    }

    auto CamProbeStore::GetObserver() const -> std::uintptr_t
    {
        return m_Observer.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::SetMeasuring(bool isMeasuring) -> void
    {
        m_IsMeasuring.store(isMeasuring, std::memory_order_relaxed);
    }

    auto CamProbeStore::IsMeasuring() const -> bool
    {
        return m_IsMeasuring.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::SetNoClipApplied(bool isApplied) -> void
    {
        m_IsNoClipApplied.store(isApplied, std::memory_order_relaxed);
    }

    auto CamProbeStore::IsNoClipApplied() const -> bool
    {
        return m_IsNoClipApplied.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::SetEntryNoClip(bool isSet) -> void
    {
        m_EntryNoClip.store(isSet ? 1 : 0, std::memory_order_relaxed);
    }

    auto CamProbeStore::GetEntryNoClip() const -> std::optional<bool>
    {
        const std::int32_t value{ m_EntryNoClip.load(std::memory_order_relaxed) };
        if (value < 0) return std::nullopt;
        return value != 0;
    }

    auto CamProbeStore::CountFrame() -> std::uint32_t
    {
        return m_Frame.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    auto CamProbeStore::GetFrame() const -> std::uint32_t
    {
        return m_Frame.load(std::memory_order_relaxed);
    }

    auto CamProbeStore::AddFx(bool isMoved, float move, float angle) -> void
    {
        m_FxFrames.fetch_add(1, std::memory_order_relaxed);
        if (isMoved) m_FxMoved.fetch_add(1, std::memory_order_relaxed);

        if (move > m_FxMaxMove.load(std::memory_order_relaxed)) m_FxMaxMove.store(move, std::memory_order_relaxed);
        if (angle > m_FxMaxAngle.load(std::memory_order_relaxed)) m_FxMaxAngle.store(angle, std::memory_order_relaxed);
    }

    auto CamProbeStore::TakeFx() -> CamProbeFx
    {
        return CamProbeFx{
            .Frames = m_FxFrames.exchange(0, std::memory_order_relaxed),
            .Moved = m_FxMoved.exchange(0, std::memory_order_relaxed),
            .MaxMove = m_FxMaxMove.exchange(0.0f, std::memory_order_relaxed),
            .MaxAngle = m_FxMaxAngle.exchange(0.0f, std::memory_order_relaxed) };
    }

    auto CamProbeStore::Reset() -> void
    {
        m_Observer.store(0, std::memory_order_relaxed);
        m_IsMeasuring.store(false, std::memory_order_relaxed);
        m_IsNoClipApplied.store(false, std::memory_order_relaxed);
        m_EntryNoClip.store(-1, std::memory_order_relaxed);
        m_Frame.store(0, std::memory_order_relaxed);
        this->TakeFx();
    }
}