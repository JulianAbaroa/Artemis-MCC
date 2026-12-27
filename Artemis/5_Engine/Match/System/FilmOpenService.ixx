export module Engine.Match.System:FilmOpen;

import :LobbyProbe;
import :FilmProbe;

import Common.Log.System;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.State;
import std;

export namespace Engine::Match::System
{
    // Opens a film of the Movie folder for a request in the FilmOpenStore (BOT4): asks for the Theater, finds the film by its name in the list MCC has just
    // made, puts its id in the screen and calls its START, as the hand does. It is Ready when the film is in the game.
    // It also takes MCC out of a film, with the function of the pause menu, and is Ready when MCC is back in the Theater or in the main menu.
    // note: MCC thread, inside the lifecycle hook. Without a request it reads nothing and calls nothing.
    class FilmOpenService
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;

        using FilmOpenFacts = Engine::Match::Type::FilmOpen::FilmOpenFacts;
        using FilmOpenFunctions = Engine::Match::Type::FilmOpen::FilmOpenFunctions;
        using FilmOpenProgress = Engine::Match::Type::FilmOpen::FilmOpenProgress;
        using FilmOpenStep = Engine::Match::Type::FilmOpen::FilmOpenStep;
        using FilmSight = Engine::Match::Type::FilmQueue::FilmSight;
        using ProbeFilm = Engine::Match::Type::FilmProbe::ProbeFilm;
        using LobbyOpenRequest = Engine::Match::Type::LobbyOpen::LobbyOpenRequest;
        using FilmOpenStore = Engine::Match::State::FilmOpenStore;
        using LobbyOpenStore = Engine::Match::State::LobbyOpenStore;

    public:
        FilmOpenService(Log& log, AOBService& aobService, MemoryReaderService& memoryReaderService, LobbyProbeService& lobbyProbeService,
            FilmProbeService& filmProbeService, LobbyOpenStore& lobbyOpenStore, FilmOpenStore& filmOpenStore) :
            m_Log(log), m_AOBService(aobService), m_MemoryReaderService(memoryReaderService), m_LobbyProbeService(lobbyProbeService),
            m_FilmProbeService(filmProbeService), m_LobbyOpenStore(lobbyOpenStore), m_FilmOpenStore(filmOpenStore) {}
        ~FilmOpenService() = default;

        FilmOpenService(const FilmOpenService&) = delete;
        auto operator=(const FilmOpenService&) -> FilmOpenService& = delete;

        // Finds the functions of MCC at their rvas and checks that the image is the build they were read from. If anything does not match
        // it logs an ERROR and every request fails.
        // return: Whether films can be opened.
        // note: It only reads. Call it before the hooks of the probes go in, because they change the prologues it checks.
        auto Resolve() -> bool;

        // Takes the functions of MCC and starts to serve the requests. Only the first call counts.
        // note: Resolve calls it. The tests give it functions of their own.
        auto SetFunctions(const FilmOpenFunctions& functions) -> void;

        // Advances the request being served, if there is one.
        // note: MCC thread, inside the lifecycle hook, after the LobbyOpenService.
        auto Update() -> void;

        // return: What the game does now. Zeros without the functions of MCC.
        // note: Any thread. The reads are the safe ones of the probe.
        auto LookAtFilm() const -> FilmSight;

        // Decides what to do on a frame, and notes in the progress what it saw.
        // note: Pure but for the progress. The caller notes the calls it makes.
        static auto Decide(const FilmOpenFacts& facts, steady_clock::time_point requestTime, steady_clock::time_point now,
            FilmOpenProgress& progress) -> FilmOpenStep;

        // The same for a request to leave the film. A game that is not a film is never left.
        static auto DecideLeave(const FilmOpenFacts& facts, steady_clock::time_point requestTime, steady_clock::time_point now,
            FilmOpenProgress& progress) -> FilmOpenStep;

        // return: Whether the path is the one of a file with that name. Windows does not tell upper from lower case.
        static auto IsFileName(std::string_view path, std::string_view name) -> bool;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        MemoryReaderService& m_MemoryReaderService;
        LobbyProbeService& m_LobbyProbeService;
        FilmProbeService& m_FilmProbeService;
        LobbyOpenStore& m_LobbyOpenStore;
        FilmOpenStore& m_FilmOpenStore;

        // Written once, before m_IsResolved is set.
        FilmOpenFunctions m_Functions{};
        std::atomic<bool> m_IsResolved{ false };

        // MCC thread only. The Theater screen is the one of this frame.
        FilmOpenProgress m_Progress{};
        std::uintptr_t m_Theatre{ 0 };
        bool m_IsCalling{ false };

        auto Serve() -> void;
        auto ReadFacts() -> FilmOpenFacts;

        // Starts the film, or takes MCC back to the main menu when it does not list it yet.
        // return: Why the film cannot be opened, nothing if it goes on.
        auto ChooseFilm(const LobbyOpenRequest& request) -> std::optional<FilmOpenStep>;
        auto StartFilm(const ProbeFilm& film, std::string_view name) -> std::optional<FilmOpenStep>;
        auto GoBack() -> void;
        auto LeaveFilm() -> void;
    };
}