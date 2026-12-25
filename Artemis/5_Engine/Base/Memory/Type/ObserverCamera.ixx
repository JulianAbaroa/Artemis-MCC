export module Engine.Base.Memory.Type:ObserverCamera;

import Common.Math.Type;
import std;

export namespace Engine::Base::Memory::Type::ObserverCamera
{
    // The observer globals of the game thread (A21 sec. 2 and 6, VW.5b): *(thread context + k_ThreadContextObserverGlobalsOffset), 0x1050 bytes,
    // one block of k_ObserverUserStride bytes per local user.
    inline constexpr std::uintptr_t k_ThreadContextObserverGlobalsOffset{ 0x688 };
    inline constexpr std::size_t k_ObserverUserStride{ 0x410 };

    // Offsets inside the block of a user. The WORK is what the director asks for (already smoothed) and what the engine turns into the camera
    // position, the location (culling) and the vertical field of view when it builds the result.
    // note: Position = focus + offset - forward * distance. The hook writes exactly these ranges and puts back exactly these bytes: focus and
    // offset (0x1C8, 0x18 bytes), distance (0x1E8, 4 bytes), forward then up (0x1F0, 0x18 bytes) and, only when a pose asks for it and the command of the
    // director fixes it, the horizontal field of view (0x1EC, 4 bytes, radians). The bytes between them (0x1E0 to 0x1E7) are never touched.
    inline constexpr std::size_t k_ObserverWorkFocus{ 0x1C8 };
    inline constexpr std::size_t k_ObserverWorkFocusSize{ 0x18 };
    inline constexpr std::size_t k_ObserverWorkDistance{ 0x1E8 };
    inline constexpr std::size_t k_ObserverWorkDistanceSize{ 0x4 };
    inline constexpr std::size_t k_ObserverWorkFov{ 0x1EC };
    inline constexpr std::size_t k_ObserverWorkFovSize{ 0x4 };
    inline constexpr std::size_t k_ObserverWorkAxes{ 0x1F0 };
    inline constexpr std::size_t k_ObserverWorkAxesSize{ 0x18 };

    // Byte that makes the engine apply the matrix at +0x208 (a camera relative to a parent, such as a vehicle). It is zeroed during the call so
    // the eye stays in world space.
    inline constexpr std::size_t k_ObserverParentFlag{ 0x11E };

    // The pointer to the command of the director, whose first 32 bits are flags. Without this flag the engine replaces the field of view of the WORK with the
    // one of the settings, so a written one would do nothing (A21 sec. 6).
    inline constexpr std::size_t k_ObserverCommand{ 0x10 };
    inline constexpr std::uint32_t k_CommandFixesFov{ 1u << 12 };

    // The field of view of the picture from the one of the WORK: the engine takes the vertical angle for an aspect of 4/3, whatever the window, and the render
    // camera multiplies that angle by this number (A21 sec. 2 and 3).
    inline constexpr float k_ObserverAspect{ 4.0f / 3.0f };
    inline constexpr float k_RenderFovScale{ 0.785f };

    // The horizontal angles the engine takes, in radians (it clamps to 1 and 150 degrees).
    inline constexpr float k_MinObserverFov{ 0.0174533f };
    inline constexpr float k_MaxObserverFov{ 2.6179939f };

    // The user whose camera is driven (the first local player).
    inline constexpr std::uint32_t k_OverrideUser{ 0 };

    // A requested pose is valid only if its eye is nearer than this to the origin (the engine clamps positions to +-50000).
    inline constexpr float k_OverrideMaxEyeLength{ 50000.0f };

    // Largest error of the length of an axis, and of the dot of the two axes, for a requested pose to count as orthonormal.
    inline constexpr float k_OverrideTolerance{ 1e-3f };

    // The pose the game camera is asked to take.
    struct CameraOverride
    {
        Common::Math::Type::Vec3 Eye{};
        Common::Math::Type::Vec3 Forward{};
        Common::Math::Type::Vec3 Up{};

        // The horizontal field of view of the WORK in radians (ObserverFovOf), none to leave the one of the engine.
        std::optional<float> Fov{};
    };

    // What the hook did with the field of view of the last pose.
    enum class FovState : std::uint8_t
    {
        // No pose asked for one.
        None,
        Applied,
        // The command of the director does not fix it, so the engine would have replaced it.
        Ignored
    };

    // What the hook changes in the observer of the user, kept to put it back.
    struct WorkBackup
    {
        std::array<std::uint8_t, k_ObserverWorkFocusSize> Focus{};
        std::array<std::uint8_t, k_ObserverWorkDistanceSize> Distance{};
        std::array<std::uint8_t, k_ObserverWorkFovSize> Fov{};
        std::array<std::uint8_t, k_ObserverWorkAxesSize> Axes{};
        std::uint8_t ParentFlag{ 0 };
        bool IsSaved{ false };
        bool IsFovSaved{ false };
    };

    // The floats of a pose in a slot: eye, forward, up and the field of view (0 for none).
    inline constexpr std::size_t k_OverrideValues{ 10 };

    // One of the two buffers of the CameraOverrideStore: a pose, whether it is active and when it was published, behind its own sequence.
    struct CameraOverrideSlot
    {
        std::atomic<std::uint32_t> Sequence{ 0 };
        std::atomic<bool> IsActive{ false };
        std::atomic<std::int64_t> StampNanoseconds{ 0 };
        std::atomic<std::uint64_t> StampFrame{ 0 };
        std::array<std::atomic<float>, k_OverrideValues> Values{};
    };

    // Signature of the engine function that builds the camera result of a user: void(uint32 user, void* out).
    using ObserverCameraFunction = auto(__fastcall*)(std::uint32_t, void*) -> void;
}