export module Engine.Match.Type:LobbyProbe;

import Engine.Base.Memory.Type;
import std;

namespace
{
    using Engine::Base::Memory::Type::Signature::Signature;
}

// Addresses and values of the lobby probe, all read from MCC-Win64-Shipping.exe 1.3528.0.0 (rvas of that build).
export namespace Engine::Match::Type::LobbyProbe
{
    // File of the Artemis storage folder that turns the probe on. Only its existence counts, and it is looked for once per process.
    inline constexpr const char* k_ProbeSwitchFile{ "lobby_probe.on" };

    // Link time of the build the rvas belong to, from the header of its image. It is what proves the rvas of the globals, which have no
    // prologue to compare.
    inline constexpr std::uint32_t k_ProbeBuildTimestamp{ 0x68A0E5D7 };

    // Offsets of the image header: the offset of the NT header, and the link time inside it.
    inline constexpr std::uint32_t k_NtHeaderOffset{ 0x3C };
    inline constexpr std::uint32_t k_NtTimestampOffset{ 0x8 };

    // Signature of the function a click on a game of the Custom Games menu calls (0x32b7e4): checks that the game is installed, sets its
    // default map and writes the lobby mode.
    // param controller: Holds the game at k_ControllerTitleOffset.
    // param isCreate: With the feature 0x4d on it asks for the Create screen instead of the lobby. The click always passes 0.
    // param isMods: 1 for the entry of the mods of the game.
    using OpenCustomGamesFunction = auto(__fastcall*)(void* controller, std::uint8_t isCreate, std::uint8_t isMods) -> void;

    // Signature of the function that starts the sign in of a user, called by the "press start" screen (0x38c928).
    using StartSignInFunction = auto(__fastcall*)(void* signIn, std::int32_t user) -> void;

    // Signature of the getter of the map id of a session (0x34d3b0).
    // return: The map id inside the properties of the session, or the empty id at k_EmptyMapIdRva if it has no properties.
    // note: It only reads. The getter of the session object itself (0x34cef8) allocates it on the first call, so the probe reads the two
    // globals instead.
    using GetSessionMapFunction = auto(__fastcall*)(const void* session) -> const std::byte*;

    inline constexpr std::uint32_t k_OpenCustomGamesRva{ 0x32B7E4 };
    inline constexpr std::uint32_t k_StartSignInRva{ 0x38C928 };
    inline constexpr std::uint32_t k_GetSessionMapRva{ 0x34D3B0 };

    // The prologue must begin exactly at the rva.
    inline constexpr std::uint32_t k_LobbyProbeWindow{ 0 };

    inline constexpr Signature k_OpenCustomGamesPrologue
    {
        "OpenCustomGamesPrologue",
        "48 8B C4 48 89 58 08 48 89 70 10 48 89 78 18 4C 89 70 20 55 48 8B EC 48 83 EC 50 48 8B D9 41 8A F8 8B 49 4C 40 8A F2 83 F9 FF"
    };

    inline constexpr Signature k_StartSignInPrologue
    {
        "StartSignInPrologue",
        "48 8B C4 55 57 41 56 48 8D 68 A1 48 81 EC B0 00 00 00 48 C7 45 07 FE FF FF FF"
    };

    // The displacements are the imports of HaloNetworkLayer_Ship.dll and the empty map id.
    inline constexpr Signature k_GetSessionMapPrologue
    {
        "GetSessionMapPrologue",
        "48 83 EC 28 83 39 00 75 08 FF 15 ?? ?? ?? ?? EB 06 FF 15 ?? ?? ?? ?? 48 85 C0 74 08 48 05 B3 00 00 00 EB 07 48 8D 05"
    };

    // Game chosen in the menu (6 = Reach), inside the controller of the click.
    inline constexpr std::size_t k_ControllerTitleOffset{ 0x4C };

    // Globals of MCC.
    inline constexpr std::uint32_t k_UiStateManagerRva{ 0x4001648 };
    inline constexpr std::uint32_t k_ScreenManagerRva{ 0x4004230 };
    inline constexpr std::uint32_t k_LocalSessionRva{ 0x4001518 };
    inline constexpr std::uint32_t k_SquadSessionRva{ 0x4001510 };
    inline constexpr std::uint32_t k_EmptyMapIdRva{ 0x327C880 };
    inline constexpr std::uint32_t k_LifecycleStateRva{ 0x3F925E8 };
    inline constexpr std::uint32_t k_SquadStateRva{ 0x3F92790 };
    inline constexpr std::uint32_t k_BootDoneRva{ 0x4000AD8 };
    inline constexpr std::uint32_t k_FirstTimeDoneRva{ 0x4001640 };
    inline constexpr std::uint32_t k_OldDialogRva{ 0x4000B9F };
    inline constexpr std::uint32_t k_SignInRva{ 0x4001578 };
    inline constexpr std::uint32_t k_OnlineRva{ 0x4000D08 };

    // UI state manager: the current state and the one that waits for it to leave. Each state is an object with its phase after the vtable.
    inline constexpr std::size_t k_UiCurrentStateOffset{ 0x0 };
    inline constexpr std::size_t k_UiPendingStateOffset{ 0x8 };
    inline constexpr std::size_t k_UiStatePhaseOffset{ 0x8 };

    // Sign in: its state, and whether one is running.
    inline constexpr std::size_t k_SignInStateOffset{ 0xE0 };
    inline constexpr std::size_t k_SignInRunningOffset{ 0x1E4 };

    // Online layer: 0 online or 1 LAN, and the state of the connection (2 = connected).
    inline constexpr std::size_t k_OnlineKindOffset{ 0xE88 };
    inline constexpr std::size_t k_OnlineStateOffset{ 0xD38 };

    // Properties of a session: the game (low four bits, 15 = none), the lobby mode (low five bits) and the map id.
    inline constexpr std::size_t k_SessionTitleOffset{ 0x1E };
    inline constexpr std::uint8_t k_SessionTitleMask{ 0xF };
    inline constexpr std::size_t k_SessionModeOffset{ 0x20 };
    inline constexpr std::uint8_t k_SessionModeMask{ 0x1F };
    inline constexpr std::size_t k_SessionMapOffset{ 0xB3 };
    inline constexpr std::size_t k_SessionMapSize{ 16 };

    // Screen manager: it holds two groups with the same layout, the screens at +0x0 and the overlays at +0x10. FindScreen (0x8aefb4) walks
    // the two lists of the first and its twin for the overlays (0x8af038) the ones of the second.
    // The first list of a group links the screens themselves: a link points k_ScreenLinkOffset bytes into its screen, and the list ends at
    // the group. The second one has nodes apart, with the screen inside.
    inline constexpr std::size_t k_OverlayGroupOffset{ 0x10 };
    inline constexpr std::size_t k_ScreenLinkOffset{ 0x8 };
    inline constexpr std::size_t k_ScreenNextOffset{ 0x10 };
    inline constexpr std::size_t k_ScreenNameOffset{ 0x58 };
    inline constexpr std::size_t k_ScreenNodesOffset{ 0x58 };
    inline constexpr std::size_t k_ScreenNodeNextOffset{ 0x8 };
    inline constexpr std::size_t k_ScreenNodeScreenOffset{ 0x10 };

    // Characters read of the name of a screen, and most screens read of one list.
    inline constexpr std::size_t k_ScreenNameSize{ 64 };
    inline constexpr std::size_t k_MaxProbeScreens{ 32 };

    // State of the UI and the rva of its vtable, which is how the probe tells which one an object is.
    struct UiStateEntry
    {
        std::int32_t Id{ 0 };
        std::uint32_t VtableRva{ 0 };
    };

    // The 24 states MCC registers at boot (0x3cf0b0): 3 is the main menu, 4 "press start", 7 the boot movie and 10 the custom games lobby.
    inline constexpr std::array<UiStateEntry, 24> k_UiStates{ {
        { .Id = 1, .VtableRva = 0x32ABC10 },
        { .Id = 2, .VtableRva = 0x32A74C0 },
        { .Id = 3, .VtableRva = 0x32ABCD0 },
        { .Id = 4, .VtableRva = 0x32ABC90 },
        { .Id = 5, .VtableRva = 0x32ABA90 },
        { .Id = 6, .VtableRva = 0x32AB7D0 },
        { .Id = 7, .VtableRva = 0x32ABD10 },
        { .Id = 8, .VtableRva = 0x32ABC50 },
        { .Id = 9, .VtableRva = 0x32ABAD0 },
        { .Id = 10, .VtableRva = 0x32ABA10 },
        { .Id = 11, .VtableRva = 0x32ABA50 },
        { .Id = 12, .VtableRva = 0x32AB810 },
        { .Id = 13, .VtableRva = 0x32ABB90 },
        { .Id = 14, .VtableRva = 0x32ABBD0 },
        { .Id = 15, .VtableRva = 0x32AB850 },
        { .Id = 16, .VtableRva = 0x32ABB10 },
        { .Id = 17, .VtableRva = 0x32ABB50 },
        { .Id = 18, .VtableRva = 0x32AB8D0 },
        { .Id = 19, .VtableRva = 0x32AB890 },
        { .Id = 20, .VtableRva = 0x32AB990 },
        { .Id = 21, .VtableRva = 0x32AB9D0 },
        { .Id = 22, .VtableRva = 0x32AB910 },
        { .Id = 23, .VtableRva = 0x32AB950 },
        { .Id = 24, .VtableRva = 0x32AB790 },
    } };

    // Value of a field that could not be read: no session properties, or an object that is none of the 24 states.
    inline constexpr std::int32_t k_ProbeUnknown{ -1 };

    // One of the two states of the manager. Id 0 = there is none.
    struct ProbeState
    {
        std::int32_t Id{ 0 };
        // 1 entering, 2 active, 3 leaving.
        std::int32_t Phase{ 0 };

        auto operator==(const ProbeState&) const -> bool = default;
    };

    // What the properties of a session say. Unknown when the session has none.
    struct ProbeSession
    {
        // 0 main menu, 6 custom games, 10 Forge, 12 theater, 16 Create.
        std::int32_t Mode{ k_ProbeUnknown };
        std::int32_t Title{ k_ProbeUnknown };
        std::array<std::uint8_t, k_SessionMapSize> Map{};

        auto operator==(const ProbeSession&) const -> bool = default;
    };

    // Field of a snapshot of a probe, as the log writes it.
    struct ProbeField
    {
        std::string_view Name{};
        std::string Value{};
    };

    // Open screen or overlay of MCC.
    struct ProbeScreen
    {
        // List it is in: screen, screen2, overlay or overlay2 (the second list of each group).
        std::string_view List{};
        // "?" if it cannot be read or is not text.
        std::string Name{};
        std::uintptr_t Address{ 0 };
    };

    // Everything the probe compares on every frame.
    struct ProbeSnapshot
    {
        ProbeState Current{};
        ProbeState Pending{};
        ProbeSession Local{};
        ProbeSession Squad{};
        std::int32_t Lifecycle{ 0 };
        std::int32_t SquadState{ 0 };
        std::int32_t BootDone{ 0 };
        std::int32_t FirstTimeDone{ 0 };
        std::int32_t OldDialog{ 0 };
        std::int32_t SignInState{ 0 };
        std::int32_t SignInRunning{ 0 };
        std::int32_t OnlineKind{ 0 };
        std::int32_t OnlineState{ 0 };

        auto operator==(const ProbeSnapshot&) const -> bool = default;
    };
}