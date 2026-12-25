module DevTools.Viewer.Camera.State;

import std;

namespace DevTools::Viewer::Camera::State
{
    auto CameraStore::IsActive() const -> bool
    {
        return m_IsActive.load();
    }

    auto CameraStore::SetActive(bool value) -> void
    {
        m_IsActive.store(value);
    }

    auto CameraStore::GetMode() const -> Mode
    {
        return m_Mode.load(std::memory_order_relaxed);
    }

    auto CameraStore::SetMode(Mode mode) -> void
    {
        m_Mode.store(mode, std::memory_order_relaxed);
    }

    auto CameraStore::ToggleMode() -> void
    {
        this->SetMode(this->GetMode() == Mode::Free ? Mode::Game : Mode::Free);
    }

    auto CameraStore::GetGameFov() const -> std::optional<float>
    {
        const float fov{ m_GameFov.load(std::memory_order_relaxed) };
        return fov > 0.0f ? std::optional<float>{ fov } : std::nullopt;
    }

    auto CameraStore::SetGameFov(std::optional<float> fov) -> void
    {
        m_GameFov.store(fov.value_or(0.0f), std::memory_order_relaxed);
    }
}