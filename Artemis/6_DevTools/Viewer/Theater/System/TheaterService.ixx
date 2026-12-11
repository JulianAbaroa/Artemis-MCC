export module DevTools.Viewer.Theater.System;

export import :Library;

import Common.Log.System;
import Services.Settings.State;
import Engine.Render.DrawCapture.State;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // The player of the theater (P6, Diseno/27): loads the runs of a training (its .gidx and the .gpose of the recorder) on a thread of its own, moves a clock
    // with the real time, takes the poses of every run at that clock and gives them to the recipe emission as ghosts (GhostFrameStore). Every run starts at 0, so
    // the runs play side by side, each where it was played.
    // note: OnFrame is for the render thread at Present. The load runs on its own thread and hands its result over behind a mutex. Never throws.
    class TheaterService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;

        using TheaterClock = Blam::Runtime::Theater::Type::Clock::TheaterClock;
        using RunPose = Blam::Runtime::Theater::Type::Run::RunPose;
        using GhostFrameStore = Engine::Render::DrawCapture::State::GhostFrameStore;
        using TheaterLibrary = DevTools::Viewer::Theater::Type::TheaterLibrary;
        using TheaterLoadRequest = DevTools::Viewer::Theater::Type::TheaterLoadRequest;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;

    public:
        // param settingsStore: Gives the Artemis folder of LOCALAPPDATA, whose Poses folder is the one of the recorder.
        TheaterService(Log& log, const SettingsStore& settingsStore, TheaterStore& theaterStore, GhostFrameStore& ghostFrameStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_TheaterStore(theaterStore), m_GhostFrameStore(ghostFrameStore) {}
        ~TheaterService() = default;

        TheaterService(const TheaterService&) = delete;
        auto operator=(const TheaterService&) -> TheaterService& = delete;

        // Takes the requests of the panel, adopts a load that finished, moves the clock and publishes the ghosts and the playback.
        auto OnFrame() noexcept -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        TheaterStore& m_TheaterStore;
        GhostFrameStore& m_GhostFrameStore;

        // Render thread only from here, but the hand-over of a load.
        std::optional<TheaterLibrary> m_Library{};
        TheaterClock m_Clock{};
        std::optional<std::chrono::steady_clock::time_point> m_LastFrame{};
        std::vector<RunPose> m_Poses{};

        // The seconds of the clock the last ghosts were made at: a paused clock does not make them again.
        std::optional<double> m_PosedSeconds{};
        // Whether those ghosts were made in real time, and how many runs had not started then.
        bool m_IsPosedRealTime{ true };
        std::uint32_t m_Waiting{ 0 };
        bool m_IsGhostsShown{ false };
        bool m_IsFailed{ false };

        // An unload asked while a load ran: its result is dropped when it arrives.
        bool m_IsDiscardPending{ false };

        std::atomic<bool> m_IsLoading{ false };
        std::mutex m_LoadedMutex{};
        std::optional<TheaterLibrary> m_Loaded{};

        // Last member: it is joined before the others go.
        std::jthread m_Loader{};

        // The body of OnFrame, which may throw.
        auto Step() -> void;

        // Starts the load of a request on the thread of the loader.
        auto StartLoad(TheaterLoadRequest request) -> void;

        // Takes the result of a load that finished: the runs to play, or the reason in the status.
        auto AdoptLoaded() -> void;

        // Forgets the runs and turns the ghosts off.
        auto Unload() -> void;

        // Turns the ghosts of the recipe on or off, and forgets the last frame when off.
        auto ShowGhosts(bool isShown) -> void;
    };
}