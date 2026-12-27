module DevTools.Viewer.Theater.System;
import :Film;
import :Library;
import :Pool;
import :Timeline;
import :Windows;

import Common.Engine.Type;
import Common.Log.System;
import Services.Settings.State;
import Services.Telemetry.State;
import Engine.Render.DrawCapture.Type;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Animator.System;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using DevTools::Viewer::Theater::Type::LoadedRuns;
    using DevTools::Viewer::Theater::Type::SpeedPlan;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterFilm;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::MeasurementPoint;
    using DevTools::Viewer::Theater::Type::PaceSample;
    using DevTools::Viewer::Theater::Type::PlayerFrame;
    using DevTools::Viewer::Theater::Type::TheaterPace;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using DevTools::Viewer::Theater::Type::TheaterSpeedStep;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
    using DevTools::Viewer::Theater::Type::TimelineImage;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Theater::Type::VideoTimeline;
    using DevTools::Viewer::Theater::Type::WindowStats;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Run::RunInstant;
    using Blam::Runtime::Theater::Type::Run::RunPhase;

    using Common::Engine::Type::k_TicksPerSecond;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using DevTools::Viewer::Theater::Type::k_AdoptBudget;
    using DevTools::Viewer::Theater::Type::k_FramesAhead;
    using DevTools::Viewer::Theater::Type::k_FrameWait;
    using DevTools::Viewer::Theater::Type::k_FrameWaitSlice;
    using DevTools::Viewer::Theater::Type::k_LookaheadSeconds;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_MaxFilmSpeed;
    using DevTools::Viewer::Theater::Type::k_PlanStepSeconds;
    using DevTools::Viewer::Theater::Type::k_ReadAheadSeconds;
    using DevTools::Viewer::Theater::Type::k_SmoothFrames;
    using DevTools::Viewer::Theater::Type::k_StartMarginSeconds;
    using DevTools::Viewer::Theater::Type::k_StartMarginWait;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::k_PosesFolderName;
    using DevTools::Viewer::Theater::Type::k_VideoClosingSeconds;

    // The longest time of a frame that counts: a hitch (a load, a breakpoint) does not jump the runs forward.
    constexpr double k_MaxFrameSeconds{ 0.25 };

    // The most errors of unreadable blocks a load writes to the log.
    constexpr std::size_t k_MaxLoggedErrors{ 5 };

    // The time of the frames in a line of the pace.
    constexpr double k_PaceMilliseconds{ 1000.0 };
    constexpr double k_MicrosecondsPerMillisecond{ 1000.0 };

    // The seconds between two takes of the rate of decoded blocks.
    constexpr double k_RateSeconds{ 1.0 };

    // The speed of a video is taken over this much of it, in seconds.
    constexpr double k_SpeedSeconds{ 0.05 };

    // Frame by frame, the part of its distance to the frame it went out in that an image moves the next ones (one of this many). Small, so the rate stays the one of the video.
    constexpr int k_ImagePull{ 50 };

    constexpr double k_BytesPerMegabyte{ 1048576.0 };

    // return: The name of a speed in the log.
    auto NameOfSpeed(const TheaterSpeedStep& step) -> std::string
    {
        return step.VideoRate == 0 ? std::format("x{:.0f} live", step.Speed) : std::format("x{:.0f} at {} images per second of video", step.Speed, step.VideoRate);
    }
}

namespace DevTools::Viewer::Theater::System
{
    auto TheaterService::OnFrame(bool isLoggingTimings) noexcept -> void
    {
        try
        {
            // The ticks are watched every frame, with runs loaded or not, so a match that starts is known to be on its loading screen until its first tick.
            const auto now{ std::chrono::steady_clock::now() };
            const bool isGameTicking{ this->ObserveTicks(now) };

            // A game that never loads a theater never pays for a thread.
            if (!m_Player.joinable() && !m_TheaterStore.HasLoadRequest()) return;

            const double lastSeconds{ m_LastFrame ? std::chrono::duration<double>(now - *m_LastFrame).count() : 0.0 };
            if (m_LastFrame)
            {
                m_FrameTimes.push_back((std::min)(lastSeconds, k_MaxFrameSeconds));
                if (m_FrameTimes.size() > k_SmoothFrames) m_FrameTimes.pop_front();
            }
            m_LastFrame = now;
            const std::vector<double> times{ m_FrameTimes.begin(), m_FrameTimes.end() };
            const double seconds{ SmoothSeconds(times) };

            std::optional<GhostFrame> next{};
            bool isClearDue{ false };
            bool isAwaited{ false };
            {
                const std::lock_guard<std::mutex> lock{ m_FrameMutex };
                isClearDue = std::exchange(m_IsClearDue, false);
                m_ImageSeconds = m_ShownSeconds;
                this->RecordVideo(now);
                if (isClearDue) m_ShownSeconds.reset();
                m_Frame.Seconds = seconds;
                // Frame by frame a game faster than the video shows each of its images more than once.
                if (this->IsImageDue(now))
                {
                    next = this->TakeReady(now);
                    isAwaited = !next && m_IsStepDue && isGameTicking;
                }

                m_Tally.WorstSeconds = (std::max)(m_Tally.WorstSeconds, lastSeconds);
                ++m_Tally.Frames;

                m_Frame.Now = now;
                m_Frame.IsGameTicking = isGameTicking;
                ++m_Frame.Frames;
                m_Frame.IsWaiting = true;
            }

            if (!m_Player.joinable()) m_Player = std::jthread{ [this](std::stop_token stop) { this->Play(stop); } };

            if (isAwaited) next = this->AwaitStep();

            this->ShowNext(std::move(next), isClearDue);
            if (isLoggingTimings) this->LogPace(now);
            else m_PaceAt.reset();

            // Last: the player runs before the ordinary threads, and must not take the processor from this one with the frame half done.
            m_FrameWake.notify_one();
        }
        catch (...)
        {
            try
            {
                if (!m_IsStartFailed) m_Log.Message("[TheaterService] ERROR: A frame of the game could not be given to the theater.");
                m_IsStartFailed = true;
            }
            catch (...)
            {
            }
        }
    }

    auto TheaterService::GetShownClock() const -> TheaterShownClock
    {
        const std::lock_guard<std::mutex> lock{ m_FrameMutex };
        TheaterShownClock clock{ m_PlayerClock };
        if (clock.Load == 0 || !m_IsGhostClock) return clock;

        // note: An image that is not due at the next frame waits, and the one on screen stays.
        const auto nextFrame{ m_Frame.Now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>{ m_Frame.Seconds }) };
        const bool isNextShown{ !m_Ready.empty() && (!m_ShownSeconds || this->IsImageDue(nextFrame)) };
        if (isNextShown) clock.Seconds = m_Ready.front().Seconds;
        else if (m_ShownSeconds && !m_IsClearDue) clock.Seconds = *m_ShownSeconds;
        return clock;
    }

    auto TheaterService::GetFilmTick() const -> std::optional<TheaterFilmTick>
    {
        const std::lock_guard<std::mutex> lock{ m_FrameMutex };
        if (!m_Film || m_PlayerClock.Load == 0) return std::nullopt;

        // With the ghosts hidden nothing of the image says the time, so it is the one of the player.
        const std::optional<double> seconds{ m_IsGhostClock ? m_ImageSeconds : std::optional<double>{ m_PlayerClock.Seconds } };
        TheaterFilmTick film{ .Load = m_PlayerClock.Load, .MatchFile = m_Film->MatchFile, .Speed = m_PlayerClock.Speed };
        if (seconds)
        {
            film.Tick = FilmTickAt(*m_Film, *seconds);
            film.IsOver = !m_PlayerClock.IsLoop && *seconds >= m_PlayerClock.Length;
        }
        return film;
    }

    auto TheaterService::RecordVideo(std::chrono::steady_clock::time_point now) -> void
    {
        if (!m_IsVideo || !m_Film)
        {
            m_Timelines.Forget();
            return;
        }
        if (!m_ImageSeconds) return;

        if (std::optional<VideoTimeline> ended{ m_Timelines.See(TimelineImage{ .Now = now, .Seconds = *m_ImageSeconds, .Length = m_PlayerClock.Length,
            .Tick = FilmTickAt(*m_Film, *m_ImageSeconds), .MatchFile = m_Film->MatchFile }) }) m_EndedVideo = std::move(ended);
    }

    auto TheaterService::WriteTimeline(const VideoTimeline& timeline) -> void
    {
        const std::filesystem::path file{ TimelineFileOf(timeline.MatchFile) };
        const std::u8string name{ file.u8string() };
        const std::string shown{ name.begin(), name.end() };
        if (Animator::System::WriteWhole(file, FormatTimeline(timeline)))
        {
            m_Log.Message("[TheaterService] INFO: The video is over after {:.1f} s, and its map of time ({} points) is in '{}'.", timeline.ClosingStart, timeline.Points.size(), shown);
        }
        else m_Log.Message("[TheaterService] WARNING: The map of time of the video could not be written to '{}'.", shown);
    }

    auto TheaterService::Play(std::stop_token stop) -> void
    {
        PrepareThread(true);
        while (!stop.stop_requested())
        {
            PlayerFrame frame{};
            std::optional<VideoTimeline> ended{};
            {
                std::unique_lock<std::mutex> lock{ m_FrameMutex };
                if (!m_FrameWake.wait(lock, stop, [this]() { return m_Frame.IsWaiting; }) || stop.stop_requested()) return;

                // The last frame is taken: the ones it replaced are only counted.
                frame = m_Frame;
                m_Frame.Frames = 0;
                m_Frame.IsWaiting = false;
                ended = std::exchange(m_EndedVideo, std::nullopt);
            }

            try
            {
                // The film stays at its end now, so nothing waits for the disk.
                if (ended) this->WriteTimeline(*ended);

                bool isMore{ true };
                while (isMore && !stop.stop_requested())
                {
                    const auto start{ std::chrono::steady_clock::now() };
                    isMore = this->Step(frame);
                    // Counted once, however many frames of ghosts it makes.
                    frame.Frames = 0;

                    const std::chrono::duration<double> took{ std::chrono::steady_clock::now() - start };
                    const auto microseconds{ static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(took).count()) };
                    m_LongestStep.store((std::max)(m_LongestStep.load(std::memory_order_relaxed), microseconds), std::memory_order_relaxed);
                    if (!m_IsMade) continue;

                    m_StepTimes.push_back((std::min)(took.count(), k_MaxFrameSeconds));
                    if (m_StepTimes.size() > k_SmoothFrames) m_StepTimes.pop_front();
                }
            }
            catch (...)
            {
                try
                {
                    this->SetStepDue(false);
                    this->ShowGhosts(false);
                    if (!m_IsFailed) m_Log.Message("[TheaterService] ERROR: The frame of the theater failed. The ghosts are turned off.");
                    m_IsFailed = true;
                }
                catch (...)
                {
                }
            }
        }
    }

    auto TheaterService::Step(const PlayerFrame& frame) -> bool
    {
        const auto now{ frame.Now };
        m_IsMade = false;
        // A player slower than the game moves the clock by its own time, once enough steps say so: the first ones of a load are longer than the rest.
        double realSeconds{ frame.Seconds };
        if (m_StepTimes.size() >= k_SmoothFrames)
        {
            const std::vector<double> steps{ m_StepTimes.begin(), m_StepTimes.end() };
            realSeconds = (std::max)(realSeconds, SmoothSeconds(steps));
        }
        const bool isGameTicking{ frame.IsGameTicking };

        if (m_TheaterStore.TakeUnloadRequest())
        {
            {
                // A load that finished and was not adopted yet goes with the unload. One still running is dropped when it arrives.
                const std::lock_guard<std::mutex> lock{ m_LoadedMutex };
                m_IsDiscardPending = !m_Loaded && m_IsLoading.load(std::memory_order_acquire);
                m_Loaded.reset();
            }
            this->Unload();
            m_TheaterStore.PublishStatus(TheaterStatus{});
        }

        // The result of a load is taken before the next load starts. The flag is read first: one that finishes in between is taken at the next frame, and no load
        // starts over a result that nobody took.
        const bool isLoading{ m_IsLoading.load(std::memory_order_acquire) };
        this->AdoptLoaded();
        if (!isLoading)
        {
            if (std::optional<TheaterLoadRequest> request{ m_TheaterStore.TakeLoadRequest() }) this->StartLoad(std::move(*request));
        }
        if (!m_Library)
        {
            if (m_Measurement)
            {
                TheaterControls controls{ m_TheaterStore.GetControls() };
                this->EndMeasurement("stopped, no runs are loaded", controls);
            }
            this->SetStepDue(false);
            this->ShowGhosts(false);
            return false;
        }

        TheaterControls controls{ m_TheaterStore.GetControls() };
        this->StepMeasurement(now, controls);
        const std::optional<TheaterHold> hold{ m_TheaterStore.GetHold() };
        if (hold) controls = ApplyHold(*hold, controls);

        // A video of the whole film goes at the speeds of its plan and ends once, and a mark of the director with a speed rules over it.
        const std::optional<TheaterFilm>& film{ m_Library->Summary.Film };
        const bool isVideo{ film && controls.VideoSeconds > 0.0f && !(hold && hold->Speed) };
        std::shared_ptr<const SpeedPlan> plan{};
        if (isVideo)
        {
            controls.IsLoop = false;
            plan = m_TheaterStore.GetSpeedPlan();
            if (plan && (plan->Points.empty() || plan->MatchFile != film->MatchFile || plan->VideoSeconds != controls.VideoSeconds)) plan.reset();
        }

        const double length{ PlaybackLength(m_Library->Summary, controls.IsRealTime) };
        std::optional<double> seek{ m_TheaterStore.TakeSeekRequest() };
        if (hold && hold->Serial != m_HoldSerial)
        {
            // The jump of the director wins over the time slider in the same frame.
            m_HoldSerial = hold->Serial;
            seek = hold->StartSeconds;
        }
        if (seek)
        {
            // The ghosts made ahead are of before the seek.
            this->ForgetReady(false);
        }

        m_Clock.IsPaused = controls.IsPaused;
        const bool isFilm{ film.has_value() };
        m_Clock.Speed = std::clamp(static_cast<double>(controls.Speed), static_cast<double>(k_MinSpeed), static_cast<double>(isFilm ? k_MaxFilmSpeed : k_MaxSpeed));

        // Frame by frame every step is one image of the video, whatever the game and the player take.
        // note: With the ghosts hidden no image is made, so nothing would keep the pace.
        const bool isFrameByFrame{ isFilm && controls.VideoRate != 0 && controls.IsShowGhosts };
        if (isFrameByFrame) realSeconds = 1.0 / static_cast<double>(controls.VideoRate);
        const auto advance = [&](const TheaterClock& clock, double stepSeconds) -> TheaterClock
        {
            TheaterClock moved{ clock };
            if (!isVideo) moved = Blam::Runtime::Theater::System::Advance(clock, stepSeconds);
            else if (plan && !clock.IsPaused)
            {
                const double video{ VideoAt(*plan, clock.Seconds) + stepSeconds };
                // note: The poses may go on a little after the last sample of the match, and the video ends with both.
                moved = Blam::Runtime::Theater::System::Seek(clock, video >= plan->Points.back().Video ? length : FilmAt(*plan, video));
            }
            moved = WrapClock(moved, length, controls.IsLoop);
            if (hold && hold->StopSeconds) moved.Seconds = (std::min)(moved.Seconds, *hold->StopSeconds);
            return moved;
        };

        // The speed of a video is the one of the place it is at, and it reads ahead what its next seconds need, which may go much faster.
        double lead{ k_ReadAheadSeconds * m_Clock.Speed };
        if (plan)
        {
            const double video{ VideoAt(*plan, seek.value_or(m_Clock.Seconds)) };
            const double from{ (std::min)(video, plan->Points.back().Video - k_SpeedSeconds) };
            m_Clock.Speed = std::clamp((FilmAt(*plan, from + k_SpeedSeconds) - FilmAt(*plan, from)) / k_SpeedSeconds, static_cast<double>(k_MinSpeed), static_cast<double>(k_MaxFilmSpeed));
            lead = FilmAt(*plan, video + k_ReadAheadSeconds) - FilmAt(*plan, video);
        }

        // The clock of this frame. It is kept only when every run inside its time holds the blocks of it (below): while a window waits for its poses the clock stays.
        // note: A seek moves the clock while the game waits too, so the ghosts can be placed before the match starts.
        const double secondsBefore{ m_Clock.Seconds };
        // The video starts with the image of its start, so a seek of one shows its place before it moves on.
        const double step{ isGameTicking && !m_IsHoldingClock && !(isVideo && seek) ? realSeconds : 0.0 };
        // note: Frame by frame a game faster than the video wakes the player more often than it takes its images.
        const bool isAhead{ isFrameByFrame && !seek && this->CountReady() >= k_FramesAhead };
        const TheaterClock candidate{ isAhead ? m_Clock : advance(seek ? Blam::Runtime::Theater::System::Seek(m_Clock, *seek) : m_Clock, step) };

        // The clock goes to a place of its own instead of moving on: it is held there until what it needs to play from there is in memory.
        // note: Other updates are other runs, whose blocks are not in memory yet, so it is one more jump.
        const bool isRunsChanged{ m_PosedSeconds && (m_IsPosedRealTime != controls.IsRealTime || m_PosedUpdates != controls.Updates) };
        const bool isJump{ seek || !m_PosedSeconds || candidate.Seconds < m_Clock.Seconds || isRunsChanged };
        if (isJump && (seek || !m_IsHoldingClock)) m_MarginSince.reset();
        if (isJump) m_IsHoldingClock = true;

        const auto& runs{ m_Library->Summary.Runs };
        const std::size_t runCount{ m_Library->Runs.size() };

        // The blocks each run needs are worked out when the clock moved a little, at a seek, at the first poses, and now and then while a run waits (so a block a run
        // read ahead is asked for as one it cannot play without).
        const bool isFar{ !m_PlannedSeconds || std::abs(candidate.Seconds - *m_PlannedSeconds) >= k_PlanStepSeconds || seek.has_value() };
        const bool isWaitDue{ m_IsWaitingForPoses && now - m_PlannedAt >= std::chrono::duration<double>(k_PlanStepSeconds) };
        if (m_IsPlanDue || isFar || m_Windows.IsPlanStale() || isWaitDue || m_IsPlannedRealTime != controls.IsRealTime || m_IsPlannedLoop != controls.IsLoop ||
            m_PlannedUpdates != controls.Updates)
        {
            const auto place{ [&](double clock, std::vector<std::optional<double>>& places)
                {
                    places.assign(runCount, std::nullopt);
                    for (std::size_t i{ 0 }; i < runCount; ++i)
                    {
                        // A run that is not shown needs no poses.
                        if (i < runs.size() && !IsUpdateShown(controls.Updates, runs[i].Update)) continue;

                        const double start{ i < runs.size() ? runs[i].StartSeconds : 0.0 };
                        const double runLength{ i < runs.size() ? runs[i].Seconds : 0.0 };
                        const std::optional<double> seconds{ RunSecondsAt(clock, start, controls.IsRealTime) };
                        // A tick more than its time: at the very end the clock may round past it while InstantAt still asks for its last pose.
                        if (seconds) places[i] = *seconds <= runLength + (1.0 / static_cast<double>(k_TicksPerSecond)) ? seconds : std::nullopt;
                        else if (start - clock < (std::max)(k_LookaheadSeconds, lead)) places[i] = clock - start;
                    }
                } };
            place(candidate.Seconds, m_PlanSeconds);

            // Near the end of the loop the start is read ahead, so the clock does not wait there.
            const double left{ (std::max)(length - candidate.Seconds, 0.0) };
            m_LoopSeconds.clear();
            if (controls.IsLoop && left <= lead) place(0.0, m_LoopSeconds);

            // Wherever a seek or the end of the loop put the clock, from there it plays forward.
            m_Windows.Plan(m_PlanSeconds, PlayDirection::Forward, lead, m_LoopSeconds, left);
            m_PlannedSeconds = candidate.Seconds;
            m_PlannedAt = now;
            m_IsPlannedRealTime = controls.IsRealTime;
            m_IsPlannedLoop = controls.IsLoop;
            m_PlannedUpdates = controls.Updates;
            m_IsPlanDue = false;
        }
        m_Windows.Adopt(k_AdoptBudget);
        for (const std::string& error : m_Windows.TakeErrors())
        {
            if (m_LoggedErrors++ < k_MaxLoggedErrors) m_Log.Message("[TheaterService] WARNING: A block of poses could not be read: {}", error);
        }

        // The poses are taken again only when the clock moved (or the ghosts were off, or a window was waiting): a paused run keeps the frame the engine path already has.
        // note: Switching real time on or off moves every run, so it takes the poses again too. So do other copies of the test of performance, because the
        // instants of an earlier frame cannot be read any more.
        const bool isCopiesChanged{ controls.Copies != m_MadeCopies || controls.CopySpacing != m_MadeSpacing };
        const bool isNew{ seek.has_value() || !m_PosedSeconds || *m_PosedSeconds != candidate.Seconds || !m_IsGhostsShown || isRunsChanged ||
            m_IsWaitingForPoses || (isCopiesChanged && controls.IsShowGhosts) };
        bool isMade{ false };
        if (isNew)
        {
            // In real time a run that has not started yet has no pose and no ghost.
            m_Instants.clear();
            m_Waiting = 0;
            m_Hidden = 0;
            for (std::size_t i{ 0 }; i < runCount; ++i)
            {
                if (i < runs.size() && !IsUpdateShown(controls.Updates, runs[i].Update))
                {
                    ++m_Hidden;
                    continue;
                }

                const double start{ i < runs.size() ? runs[i].StartSeconds : 0.0 };
                const std::optional<double> seconds{ RunSecondsAt(candidate.Seconds, start, controls.IsRealTime) };
                if (!seconds)
                {
                    ++m_Waiting;
                    continue;
                }

                m_Instants.push_back(Blam::Runtime::Theater::System::InstantAt(m_Windows.Window(i), *seconds));
            }
            m_Counts = CountPlayback(m_Instants);

            const bool isPending{ std::ranges::any_of(m_Instants, [](const RunInstant& instant) { return instant.Phase == RunPhase::Pending; }) };
            // What a run waits for from now on is asked first at the next frame, not at the next plan.
            if (isPending && !m_IsWaitingForPoses) m_IsPlanDue = true;

            // A clock that is about to run after a jump waits a little more for the blocks right after. One that stays still shows the place at once.
            bool isMarginDue{ false };
            if (!isPending && m_IsHoldingClock && isGameTicking && !controls.IsPaused)
            {
                if (!m_MarginSince) m_MarginSince = now;
                isMarginDue = now - *m_MarginSince < k_StartMarginWait && !m_Windows.HasAhead(k_StartMarginSeconds * m_Clock.Speed);
            }

            m_IsWaitingForPoses = isPending || isMarginDue;
            if (m_IsWaitingForPoses)
            {
                // Nothing new is shown and the clock waits: where a jump put it, or where the last whole poses were.
                if (m_IsHoldingClock) m_Clock = candidate;
            }
            else
            {
                m_Clock = candidate;
                m_IsHoldingClock = false;
                m_PosedSeconds = m_Clock.Seconds;
                m_IsPosedRealTime = controls.IsRealTime;
                m_PosedUpdates = controls.Updates;
                isMade = true;
            }
        }

        // Only a wait the user sees is worth more of the machine.
        m_Windows.SetRush(m_IsHoldingClock && m_IsWaitingForPoses && controls.IsShowGhosts);

        // The ghosts are made right here, while the instants of this frame are good.
        if (controls.IsShowGhosts && isMade)
        {
            this->MakeGhosts(std::clamp(controls.Copies, std::uint32_t{ 1 }, k_MaxCopies), controls.CopySpacing);
            m_MadeCopies = controls.Copies;
            m_MadeSpacing = controls.CopySpacing;
        }
        if (m_MeasurementPoint && m_MeasurementPoint->Phase == MeasurementPhase::Measuring)
        {
            m_MeasuredFrames += frame.Frames;
            if (!seek) m_MeasuredFilmSeconds += (std::max)(m_Clock.Seconds - secondsBefore, 0.0);
        }

        const WindowStats stats{ m_Windows.GetStats() };
        if (std::chrono::duration<double>(now - m_RateAt).count() >= k_RateSeconds)
        {
            const double seconds{ std::chrono::duration<double>(now - m_RateAt).count() };
            m_BlocksPerSecond = static_cast<float>(static_cast<double>(stats.Decoded - (std::min)(stats.Decoded, m_RateDecoded)) / seconds);
            m_RateDecoded = stats.Decoded;
            m_RateAt = now;
        }

        TheaterPlayback playback{ m_Counts };
        playback.Waiting = m_Waiting;
        playback.Hidden = m_Hidden;
        playback.Seconds = m_Clock.Seconds;
        playback.Length = length;
        playback.IsWaitingForGame = !isGameTicking;
        playback.IsWaitingForPlan = isVideo && !plan;
        if (plan)
        {
            playback.VideoSeconds = VideoAt(*plan, m_Clock.Seconds);
            playback.VideoLength = plan->Points.back().Video + k_VideoClosingSeconds;
        }
        playback.PoseBytes = m_Windows.HeldBytes();
        playback.BlocksWanted = stats.QueuedRequired + stats.QueuedPrefetch + stats.InFlight;
        playback.BlocksPerSecond = m_BlocksPerSecond;
        playback.Ghosts = controls.IsShowGhosts ? m_MadeGhosts : 0;
        playback.MakeMicroseconds = m_MakeMicroseconds;
        if (m_Measurement && m_MeasurementPoint)
        {
            playback.MeasurementStep = m_MeasurementPoint->Step + 1;
            playback.MeasurementSteps = CountSteps(*m_Measurement);
            playback.StepPhase = m_MeasurementPoint->Phase;
        }
        m_TheaterStore.PublishPlayback(playback);

        this->ShowGhosts(controls.IsShowGhosts);
        this->SetStepDue(isFrameByFrame && isGameTicking && !m_IsMakeFailed && controls.IsShowGhosts && !m_Clock.IsPaused &&
            (m_IsWaitingForPoses || advance(m_Clock, realSeconds).Seconds != m_Clock.Seconds));

        const std::lock_guard<std::mutex> lock{ m_FrameMutex };
        m_PlayerClock = TheaterShownClock{ .Load = m_Loads, .Seconds = m_Clock.Seconds, .Length = length, .IsLoop = controls.IsLoop, .IsRealTime = controls.IsRealTime,
            .HoldSerial = m_HoldSerial, .IsWaitingForPoses = m_IsWaitingForPoses, .Speed = m_Clock.Speed };
        m_Film = m_Library->Summary.Film;
        m_IsGhostClock = controls.IsShowGhosts;
        // note: Also while it waits for its plan and under a mark of the director with a speed: the images that come out are its own all the same.
        m_IsVideo = film && controls.VideoSeconds > 0.0f && controls.IsShowGhosts;
        m_ImagePeriod = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>{ isFrameByFrame ? realSeconds : 0.0 });
        // A frame of the game that came meanwhile goes first: it says whether the game still ticks.
        return m_IsMade && m_Ready.size() < k_FramesAhead && !m_Frame.IsWaiting;
    }

    auto TheaterService::StepMeasurement(std::chrono::steady_clock::time_point now, TheaterControls& controls) -> void
    {
        if (m_TheaterStore.TakeMeasurementStopRequest() && m_Measurement) this->EndMeasurement("stopped", controls);

        if (std::optional<TheaterMeasurement> request{ m_TheaterStore.TakeMeasurementRequest() })
        {
            if (m_Measurement) this->EndMeasurement("replaced by a new one", controls);
            const std::size_t count{ CountSteps(*request) };
            if (count == 0)
            {
                m_Log.Message("[TheaterService] WARNING: The measurement has no ghost count, it does not start.");
            }
            else if (!request->Speeds.empty() && !m_Library->Summary.Film)
            {
                m_Log.Message("[TheaterService] WARNING: The speeds are measured with a film, and the runs are of a training. The measurement does not start.");
            }
            else if (!request->Speeds.empty())
            {
                m_Measurement = std::move(*request);
                m_MeasurementStart = now;
                m_MeasurementPoint.reset();
                m_ControlsBeforeMeasurement = controls;
                m_Log.Message("[TheaterService] INFO: Measurement of speeds started: {} steps, {} runs, settle {:.1f} s, hold {:.1f} s.", count, m_Library->Runs.size(),
                    m_Measurement->SettleSeconds, m_Measurement->HoldSeconds);
            }
            else
            {
                std::string counts{};
                for (const std::uint32_t ghosts : request->Ghosts) counts += std::format("{}{}", counts.empty() ? "" : " ", ghosts);

                m_Measurement = std::move(*request);
                m_MeasurementStart = now;
                m_MeasurementPoint.reset();
                m_ControlsBeforeMeasurement = controls;
                m_Log.Message("[TheaterService] INFO: Measurement started: label '{}', ghost counts {}, {} runs, copy spacing {:.2f} wu, settle {:.1f} s, hold {:.1f} s, "
                    "ghosts {}.", m_Measurement->Label, counts, m_Library->Runs.size(), controls.CopySpacing, m_Measurement->SettleSeconds,
                    m_Measurement->HoldSeconds, controls.IsShowGhosts ? "shown" : "hidden");
            }
        }

        if (!m_Measurement) return;

        const std::size_t steps{ CountSteps(*m_Measurement) };
        const MeasurementPoint point{ MeasurementAt(*m_Measurement, std::chrono::duration<double>(now - m_MeasurementStart).count()) };
        const bool isNewStep{ !m_MeasurementPoint || m_MeasurementPoint->Step != point.Step };
        if (isNewStep && m_MeasurementPoint && m_MeasurementPoint->Phase == MeasurementPhase::Measuring)
        {
            // The time the ghosts took to make in the step, on the thread of the player (not in Artemis at Present).
            const std::uint64_t makes{ m_Makes - m_MeasuredMakesStart };
            const std::uint64_t nanoseconds{ m_MakeNanoseconds - m_MeasuredNanosecondsStart };
            const double makeMilliseconds{ makes == 0 ? 0.0 : static_cast<double>(nanoseconds) / 1'000'000.0 / static_cast<double>(makes) };
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {}: the theater made the ghosts {} times in {} frames, {:.2f} ms each, on a thread of its own.",
                m_MeasurementPoint->Step + 1, steps, makes, m_MeasuredFrames, makeMilliseconds);
            if (!m_Measurement->Speeds.empty()) this->LogSpeedStep(now, makeMilliseconds);
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {} ends.", m_MeasurementPoint->Step + 1, steps);
        }

        if (point.Phase == MeasurementPhase::Finished)
        {
            this->EndMeasurement("finished", controls);
            return;
        }

        if (isNewStep && !m_Measurement->Speeds.empty()) this->BeginSpeedStep(point.Step, controls);
        else if (isNewStep)
        {
            const auto runs{ static_cast<std::uint32_t>(m_Library->Runs.size()) };
            const std::uint32_t asked{ m_Measurement->Ghosts[point.Step] };
            controls.Copies = CopiesForGhosts(asked, runs);
            m_TheaterStore.ChangeControls([copies = controls.Copies](TheaterControls& each) { each.Copies = copies; });
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {}: {} copies of {} runs for {} ghosts asked.", point.Step + 1, steps, controls.Copies, runs,
                asked);
        }

        const bool isMeasuringNow{ point.Phase == MeasurementPhase::Measuring && (isNewStep || m_MeasurementPoint->Phase != MeasurementPhase::Measuring) };
        if (isMeasuringNow)
        {
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {} measured from here: {} ghosts made, label '{}'.", point.Step + 1, steps,
                m_MadeGhosts, m_Measurement->Speeds.empty() ? m_Measurement->Label : NameOfSpeed(m_Measurement->Speeds[point.Step]));
            m_MeasuredFrames = 0;
            m_MeasuredMakesStart = m_Makes;
            m_MeasuredNanosecondsStart = m_MakeNanoseconds;
            m_MeasuredAt = now;
            m_MeasuredBlocksStart = m_Windows.GetStats().Decoded;
            m_MeasuredFilmSeconds = 0.0;

            const std::lock_guard<std::mutex> lock{ m_FrameMutex };
            m_Tally.WorstSeconds = 0.0;
            m_MeasuredTally = m_Tally;
        }

        m_MeasurementPoint = point;
    }

    auto TheaterService::BeginSpeedStep(std::size_t step, TheaterControls& controls) -> void
    {
        const TheaterSpeedStep& asked{ m_Measurement->Speeds[step] };
        const auto change = [&asked](TheaterControls& each) -> void
        {
            each.Speed = asked.Speed;
            each.VideoRate = asked.VideoRate;
            each.VideoSeconds = 0.0f;
            each.IsPaused = false;
            // A film shorter than the step starts again.
            each.IsLoop = true;
            each.IsShowGhosts = true;
        };
        change(controls);
        m_TheaterStore.ChangeControls(change);
        m_TheaterStore.RequestSeek(0.0);
    }

    auto TheaterService::LogSpeedStep(std::chrono::steady_clock::time_point now, double makeMilliseconds) -> void
    {
        FrameTally tally{};
        {
            const std::lock_guard<std::mutex> lock{ m_FrameMutex };
            tally = m_Tally;
        }

        const TheaterSpeedStep& asked{ m_Measurement->Speeds[m_MeasurementPoint->Step] };
        const double seconds{ (std::max)(std::chrono::duration<double>(now - m_MeasuredAt).count(), std::numeric_limits<double>::epsilon()) };
        const std::uint64_t frames{ tally.Frames - m_MeasuredTally.Frames };
        m_Log.Message("[TheaterService] INFO: Speed step {} of {}, {}: {} frames in {:.2f} s, {:.1f} per second, worst {:.1f} ms; {} with new ghosts; the film went {:.1f} s, x{:.2f} in the "
            "video; {} frames waited {:.1f} ms in all; {:.1f} blocks read per second; {:.2f} ms to make the ghosts; {:.0f} MB of poses.", m_MeasurementPoint->Step + 1,
            CountSteps(*m_Measurement), NameOfSpeed(asked), frames, seconds, static_cast<double>(frames) / seconds, tally.WorstSeconds * k_PaceMilliseconds,
            tally.NewFrames - m_MeasuredTally.NewFrames, m_MeasuredFilmSeconds, m_MeasuredFilmSeconds / seconds, tally.Waits - m_MeasuredTally.Waits,
            (tally.WaitSeconds - m_MeasuredTally.WaitSeconds) * k_PaceMilliseconds, static_cast<double>(m_Windows.GetStats().Decoded - m_MeasuredBlocksStart) / seconds, makeMilliseconds,
            static_cast<double>(m_Windows.HeldBytes()) / k_BytesPerMegabyte);
    }

    auto TheaterService::EndMeasurement(std::string_view why, TheaterControls& controls) -> void
    {
        if (m_Measurement && !m_Measurement->Speeds.empty())
        {
            // note: With no runs loaded the next Play already said whether its ghosts are drawn.
            const auto restore = [this, isLoaded = m_Library != nullptr](TheaterControls& each) -> void
            {
                each.Speed = m_ControlsBeforeMeasurement.Speed;
                each.VideoRate = m_ControlsBeforeMeasurement.VideoRate;
                each.IsLoop = m_ControlsBeforeMeasurement.IsLoop;
                if (!isLoaded) return;

                each.IsPaused = m_ControlsBeforeMeasurement.IsPaused;
                each.IsShowGhosts = m_ControlsBeforeMeasurement.IsShowGhosts;
            };
            restore(controls);
            m_TheaterStore.ChangeControls(restore);
            m_Log.Message("[TheaterService] INFO: Measurement {}, the speed is back to x{:.2f}.", why, controls.Speed);
            m_Measurement.reset();
            m_MeasurementPoint.reset();
            return;
        }

        // The copies are back before the log says the measurement ended.
        controls.Copies = m_ControlsBeforeMeasurement.Copies;
        m_TheaterStore.ChangeControls([copies = controls.Copies](TheaterControls& each) { each.Copies = copies; });
        m_Log.Message("[TheaterService] INFO: Measurement {} (label '{}'), copies back to {}.", why, m_Measurement ? m_Measurement->Label : std::string{},
            m_ControlsBeforeMeasurement.Copies);
        m_Measurement.reset();
        m_MeasurementPoint.reset();
    }

    auto TheaterService::LogPace(std::chrono::steady_clock::time_point now) -> void
    {
        const std::shared_ptr<const GhostFrame> newer{ m_GhostFrameStore.ShareIfNewer(m_PaceVersion) };
        const bool isFirst{ !m_PaceAt };
        if (isFirst) m_Pace.clear();

        PaceSample sample{ .Milliseconds = isFirst ? 0.0 : std::chrono::duration<double, std::milli>(now - *m_PaceAt).count() };
        sample.Seconds = newer ? newer->Seconds : (m_Pace.empty() ? 0.0 : m_Pace.back().Seconds);
        sample.IsNew = newer != nullptr;
        const TheaterPlayback playback{ m_TheaterStore.GetPlayback() };
        sample.IsPending = playback.Pending != 0;
        if (newer) m_PaceVersion = newer->Version;
        m_PaceAt = now;
        m_Pace.push_back(sample);

        double milliseconds{ 0.0 };
        for (std::size_t index{ 1 }; index < m_Pace.size(); ++index) milliseconds += m_Pace[index].Milliseconds;
        if (milliseconds < k_PaceMilliseconds) return;

        const TheaterControls controls{ m_TheaterStore.GetControls() };
        double speed{ 0.0 };
        bool isFrameByFrame{ false };
        {
            const std::lock_guard<std::mutex> lock{ m_FrameMutex };
            speed = m_PlayerClock.Speed;
            isFrameByFrame = m_Film && controls.VideoRate != 0;
        }
        // Frame by frame the clock goes with the images, not with the time.
        const double asked{ speed };
        const auto images{ static_cast<double>(std::ranges::count_if(m_Pace | std::views::drop(1), &PaceSample::IsNew)) * k_PaceMilliseconds / milliseconds };
        if (isFrameByFrame) speed *= images / static_cast<double>(controls.VideoRate);
        const TheaterPace pace{ MeasurePace(m_Pace, speed) };
        m_Pace.assign(1, sample);
        const std::uint32_t longest{ m_LongestStep.exchange(0, std::memory_order_relaxed) };
        if (playback.Ghosts == 0 || controls.IsPaused) return;

        m_Log.Message("[TheaterService] INFO: Pace of the theater at x{:.2f} over {} frames: {:.1f} ghost frames per second, between them median {:.1f} ms, p99 {:.1f}, worst {:.1f}; "
            "clock step per frame (even = 1) median {:.2f}, p99 {:.2f}, worst {:.2f}, {} still and {} uneven; {} frames waited for poses; frame of the game median {:.1f} ms, "
            "p99 {:.1f}, worst {:.1f}; longest step of the player {:.1f} ms, {} blocks wanted, {:.0f} read per second.", asked, pace.Frames, pace.GhostFramesPerSecond,
            pace.Interval.Median, pace.Interval.High, pace.Interval.Worst, pace.Step.Median, pace.Step.High, pace.Step.Worst, pace.Still, pace.Uneven, pace.Pending,
            pace.Frame.Median, pace.Frame.High, pace.Frame.Worst, static_cast<double>(longest) / k_MicrosecondsPerMillisecond, playback.BlocksWanted, playback.BlocksPerSecond);
    }

    auto TheaterService::ObserveTicks(std::chrono::steady_clock::time_point now) -> bool
    {
        const std::uint64_t ticks{ m_TelemetryStore.m_TotalTicks.load(std::memory_order_relaxed) };
        if (m_SeenTicks && *m_SeenTicks != ticks) m_LastTickAt = now;
        m_SeenTicks = ticks;

        std::optional<double> secondsSinceTick{};
        if (m_LastTickAt) secondsSinceTick = std::chrono::duration<double>(now - *m_LastTickAt).count();
        return IsGameTicking(secondsSinceTick);
    }

    auto TheaterService::StartLoad(TheaterLoadRequest request) -> void
    {
        m_IsLoading.store(true, std::memory_order_release);
        m_TheaterStore.PublishStatus(TheaterStatus{ .State = TheaterLoadState::Loading, .Message = std::format("loading {}", request.IndexPath) });

        const std::filesystem::path poses{ std::filesystem::path{ m_SettingsStore.GetAppDataDirectory() } / k_PosesFolderName };
        m_Loader = std::jthread{ [this, request = std::move(request), poses]() {
            TheaterLibrary library{ LoadLibrary(request, poses, PoseBudgetBytes()) };
            // Both change together, so an unload sees the load as running or as arrived, never as neither.
            const std::lock_guard<std::mutex> lock{ m_LoadedMutex };
            m_Loaded = std::move(library);
            m_IsLoading.store(false, std::memory_order_release);
        } };
    }

    auto TheaterService::AdoptLoaded() -> void
    {
        std::optional<TheaterLibrary> loaded{};
        {
            const std::lock_guard<std::mutex> lock{ m_LoadedMutex };
            loaded.swap(m_Loaded);
        }

        if (!loaded) return;

        if (m_IsDiscardPending)
        {
            m_IsDiscardPending = false;
            return;
        }

        // A new load replaces what was playing, also when it fails, so the panel never shows the runs of one load with the summary of another.
        this->Unload();
        if (!loaded->Reason.empty())
        {
            m_Log.Message("[TheaterService] WARNING: Nothing was loaded: {}", loaded->Reason);
            m_TheaterStore.PublishStatus(TheaterStatus{ .State = TheaterLoadState::Failed, .Message = loaded->Reason, .Summary = std::move(loaded->Summary) });
            return;
        }

        const auto& summary{ loaded->Summary };
        m_Log.Message("[TheaterService] INFO: Loaded {} runs of {} ({} lines in the index, {} .gpose files, {} without poses, {} on another map variant).", summary.Runs.size(),
            summary.TrainingName, summary.IndexLines, summary.PoseFiles, summary.WithoutPoses, summary.OtherMapVariant);

        m_TheaterStore.PublishStatus(TheaterStatus{ .State = TheaterLoadState::Loaded, .Summary = summary });
        // The runs are there only once their windows are.
        auto library{ std::make_shared<const TheaterLibrary>(std::move(*loaded)) };
        m_Windows.Begin(library);
        m_Library = std::move(library);
        m_GhostFrameStore.SetTheaterLoaded(true);
        ++m_Loads;
        m_TheaterStore.PublishRuns(LoadedRuns{ .Load = m_Loads, .Runs = m_Library });
        m_Clock = {};
        m_PosedSeconds.reset();
        m_PlannedSeconds.reset();
        m_IsPlanDue = true;
        m_IsWaitingForPoses = false;
        m_IsHoldingClock = false;
        m_RateDecoded = 0;
        m_RateAt = std::chrono::steady_clock::now();
        m_BlocksPerSecond = 0.0f;
        m_LoggedErrors = 0;
        m_IsFailed = false;
    }

    auto TheaterService::Unload() -> void
    {
        m_GhostFrameStore.SetTheaterLoaded(false);
        m_Instants.clear();
        m_Counts = {};
        m_Windows.End();
        m_TheaterStore.PublishRuns(LoadedRuns{});
        m_Library.reset();
        m_IsWaitingForPoses = false;
        m_IsHoldingClock = false;
        m_PlannedSeconds.reset();
        m_PosedSeconds.reset();
        m_Clock = {};
        m_StepTimes.clear();
        m_TheaterStore.PublishPlayback(TheaterPlayback{});
        {
            const std::lock_guard<std::mutex> lock{ m_FrameMutex };
            m_PlayerClock = {};
            m_Film.reset();
            m_IsVideo = false;
        }
        this->ShowGhosts(false);
    }

    auto TheaterService::ShowGhosts(bool isShown) -> void
    {
        if (isShown == m_IsGhostsShown) return;

        m_IsGhostsShown = isShown;
        if (isShown) return;

        m_StepTimes.clear();
        this->ForgetReady(true);
    }

    auto TheaterService::ForgetReady(bool isClearDue) -> void
    {
        std::deque<GhostFrame> forgotten{};
        {
            const std::lock_guard<std::mutex> lock{ m_FrameMutex };
            forgotten.swap(m_Ready);
            m_IsClearDue = m_IsClearDue || isClearDue;
        }
    }

    auto TheaterService::AwaitStep() -> std::optional<GhostFrame>
    {
        const auto start{ std::chrono::steady_clock::now() };
        std::unique_lock<std::mutex> lock{ m_FrameMutex };
        while (m_Ready.empty() && m_IsStepDue && std::chrono::steady_clock::now() - start < k_FrameWait)
        {
            m_Frame.Now = std::chrono::steady_clock::now();
            m_Frame.IsWaiting = true;
            m_FrameWake.notify_one();
            m_ReadyWake.wait_for(lock, k_FrameWaitSlice);
        }

        const auto end{ std::chrono::steady_clock::now() };
        ++m_Tally.Waits;
        m_Tally.WaitSeconds += std::chrono::duration<double>(end - start).count();
        return this->TakeReady(end);
    }

    auto TheaterService::TakeReady(std::chrono::steady_clock::time_point now) -> std::optional<GhostFrame>
    {
        if (m_Ready.empty()) return std::nullopt;

        std::optional<GhostFrame> next{ std::move(m_Ready.front()) };
        m_Ready.pop_front();
        m_ShownSeconds = next->Seconds;
        ++m_Tally.NewFrames;
        // A late image does not make the next ones come sooner to catch up. The others move a little towards the frame they went out in, so in a game at a multiple of the
        // rate of the video, or within about half a percent of one, whose rate they then take, the images end in the middle of its frames, and not between two, where any delay changes how many frames each one has.
        const auto late{ now - m_NextImage };
        m_NextImage = (late > m_ImagePeriod ? now : m_NextImage + late / k_ImagePull) + m_ImagePeriod;
        return next;
    }

    auto TheaterService::IsImageDue(std::chrono::steady_clock::time_point at) const -> bool
    {
        const auto frame{ std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>{ m_Frame.Seconds }) };
        const auto slack{ frame.count() > 0 ? (std::min)(m_ImagePeriod, frame) : m_ImagePeriod };
        return at >= m_NextImage - slack / 2;
    }

    auto TheaterService::CountReady() const -> std::size_t
    {
        const std::lock_guard<std::mutex> lock{ m_FrameMutex };
        return m_Ready.size();
    }

    auto TheaterService::SetStepDue(bool isDue) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_FrameMutex };
            m_IsStepDue = isDue;
        }
        if (!isDue) m_ReadyWake.notify_all();
    }

    auto TheaterService::ShowNext(std::optional<GhostFrame> next, bool isClearDue) -> void
    {
        if (isClearDue) m_GhostFrameStore.Clear();
        if (next) m_GhostFrameStore.Publish(std::move(*next));
    }

    auto TheaterService::MakeGhosts(std::uint32_t copies, float spacing) -> void
    {
        try
        {
            const auto start{ std::chrono::steady_clock::now() };
            GhostFrame frame{ m_GhostFrameStore.TakeSpare() };
            FillGhosts(m_Instants, copies, spacing, m_Pool, frame);
            // The clock of the theater at these poses, for GetShownClock.
            frame.Seconds = m_Clock.Seconds;
            const auto made{ static_cast<std::uint32_t>((std::min)(frame.Ghosts.size(), k_MaxGhosts)) };
            {
                const std::lock_guard<std::mutex> lock{ m_FrameMutex };
                m_Ready.push_back(std::move(frame));
            }
            m_ReadyWake.notify_all();
            m_IsGhostsShown = true;
            m_IsMade = true;
            m_IsMakeFailed = false;

            const auto nanoseconds{ std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count() };
            m_MadeGhosts = made;
            m_MakeMicroseconds = static_cast<float>(nanoseconds) / 1000.0f;
            m_MakeNanoseconds += static_cast<std::uint64_t>(nanoseconds);
            ++m_Makes;
        }
        catch (const std::exception& exception)
        {
            // note: An image that waits asks for a step after another, and each one fails the same way.
            if (!m_IsMakeFailed) m_Log.Message("[TheaterService] ERROR: The ghosts could not be made: {}.", exception.what());
            m_IsMakeFailed = true;
        }
    }
}