export module Engine.Match.Type:FilmOpen;

import :LobbyProbe;
import :FilmProbe;
import :LobbyOpen;

import std;

namespace
{
    using Engine::Match::Type::FilmProbe::LeaveGameFunction;
    using Engine::Match::Type::FilmProbe::StartFilmFunction;
    using Engine::Match::Type::LobbyOpen::GetMenuSessionFunction;
    using Engine::Match::Type::LobbyOpen::LobbyOpenProblem;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenStatus;
    using Engine::Match::Type::LobbyOpen::SetLobbyModeFunction;
    using Engine::Match::Type::LobbyProbe::ProbeSnapshot;
}

// Addresses and values of the opening of a film of the Theater and of the way out of it (BOT4), read from MCC-Win64-Shipping.exe 1.3528.0.0.
export namespace Engine::Match::Type::FilmOpen
{
    // Functions of MCC the opening calls, and the base of its image.
    struct FilmOpenFunctions
    {
        std::uintptr_t ModuleBase{ 0 };
        StartFilmFunction StartFilm{ nullptr };
        GetMenuSessionFunction GetMenuSession{ nullptr };
        SetLobbyModeFunction SetLobbyMode{ nullptr };
        LeaveGameFunction LeaveGame{ nullptr };
    };

    // What is seen of MCC on a frame.
    struct FilmOpenFacts
    {
        ProbeSnapshot Snapshot{};
        std::vector<std::string> Screens{};
        std::int32_t LoaderPhase{ 0 };
        std::int32_t GameMode{ 0 };
        std::int32_t EndCode{ 0 };
        // Step of the Theater screen, 0 while it is closed.
        std::int32_t TheatreStep{ 0 };
        // How the way to the Theater goes.
        LobbyOpenStatus Menu{};
    };

    // What was already done for a request.
    struct FilmOpenProgress
    {
        std::uint64_t Number{ 0 };

        // The Theater was asked for, and it has not been left since.
        bool IsMenuAsked{ false };

        // MCC lists the films when the Theater opens. A film that is not listed takes MCC back to the main menu once, to list them again.
        bool HasGoneBack{ false };
        bool IsGoingBack{ false };

        // The first look of a request to leave the film. The limit counts from it and not from the request: when MCC stops drawing this thread stops too, and
        // the time it lost would end the request before the film is left.
        std::optional<std::chrono::steady_clock::time_point> LeaveSince{};

        // The film was left. Once per request.
        bool IsLeaveCalled{ false };

        // Since when the Theater is quiet with its list ready, or, after a film, MCC in one of its menus.
        std::optional<std::chrono::steady_clock::time_point> QuietSince{};

        // START was pressed, and MCC was seen loading after it.
        bool IsStarted{ false };
        std::chrono::steady_clock::time_point StartTime{};
        bool IsLoading{ false };

        // What the request last waited for, to tell it if the time ends.
        std::string Waiting{};
    };

    enum class FilmOpenAction : std::uint8_t
    {
        None,
        OpenTheatre,
        ChooseFilm,
        LeaveFilm
    };

    // What to do on a frame, and what to tell about it.
    struct FilmOpenStep
    {
        FilmOpenAction Action{ FilmOpenAction::None };
        LobbyOpenState State{ LobbyOpenState::Working };
        std::string Message{};
        LobbyOpenProblem Problem{ LobbyOpenProblem::None };
    };
}