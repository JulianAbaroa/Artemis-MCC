export module Engine.Match.Type:FilmStall;

import std;

export namespace Engine::Match::Type::FilmStall
{
    // What a film that stands still looks like (BOT5).
    enum class FilmStallKind : std::uint8_t
    {
        // It moves.
        None,
        // Present goes on: a pause, or the engine waiting for the film.
        Paused,
        // No Present: MCC does not draw.
        NotDrawing
    };

    // How long the film and Present must stand still to say so.
    inline constexpr std::chrono::seconds k_StallNotice{ 5 };

    // How long Present must go on after the film stopped to call it a pause. Both stop at about the same time when MCC does not draw.
    inline constexpr std::chrono::seconds k_PauseNotice{ 1 };

    // The frames the threads of Present and of the game made, and which threads they are. 0 before the first one.
    struct FrameBeats
    {
        std::uint64_t PresentFrames{ 0 };
        std::uint32_t PresentThread{ 0 };
        std::uint64_t GameFrames{ 0 };
        std::uint32_t GameThread{ 0 };
    };

    // The window of MCC.
    struct WindowSight
    {
        // The thread that made it, 0 if it was not found.
        std::uint32_t Thread{ 0 };
        bool IsForeground{ false };
        bool IsMinimized{ false };
        // It does not attend its messages.
        bool IsHung{ false };

        auto operator==(const WindowSight&) const -> bool = default;
    };

    // What the watch saw of the film that is playing.
    struct FilmStallProgress
    {
        FilmStallKind Kind{ FilmStallKind::None };

        std::int32_t Frame{ 0 };
        std::chrono::steady_clock::time_point FrameTime{};

        FrameBeats Beats{};
        std::chrono::steady_clock::time_point PresentTime{};
        std::chrono::steady_clock::time_point GameTime{};

        // The window of the last line of the log.
        WindowSight Window{};
    };

    // Quadwords of the stack of a thread that are copied, and calls of it that are written.
    inline constexpr std::size_t k_StackWords{ 8192 };
    inline constexpr std::size_t k_StackCalls{ 32 };

    // Bytes of the longest x64 call instruction. A return address has one that ends right before it.
    inline constexpr std::size_t k_LongestCall{ 7 };

    // "call rel32", and "call r/m64": the opcode, its /2 in the ModRM byte and the values of ModRM and SIB that change its length.
    inline constexpr std::uint8_t k_CallRelativeOpcode{ 0xE8 };
    inline constexpr std::size_t k_CallRelativeSize{ 5 };
    inline constexpr std::uint8_t k_CallIndirectOpcode{ 0xFF };
    inline constexpr std::uint8_t k_CallIndirectExtension{ 2 };
    inline constexpr std::uint8_t k_ModRmFieldMask{ 0x7 };
    inline constexpr std::uint8_t k_ModRmSib{ 4 };
    inline constexpr std::uint8_t k_ModRmDisplacementOnly{ 5 };
}