export module DevTools.Viewer.Camera.State;

import DevTools.Viewer.Camera.Type;
import std;

export namespace DevTools::Viewer::Camera::State
{
    // Holds whether the Viewer is active and the camera mode.
    // The values are atomic because the window messages write them and the render frame reads them.
    class CameraStore
    {
    private:
        using Mode = DevTools::Viewer::Camera::Type::Mode;

    public:
        CameraStore() = default;
        ~CameraStore() = default;

        CameraStore(const CameraStore&) = delete;
        auto operator=(const CameraStore&) -> CameraStore& = delete;

        auto IsActive() const -> bool;
        auto SetActive(bool value) -> void;

        auto GetMode() const -> Mode;
        auto SetMode(Mode mode) -> void;

        // Switches between the Free and the Game mode.
        auto ToggleMode() -> void;

        // The vertical field of view the game drew the last frame with, in radians, nothing without its camera.
        auto GetGameFov() const -> std::optional<float>;
        auto SetGameFov(std::optional<float> fov) -> void;

    private:
        std::atomic<bool> m_IsActive{ false };
        std::atomic<Mode> m_Mode{ Mode::Free };
        // Zero for none.
        std::atomic<float> m_GameFov{ 0.0f };
    };
}