export module DevTools.Viewer.Camera.Type;

import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    // 4x4 matrix stored row by row.
    using Common::Math::Type::Matrix;
}

export namespace DevTools::Viewer::Camera::Type
{
    // How the camera is driven while the viewer is active.
    // Free: the own camera of the engine (the debug director, DA0399) flies with the input of the game. The viewer takes the camera of the game only for
    // the pose of a shot of the director.
    // Game: the camera is the one of the game, with its effects.
    enum class Mode : std::uint8_t
    {
        Free,
        Game
    };

    // Perspective of the camera. FovY is the vertical field of view in radians.
    struct Lens
    {
        float FovY{ 1.0472f };
        float Near{ 0.05f };
        float Far{ 10000.0f };
    };

    // Screen rectangle the camera renders to, in pixels.
    struct Viewport
    {
        Vec2 Position{};
        Vec2 Size{};
    };

    // The render pose of the camera as the overlay draws a billboard: the eye, the three unit axes and the focal term of the vertical projection
    // (cot(FovY / 2), the m11 of the projection, so a point at depth w measures FocalY * h / 2 / w pixels per world unit in a target of height h).
    struct CameraFrame
    {
        Vec3 Eye{};
        Vec3 Forward{};
        Vec3 Right{};
        Vec3 Up{};
        float FocalY{ 1.0f };
    };

    // Half line in world space. Direction is normalized.
    struct Ray
    {
        Vec3 Origin{};
        Vec3 Direction{};
    };
}