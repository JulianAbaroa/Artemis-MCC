export module Engine.Match.Type:FilmProbe;

import :LobbyProbe;

import Engine.Base.Memory.Type;
import std;

namespace
{
    using Engine::Base::Memory::Type::Signature::Signature;
}

// Addresses and values of the film probe (DA0548): how MCC opens a film of Reach from the Theater screen, how the film ends and where MCC goes
// after it. The rvas of MCC are of MCC-Win64-Shipping.exe 1.3528.0.0 and the ones of Reach of the haloreach.dll that comes with it.
export namespace Engine::Match::Type::FilmProbe
{
    // File of the Artemis storage folder that turns the probe on. Only its existence counts, and it is looked for once per process.
    inline constexpr const char* k_FilmProbeSwitchFile{ "film_probe.on" };

    // Link time of the haloreach.dll the rvas belong to, from the header of its image.
    inline constexpr std::uint32_t k_ReachBuildTimestamp{ 0x68A0EFE1 };

    // Signature of the function the Theater button of the menu calls (0x32c42c): writes the lobby mode 12 and nothing else.
    // param controller: MCC passes it but the function does not read it.
    using OpenTheatreFunction = auto(__fastcall*)(void* controller) -> void;

    // Signature of the START of the Theater screen (0x35b3ec): starts the countdown of the film whose id the screen holds.
    using StartFilmFunction = auto(__fastcall*)(void* screen) -> void;

    // Signature of the function that leaves the running game (0x1edbe4), the one the pause menu calls.
    using LeaveGameFunction = auto(__fastcall*)() -> void;

    // Signature of the function that moves the new films to the Movie folder and deletes the oldest ones over the limit (0x47b300).
    // return: A bool its caller keeps.
    using MoveFilmsFunction = auto(__fastcall*)() -> bool;

    // Signature of the entry the game module calls to tell something to MCC (0x1e65b4, entry 3 of the system interface).
    // param third, fourth: MCC reads neither, but the game module may pass them.
    using EngineEventFunction = auto(__fastcall*)(void* systemInterface, std::int32_t event, std::uint64_t third, std::uint64_t fourth) -> void;

    // Signature of the entry the game module calls when it ends (0x1e6424, entry 4 of the system interface).
    // param code: 0 for a normal end, 4 or 12 for a film that fails.
    // param reason: Text of the reason, or null.
    using EngineEndFunction = auto(__fastcall*)(void* systemInterface, std::int32_t code, const char* reason) -> void;

    inline constexpr std::uint32_t k_OpenTheatreRva{ 0x32C42C };
    inline constexpr std::uint32_t k_StartFilmRva{ 0x35B3EC };
    inline constexpr std::uint32_t k_LeaveGameRva{ 0x1EDBE4 };
    inline constexpr std::uint32_t k_MoveFilmsRva{ 0x47B300 };
    inline constexpr std::uint32_t k_EngineEventRva{ 0x1E65B4 };
    inline constexpr std::uint32_t k_EngineEndRva{ 0x1E6424 };

    // The prologue must begin exactly at the rva.
    inline constexpr std::uint32_t k_FilmProbeWindow{ 0 };

    inline constexpr Signature k_OpenTheatrePrologue
    {
        "OpenTheatrePrologue",
        "48 83 EC 28 B9 01 00 00 00 E8 ?? ?? ?? ?? BA 0C 00 00 00 48 8B C8 48 83 C4 28 E9"
    };

    inline constexpr Signature k_StartFilmPrologue
    {
        "StartFilmPrologue",
        "48 8B C4 55 48 8D 68 A1 48 81 EC C0 00 00 00 48 C7 45 17 FE FF FF FF 48 89 58 08 48 89 70 18 48 89 78 20 48 8B F9"
    };

    inline constexpr Signature k_LeaveGamePrologue
    {
        "LeaveGamePrologue",
        "48 83 EC 28 80 3D ?? ?? ?? ?? 00 75 20 48 8B 0D ?? ?? ?? ?? C6 05 ?? ?? ?? ?? 01 48 85 C9 74 0D"
    };

    inline constexpr Signature k_MoveFilmsPrologue
    {
        "MoveFilmsPrologue",
        "48 8B C4 55 41 54 41 55 41 56 41 57 48 8D A8 F8 FE FF FF 48 81 EC E0 01 00 00 48 C7 44 24 60 FE FF FF FF"
    };

    inline constexpr Signature k_EngineEventPrologue
    {
        "EngineEventPrologue",
        "48 8B C4 57 48 83 EC 30 48 C7 40 E8 FE FF FF FF 48 89 58 08 48 89 68 18 48 89 70 20 8B F2 48 8D 2D"
    };

    inline constexpr Signature k_EngineEndPrologue
    {
        "EngineEndPrologue",
        "48 8B C4 55 56 57 48 8B EC 48 81 EC 80 00 00 00 48 C7 45 B0 FE FF FF FF 48 89 58 20 48 8B 05"
    };

    // Globals of MCC.
    inline constexpr std::uint32_t k_LoaderRva{ 0x4000BC8 };
    inline constexpr std::uint32_t k_ContentManagerRva{ 0x40016C0 };
    inline constexpr std::uint32_t k_EndCodeRva{ 0x4000B70 };
    inline constexpr std::uint32_t k_HasEndedRva{ 0x4000B75 };
    inline constexpr std::uint32_t k_IsLeaveSentRva{ 0x4000B9A };

    // Loader of the game: the phase it asks for and the one it is in (0 nothing, 1 loading, 2 in the game, 3 closing).
    inline constexpr std::size_t k_LoaderTargetOffset{ 0x2BFD8 };
    inline constexpr std::size_t k_LoaderPhaseOffset{ 0x2BFDC };
    inline constexpr std::int32_t k_InGameLoaderPhase{ 2 };

    // Configuration of the game MCC launches: its mode, and the path of the film as a string of MCC.
    inline constexpr std::size_t k_GameModeOffset{ 0x64 };
    inline constexpr std::size_t k_LaunchPathOffset{ 0x2C098 };
    inline constexpr std::int32_t k_FilmGameMode{ 7 };

    // String of MCC: its length and its characters.
    inline constexpr std::size_t k_StringLengthOffset{ 0x14 };
    inline constexpr std::size_t k_StringTextOffset{ 0x18 };

    // Theater screen: its name, the step of its opening (5 = the list is ready), the id of the chosen film and whether there are films.
    inline constexpr std::string_view k_TheatreScreenName{ "Theatre" };
    inline constexpr std::size_t k_TheatreHasFilmsOffset{ 0x240 };
    inline constexpr std::size_t k_TheatreFilmIdOffset{ 0xFF4 };
    inline constexpr std::size_t k_TheatreStepOffset{ k_TheatreFilmIdOffset - sizeof(std::int32_t) };
    inline constexpr std::int32_t k_TheatreReadyStep{ 5 };

    // Content on this PC: the first provider of the content manager. It has a list per kind of content and game, and each list is a ring of
    // nodes that ends at its head.
    inline constexpr std::size_t k_LocalProviderOffset{ 0x8 };
    inline constexpr std::size_t k_ContentListsOffset{ 0x588 };
    inline constexpr std::size_t k_ContentListSize{ 0x10 };
    inline constexpr std::size_t k_ContentKindCount{ 4 };
    inline constexpr std::size_t k_FilmContentKind{ 2 };
    inline constexpr std::size_t k_ContentGameCount{ 7 };
    inline constexpr std::size_t k_ContentNextOffset{ 0x8 };
    inline constexpr std::size_t k_ContentItemOffset{ 0x10 };

    // Item of a film: its id (made again on every listing), whether MCC could not read it, its path as a string of MCC, its kind (1 campaign,
    // 2 firefight, 3 multiplayer) and its length in seconds.
    inline constexpr std::size_t k_FilmIdOffset{ 0x24 };
    inline constexpr std::size_t k_FilmIsCorruptOffset{ 0xF4 };
    inline constexpr std::size_t k_FilmPathOffset{ 0x1F8 };
    inline constexpr std::size_t k_FilmKindOffset{ 0x468 };
    inline constexpr std::size_t k_FilmSecondsOffset{ k_FilmKindOffset + 0x28 };
    inline constexpr std::size_t k_FilmIdSize{ 16 };

    // Most films read of one list, most characters of a path and characters read of the reason of an end.
    inline constexpr std::size_t k_MaxProbeFilms{ 64 };
    inline constexpr std::uint32_t k_MaxProbePath{ 512 };
    inline constexpr std::size_t k_EndReasonSize{ 64 };

    // Globals of Reach: the state of the film being played.
    // The reader: -1 without a film, 0 while it reads it.
    inline constexpr std::uint32_t k_FilmReaderRva{ 0x276EAD8 };
    // How much of the film is read, and how much there is. The film is read whole when they are equal.
    inline constexpr std::uint32_t k_FilmReadRva{ 0x276EF3C };
    inline constexpr std::uint32_t k_FilmRequiredRva{ 0x278E390 };
    inline constexpr std::uint32_t k_FilmFrameRva{ 0x275A228 };
    // The speed (0 = paused, and at the end of the film), and who wrote it.
    inline constexpr std::uint32_t k_FilmScaleRva{ 0x278EE3C };
    inline constexpr std::uint32_t k_FilmScaleSourceRva{ 0x278EE40 };
    inline constexpr std::uint32_t k_FilmIsLeavingRva{ 0x278EE42 };
    // The frame a jump goes to and the index of a forced one. -1 without a jump.
    inline constexpr std::uint32_t k_FilmSeekFrameRva{ 0x278EE48 };
    inline constexpr std::uint32_t k_FilmJumpIndexRva{ 0x278EE54 };
    inline constexpr std::uint32_t k_FilmHasErrorRva{ 0x278EE88 };
    inline constexpr std::uint32_t k_FilmErrorCodeRva{ 0x278EE8C };
    // Oldest version of the options of a match the game accepts. Written when the game module starts.
    inline constexpr std::uint32_t k_FilmMinVersionRva{ 0xD21444 };

    // UI states MCC only goes through: 8 while the game closes and 19 while it loads or runs.
    inline constexpr std::int32_t k_ClosingUiState{ 8 };
    inline constexpr std::int32_t k_InGameUiState{ 19 };

    // How long the UI must stay in one state after a film to say that MCC came back to it.
    inline constexpr std::chrono::milliseconds k_ReturnSettleTime{ 1000 };

    // Id MCC gives to a film when it lists it.
    struct FilmId
    {
        std::array<std::uint8_t, k_FilmIdSize> Bytes{};

        auto operator==(const FilmId&) const -> bool = default;
    };

    // What MCC and Reach say about the film, without what changes on every frame. The probe compares it with the last one.
    struct FilmProbeSnapshot
    {
        Engine::Match::Type::LobbyProbe::ProbeState Current{};
        Engine::Match::Type::LobbyProbe::ProbeState Pending{};
        std::int32_t Lifecycle{ 0 };
        std::int32_t SquadState{ 0 };
        std::int32_t LoaderPhase{ 0 };
        std::int32_t LoaderTarget{ 0 };
        std::int32_t GameMode{ 0 };
        std::int32_t EndCode{ 0 };
        std::int32_t HasEnded{ 0 };
        std::int32_t IsLeaveSent{ 0 };
        // Zeros while the Theater screen is closed.
        std::int32_t TheatreStep{ 0 };
        std::int32_t TheatreHasFilms{ 0 };
        FilmId TheatreFilm{};
        // Zeros while no game of Reach is loaded.
        std::int32_t Reader{ 0 };
        std::int32_t IsRead{ 0 };
        float Scale{ 0.0f };
        std::int32_t ScaleSource{ 0 };
        std::int32_t IsLeaving{ 0 };
        std::int32_t SeekFrame{ 0 };
        std::int32_t JumpIndex{ 0 };
        std::int32_t HasError{ 0 };
        std::int32_t ErrorCode{ 0 };
        std::int32_t MinVersion{ 0 };

        auto operator==(const FilmProbeSnapshot&) const -> bool = default;
    };

    // Where the film being played is. It changes on every frame, so the probe only logs it from time to time.
    struct FilmProgress
    {
        std::int32_t Frame{ 0 };
        std::int32_t Read{ 0 };
        std::int32_t Required{ 0 };
        float Scale{ 0.0f };
    };

    // Film of the list of the Theater screen.
    struct ProbeFilm
    {
        std::size_t Game{ 0 };
        FilmId Id{};
        std::string Path{};
        std::int32_t IsCorrupt{ 0 };
        std::int32_t Kind{ 0 };
        std::int32_t Seconds{ 0 };
    };

    // Follows the end of a film until MCC settles in a screen.
    struct FilmReturn
    {
        // A game is loaded, and it is a film.
        bool IsRunning{ false };
        bool IsFilm{ false };
        // The film ended and MCC has not settled yet.
        bool IsWaiting{ false };
        std::chrono::milliseconds EndTime{ 0 };
        // The state MCC is in while it settles, and since when.
        Engine::Match::Type::LobbyProbe::ProbeState Ui{};
        std::chrono::milliseconds UiTime{ 0 };
    };
}