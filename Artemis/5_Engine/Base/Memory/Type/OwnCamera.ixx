export module Engine.Base.Memory.Type:OwnCamera;

import std;

// The own camera of the Viewer (DA0399, A21 sec. 10): the debug director of the engine for user 0, with its own input, no effects of the player and the
// biped of the agent visible.
export namespace Engine::Base::Memory::Type::OwnCamera
{
    // Pointer of the thread context to the director globals (A21 sec. 10): one block of k_DirectorBlockStride bytes per user. The block holds the
    // vtable of the director at +0 and, embedded at k_DirectorCameraOffset, the vtable of the camera of the director.
    inline constexpr std::uintptr_t k_ThreadContextDirectorOffset{ 0x188 };
    inline constexpr std::size_t k_DirectorBlockStride{ 0x1AC };
    inline constexpr std::size_t k_DirectorCameraOffset{ 0x8 };

    // The state of a user in the director globals: three u32 per user, the type of the director, the perspective of the camera and its mode.
    inline constexpr std::size_t k_DirectorStateOffset{ 0x6B0 };
    inline constexpr std::size_t k_DirectorStateStride{ 0xC };
    inline constexpr std::size_t k_DirectorModeOffset{ 0x8 };

    // The director type of the debug director: its camera flies (mode 2) or stays still (mode 5), has perspective 3 and no effects of the player.
    inline constexpr std::uint32_t k_DirectorTypeDebug{ 3 };

    // Value of a stored director type that means none was saved.
    inline constexpr std::int64_t k_NoDirectorType{ -1 };

    // Value of a type or a mode of the status that was not read.
    inline constexpr std::uint32_t k_NotRead{ std::numeric_limits<std::uint32_t>::max() };

    // Vtables (rva) of the camera of the debug director: the fly mode and the static mode.
    inline constexpr std::uint32_t k_CameraVtableFly{ 0xA2E078 };
    inline constexpr std::uint32_t k_CameraVtableStatic{ 0xA2E188 };

    // A request older than this is taken as none: the Viewer asks for it at every Present, so an older one means nobody asks any more (the Viewer
    // stopped, a map load, the next engine) and the director goes back to the game (DA0379). The stalls of the game thread do not count.
    inline constexpr std::chrono::milliseconds k_OwnCameraMaxAge{ 100 };

    // Time between two looks of Release at the director type while it waits for the game thread.
    inline constexpr std::chrono::milliseconds k_OwnCameraReleasePoll{ 5 };

    // Camera modes of the debug director the Viewer can ask for.
    enum class OwnCameraMode : std::uint8_t
    {
        Fly,
        Static,
    };

    // What the game thread did with the own camera, for the telemetry of the Viewer.
    struct OwnCameraStatus
    {
        bool IsOn{};
        std::uint32_t Type{ k_NotRead };
        std::uint32_t Mode{ k_NotRead };
        std::uint32_t Reclaims{};
        std::uint32_t Faults{};
    };

    // Engine function that sets the type of the director of a user: void(uint32 user, int32 type).
    using DirectorSetModeFunction = auto(__fastcall*)(std::uint32_t, std::int32_t) -> void;

    // Engine function of the debug director: void(void* block, uint8 fly), flying or static camera.
    using DebugSetFlyingFunction = auto(__fastcall*)(void*, std::uint8_t) -> void;
}