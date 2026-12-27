export module Engine.Match.System:FilmStall;

import :HostLook;

import Common.Log.System;
import Engine.Base.Memory.State;
import Engine.Match.Type;
import std;

export namespace Engine::Match::System
{
    // Watches a film of the queue that stands still, and tells a pause (Present goes on) from an MCC that does not draw (BOT5). It writes in the log when that
    // starts, when it changes and when it ends, with what helps to find the cause: the window, the threads of Present and of the game, and the calls they are in.
    // note: Film thread only.
    class FilmStallService
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using PresentBeatStore = Engine::Base::Memory::State::PresentBeatStore;

        using FilmStallKind = Engine::Match::Type::FilmStall::FilmStallKind;
        using FilmStallProgress = Engine::Match::Type::FilmStall::FilmStallProgress;
        using FrameBeats = Engine::Match::Type::FilmStall::FrameBeats;
        using WindowSight = Engine::Match::Type::FilmStall::WindowSight;

    public:
        FilmStallService(Log& log, const PresentBeatStore& presentBeatStore, HostLookService& hostLookService) :
            m_Log(log), m_LookAtBeats([&presentBeatStore] { return FilmStallService::ReadBeats(presentBeatStore); }),
            m_LookAtWindow([&hostLookService] { return hostLookService.LookAtWindow(); }),
            m_ReadCalls([&hostLookService](std::uint32_t thread) { return hostLookService.ReadCalls(thread); }) {}
        ~FilmStallService() = default;

        FilmStallService(const FilmStallService&) = delete;
        auto operator=(const FilmStallService&) -> FilmStallService& = delete;

        // Uses these looks instead of the ones of MCC. For the tests.
        auto SetWorld(std::function<FrameBeats()> lookAtBeats, std::function<WindowSight()> lookAtWindow,
            std::function<std::vector<std::string>(std::uint32_t)> readCalls) -> void;

        // Starts over with a film that is in the game.
        auto Begin(steady_clock::time_point now) -> void;

        // Looks at the film that is playing.
        // param frame: The frame of the film.
        auto Update(std::int32_t frame, steady_clock::time_point now) -> void;

        // Writes once more where MCC is, before the film that stands still is left.
        auto TellAgain(steady_clock::time_point now) -> void;

        // The film is not in the game any more.
        auto End(steady_clock::time_point now) -> void;

        // return: How the film stands still, None if it moves.
        auto GetKind() const -> FilmStallKind;

        // Decides how the film is, and notes in the progress what it saw.
        // note: Pure but for the progress. The caller changes its Kind.
        static auto Decide(std::int32_t frame, const FrameBeats& beats, steady_clock::time_point now, FilmStallProgress& progress) -> FilmStallKind;

    private:
        Log& m_Log;

        std::function<FrameBeats()> m_LookAtBeats{};
        std::function<WindowSight()> m_LookAtWindow{};
        std::function<std::vector<std::string>(std::uint32_t)> m_ReadCalls{};

        FilmStallProgress m_Progress{};

        static auto ReadBeats(const PresentBeatStore& presentBeatStore) -> FrameBeats;
        static auto ToText(const WindowSight& window) -> std::string;

        // Writes the window and the threads, and the calls of the threads if MCC does not draw.
        auto TellHost(steady_clock::time_point now) -> void;
    };
}