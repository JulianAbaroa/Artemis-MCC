export module Engine.Base.Memory.Type:CamProbe;

import std;

// TEMPORAL VW.24 A: the whole CamProbe (this file, the store, the service, the detour and their wiring) is deleted when VW.24 A closes.
export namespace Engine::Base::Memory::Type::CamProbe
{
    // Pointer of the thread context to the director globals (A21 sec. 10): one block of k_DirectorBlockStride bytes per user. The block holds the
    // vtable of the director at +0 and, embedded at k_DirectorCameraOffset, the vtable of the camera of the director.
    inline constexpr std::uintptr_t k_ThreadContextDirectorOffset{ 0x188 };
    inline constexpr std::size_t k_DirectorBlockStride{ 0x1AC };
    inline constexpr std::size_t k_DirectorCameraOffset{ 0x8 };

    // The state of a user in the director globals: three u32 per user, the type of the director, the perspective of the camera and its mode.
    inline constexpr std::size_t k_DirectorStateOffset{ 0x6B0 };
    inline constexpr std::size_t k_DirectorStateStride{ 0xC };
    inline constexpr std::size_t k_DirectorPerspectiveOffset{ 0x4 };
    inline constexpr std::size_t k_DirectorModeOffset{ 0x8 };

    // The director type of the debug director: its camera flies (mode 2) or stays still (mode 5), has perspective 3 and no effects of the player.
    inline constexpr std::uint32_t k_DirectorTypeDebug{ 3 };

    // Value of a stored director type that means none was saved.
    inline constexpr std::int64_t k_NoDirectorType{ -1 };

    // Vtables (rva) of the camera of the debug director: the fly mode and the static mode.
    inline constexpr std::uint32_t k_CameraVtableFly{ 0xA2E078 };
    inline constexpr std::uint32_t k_CameraVtableStatic{ 0xA2E188 };

    // Entry of the player mapping that says which unit a view shows (the array of players of the views is k_OutputUserPlayer).
    inline constexpr std::uintptr_t k_MappingViewUnitOffset{ 0xC8 };

    // The result of the camera in the observer of the user (A21 sec. 6): valid flag (u32), position (3 floats), location (u32 after the position),
    // forward and up (3 floats each), the command pointer (+0x10, its first u32 is the command of the user) and the flags byte, whose bit
    // k_ObserverNoClipBit makes the engine skip the collision of the camera.
    inline constexpr std::size_t k_ObserverPositionOffset{ 0x154 };
    inline constexpr std::size_t k_ObserverResultValidOffset{ k_ObserverPositionOffset - 0x4 };
    inline constexpr std::size_t k_ObserverLocationOffset{ k_ObserverPositionOffset + 0xC };
    inline constexpr std::size_t k_ObserverForwardOffset{ 0x17C };
    inline constexpr std::size_t k_ObserverUpOffset{ 0x188 };
    inline constexpr std::size_t k_ObserverCommandPointerOffset{ 0x10 };
    inline constexpr std::size_t k_ObserverFlagsOffset{ 0x18 };
    inline constexpr std::uint8_t k_ObserverNoClipBit{ 0x10 };

    // Most lines the probe writes to the log in one second of the clock. Past it, one line per second says how many were dropped.
    inline constexpr std::size_t k_CamProbeMaxLinesPerSecond{ 200 };

    // A frame counts as moved when the position changed by more than this (world units) or forward or up turned by more than the angle (degrees).
    inline constexpr float k_CamProbeMoveEpsilon{ 0.0001f };
    inline constexpr float k_CamProbeAngleEpsilon{ 0.01f };

    // Time between two looks of Release at the director type while it waits for the game thread.
    inline constexpr std::chrono::milliseconds k_CamProbeReleasePoll{ 5 };

    // Camera modes of the debug director the Viewer can ask for.
    enum class CamProbeMode : std::uint8_t
    {
        Fly,
        Static,
    };

    // A vtable of a camera of the director and its name (A21 sec. 10).
    struct CamProbeCameraName
    {
        std::uint32_t Rva{};
        std::string_view Name{};
    };

    inline constexpr std::array<CamProbeCameraName, 12> k_CamProbeCameraNames{ {
        { 0x9D8440, "firstperson" },
        { k_CameraVtableFly, "fly" },
        { k_CameraVtableStatic, "static" },
        { 0xA2DFF0, "orbit" },
        { 0xA2DF68, "follow" },
        { 0xA2E100, "death" },
        { 0xA2E298, "theater" },
        { 0xA2E210, "authored" },
        { 0xA2DD48, "mode6" },
        { 0xA2E3A8, "mode10" },
        { 0xA2E320, "mode9" },
        { 0x9E7830, "mode11" },
    } };

    // What the detour of the camera effects saw in one frame of user 0, summed over a second by the service.
    struct CamProbeFx
    {
        std::uint32_t Frames{};
        std::uint32_t Moved{};
        float MaxMove{};
        float MaxAngle{};
    };

    // Engine function that sets the type of the director of a user: void(uint32 user, int32 type).
    using DirectorSetModeFunction = auto(__fastcall*)(std::uint32_t, std::int32_t) -> void;

    // Engine function of the debug director: void(void* block, uint8 fly), flying or static camera.
    using DebugSetFlyingFunction = auto(__fastcall*)(void*, std::uint8_t) -> void;

    // The effects of the camera of a user (A21 sec. 10): only the first parameter (the user) is used, the three are passed on as they come.
    using CameraEffectsFunction = auto(__fastcall*)(std::uint64_t, std::uint64_t, std::uint64_t) -> void;
}