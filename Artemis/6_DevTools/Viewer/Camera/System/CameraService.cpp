module DevTools.Viewer.Camera.System;

import Common.Math.Type;
import Common.Math.System;
import Engine.Base.Memory.Type;
import DevTools.Viewer.Camera.Type;
import std;

namespace
{
    namespace VecMath = Common::Math::System;

    using DevTools::Viewer::Camera::Type::Mode;
    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::ObserverCamera::FovState;

    using Common::Math::Type::k_WorldUp;

    constexpr float k_MaxPitch{ 1.55334f };
}

namespace DevTools::Viewer::Camera::System
{
    auto DecideOwnCamera(bool isViewerActive, bool isFreeMode) -> bool
    {
        return isViewerActive && isFreeMode;
    }

    auto CameraService::Update(const Viewport& viewport) -> void
    {
        m_Viewport = viewport;

        m_GameCamera.reset();

        if (m_CameraStore.GetMode() == Mode::Game)
        {
            m_GameCamera = m_GameCameraService.Read();

            m_IsOverriding = false;
            m_IsScripted = false;
        }
        else
        {
            // note: Only the director moves the camera of the game. Without its pose the own camera of the engine flies by itself, so the override goes.
            m_IsOverriding = m_IsScripted;

            if (m_IsScripted)
            {
                this->SetPose(m_ScriptedEye, m_ScriptedYaw, m_ScriptedPitch);
                m_IsScripted = false;
            }

            // note: Read before the new pose is asked, so it is the frame of the game made from the previous request.
            m_GameCamera = m_GameCameraService.Read();
        }

        if (!m_IsOverriding && m_GameCameraService.IsOverrideActive()) m_GameCameraService.ClearOverride();

        this->Build();

        // note: The requested pose, never the render pose: the game draws one frame behind the request, and the pose of the director must not
        // follow the frame the game happened to draw.
        if (m_IsOverriding) m_GameCameraService.SetOverride(m_Eye, m_RequestedForward, m_RequestedUp, m_ScriptedFov);
    }

    auto CameraService::SetScriptedPose(const Vec3& eye, float yaw, float pitch, std::optional<float> verticalFov) -> void
    {
        if (!VecMath::IsFinite(eye) || !std::isfinite(yaw) || !std::isfinite(pitch)) return;

        m_IsScripted = true;
        m_ScriptedEye = eye;
        m_ScriptedYaw = yaw;
        m_ScriptedPitch = pitch;
        m_ScriptedFov = verticalFov;
    }

    auto CameraService::IsFovIgnored() const -> bool
    {
        return m_GameCameraService.GetFovState() == FovState::Ignored;
    }

    auto CameraService::GetGameFov() const -> std::optional<float>
    {
        if (!m_GameCamera) return std::nullopt;

        return 2.0f * std::atan(1.0f / m_GameCamera->M11);
    }

    auto CameraService::Deactivate() -> void
    {
        if (m_GameCameraService.IsOverrideActive()) m_GameCameraService.ClearOverride();
        m_IsOverriding = false;
        m_IsScripted = false;
    }

    auto CameraService::SetPose(const Vec3& eye, float yaw, float pitch) -> void
    {
        m_Eye = eye;
        m_Yaw = yaw;
        m_Pitch = std::clamp(pitch, -k_MaxPitch, k_MaxPitch);
    }

    auto CameraService::Build() -> void
    {
        const float cosPitch = std::cos(m_Pitch);
        const float sinPitch = std::sin(m_Pitch);

        // note: The requested pose: the axes of yaw and pitch. It is what SetOverride asks of the game.
        m_RequestedForward = VecMath::Normalize(Vec3{
            cosPitch * std::cos(m_Yaw), cosPitch * std::sin(m_Yaw), sinPitch });

        const Vec3 requestedRight{ VecMath::Normalize(VecMath::Cross(m_RequestedForward, k_WorldUp)) };
        m_RequestedUp = VecMath::Cross(requestedRight, m_RequestedForward);

        if (m_GameCamera)
        {
            // note: The render pose is the camera the game drew this frame (in Game mode and with the own camera or a pose of the director, where
            // it comes from the request of a frame before), with its own axes, not rebuilt from yaw and pitch, so the roll and the exact aim are kept.
            m_RenderEye = m_GameCamera->Position;
            m_Forward = m_GameCamera->Forward;
            m_Right = m_GameCamera->Right;
            m_Up = m_GameCamera->Up;
        }
        else
        {
            m_RenderEye = m_Eye;
            m_Forward = m_RequestedForward;
            m_Right = requestedRight;
            m_Up = m_RequestedUp;
        }

        const Vec3& f = m_Forward;
        const Vec3& r = m_Right;
        const Vec3& u = m_Up;

        const Matrix view = {
            r.X, u.X, -f.X, 0.0f,
            r.Y, u.Y, -f.Y, 0.0f,
            r.Z, u.Z, -f.Z, 0.0f,
            -VecMath::Dot(r, m_RenderEye), -VecMath::Dot(u, m_RenderEye), VecMath::Dot(f, m_RenderEye), 1.0f,
        };

        const float aspect = m_Viewport.Size.Y > 0.0f ?
            m_Viewport.Size.X / m_Viewport.Size.Y : 1.0f;

        // note: With the game camera x and y are the projection of the game as it is. The depth is the Viewer's own (DA0325).
        const float focal = 1.0f / std::tan(m_Lens.FovY * 0.5f);
        m_FocalX = m_GameCamera ? m_GameCamera->M00 : focal / aspect;
        m_FocalY = m_GameCamera ? m_GameCamera->M11 : focal;
        m_CenterX = m_GameCamera ? m_GameCamera->M20 : 0.0f;
        m_CenterY = m_GameCamera ? m_GameCamera->M21 : 0.0f;

        // note: Reversed depth (DA0325): a point at Near gives z/w = 1 and one at Far gives 0, so the float depth buffer keeps its precision.
        const float range = m_Lens.Far - m_Lens.Near;

        // note: Drawing in the depth of the game (DA0414), the z row is the one of the game projection.
        m_IsGameZ = m_IsGameDepth && m_GameCamera.has_value();
        const float depthScale{ m_IsGameZ ? m_GameCamera->M22 : m_Lens.Near / range };
        const float depthOffset{ m_IsGameZ ? m_GameCamera->M32 : m_Lens.Near * m_Lens.Far / range };

        const Matrix projection = {
            m_FocalX, 0.0f, 0.0f, 0.0f,
            0.0f, m_FocalY, 0.0f, 0.0f,
            m_CenterX, m_CenterY, depthScale, -1.0f,
            0.0f, 0.0f, depthOffset, 0.0f,
        };

        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                float sum = 0.0f;

                for (int k = 0; k < 4; ++k)
                {
                    sum += view[row * 4 + k] * projection[k * 4 + column];
                }

                m_ViewProjection[row * 4 + column] = sum;
            }
        }
    }

    auto CameraService::GetEye() const -> Vec3
    {
        return m_RenderEye;
    }

    auto CameraService::GetForward() const -> Vec3
    {
        return m_Forward;
    }

    auto CameraService::GetRight() const -> Vec3
    {
        return m_Right;
    }

    auto CameraService::GetUp() const -> Vec3
    {
        return m_Up;
    }

    auto CameraService::GetFrame() const -> CameraFrame
    {
        return CameraFrame{ .Eye = this->GetEye(), .Forward = this->GetForward(), .Right = this->GetRight(), .Up = this->GetUp(), .FocalY = m_FocalY };
    }

    auto CameraService::GetYaw() const -> float
    {
        return std::atan2(m_Forward.Y, m_Forward.X);
    }

    auto CameraService::GetPitch() const -> float
    {
        return std::clamp(std::asin(std::clamp(m_Forward.Z, -1.0f, 1.0f)), -k_MaxPitch, k_MaxPitch);
    }

    auto CameraService::GetViewport() const -> const Viewport&
    {
        return m_Viewport;
    }

    auto CameraService::HasRenderPose() const -> bool
    {
        return m_IsOverriding || m_GameCamera.has_value();
    }

    auto CameraService::IsOverrideActive() const -> bool
    {
        return m_GameCameraService.IsOverrideActive();
    }

    auto CameraService::GetOverrideFaults() const -> std::uint32_t
    {
        return m_GameCameraService.GetOverrideFaultCount();
    }

    auto CameraService::SetGameDepth(bool isGameDepth) -> void
    {
        m_IsGameDepth = isGameDepth;
    }

    auto CameraService::IsGameZ() const -> bool
    {
        return m_IsGameZ;
    }

    auto CameraService::GetGameCamera() const -> const std::optional<GameCamera>&
    {
        return m_GameCamera;
    }

    auto CameraService::GetViewProjection() const -> const Matrix&
    {
        return m_ViewProjection;
    }

    auto CameraService::ToScreen(const Vec3& world, Vec2& outPixel) const -> bool
    {
        const Matrix& m = m_ViewProjection;

        const float clipX = world.X * m[0] + world.Y * m[4] + world.Z * m[8] + m[12];
        const float clipY = world.X * m[1] + world.Y * m[5] + world.Z * m[9] + m[13];
        const float clipW = world.X * m[3] + world.Y * m[7] + world.Z * m[11] + m[15];

        if (clipW <= 1e-6f) return false;

        const float ndcX = clipX / clipW;
        const float ndcY = clipY / clipW;

        outPixel.X = m_Viewport.Position.X + (ndcX * 0.5f + 0.5f) * m_Viewport.Size.X;
        outPixel.Y = m_Viewport.Position.Y + (1.0f - (ndcY * 0.5f + 0.5f)) * m_Viewport.Size.Y;

        return true;
    }

    auto CameraService::ScreenToRay(const Vec2& pixel) const -> Ray
    {
        if (m_Viewport.Size.X <= 0.0f || m_Viewport.Size.Y <= 0.0f)
        {
            return Ray{ m_RenderEye, m_Forward };
        }

        const float u = (pixel.X - m_Viewport.Position.X) / m_Viewport.Size.X;
        const float v = (pixel.Y - m_Viewport.Position.Y) / m_Viewport.Size.Y;

        const float ndcX = u * 2.0f - 1.0f;
        const float ndcY = (1.0f - v) * 2.0f - 1.0f;

        // note: The inverse of the x and y of the projection at unit depth, with the off-center terms.
        const Vec3 direction = VecMath::Add(m_Forward,
            VecMath::Add(VecMath::Scale(m_Right, (ndcX + m_CenterX) / m_FocalX),
                VecMath::Scale(m_Up, (ndcY + m_CenterY) / m_FocalY)));

        return Ray{ m_RenderEye, VecMath::Normalize(direction, m_Forward) };
    }

    auto CameraService::GetCenterRay() const -> Ray
    {
        return Ray{ m_RenderEye, m_Forward };
    }
}