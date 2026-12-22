export module DevTools.Viewer.Theater.System;

export import :Library;
export import :Windows;

import Common.Log.System;
import Services.Settings.State;
import Services.Telemetry.State;
import Engine.Render.DrawCapture.State;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // The player of the theater (P6, Diseno/27): loads the runs of a training (its .gidx and the .gpose of the recorder) on a thread of its own, moves a clock
    // with the real time, takes the poses of every run at that clock and gives them to the engine path as ghosts (GhostFrameStore). Every run starts at 0, so
    // the runs play side by side, each where it was played. The clock moves only while the game advances its ticks (DA0434): not on the loading screen, in the
    // menus of MCC or with the game paused.
    // note: OnFrame is for the render thread at Present. The load runs on its own thread and hands its result over behind a mutex. Never throws.
    class TheaterService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using TelemetryStore = Services::Telemetry::State::TelemetryStore;

        using TheaterClock = Blam::Runtime::Theater::Type::Clock::TheaterClock;
        using RunPose = Blam::Runtime::Theater::Type::Run::RunPose;
        using GhostFrameStore = Engine::Render::DrawCapture::State::GhostFrameStore;
        using TheaterLibrary = DevTools::Viewer::Theater::Type::TheaterLibrary;
        using TheaterLoadRequest = DevTools::Viewer::Theater::Type::TheaterLoadRequest;
        using TheaterControls = DevTools::Viewer::Theater::Type::TheaterControls;
        using TheaterMeasurement = DevTools::Viewer::Theater::Type::TheaterMeasurement;
        using MeasurementPoint = DevTools::Viewer::Theater::Type::MeasurementPoint;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;
        using TheaterWindowStore = DevTools::Viewer::Theater::State::TheaterWindowStore;
        using PlayDirection = Blam::Runtime::Theater::Type::Run::PlayDirection;

    public:
        // param settingsStore: Gives the Artemis folder of LOCALAPPDATA, whose Poses folder is the one of the recorder.
        // param telemetryStore: Gives the count of the ticks of the game, which tells whether the game runs.
        // param windowStore: The work of the workers that decode the blocks of poses of the runs (TL1).
        TheaterService(Log& log, const SettingsStore& settingsStore, const TelemetryStore& telemetryStore, TheaterStore& theaterStore,
            TheaterWindowStore& windowStore, GhostFrameStore& ghostFrameStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_TelemetryStore(telemetryStore), m_TheaterStore(theaterStore), m_GhostFrameStore(ghostFrameStore),
            m_Windows(windowStore, WorkerCount()) {}
        ~TheaterService() = default;

        TheaterService(const TheaterService&) = delete;
        auto operator=(const TheaterService&) -> TheaterService& = delete;

        // Takes the requests of the panel, adopts a load that finished, moves the clock and publishes the ghosts and the playback.
        auto OnFrame() noexcept -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        const TelemetryStore& m_TelemetryStore;
        TheaterStore& m_TheaterStore;
        GhostFrameStore& m_GhostFrameStore;

        // The poses of the runs in memory, a window of blocks for each (TL1).
        TheaterWindows m_Windows;

        // Render thread only from here, but the hand-over of a load.
        std::shared_ptr<const TheaterLibrary> m_Library{};
        TheaterClock m_Clock{};
        std::optional<std::chrono::steady_clock::time_point> m_LastFrame{};

        // The count of the ticks of the game at the last frame, and when it last changed. None until it changed once while the theater looked, so the ticks
        // of a match that ended before do not count.
        std::optional<std::uint64_t> m_SeenTicks{};
        std::optional<std::chrono::steady_clock::time_point> m_LastTickAt{};
        std::vector<RunPose> m_Poses{};

        // The seconds of the clock the last ghosts were made at: a paused clock does not make them again.
        std::optional<double> m_PosedSeconds{};
        // Whether those ghosts were made in real time, and how many runs had not started then.
        bool m_IsPosedRealTime{ true };
        std::uint32_t m_Waiting{ 0 };

        // The copies of the test of performance the last ghosts were asked with.
        std::uint32_t m_MadeCopies{ 0 };
        float m_MadeSpacing{ 0.0f };
        bool m_IsGhostsShown{ false };
        bool m_IsFailed{ false };

        // An unload asked while a load ran: its result is dropped when it arrives.
        bool m_IsDiscardPending{ false };

        // The clock waits for poses (TL1): some run inside its time has not got the blocks of the clock in memory yet. The clock then stays where the last poses that
        // were whole were made, or, at a seek or the first poses of a load, where it was put (IsHoldingClock) until every window holds its blocks.
        bool m_IsWaitingForPoses{ false };
        bool m_IsHoldingClock{ false };
        // Where the blocks each run needs were last worked out, and when. The first poses of a load and a seek work them out at once.
        std::optional<double> m_PlannedSeconds{};
        std::chrono::steady_clock::time_point m_PlannedAt{};
        bool m_IsPlanDue{ true };
        std::vector<std::optional<double>> m_PlanSeconds{};
        // The blocks decoded when the rate was last taken, and the rate (blocks per second) the panel shows.
        std::uint64_t m_RateDecoded{ 0 };
        std::chrono::steady_clock::time_point m_RateAt{};
        float m_BlocksPerSecond{ 0.0f };
        std::size_t m_LoggedErrors{ 0 };

        // The measurement of the test of performance in progress (GR0 R0): what was asked, when it started, the step and phase last seen, and the copies to put
        // back when it ends.
        std::optional<TheaterMeasurement> m_Measurement{};
        std::chrono::steady_clock::time_point m_MeasurementStart{};
        std::optional<MeasurementPoint> m_MeasurementPoint{};
        std::uint32_t m_CopiesBeforeMeasurement{ 1 };
        // While a step is measured: its frames, and the makes and their time counted by the maker when the step started.
        std::uint32_t m_MeasuredFrames{ 0 };
        std::uint64_t m_MeasuredMakesStart{ 0 };
        std::uint64_t m_MeasuredNanosecondsStart{ 0 };

        std::atomic<bool> m_IsLoading{ false };
        std::mutex m_LoadedMutex{};
        std::optional<TheaterLibrary> m_Loaded{};

        // GR0 R3: the maker of the ghosts, a thread of its own, so the frame of Present does not wait for the 4096 ghosts to be filled (2.5 ms in Artemis_5).
        // Each frame with new poses leaves a job (the poses, the copies, their spacing and the generation of the shown ghosts) and the maker takes the
        // last one: a job it did not reach is replaced. Hiding the ghosts moves the generation, so a job of before is not published after the clear.
        std::mutex m_MakeMutex{};
        std::condition_variable_any m_MakeWake{};
        std::vector<RunPose> m_JobPoses{};
        std::uint32_t m_JobCopies{ 1 };
        float m_JobSpacing{ 0.0f };
        // POSE.1: the clock of the theater at the poses of the job, given to the frame so an animated custom pose follows the clock.
        double m_JobSeconds{ 0.0 };
        std::uint64_t m_JobGeneration{ 0 };
        bool m_IsJobWaiting{ false };
        std::uint64_t m_ShownGeneration{ 0 };
        // What the maker made last (for the panel and the marks of the measurement) and how many makes and nanoseconds it counted since it started.
        std::atomic<std::uint32_t> m_MadeGhosts{ 0 };
        std::atomic<float> m_MakeMicroseconds{ 0.0f };
        std::atomic<std::uint64_t> m_Makes{ 0 };
        std::atomic<std::uint64_t> m_MakeNanoseconds{ 0 };
        std::jthread m_Maker{};

        // Last member: it is joined before the others go.
        std::jthread m_Loader{};

        // The body of OnFrame, which may throw.
        auto Step() -> void;

        // Notes whether the count of the ticks of the game changed since the last frame.
        // return: Whether the game advances its ticks (IsGameTicking).
        auto ObserveTicks(std::chrono::steady_clock::time_point now) -> bool;

        // Starts the load of a request on the thread of the loader.
        auto StartLoad(TheaterLoadRequest request) -> void;

        // Takes the result of a load that finished: the runs to play, or the reason in the status.
        auto AdoptLoaded() -> void;

        // Forgets the runs and turns the ghosts off.
        auto Unload() -> void;

        // Turns the ghosts on or off, and forgets the last frame when off.
        auto ShowGhosts(bool isShown) -> void;

        // Leaves the poses of the frame to the maker of the ghosts, which it starts the first time.
        auto AskGhosts(std::uint32_t copies, float spacing) -> void;

        // The loop of the maker: waits for a job, fills a spare of the store with its ghosts (FillGhostFrame) and publishes it, until it is asked to stop.
        auto MakeGhosts(std::stop_token stop) -> void;

        // Starts, advances and ends the measurement: sets the copies of each step (CopiesForGhosts) before the ghosts of the frame are made, and writes its marks
        // to the log (start, each step with its copies, the start and the end of the measured part of each step, the end), which Tools/read_timings.py reads
        // with the times of the ghosts.
        auto StepMeasurement(std::chrono::steady_clock::time_point now, TheaterControls& controls) -> void;

        // Ends the measurement in progress, logs why and puts the copies back.
        auto EndMeasurement(std::string_view why, TheaterControls& controls) -> void;

    };
}