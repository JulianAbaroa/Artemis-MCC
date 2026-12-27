export module DevTools.Viewer.Theater.System;

export import :Library;
export import :Film;
export import :Timeline;
export import :Bin;
export import :Pool;
export import :Windows;

import Common.Log.System;
import Services.Settings.State;
import Services.Telemetry.State;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import std;

namespace
{
    using DevTools::Viewer::Theater::Type::k_PoseThreads;
}

export namespace DevTools::Viewer::Theater::System
{
    // The player of the theater (P6, Diseno/27): loads the runs of a training (its .gidx and the .gpose of the recorder) on a thread of its own, moves a clock
    // with the real time, takes the poses of every run at that clock and gives them to the engine path as ghosts (GhostFrameStore). Every run starts at 0, so
    // the runs play side by side, each where it was played. The clock moves only while the game advances its ticks (DA0434): not on the loading screen, in the
    // menus of MCC or with the game paused.
    // The ghosts move one even step in each frame of the game (TL2 P3): the clock moves by the time of a frame lately, not by the time between two calls, the
    // player keeps k_FramesAhead frames of ghosts made, and each OnFrame shows the next one. So what is seen changes at Present only, never while a frame draws.
    // While the director holds the clock (TheaterStore::SetHold, TV4 D4a) its switches go over the ones of the panel, which are not changed.
    // note: OnFrame is for the render thread at Present. It shows the ghosts made, notes the instant and leaves it to the thread of the player, which does
    // everything else (the requests, the clock, the windows, the poses, the ghosts and the measurement) with a pool of threads to pose (TL2). That thread
    // starts with the first load asked. The load runs on its own thread and hands its result over behind a mutex. Never throws.
    class TheaterService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using TelemetryStore = Services::Telemetry::State::TelemetryStore;

        using TheaterClock = Blam::Runtime::Theater::Type::Clock::TheaterClock;
        using RunInstant = Blam::Runtime::Theater::Type::Run::RunInstant;
        using GhostFrame = Engine::Render::DrawCapture::Type::GhostFrame;
        using GhostFrameStore = Engine::Render::DrawCapture::State::GhostFrameStore;
        using TheaterLibrary = DevTools::Viewer::Theater::Type::TheaterLibrary;
        using TheaterLoadRequest = DevTools::Viewer::Theater::Type::TheaterLoadRequest;
        using TheaterControls = DevTools::Viewer::Theater::Type::TheaterControls;
        using TheaterMeasurement = DevTools::Viewer::Theater::Type::TheaterMeasurement;
        using MeasurementPoint = DevTools::Viewer::Theater::Type::MeasurementPoint;
        using TheaterPlayback = DevTools::Viewer::Theater::Type::TheaterPlayback;
        using PaceSample = DevTools::Viewer::Theater::Type::PaceSample;
        using PlayerFrame = DevTools::Viewer::Theater::Type::PlayerFrame;
        using FrameTally = DevTools::Viewer::Theater::Type::FrameTally;
        using TheaterShownClock = DevTools::Viewer::Theater::Type::TheaterShownClock;
        using TheaterFilm = DevTools::Viewer::Theater::Type::TheaterFilm;
        using TheaterFilmTick = DevTools::Viewer::Theater::Type::TheaterFilmTick;
        using UpdateRange = DevTools::Viewer::Theater::Type::UpdateRange;
        using VideoTimeline = DevTools::Viewer::Theater::Type::VideoTimeline;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;
        using TheaterWindowStore = DevTools::Viewer::Theater::State::TheaterWindowStore;
        using PlayDirection = Blam::Runtime::Theater::Type::Run::PlayDirection;

    public:
        // param settingsStore: Gives the Artemis folder of LOCALAPPDATA, whose Poses folder is the one of the recorder.
        // param telemetryStore: Gives the count of the ticks of the game, which tells whether the game runs.
        // param windowStore: The work of the workers that decode the blocks of poses of the runs (TL1).
        // param workers: How many of them there are. With none, whoever has the store does the work (the tests).
        TheaterService(Log& log, const SettingsStore& settingsStore, const TelemetryStore& telemetryStore, TheaterStore& theaterStore,
            TheaterWindowStore& windowStore, GhostFrameStore& ghostFrameStore, std::size_t workers = WorkerCount()) :
            m_Log(log), m_SettingsStore(settingsStore), m_TelemetryStore(telemetryStore), m_TheaterStore(theaterStore), m_GhostFrameStore(ghostFrameStore),
            m_Windows(windowStore, workers, PoseBudgetBytes(), workers == 0 ? 0 : HelperCount()) {}
        ~TheaterService() = default;

        TheaterService(const TheaterService&) = delete;
        auto operator=(const TheaterService&) -> TheaterService& = delete;

        // Notes whether the game ticks and leaves the frame to the thread of the player, which it starts once a load is asked. It never waits for its work, but for a film
        // that plays frame by frame (TheaterControls::VideoRate), whose image waits for its ghosts up to k_FrameWait.
        // param isLoggingTimings: Write to the log once a second how even the ghosts move (TheaterPace), with 'Log timings' of the Viewer.
        auto OnFrame(bool isLoggingTimings = false) noexcept -> void;

        // return: The clock of the ghosts the next frame of the game shows, so a camera set in this one, which is seen in the next, goes with them.
        // note: For the render thread, at the scene point. Any thread may call it.
        auto GetShownClock() const -> TheaterShownClock;

        // return: The tick of the film in the image of this Present, none without a film loaded. The image was drawn with the ghosts the Present before gave, so it is
        // not the tick of GetShownClock.
        // note: Render thread, after the OnFrame of this Present.
        auto GetFilmTick() const -> std::optional<TheaterFilmTick>;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        const TelemetryStore& m_TelemetryStore;
        TheaterStore& m_TheaterStore;
        GhostFrameStore& m_GhostFrameStore;

        // The poses of the runs in memory, a window of blocks for each (TL1).
        TheaterWindows m_Windows;

        // Render thread only: the count of the ticks of the game at the last frame, and when it last changed. None until it changed once while the theater
        // looked, so the ticks of a match that ended before do not count.
        std::optional<std::uint64_t> m_SeenTicks{};
        std::optional<std::chrono::steady_clock::time_point> m_LastTickAt{};
        // Render thread only: a failure of OnFrame (the thread of the player did not start, no memory) was logged.
        bool m_IsStartFailed{ false };
        // Render thread only: the frames of the game since the last line of the pace, and the ghosts of the last one.
        std::vector<PaceSample> m_Pace{};
        std::optional<std::chrono::steady_clock::time_point> m_PaceAt{};
        std::uint64_t m_PaceVersion{ 0 };
        // The longest Step of the player since the last line of the pace, in microseconds.
        std::atomic<std::uint32_t> m_LongestStep{ 0 };

        // Render thread only: when the last frame came, and the times of the last k_SmoothFrames.
        std::optional<std::chrono::steady_clock::time_point> m_LastFrame{};
        std::deque<double> m_FrameTimes{};

        // What the render thread and the thread of the player leave each other, under a mutex held only to give or take: the frame of the game, the ghosts made
        // and not shown yet, and whether the ghosts shown go first (hidden, or an unload).
        mutable std::mutex m_FrameMutex{};
        std::condition_variable_any m_FrameWake{};
        PlayerFrame m_Frame{};
        std::deque<GhostFrame> m_Ready{};
        bool m_IsClearDue{ false };
        // Under the same mutex: a film plays frame by frame and has a next step to show, so an image without ghosts ready waits for them (AwaitStep), and what the render
        // thread counted.
        bool m_IsStepDue{ false };
        // Under the same mutex: frame by frame, how long an image of the video lasts (0 otherwise), and when the next one is due.
        std::chrono::steady_clock::duration m_ImagePeriod{};
        std::chrono::steady_clock::time_point m_NextImage{};
        FrameTally m_Tally{};
        std::condition_variable_any m_ReadyWake{};
        // Under the same mutex: the seconds of the ghosts shown, the clock of the player after its last Step, and whether that Step had the ghosts on.
        std::optional<double> m_ShownSeconds{};
        // The seconds of the ghosts in the image of the last OnFrame: the ones shown before it gave the next.
        std::optional<double> m_ImageSeconds{};
        TheaterShownClock m_PlayerClock{};
        // The film of the runs of the player clock, none when they are of a training.
        std::optional<TheaterFilm> m_Film{};
        bool m_IsGhostClock{ false };
        // Under the same mutex: whether that Step played the video of a film, what was seen of it, and the map of one that ended, for the player to write.
        bool m_IsVideo{ false };
        VideoTimelineRecorder m_Timelines{};
        std::optional<VideoTimeline> m_EndedVideo{};

        // Thread of the player only from here, but the hand-over of a load.
        std::shared_ptr<const TheaterLibrary> m_Library{};
        std::uint64_t m_Loads{ 0 };
        // The last TheaterHold::Serial the clock was moved for.
        std::uint64_t m_HoldSerial{ 0 };
        TheaterClock m_Clock{};
        // How long the last steps that made ghosts took. When it is longer than a frame of the game the clock moves by it, so it keeps its speed.
        std::deque<double> m_StepTimes{};

        // The instant of each run that started, of the last frame that took the poses. It points into the windows, which Plan and Adopt change: only the frame
        // that built it reads it. What it counted is kept for the playback.
        std::vector<RunInstant> m_Instants{};
        TheaterPlayback m_Counts{};

        // The seconds of the clock the last ghosts were made at: a paused clock does not make them again.
        std::optional<double> m_PosedSeconds{};
        // Whether those ghosts were made in real time, and how many runs had not started then.
        bool m_IsPosedRealTime{ true };
        // The updates those ghosts were made with, and how many runs they left out.
        UpdateRange m_PosedUpdates{};
        std::uint32_t m_Hidden{ 0 };
        std::uint32_t m_Waiting{ 0 };

        // The copies of the test of performance the last ghosts were made with.
        std::uint32_t m_MadeCopies{ 0 };
        float m_MadeSpacing{ 0.0f };
        bool m_IsGhostsShown{ false };
        // The Step in progress made ghosts.
        bool m_IsMade{ false };
        // The last ghosts could not be made: nothing waits for them and the log said it.
        bool m_IsMakeFailed{ false };
        bool m_IsFailed{ false };

        // An unload asked while a load ran: its result is dropped when it arrives.
        bool m_IsDiscardPending{ false };

        // The clock waits for poses (TL1): some run inside its time has not got the blocks of the clock in memory yet. The clock then stays where the last poses that
        // were whole were made, or, after a jump (the first poses of a load, a seek, the loop, real time on or off), where it was put (IsHoldingClock) until every
        // window holds its blocks and those right after.
        bool m_IsWaitingForPoses{ false };
        bool m_IsHoldingClock{ false };
        // Since when a held clock has the poses of its place and waits only for the blocks right after (k_StartMarginWait).
        std::optional<std::chrono::steady_clock::time_point> m_MarginSince{};
        // Where the blocks each run needs were last worked out, and when. The first poses of a load and a seek work them out at once.
        std::optional<double> m_PlannedSeconds{};
        std::chrono::steady_clock::time_point m_PlannedAt{};
        bool m_IsPlannedRealTime{ true };
        UpdateRange m_PlannedUpdates{};
        bool m_IsPlannedLoop{ true };
        bool m_IsPlanDue{ true };
        std::vector<std::optional<double>> m_PlanSeconds{};
        // By run, its seconds at the start of the loop. Empty: the clock is not near the end, or it does not loop.
        std::vector<std::optional<double>> m_LoopSeconds{};
        // The blocks decoded when the rate was last taken, and the rate (blocks per second) the panel shows.
        std::uint64_t m_RateDecoded{ 0 };
        std::chrono::steady_clock::time_point m_RateAt{};
        float m_BlocksPerSecond{ 0.0f };
        std::size_t m_LoggedErrors{ 0 };

        // The measurement of the test of performance in progress (GR0 R0): what was asked, when it started, the step and phase last seen, and the switches to put
        // back when it ends (the copies, or the ones of the clock when it measures speeds).
        std::optional<TheaterMeasurement> m_Measurement{};
        std::chrono::steady_clock::time_point m_MeasurementStart{};
        std::optional<MeasurementPoint> m_MeasurementPoint{};
        TheaterControls m_ControlsBeforeMeasurement{};
        // While a step is measured: its frames of the game, and the makes and their time counted when the step started.
        std::uint64_t m_MeasuredFrames{ 0 };
        std::uint64_t m_MeasuredMakesStart{ 0 };
        std::uint64_t m_MeasuredNanosecondsStart{ 0 };
        // While a speed is measured: when it started, what the render thread and the workers had counted then, and the seconds of the film played since.
        std::chrono::steady_clock::time_point m_MeasuredAt{};
        FrameTally m_MeasuredTally{};
        std::uint64_t m_MeasuredBlocksStart{ 0 };
        double m_MeasuredFilmSeconds{ 0.0 };

        std::atomic<bool> m_IsLoading{ false };
        std::mutex m_LoadedMutex{};
        std::optional<TheaterLibrary> m_Loaded{};

        // The ghosts made last (for the panel and the marks of the measurement) and how many makes and nanoseconds were counted since the start.
        std::uint32_t m_MadeGhosts{ 0 };
        float m_MakeMicroseconds{ 0.0f };
        std::uint64_t m_Makes{ 0 };
        std::uint64_t m_MakeNanoseconds{ 0 };

        // Poses the runs and makes the ghosts with the thread of the player.
        TheaterPool m_Pool{ k_PoseThreads };

        // Joined after the thread of the player and before what they use goes.
        std::jthread m_Loader{};
        // Last member: the thread of the player is joined before anything it uses goes.
        std::jthread m_Player{};

        // The loop of the thread of the player: waits for a frame, takes the last one and does it (Step), until it is asked to stop.
        auto Play(std::stop_token stop) -> void;

        // The work of the player for a frame, which may throw.
        // return: Whether it made ghosts and there is room for more ahead: then it is to be called again for the same frame.
        auto Step(const PlayerFrame& frame) -> bool;

        // Notes the image of this Present in the map of the video, if one goes. Under m_FrameMutex.
        auto RecordVideo(std::chrono::steady_clock::time_point now) -> void;

        // Writes the map of a video that ended next to its .gmatch, and says it in the log. Thread of the player.
        auto WriteTimeline(const VideoTimeline& timeline) -> void;

        // Makes the ghosts of m_Instants with their copies and leaves them for the render thread to show.
        // note: Only in the Step that built m_Instants.
        auto MakeGhosts(std::uint32_t copies, float spacing) -> void;

        // Waits for the ghosts of the image of a film that plays frame by frame, asking the player for them again meanwhile: the poses they need may still be on their way.
        // return: The ghosts, or none when they did not come within k_FrameWait or nothing is due any more. Render thread.
        auto AwaitStep() -> std::optional<GhostFrame>;

        // return: Whether the next image of the video goes out in a frame of the game at that time: in the one nearest to its moment (half a frame of slack).
        // note: Under m_FrameMutex.
        auto IsImageDue(std::chrono::steady_clock::time_point at) const -> bool;

        // return: How many frames of ghosts wait to be shown.
        auto CountReady() const -> std::size_t;

        // Takes the next ghosts made and says when the image after them is due. Under m_FrameMutex.
        // return: None when there are none.
        auto TakeReady(std::chrono::steady_clock::time_point now) -> std::optional<GhostFrame>;

        // Notes whether an image without ghosts ready is to wait for them.
        auto SetStepDue(bool isDue) -> void;

        // Shows the next ghosts made, if any, after taking away the ones shown when that was asked. Render thread.
        auto ShowNext(std::optional<GhostFrame> next, bool isClearDue) -> void;

        // Notes the ghosts this frame of the game shows and writes the line of the pace once a second.
        auto LogPace(std::chrono::steady_clock::time_point now) -> void;

        // Forgets the ghosts made and not shown yet, and asks the render thread to take away the ones shown.
        auto ForgetReady(bool isClearDue) -> void;

        // Notes whether the count of the ticks of the game changed since the last frame.
        // return: Whether the game advances its ticks (IsGameTicking).
        auto ObserveTicks(std::chrono::steady_clock::time_point now) -> bool;

        // Starts the load of a request on the thread of the loader.
        auto StartLoad(TheaterLoadRequest request) -> void;

        // Takes the result of a load that finished: the runs to play, or the reason in the status.
        auto AdoptLoaded() -> void;

        // Forgets the runs and turns the ghosts off.
        auto Unload() -> void;

        // Turns the ghosts on or off. Off, the ones made and not shown are forgotten, and the ones shown go at the next frame of the game.
        auto ShowGhosts(bool isShown) -> void;

        // Starts, advances and ends the measurement: sets the copies of each step (CopiesForGhosts) before the ghosts of the frame are made, and writes its marks
        // to the log (start, each step with its copies, the start and the end of the measured part of each step, the end), which Tools/read_timings.py reads
        // with the times of the ghosts.
        auto StepMeasurement(std::chrono::steady_clock::time_point now, TheaterControls& controls) -> void;

        // Sets the speed of a step of a measurement of speeds and takes the film to its start.
        auto BeginSpeedStep(std::size_t step, TheaterControls& controls) -> void;

        // Writes what a speed gave: the frames of the game, how far the film went in the video, and what it waited for.
        auto LogSpeedStep(std::chrono::steady_clock::time_point now, double makeMilliseconds) -> void;

        // Ends the measurement in progress, logs why and puts the switches back.
        auto EndMeasurement(std::string_view why, TheaterControls& controls) -> void;
    };
}