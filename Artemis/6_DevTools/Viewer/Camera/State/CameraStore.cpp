module DevTools.Viewer.Camera.State;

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
}