export module DevTools.Viewer.Camera.System;

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.System;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Camera.State;
import std;

export namespace DevTools::Viewer::Camera::System
{
    // return: Whether the own camera of the engine must be on: the Viewer is active and its mode is Free (DA0399). Game mode or an inactive Viewer give
    // the camera back to the game.
    auto DecideOwnCamera(bool isViewerActive, bool isFreeMode) -> bool;

    // Camera of the viewer: the camera of the game (Game mode) or the own camera of the engine (Free mode, the debug director with its own input, DA0399).
    // The viewer only asks the game for a pose while the director plays a Fixed or Orbit shot. It builds the view and projection matrices on every update
    // and projects between the world and the screen.
    class CameraService
    {
    private:
        using Vec2 = Common::Math::Type::Vec2;
        using Vec3 = Common::Math::Type::Vec3;
        using Matrix = Common::Math::Type::Matrix;
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using CameraFrame = DevTools::Viewer::Camera::Type::CameraFrame;
        using Lens = DevTools::Viewer::Camera::Type::Lens;
        using Viewport = DevTools::Viewer::Camera::Type::Viewport;
        using Ray = DevTools::Viewer::Camera::Type::Ray;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;

    public:
        CameraService(CameraStore& cameraStore, GameCameraService& gameCameraService) :
            m_CameraStore(cameraStore), m_GameCameraService(gameCameraService) {}
        ~CameraService() = default;

        CameraService(const CameraService&) = delete;
        auto operator=(const CameraService&) -> CameraService& = delete;

        // Rebuilds the matrices from the camera the game rendered the frame with (DA0323), read at the render thread. Without a valid one the camera
        // has no render pose (HasRenderPose) and nothing is drawn, unless the director gives a pose.
        // note: In Free mode with a pose of the director (SetScriptedPose) it asks the game for that pose (the override of the game camera). Without it
        // the override is cleared and the own camera of the engine moves by itself. In Game mode the override is always cleared.
        auto Update(const Viewport& viewport) -> void;

        // Gives the game camera back to the game.
        auto Deactivate() -> void;

        // Asks for the pose of the director (VW.14): the next Update in Free mode asks the game for it (the override of the game camera). It is used
        // once. A pose that is not finite is ignored. Yaw and pitch are in radians.
        // param verticalFov: The vertical field of view of the picture in radians, none for the one of the settings of the game.
        auto SetScriptedPose(const Vec3& eye, float yaw, float pitch, std::optional<float> verticalFov = std::nullopt) -> void;

        // return: Whether the game did not take the field of view of the last pose that had one: its camera is in a mode that does not let it change.
        auto IsFovIgnored() const -> bool;

        // return: The vertical field of view the game drew this frame with, in radians, or nothing without its camera.
        auto GetGameFov() const -> std::optional<float>;

        // The render pose: the one the overlay is drawn with. It is the camera of the game read this frame, or the pose asked of the game when there
        // is no valid game camera. With a pose asked it is NOT that pose: the game draws one frame behind the request, so the overlay must use what the
        // game drew (DA0323). Everything that draws or measures against the frame (view-projection, labels, rays, picking) reads these.
        auto GetEye() const -> Vec3;
        auto GetForward() const -> Vec3;
        auto GetRight() const -> Vec3;
        auto GetUp() const -> Vec3;

        // return: The render pose as a frame for what is drawn facing the camera (the icons): eye, axes and the vertical focal term of the projection.
        auto GetFrame() const -> CameraFrame;

        // The aim of the render pose, in radians (yaw around the world up, pitch above the horizon).
        auto GetYaw() const -> float;
        auto GetPitch() const -> float;

        auto GetViewport() const -> const Viewport&;

        // Asks the next Update to use the depth row of the game projection (M22 and M32) when there is a game
        // camera, so the depth of the overlay is the same function of the distance as the depth of the game. Set each frame from the scene point.
        auto SetGameDepth(bool isGameDepth) -> void;

        // return: Whether the last Update used the depth row of the game (it was asked for and the game camera is valid).
        auto IsGameZ() const -> bool;

        // return: The camera of the game this frame, or nothing when the game camera is not valid.
        auto GetGameCamera() const -> const std::optional<GameCamera>&;

        // return: Whether there is a pose to draw with this frame: the camera of the game is valid, or a pose is asked of the game (without a valid game
        // camera it draws with that pose).
        auto HasRenderPose() const -> bool;

        // return: Whether the override of the game camera is published (it can fail to publish when the pose is not valid).
        auto IsOverrideActive() const -> bool;

        // return: How many faults the observer hook caught while it touched the engine memory.
        auto GetOverrideFaults() const -> std::uint32_t;

        // return: The view matrix multiplied by the projection matrix.
        auto GetViewProjection() const -> const Matrix&;

        // param outPixel: Written only if the point is in front of the camera.
        // return: False if the point is behind the camera.
        auto ToScreen(const Vec3& world, Vec2& outPixel) const -> bool;

        // return: The ray from the eye through the pixel. The center ray if the viewport is empty.
        auto ScreenToRay(const Vec2& pixel) const -> Ray;

        // return: The ray from the eye along the forward direction.
        auto GetCenterRay() const -> Ray;

    private:
        CameraStore& m_CameraStore;
        GameCameraService& m_GameCameraService;

        std::optional<GameCamera> m_GameCamera{};

        bool m_IsGameDepth{ false };
        bool m_IsGameZ{ false };

        // True while the pose of the director is asked of the game.
        bool m_IsOverriding{ false };

        // The pose the director asked for and Update has not taken yet.
        bool m_IsScripted{ false };
        Vec3 m_ScriptedEye{};
        float m_ScriptedYaw{ 0.0f };
        float m_ScriptedPitch{ 0.0f };
        std::optional<float> m_ScriptedFov{};

        // Projection terms of the last Build: the focal values and the off-center terms of x and y.
        float m_FocalX{ 1.0f };
        float m_FocalY{ 1.0f };
        float m_CenterX{ 0.0f };
        float m_CenterY{ 0.0f };

        // Requested pose: m_Eye, m_Yaw and m_Pitch, with the axes they give. Render pose: m_RenderEye and m_Forward, m_Right and m_Up (see GetEye).
        Vec3 m_Eye{};
        Vec3 m_RenderEye{};
        Vec3 m_RequestedForward{ 1.0f, 0.0f, 0.0f };
        Vec3 m_RequestedUp{ 0.0f, 0.0f, 1.0f };
        float m_Yaw{ 0.0f };
        float m_Pitch{ 0.0f };
        Lens m_Lens{};

        Vec3 m_Forward{ 1.0f, 0.0f, 0.0f };
        Vec3 m_Right{ 0.0f, -1.0f, 0.0f };
        Vec3 m_Up{ 0.0f, 0.0f, 1.0f };

        Viewport m_Viewport{};
        Matrix m_ViewProjection{};

        // note: The pitch is clamped so the camera never flips.
        auto SetPose(const Vec3& eye, float yaw, float pitch) -> void;

        // Recomputes the axes and the view projection matrix from the pose, the lens and the viewport.
        auto Build() -> void;
    };
}