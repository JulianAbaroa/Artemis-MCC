export module Common.Math.Type;

import std;

export namespace Common::Math::Type
{
    // Two-component vector.
    // note: also the engine vector inside the generated datum and tag structs (packed floats). Do not add members, the layout is fixed.
    struct Vec2
    {
        float X{};
        float Y{};
    };

    // Three-component vector.
    // note: also the engine vector inside the generated datum and tag structs (packed floats). Do not add members, the layout is fixed.
    struct Vec3
    {
        float X{};
        float Y{};
        float Z{};
    };

    // Four-component vector. Also used for quaternions.
    // note: also the engine vector inside the generated datum and tag structs (packed floats). Do not add members, the layout is fixed.
    struct Vec4
    {
        float X{};
        float Y{};
        float Z{};
        float W{};
    };

    static_assert(sizeof(Vec2) == 8 && std::is_trivially_copyable_v<Vec2> && std::is_standard_layout_v<Vec2>);
    static_assert(sizeof(Vec3) == 12 && std::is_trivially_copyable_v<Vec3> && std::is_standard_layout_v<Vec3>);
    static_assert(sizeof(Vec4) == 16 && std::is_trivially_copyable_v<Vec4> && std::is_standard_layout_v<Vec4>);

    // Triangle of a mesh with its surface flags and material.
    struct Triangle
    {
        Vec3 A{};
        Vec3 B{};
        Vec3 C{};

        std::uint8_t SurfaceFlags{ 0 };
        std::int16_t Material{ -1 };
    };

    // Node of a model skeleton.
    // The indices link to the parent, the next sibling and the first child, with -1 for none.
    struct Node
    {
        std::uint32_t Name{};
        std::int16_t ParentIndex{ -1 };
        std::int16_t NextSiblingIndex{ -1 };
        std::int16_t FirstChildIndex{ -1 };

        // Local-space transform of the T-pose.
        Vec3 DefaultTranslation{};
        Vec4 DefaultRotation{};
        float InverseScale{ 1.0f };

        bool DoesNotAnimate{ false };
    };

    // Up axis of the world. The engine is Z-up.
    inline constexpr Vec3 k_WorldUp{ 0.0f, 0.0f, 1.0f };

    // Full turn and quarter turn in radians.
    inline constexpr float k_TwoPi{ 6.28318530718f };
    inline constexpr float k_HalfPi{ 1.57079632679f };

    // Factors between degrees and radians.
    inline constexpr float k_RadiansPerDegree{ std::numbers::pi_v<float> / 180.0f };
    inline constexpr float k_DegreesPerRadian{ 180.0f / std::numbers::pi_v<float> };

    // Largest float, the start value of a running minimum.
    inline constexpr float k_FloatMax{ (std::numeric_limits<float>::max)() };

    // Row-major 4x4 matrix.
    struct Matrix : std::array<float, 16> {};

    // Where an object is and which way it faces: its position, the forward axis and the up axis (unit vectors, at right angles).
    struct Pose
    {
        Vec3 Position{};
        Vec3 Forward{};
        Vec3 Up{};
    };

    // How the pose an object is drawn with was found (VW.5e, DA0330).
    // Exact: between two ticks the engine has. Extrapolated: from the last two ticks at constant velocity. None: the pose of the tick as is.
    enum class PoseSource : std::uint8_t
    {
        None = 0,
        Exact = 1,
        Extrapolated = 2,
    };

    // The two joints that a pair of bones put past the one they hang from: the elbow and the wrist, or the knee and the ankle.
    struct TwoBones
    {
        Vec3 Middle{};
        Vec3 End{};
    };

    // The pose an object is drawn with and how it was found.
    struct RenderPose
    {
        Pose Value{};
        PoseSource Source{ PoseSource::None };
    };
}