export module Engine.Match.Type:LobbyOpen;

import :LobbyProbe;
import :FilmProbe;

import Engine.Base.Memory.Type;
import std;

namespace
{
    using Engine::Base::Memory::Type::Signature::Signature;
    using Engine::Match::Type::FilmProbe::OpenTheatreFunction;
    using Engine::Match::Type::LobbyProbe::GetSessionMapFunction;
    using Engine::Match::Type::LobbyProbe::OpenCustomGamesFunction;
    using Engine::Match::Type::LobbyProbe::ProbeSnapshot;
    using Engine::Match::Type::LobbyProbe::StartSignInFunction;
}

// Addresses and values of the opening of the custom games lobby and of the Theater, all read from MCC-Win64-Shipping.exe 1.3528.0.0. The two functions it calls
// to act and the state it looks at are the ones of the lobby probe.
export namespace Engine::Match::Type::LobbyOpen
{
    // What the lookup of the default maps of a game fills in: the first and the last entry of the maps of a kind. MCC takes the first one.
    struct MapRange
    {
        std::uint8_t Kind{ 0 };
        std::uint8_t Index{ 0 };
        const std::byte* Begin{ nullptr };
        const std::byte* End{ nullptr };
    };

    static_assert(sizeof(MapRange) == 0x18);

    // Signature of the lookup of the default maps of a game (0x210a50).
    // return: Whether the game has maps loaded.
    // note: It writes only the range. The function of the click (0x32b7e4) calls it too, but reads the first map without looking at the
    // answer, so with an empty list MCC crashes.
    using FindDefaultMapsFunction = auto(__fastcall*)(void* catalog, std::int32_t title, MapRange* range) -> bool;

    // Signature of the check of an installed game (0x3c34fc), which the function of the click makes first.
    // param part: 1 for the multiplayer of the game.
    // note: It only asks. When it says no the click shows a dialog to install the game, so it is asked before.
    using IsGameInstalledFunction = auto(__fastcall*)(std::int32_t game, std::int32_t part) -> bool;

    // Functions of MCC the opening calls, and the base of its image.
    struct LobbyOpenFunctions
    {
        std::uintptr_t ModuleBase{ 0 };
        StartSignInFunction StartSignIn{ nullptr };
        OpenCustomGamesFunction OpenCustomGames{ nullptr };
        GetSessionMapFunction GetSessionMap{ nullptr };
        FindDefaultMapsFunction FindDefaultMaps{ nullptr };
        IsGameInstalledFunction IsGameInstalled{ nullptr };
        // Null if it was not found: then only the lobby can be opened.
        OpenTheatreFunction OpenTheatre{ nullptr };
    };

    inline constexpr std::uint32_t k_FindDefaultMapsRva{ 0x210A50 };
    inline constexpr std::uint32_t k_IsGameInstalledRva{ 0x3C34FC };

    inline constexpr Signature k_FindDefaultMapsPrologue
    {
        "FindDefaultMapsPrologue",
        "40 53 48 83 EC 20 49 8B D8 E8 ?? ?? ?? ?? 83 38 FF 74 0B 48 8B D3 48 8B C8 E8 ?? ?? ?? ?? 33 C0 48 39 43 08 74 08 48 39 43 10"
    };

    // The displacement is the global of the installer.
    inline constexpr Signature k_IsGameInstalledPrologue
    {
        "IsGameInstalledPrologue",
        "48 89 5C 24 08 57 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 8B FA 8B D9 80 B8 EF 00 00 00 00 75 2A"
    };

    // Kind of the maps a click asks for.
    inline constexpr std::uint8_t k_DefaultMapKind{ 1 };

    // Globals the function of the click uses without checking them: the catalog of maps, the configuration of the match, the installer and
    // the table of installed games (read only while the byte of the installer is set).
    inline constexpr std::uint32_t k_MapCatalogRva{ 0x4000C40 };
    inline constexpr std::uint32_t k_GameConfigurationRva{ 0x4001658 };
    inline constexpr std::uint32_t k_InstallerRva{ 0x4001628 };
    inline constexpr std::uint32_t k_InstalledGamesRva{ 0x4000BC0 };
    inline constexpr std::size_t k_InstallerCheckOffset{ 0xEF };

    // Another user waits to be activated: "press start" has the dialog that asks for it on top, and takes no key until it is answered. It is so
    // while the byte is set and the user is k_NoWaitingUser.
    inline constexpr std::uint32_t k_IsUserWaitingRva{ 0x3F92698 };
    inline constexpr std::uint32_t k_WaitingUserRva{ 0x3F92660 };
    inline constexpr std::int64_t k_NoWaitingUser{ -1 };

    // Controller of the menu: only its game is read, so a block of zeros with the game in it stands for it.
    inline constexpr std::size_t k_ControllerSize{ 0x50 };
    inline constexpr std::int32_t k_ReachTitle{ 6 };

    // Reach and its multiplayer, as the installer counts them.
    inline constexpr std::int32_t k_ReachInstallId{ 6 };
    inline constexpr std::int32_t k_MultiplayerPart{ 1 };

    // User of the sign in as "press start" passes it: the device in use, which is the keyboard from the boot on.
    inline constexpr std::int32_t k_ActiveUser{ -1 };

    // States of the UI, its active phase, and the lobby mode of the main menu.
    inline constexpr std::int32_t k_MainMenuState{ 3 };
    inline constexpr std::int32_t k_PressStartState{ 4 };
    inline constexpr std::int32_t k_TheatreState{ 18 };
    inline constexpr std::int32_t k_ActivePhase{ 2 };
    inline constexpr std::int32_t k_MainMenuMode{ 0 };

    // States of the squad with which MCC deduces the screen from the lobby mode: established as host, and the two of a host migration.
    inline constexpr std::array<std::int32_t, 3> k_SquadHostStates{ 8, 10, 11 };

    // How long MCC must be quiet in a screen before the call that belongs to it.
    inline constexpr std::chrono::milliseconds k_QuietTime{ 1000 };

    // Open screens as the probe lists them. The ones of "screen2" are still opening or closing.
    inline constexpr std::string_view k_PressStartScreen{ "screen:PressStart" };
    inline constexpr std::string_view k_MainMenuScreen{ "screen:MainMenuBeta" };
    inline constexpr std::string_view k_DialogScreenSuffix{ ":DialogBox" };

    // What a tool asks for: the custom games lobby of Reach, its Theater, or, in the FilmOpenStore, a film of the Theater already playing or MCC back in its
    // menus after one.
    enum class LobbyOpenTarget : std::uint8_t
    {
        CustomGames,
        Theatre,
        Film,
        LeaveFilm
    };

    enum class LobbyOpenState : std::uint8_t
    {
        Idle,
        Working,
        Ready,
        Failed
    };

    // Why a film could not be opened, for the ones a queue tells apart. The message says the rest.
    enum class LobbyOpenProblem : std::uint8_t
    {
        // Before START was pressed: whatever MCC runs is not the film.
        None,
        // MCC does not have it in its list.
        NotListed,
        // MCC closed it while it loaded.
        Closed,
        // After START was pressed: MCC may still open it.
        Started
    };

    // Request of a tool to open something. Number tells a request from the one before.
    struct LobbyOpenRequest
    {
        std::uint64_t Number{ 0 };
        std::chrono::steady_clock::time_point Time{};
        std::string Id{};
        LobbyOpenTarget Target{ LobbyOpenTarget::CustomGames };
        // Name of the file in the Movie folder. Only for a film.
        std::string Film{};
    };

    // Where the last request is, for the tool that made it.
    struct LobbyOpenStatus
    {
        std::string Id{};
        LobbyOpenState State{ LobbyOpenState::Idle };
        std::string Message{};
        LobbyOpenProblem Problem{ LobbyOpenProblem::None };
    };

    // What is seen of MCC on a frame.
    struct LobbyOpenFacts
    {
        ProbeSnapshot Snapshot{};
        std::vector<std::string> Screens{};

        LobbyOpenTarget Target{ LobbyOpenTarget::CustomGames };

        // What was asked for is open: the lobby as the bench reports it (lobbyReady), or the Theater.
        bool IsLobbyReady{ false };

        // "Press start" asks whether to activate another user.
        bool IsUserWaiting{ false };

        // The globals each of the two calls needs are there.
        bool CanSignIn{ false };
        bool CanOpenLobby{ false };
    };

    // Screen from which one of the two calls can be made.
    enum class LobbyOpenPlace : std::uint8_t
    {
        None,
        PressStart,
        MainMenu
    };

    // What was already done for a request.
    struct LobbyOpenProgress
    {
        std::uint64_t Number{ 0 };

        // Place MCC is quiet in, and since when.
        LobbyOpenPlace Place{ LobbyOpenPlace::None };
        std::chrono::steady_clock::time_point PlaceSince{};

        std::uint32_t SignInCount{ 0 };
        std::chrono::steady_clock::time_point SignInTime{};

        // What the request last waited for, to tell it if the time ends.
        std::string Waiting{};

        // The function of the click on Reach or on the Theater is called once per request.
        bool IsLobbyCalled{ false };
        std::chrono::steady_clock::time_point LobbyCallTime{};
    };

    enum class LobbyOpenAction : std::uint8_t
    {
        None,
        SignIn,
        OpenLobby
    };

    // What to do on a frame, and what to tell about it.
    struct LobbyOpenStep
    {
        LobbyOpenAction Action{ LobbyOpenAction::None };
        LobbyOpenState State{ LobbyOpenState::Working };
        std::string Message{};
    };
}