export module DevTools.Viewer.Theater.Type;

import Common.Math.Type;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Blam::Runtime::Theater::Type::Run::RunShare;
}

export namespace DevTools::Viewer::Theater::Type
{
    // The runs the panel loads when nothing else is asked: the best this many of the filter.
    inline constexpr std::uint32_t k_DefaultBest{ 8 };

    // The most runs the panel offers to load at once: as many ghosts as the engine path draws (k_MaxGhosts of Engine.Render.DrawCapture.Type).
    inline constexpr std::uint32_t k_MaxGhostRuns{ 4096 };

    // The part of the physical memory the decoded poses of the runs may take. A load whose estimate (EstimateWindowBytes of every run) is over it is refused.
    inline constexpr double k_PoseBudgetFraction{ 0.5 };

    // The clock moves this many seconds (or this many real seconds pass while a run waits for its poses) before the blocks each run needs are worked out again.
    inline constexpr double k_PlanStepSeconds{ 0.25 };

    // A run that has not started yet on the clock of the training reads its first block when it is this close to starting, so it does not start waiting.
    inline constexpr double k_LookaheadSeconds{ 10.0 };

    // The longest time of a frame the player spends putting what the workers decoded into the windows of the runs (the rest waits for the next frame).
    inline constexpr std::chrono::microseconds k_AdoptBudget{ 2000 };

    // The frames of ghosts made ahead of the one shown (TL2 P3): a frame of the player that takes longer than one of the game does not show as a jump.
    inline constexpr std::size_t k_FramesAhead{ 2 };

    // The frames the time of a frame is averaged over (SmoothSeconds), so the clock moves the same in each.
    inline constexpr std::size_t k_SmoothFrames{ 32 };

    // How long before the clock reaches the end of its block, in seconds of real time, a run reads the next one (at x1 the middle of the block is earlier).
    inline constexpr double k_ReadAheadSeconds{ 3.0 };

    // The most blocks each run of a film reads ahead inside that time (a block is about 0.65 s of film). With one, the reads came one after the other and a film
    // went at x95 to x140 whatever was asked. About 0.13 s of real time at k_MaxFilmSpeed.
    inline constexpr std::size_t k_FilmBlocksAhead{ 48 };

    // After a jump of the clock (the first poses, a seek, the loop, real time on or off) it starts when the blocks of this much real time from there are in memory
    // too, so it waits once and does not stop again right away. Those blocks are waited for at most k_StartMarginWait once the ones of the place are there.
    inline constexpr double k_StartMarginSeconds{ 0.25 };
    inline constexpr std::chrono::milliseconds k_StartMarginWait{ 500 };

    // The threads that pose the runs and make the ghosts, the thread of the player counted (TheaterPool). Measured in TL2 with the runs of a night: 4 threads take
    // 9.7 to 10.7 ms where one takes 37 to 39.
    inline constexpr std::size_t k_PoseThreads{ 4 };

    // The runs a thread of the pool takes at a time.
    inline constexpr std::size_t k_RunsPerChunk{ 32 };

    // The test of performance: the runs drawn this many times, each copy moved on a grid around the runs as recorded (CopyOffsets). The ghosts past k_MaxGhosts of
    // Engine.Render.DrawCapture.Type are left out. With the 32 runs of a training, 16 copies are 512 ghosts, 64 are 2048 and 128 are 4096.
    inline constexpr std::uint32_t k_MaxCopies{ 128 };
    // The distance between two copies, in world units: by default about the width of a spartan, so the copies of a run stand side by side.
    inline constexpr float k_DefaultCopySpacing{ 0.5f };
    inline constexpr float k_MinCopySpacing{ 0.1f };
    inline constexpr float k_MaxCopySpacing{ 20.0f };

    // A speed of a film to measure (BOT6).
    struct TheaterSpeedStep
    {
        float Speed{ 1.0f };
        // TheaterControls::VideoRate of the step.
        std::uint32_t VideoRate{ 0 };
    };

    // The automatic measurement of the test of performance (GR0 R0): each ghost count in turn, the copies set for it, a time to settle (the ghosts are made and
    // the window of the times in progress passes) and a time measured. Its marks go to the log with the times of the ghosts, so nothing is noted by hand.
    // With speeds it measures a film at each of them instead (BOT6), every one from the start of the film, and leaves the copies alone.
    struct TheaterMeasurement
    {
        std::vector<std::uint32_t> Ghosts{};
        std::vector<TheaterSpeedStep> Speeds{};
        double SettleSeconds{ 3.0 };
        double HoldSeconds{ 8.0 };
        // A word of the user written with the marks, such as near or far.
        std::string Label{};
    };

    enum class MeasurementPhase : std::uint8_t
    {
        Settling,
        Measuring,
        Finished
    };

    // Where a measurement is at a time since it started: the step (index in TheaterMeasurement::Speeds, or in Ghosts without them) and its phase.
    struct MeasurementPoint
    {
        std::size_t Step{ 0 };
        MeasurementPhase Phase{ MeasurementPhase::Settling };
    };

    // The slowest and the fastest speed of the player.
    inline constexpr float k_MinSpeed{ 0.1f };
    inline constexpr float k_MaxSpeed{ 8.0f };
    // The fastest one of a film: a match of two hours goes by in about a minute of video, with its plays slow.
    inline constexpr float k_MaxFilmSpeed{ 240.0f };

    // The images per second of the video a film is recorded for frame by frame (TheaterControls::VideoRate).
    inline constexpr std::uint32_t k_VideoRate{ 60 };

    // How long the video of a whole match may be asked to last, and by default, in seconds. At its end the last image stays for the closing, which is part of it.
    inline constexpr float k_MinVideoSeconds{ 30.0f };
    inline constexpr float k_MaxVideoSeconds{ 180.0f };
    inline constexpr float k_DefaultVideoSeconds{ 75.0f };
    inline constexpr float k_VideoClosingSeconds{ 3.0f };

    // The file with the map of a video: what it is, how its name ends, the least time between two of its points (the reader is promised one every 0.1 s) and the most of them,
    // an hour of video: one left on pause is dropped.
    inline constexpr std::string_view k_TimelineSchema{ "reach-video-timeline/1" };
    inline constexpr std::string_view k_TimelineExtension{ ".timeline.json" };
    inline constexpr double k_TimelineStepSeconds{ 0.05 };
    inline constexpr std::size_t k_MaxTimelinePoints{ 72000 };

    // Frame by frame, the longest an image of the game waits for its ghosts, and how often it asks for them meanwhile. Shorter than k_TickGapSeconds, so a wait does
    // not pass for a game that stopped.
    inline constexpr std::chrono::milliseconds k_FrameWait{ 250 };
    inline constexpr std::chrono::milliseconds k_FrameWaitSlice{ 2 };

    // The folder of the poses inside the Artemis folder of LOCALAPPDATA, where the recorder writes (DA0426).

    // The longest time since the last tick of the game for which the game still counts as running (DA0434). While the map loads, in the menus of MCC or with the
    // game paused no tick comes, so the clock of the theater waits. Longer than a hitch of the game, shorter than a loading screen.
    inline constexpr double k_TickGapSeconds{ 0.5 };
    inline constexpr std::string_view k_PosesFolderName{ "Poses" };

    // What to load (P6, Diseno/27): the .gidx of a training and the runs of it to play. A field left empty (or 0) does not filter.
    struct TheaterLoadRequest
    {
        // The .gidx that python -m artemis.theater.index wrote for the run, or the .gmatch of a film (BOT3 A2). Of a film every player is loaded: only the folder
        // of the poses counts.
        std::string IndexPath{};
        // The folder of the .gpose files. Empty: the Poses folder of the Artemis folder.
        std::string PosesFolder{};
        RunOutcome Outcome{ RunOutcome::Any };
        std::uint32_t Best{ k_DefaultBest };
        // The range of updates of the training, both ends included. 0 does not limit that end.
        std::uint64_t FirstUpdate{ 0 };
        std::uint64_t LastUpdate{ 0 };
        // Only the runs played on the map variant of this name.
        std::string MapVariantName{};
        // The name is the one of the game: when no run has it, the load shows every run (ShouldDropGameVariant).
        bool IsMapVariantFromGame{ false };
        // The map of the match that runs, 0 when it is not known. A film of another map is not loaded: its objects would be others.
        std::uint32_t MapId{ 0 };
    };

    enum class TheaterLoadState : std::uint8_t
    {
        Empty,
        Loading,
        Loaded,
        Failed
    };

    // A map variant some runs of a training were played on, and how many.
    struct RunsMap
    {
        std::string Name{};
        std::size_t Runs{ 0 };

        friend auto operator==(const RunsMap&, const RunsMap&) -> bool = default;
    };

    // One run that was loaded, as the panel shows it.
    struct TheaterRunInfo
    {
        std::uint64_t Episode{ 0 };
        std::uint64_t Update{ 0 };
        std::uint32_t Player{ 0 };
        float Return{ 0.0f };
        bool Took{ false };
        bool Captured{ false };
        double Seconds{ 0.0 };
        // When the run started on the clock of the training (StartRuns), in seconds.
        double StartSeconds{ 0.0 };
        std::string MapVariantName{};
        // The poses cover the whole run, and no other file had its ticks.
        bool IsComplete{ false };
        bool IsAmbiguous{ false };
    };

    // The film whose match is played (BOT3 A2). Its first tick is second 0 of the clock.
    struct TheaterFilm
    {
        std::filesystem::path MatchFile{};
        std::string MapVariantName{};
        std::uint32_t FirstTick{ 0 };
        std::uint32_t LastTick{ 0 };
    };

    // The players of a match at a sample of its .gmatch, by the handle of the player: those alive and on foot, whose position is the root of their biped.
    struct FilmProbe
    {
        std::uint32_t Tick{ 0 };
        std::vector<std::pair<std::uint32_t, Vec3>> Bodies{};
    };

    // Which match of which files a film is.
    struct FilmMatch
    {
        std::uint32_t Pid{ 0 };
        std::uint32_t MatchId{ 0 };
    };

    // Where the poses of a film are, or in Reason why it cannot be played.
    struct FilmRuns
    {
        std::string Reason{};
        TheaterFilm Film{};
        // A run for each player and, last, the one of what is of nobody (RunScope).
        std::vector<RunLocation> Runs{};
    };

    // What a load found: the counts of the index, the files and the filter, and the runs.
    struct TheaterSummary
    {
        std::string IndexPath{};
        std::string PosesFolder{};
        std::string TrainingName{};
        std::size_t IndexLines{ 0 };
        std::size_t PoseFiles{ 0 };
        // .gpose files that could not be opened, and the ones without footer (a game that closed or crashed while it wrote).
        std::size_t UnreadFiles{ 0 };
        std::size_t CutFiles{ 0 };
        std::size_t Filtered{ 0 };
        std::size_t WithoutPoses{ 0 };
        std::size_t OtherMapVariant{ 0 };
        std::size_t Invalid{ 0 };
        // The map variant of the game that no run had, so the load showed every run. Empty when it did not.
        std::string DroppedMapVariant{};
        std::vector<TheaterRunInfo> Runs{};
        // The longest run, in seconds of the clock.
        double Seconds{ 0.0 };
        // The end of the last run on the clock of the training (the longest StartSeconds plus Seconds).
        double RealSeconds{ 0.0 };
        // The runs are the players of a film and not of a training.
        std::optional<TheaterFilm> Film{};
    };

    // A load: the summary and where the poses of its runs are (no pose is read at load), in the order of the summary. Reason says why nothing was loaded.
    struct TheaterLibrary
    {
        std::string Reason{};
        TheaterSummary Summary{};
        std::vector<RunLocation> Runs{};
        // The .gpose files of the folder and what OpenReader said of each (the blocks of RunLocation index into them). A file that could not be opened is not IsOpen.
        std::vector<std::filesystem::path> Paths{};
        std::vector<PoseReaderState> Files{};
        // What the windows of all the runs can take at most, from the raw bytes of their blocks (EstimateWindowBytes).
        std::uint64_t EstimatedBytes{ 0 };
    };

    // The runs the player plays and the number of their load (TheaterShownClock::Load), 0 and null without them.
    struct LoadedRuns
    {
        std::uint64_t Load{ 0 };
        std::shared_ptr<const TheaterLibrary> Runs{};
    };

    // The updates of the training whose runs are shown, both ends included. 0 does not limit that end.
    struct UpdateRange
    {
        std::uint64_t First{ 0 };
        std::uint64_t Last{ 0 };

        friend auto operator==(const UpdateRange&, const UpdateRange&) -> bool = default;
    };

    // The switches of the panel.
    struct TheaterControls
    {
        bool IsPaused{ false };
        float Speed{ 1.0f };
        // Of a film only: the images per second of the video it is recorded for, frame by frame. Each image of the game then moves the clock by one of the video, however
        // long it took, and waits for its ghosts, so the speed of the video does not depend on the one of the game. 0: the clock goes with the real time.
        std::uint32_t VideoRate{ 0 };
        // Of a film only: the whole match goes by in a video of this many seconds, at the speeds of its SpeedPlan, and stays at its end whatever the loop says. The film
        // waits where it is until its plan is there. 0: at Speed all the time.
        float VideoSeconds{ 0.0f };
        // Starts again at the end of the longest run.
        bool IsLoop{ true };
        // The ghosts are drawn as engine objects. Off, none is drawn.
        bool IsShowGhosts{ true };
        // Each run starts when it started in the training (StartSeconds). Off, every run starts at 0.
        bool IsRealTime{ true };
        // Only the runs of these updates play and are drawn, of the ones loaded (TV4 D4a). The length of the clock is still the one of all of them.
        UpdateRange Updates{};
        // The test of performance: how many times the runs are drawn, and the world units between two copies.
        std::uint32_t Copies{ 1 };
        float CopySpacing{ k_DefaultCopySpacing };
    };

    // Where the film is at a second of its video.
    struct SpeedPoint
    {
        double Video{ 0.0 };
        double Film{ 0.0 };
    };

    // How fast a film goes in each moment of a video of a given length (BOT6): fast where little happens and slow in its plays. It never changes once made.
    struct SpeedPlan
    {
        // The .gmatch of the film, and the length asked with its closing.
        std::filesystem::path MatchFile{};
        float VideoSeconds{ 0.0f };
        // The speed where nothing happens.
        double FastSpeed{ 0.0 };
        // In order, both going up, from 0 to the end of the film.
        std::vector<SpeedPoint> Points{};
    };

    // Where the player is, published every frame.
    struct TheaterPlayback
    {
        double Seconds{ 0.0 };
        double Length{ 0.0 };
        // Runs with poses now, in a hole of the recording and past their end, and the objects of the runs with poses.
        std::uint32_t Playing{ 0 };
        std::uint32_t Missing{ 0 };
        std::uint32_t Ended{ 0 };
        // Runs inside their time whose poses are not in memory yet: the clock waits for them.
        std::uint32_t Pending{ 0 };
        std::uint32_t Objects{ 0 };
        // Runs that have not started yet on the clock of the training.
        std::uint32_t Waiting{ 0 };
        // Runs left out by TheaterControls::Updates. They are in none of the counts above.
        std::uint32_t Hidden{ 0 };
        // The ghosts given to the engine path with their copies, and the time the last frame of ghosts took to make (the ghosts, their copies and the hand-over).
        std::uint32_t Ghosts{ 0 };
        float MakeMicroseconds{ 0.0f };
        // The measurement in progress: its step counted from 1 (0 while none runs), its steps and the phase of the step.
        std::size_t MeasurementStep{ 0 };
        std::size_t MeasurementSteps{ 0 };
        MeasurementPhase StepPhase{ MeasurementPhase::Settling };

        // The poses in memory (the windows of the runs, what is on its way to them and what waits to be freed), the blocks waiting to be decoded or being decoded, and the blocks decoded each second lately.
        std::uint64_t PoseBytes{ 0 };
        std::uint32_t BlocksWanted{ 0 };
        float BlocksPerSecond{ 0.0f };

        // With a video of the whole match: the second of the video and the ones it takes with its closing, both 0 without one, and whether its plan is still being made.
        double VideoSeconds{ 0.0 };
        double VideoLength{ 0.0 };
        bool IsWaitingForPlan{ false };

        // The clock waits because the game advances no ticks (IsGameTicking): the map loads, the menus of MCC or a pause.
        bool IsWaitingForGame{ false };
    };

    // What the director asks of the player while it holds the clock for a shot with a mark or a retake (TV4 D4a). It goes over the switches of the panel without
    // changing them, so they are as the user left them when the director lets go. The loop is always off.
    struct TheaterHold
    {
        // A new one moves the clock to StartSeconds, once.
        std::uint64_t Serial{ 0 };
        double StartSeconds{ 0.0 };
        // The clock never goes past it.
        std::optional<double> StopSeconds{};
        // The speed (0 keeps the ghosts frozen) and whether the runs are in real time. None leaves the switches of the panel, the pause too.
        std::optional<float> Speed{};
        std::optional<bool> IsRealTime{};
        // The updates shown. None leaves the ones of the panel.
        std::optional<UpdateRange> Updates{};
        // The runs play even when the panel has them paused. Speed says so by itself.
        bool IsUnpaused{ false };
        // The clock stays where it is, whatever the speed.
        bool IsStill{ false };

        friend auto operator==(const TheaterHold&, const TheaterHold&) -> bool = default;
    };

    // The clock of the ghosts on screen, for whoever moves with them (the director).
    // note: TheaterPlayback::Seconds is the clock of the player, up to k_FramesAhead frames ahead of what is seen.
    struct TheaterShownClock
    {
        // Which load the runs are of, counted from 1. 0: no runs, so there is no clock.
        std::uint64_t Load{ 0 };
        // The seconds of the ghosts the next frame of the game shows: the next ones made, else the ones shown now. With the ghosts hidden, the clock of the player.
        double Seconds{ 0.0 };
        double Length{ 0.0 };
        // At the end the clock goes back to 0.
        bool IsLoop{ false };
        // Each run starts when it started in the training, else all at 0.
        bool IsRealTime{ true };
        // The last TheaterHold::Serial the clock was moved for, and whether the poses of the place it went to are not all in memory yet.
        std::uint64_t HoldSerial{ 0 };
        bool IsWaitingForPoses{ false };
        // Seconds of the runs per second of the video.
        double Speed{ 1.0 };
    };

    // An image of the game on screen while the video of a film goes (BOT8 1).
    struct TimelineImage
    {
        std::chrono::steady_clock::time_point Now{};
        // Where the film is in it, how long the film is, and the tick of the match.
        double Seconds{ 0.0 };
        double Length{ 0.0 };
        std::uint32_t Tick{ 0 };
        std::filesystem::path MatchFile{};
    };

    // The tick of the match a second of the video shows.
    struct TimelinePoint
    {
        double Video{ 0.0 };
        std::uint32_t Tick{ 0 };
    };

    // Which tick each second of a video shows, by the images that came out (BOT8 1): what the music goes by. In order, from second 0 to the end of the film.
    struct VideoTimeline
    {
        std::filesystem::path MatchFile{};
        // The second the film reached its end. The closing goes after it (k_VideoClosingSeconds).
        double ClosingStart{ 0.0 };
        std::vector<TimelinePoint> Points{};
    };

    // Where the image on screen is in the film that is loaded, for what is drawn over it (the match recap).
    struct TheaterFilmTick
    {
        std::uint64_t Load{ 0 };
        std::filesystem::path MatchFile{};
        // None while no pose of the film was seen yet.
        std::optional<std::uint32_t> Tick{};
        // Seconds of the film per second of the video, and whether it is over and stays at its end.
        double Speed{ 1.0 };
        bool IsOver{ false };
    };

    // What the render thread leaves to the thread of the player: the last frame of the game and how many came since the player took one.
    struct PlayerFrame
    {
        std::chrono::steady_clock::time_point Now{};
        // The time of a frame of the game lately (SmoothSeconds): what the clock moves in this one at x1.
        double Seconds{ 0.0 };
        bool IsGameTicking{ false };
        std::uint64_t Frames{ 0 };
        bool IsWaiting{ false };
    };

    // What the render thread counted since the start of the theater, for the measurement of the speeds of a film.
    struct FrameTally
    {
        std::uint64_t Frames{ 0 };
        // The frames with ghosts that were not in the one before, and the ones that waited for theirs (k_FrameWait) and how long in all.
        std::uint64_t NewFrames{ 0 };
        std::uint64_t Waits{ 0 };
        double WaitSeconds{ 0.0 };
        // The longest time between two frames since a step was measured.
        double WorstSeconds{ 0.0 };
    };

    // One frame of the game, for the pace of the theater: the time since the one before, the clock of the ghosts it shows, whether they are new, and whether some
    // run waited for its poses.
    struct PaceSample
    {
        double Milliseconds{ 0.0 };
        double Seconds{ 0.0 };
        bool IsNew{ false };
        bool IsPending{ false };
    };

    // The middle, the 99th percentile and the largest of some values.
    struct PaceSpread
    {
        double Median{ 0.0 };
        double High{ 0.0 };
        double Worst{ 0.0 };
    };

    // How even the ghosts moved in some frames of the game (TL2 P3). A step is what the clock moved in a frame, as parts of an even one: the speed by the time of
    // a frame. Even movement is every step at 1.
    struct TheaterPace
    {
        std::size_t Frames{ 0 };
        double GhostFramesPerSecond{ 0.0 };
        // The time of a frame of the game, and the time between two frames of ghosts, in milliseconds.
        PaceSpread Frame{};
        PaceSpread Interval{};
        PaceSpread Step{};
        // The frames where the clock did not move, those where it moved more than a quarter off an even step, and those where a run waited for its poses.
        std::size_t Still{ 0 };
        std::size_t Uneven{ 0 };
        std::size_t Pending{ 0 };
    };

    // A block a worker has to decode and the runs that wait for it.
    struct WindowJob
    {
        // The load the job is of: what a worker gives back for another one is dropped.
        std::uint64_t Generation{ 0 };
        RunBlock Block{};
        std::vector<std::size_t> Runs{};
    };

    // What a worker decoded for one run of a job.
    struct WindowArrival
    {
        std::uint64_t Generation{ 0 };
        std::size_t Run{ 0 };
        RunShare Share{};
    };

    // Which queue of the store of the windows a block waits in.
    enum class WindowQueue : std::uint8_t
    {
        None,
        // Some run reads the block ahead only.
        Prefetch,
        // Some run cannot play without it.
        Required
    };

    // A run that waits for a block, and in how many seconds of the clock it cannot play without it.
    struct WindowWait
    {
        std::size_t Run{ 0 };
        double Due{ 0.0 };
        // It cannot play without it now.
        bool IsRequired{ false };
    };

    // What the store of the windows knows of a block some run wants.
    struct WindowEntry
    {
        // The runs that wait for the block and no worker took it for yet.
        std::vector<WindowWait> Runs{};
        // Its place in the queue of the blocks read ahead: the soonest any of those runs needs it.
        double Due{ 0.0 };
        // The runs a worker is decoding the block for.
        std::vector<std::size_t> InFlightRuns{};
        WindowQueue Queue{ WindowQueue::None };
        // Some of the runs that wait cannot play without it.
        bool IsRequired{ false };
        bool IsInFlight{ false };
    };

    // What a run asks of the store after a Plan.
    struct WindowWish
    {
        std::size_t Run{ 0 };
        std::vector<RunBlock> Required{};
        std::vector<RunBlock> Prefetch{};
        std::vector<double> Dues{};
    };

    // A block with its place in the list of the bin, so letting it go asks for no memory.
    struct HeldPoses
    {
        PoseBlock Poses{};
        std::uint64_t Bytes{ 0 };
        HeldPoses* Next{ nullptr };
    };

    // What the bin, its thread and every block share, so the thread may let the last share of a block go.
    struct BinState
    {
        std::atomic<std::uint64_t> Bytes{ 0 };
        std::mutex Mutex{};
        std::condition_variable_any Wake{};
        std::condition_variable_any Freed{};
        // The blocks and the shares to free, and how many are not freed yet (the ones being freed count).
        HeldPoses* First{ nullptr };
        std::vector<std::shared_ptr<const void>> Shares{};
        std::uint64_t ShareBytes{ 0 };
        std::size_t Waiting{ 0 };
        // The thread takes what is left. Without it, whoever lets a block go frees it.
        bool IsOpen{ false };
    };

    // What the store of the windows holds, for the panel.
    struct WindowStats
    {
        // Blocks waiting for a worker that a run needs now, and blocks waiting that a run only reads ahead.
        std::uint32_t QueuedRequired{ 0 };
        std::uint32_t QueuedPrefetch{ 0 };
        std::uint32_t InFlight{ 0 };
        // Decoded blocks since the load began.
        std::uint64_t Decoded{ 0 };
    };

    struct TheaterStatus
    {
        TheaterLoadState State{ TheaterLoadState::Empty };
        // Why the last load failed, or what it left out.
        std::string Message{};
        TheaterSummary Summary{};
    };
}