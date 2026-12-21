module DevTools.Viewer.Theater.System;
import :Library;

import Common.Log.System;
import Services.Settings.State;
import Services.Telemetry.State;
import Engine.Render.DrawCapture.Type;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::MeasurementPoint;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
    using DevTools::Viewer::Theater::Type::WindowStats;
    using Blam::Runtime::Theater::Type::Run::RunPhase;

    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using DevTools::Viewer::Theater::Type::k_AdoptBudget;
    using DevTools::Viewer::Theater::Type::k_LookaheadSeconds;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_PlanStepSeconds;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::k_PosesFolderName;

    // The longest step of the clock in one frame: a hitch (a load, a breakpoint) does not jump the runs forward.
    constexpr double k_MaxFrameSeconds{ 0.25 };

    // The most errors of unreadable blocks a load writes to the log.
    constexpr std::size_t k_MaxLoggedErrors{ 5 };

    // The seconds between two takes of the rate of decoded blocks.
    constexpr double k_RateSeconds{ 1.0 };
}

namespace DevTools::Viewer::Theater::System
{
    auto TheaterService::OnFrame() noexcept -> void
    {
        try
        {
            this->Step();
        }
        catch (...)
        {
            try
            {
                this->ShowGhosts(false);
                if (!m_IsFailed) m_Log.Message("[TheaterService] ERROR: The frame of the theater failed. The ghosts are turned off.");
                m_IsFailed = true;
            }
            catch (...)
            {
            }
        }
    }

    auto TheaterService::Step() -> void
    {
        const auto now{ std::chrono::steady_clock::now() };
        double realSeconds{ 0.0 };
        if (m_LastFrame) realSeconds = std::clamp(std::chrono::duration<double>(now - *m_LastFrame).count(), 0.0, k_MaxFrameSeconds);
        m_LastFrame = now;

        // The ticks are watched every frame, with runs loaded or not, so a match that starts is known to be on its loading screen until its first tick.
        const bool isGameTicking{ this->ObserveTicks(now) };

        if (m_TheaterStore.TakeUnloadRequest())
        {
            m_IsDiscardPending = m_IsLoading.load(std::memory_order_acquire);
            this->Unload();
        }

        // The result of a load is taken before the next load starts. A load that finishes in between is taken at the next frame.
        this->AdoptLoaded();
        if (!m_IsLoading.load(std::memory_order_acquire))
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
            this->ShowGhosts(false);
            return;
        }

        TheaterControls controls{ m_TheaterStore.GetControls() };
        this->StepMeasurement(now, controls);
        const double length{ PlaybackLength(m_Library->Summary, controls.IsRealTime) };
        const std::optional<double> seek{ m_TheaterStore.TakeSeekRequest() };

        m_Clock.IsPaused = controls.IsPaused;
        m_Clock.Speed = std::clamp(static_cast<double>(controls.Speed), static_cast<double>(k_MinSpeed), static_cast<double>(k_MaxSpeed));

        // The clock of this frame. It is kept only when every run inside its time holds the blocks of it (below): while a window waits for its poses the clock stays.
        // note: A seek moves the clock while the game waits too, so the ghosts can be placed before the match starts.
        TheaterClock candidate{ seek ? Blam::Runtime::Theater::System::Seek(m_Clock, *seek) : m_Clock };
        const double step{ isGameTicking && !m_IsHoldingClock ? realSeconds : 0.0 };
        candidate = WrapClock(Blam::Runtime::Theater::System::Advance(candidate, step), length, controls.IsLoop);

        const auto& runs{ m_Library->Summary.Runs };
        const std::size_t runCount{ m_Library->Runs.size() };

        // The blocks each run needs are worked out when the clock moved a little, at a seek, at the first poses, and now and then while a run waits (so a block a run
        // read ahead is asked for as one it cannot play without).
        const bool isFar{ !m_PlannedSeconds || std::abs(candidate.Seconds - *m_PlannedSeconds) >= k_PlanStepSeconds || seek.has_value() };
        const bool isWaitDue{ m_IsWaitingForPoses && now - m_PlannedAt >= std::chrono::duration<double>(k_PlanStepSeconds) };
        if (m_IsPlanDue || isFar || isWaitDue || m_IsPosedRealTime != controls.IsRealTime)
        {
            m_PlanSeconds.assign(runCount, std::nullopt);
            for (std::size_t i{ 0 }; i < runCount; ++i)
            {
                const double start{ i < runs.size() ? runs[i].StartSeconds : 0.0 };
                const double runLength{ i < runs.size() ? runs[i].Seconds : 0.0 };
                const std::optional<double> seconds{ RunSecondsAt(candidate.Seconds, start, controls.IsRealTime) };
                if (seconds) m_PlanSeconds[i] = *seconds <= runLength ? seconds : std::nullopt;
                else if (start - candidate.Seconds < k_LookaheadSeconds) m_PlanSeconds[i] = 0.0;
            }

            const PlayDirection direction{ candidate.Seconds < m_Clock.Seconds ? PlayDirection::Backward : PlayDirection::Forward };
            m_Windows.Plan(m_PlanSeconds, direction);
            m_PlannedSeconds = candidate.Seconds;
            m_PlannedAt = now;
            m_IsPlanDue = false;
        }
        m_Windows.Adopt(k_AdoptBudget);
        for (const std::string& error : m_Windows.TakeErrors())
        {
            if (m_LoggedErrors++ < k_MaxLoggedErrors) m_Log.Message("[TheaterService] WARNING: A block of poses could not be read: {}", error);
        }

        // The poses are taken again only when the clock moved (or the ghosts were off, or a window was waiting): a paused run keeps the frame the engine path already has.
        // note: Switching real time on or off moves every run, so it takes the poses again too.
        const bool isNew{ !m_PosedSeconds || *m_PosedSeconds != candidate.Seconds || !m_IsGhostsShown || m_IsPosedRealTime != controls.IsRealTime ||
            m_IsWaitingForPoses };
        bool isMade{ false };
        if (isNew)
        {
            // In real time a run that has not started yet has no pose and no ghost.
            m_Poses.clear();
            m_Waiting = 0;
            for (std::size_t i{ 0 }; i < runCount; ++i)
            {
                const double start{ i < runs.size() ? runs[i].StartSeconds : 0.0 };
                const std::optional<double> seconds{ RunSecondsAt(candidate.Seconds, start, controls.IsRealTime) };
                if (!seconds)
                {
                    ++m_Waiting;
                    continue;
                }

                m_Poses.push_back(Blam::Runtime::Theater::System::PoseAt(m_Windows.Window(i), *seconds));
            }

            const bool isPending{ std::ranges::any_of(m_Poses, [](const RunPose& pose) { return pose.Phase == RunPhase::Pending; }) };
            m_IsWaitingForPoses = isPending;
            if (isPending)
            {
                // The poses are not whole: nothing new is shown and the clock waits. After a seek, or with no poses yet, it waits where it was put.
                if (seek || !m_PosedSeconds)
                {
                    m_Clock = candidate;
                    m_IsHoldingClock = true;
                }
            }
            else
            {
                m_Clock = candidate;
                m_IsHoldingClock = false;
                m_PosedSeconds = m_Clock.Seconds;
                m_IsPosedRealTime = controls.IsRealTime;
                isMade = true;
            }
        }

        // The ghosts are made again with new poses or when the copies of the test of performance change.
        const bool isCopiesChanged{ controls.Copies != m_MadeCopies || controls.CopySpacing != m_MadeSpacing };
        if (controls.IsShowGhosts && (isMade || (isCopiesChanged && !m_IsWaitingForPoses)))
        {
            this->AskGhosts(std::clamp(controls.Copies, std::uint32_t{ 1 }, k_MaxCopies), controls.CopySpacing);
            m_MadeCopies = controls.Copies;
            m_MadeSpacing = controls.CopySpacing;
        }
        if (m_MeasurementPoint && m_MeasurementPoint->Phase == MeasurementPhase::Measuring) ++m_MeasuredFrames;

        const WindowStats stats{ m_Windows.GetStats() };
        if (std::chrono::duration<double>(now - m_RateAt).count() >= k_RateSeconds)
        {
            const double seconds{ std::chrono::duration<double>(now - m_RateAt).count() };
            m_BlocksPerSecond = static_cast<float>(static_cast<double>(stats.Decoded - (std::min)(stats.Decoded, m_RateDecoded)) / seconds);
            m_RateDecoded = stats.Decoded;
            m_RateAt = now;
        }

        TheaterPlayback playback{ CountPlayback(m_Poses) };
        playback.Waiting = m_Waiting;
        playback.Seconds = m_Clock.Seconds;
        playback.Length = length;
        playback.IsWaitingForGame = !isGameTicking;
        playback.PoseBytes = m_Windows.Bytes();
        playback.BlocksWanted = stats.QueuedRequired + stats.QueuedPrefetch + stats.InFlight;
        playback.BlocksPerSecond = m_BlocksPerSecond;
        playback.Ghosts = controls.IsShowGhosts ? m_MadeGhosts.load(std::memory_order_relaxed) : 0;
        playback.MakeMicroseconds = m_MakeMicroseconds.load(std::memory_order_relaxed);
        if (m_Measurement && m_MeasurementPoint)
        {
            playback.MeasurementStep = m_MeasurementPoint->Step + 1;
            playback.MeasurementSteps = m_Measurement->Ghosts.size();
            playback.StepPhase = m_MeasurementPoint->Phase;
        }
        m_TheaterStore.PublishPlayback(playback);

        this->ShowGhosts(controls.IsShowGhosts);
    }

    auto TheaterService::StepMeasurement(std::chrono::steady_clock::time_point now, TheaterControls& controls) -> void
    {
        if (m_TheaterStore.TakeMeasurementStopRequest() && m_Measurement) this->EndMeasurement("stopped", controls);

        if (std::optional<TheaterMeasurement> request{ m_TheaterStore.TakeMeasurementRequest() })
        {
            if (m_Measurement) this->EndMeasurement("replaced by a new one", controls);
            if (request->Ghosts.empty())
            {
                m_Log.Message("[TheaterService] WARNING: The measurement has no ghost count, it does not start.");
            }
            else
            {
                std::string counts{};
                for (const std::uint32_t ghosts : request->Ghosts) counts += std::format("{}{}", counts.empty() ? "" : " ", ghosts);

                m_Measurement = std::move(*request);
                m_MeasurementStart = now;
                m_MeasurementPoint.reset();
                m_CopiesBeforeMeasurement = controls.Copies;
                m_Log.Message("[TheaterService] INFO: Measurement started: label '{}', ghost counts {}, {} runs, copy spacing {:.2f} wu, settle {:.1f} s, hold {:.1f} s, "
                    "ghosts {}.", m_Measurement->Label, counts, m_Library->Runs.size(), controls.CopySpacing, m_Measurement->SettleSeconds,
                    m_Measurement->HoldSeconds, controls.IsShowGhosts ? "shown" : "hidden");
            }
        }

        if (!m_Measurement) return;

        const std::size_t steps{ m_Measurement->Ghosts.size() };
        const MeasurementPoint point{ MeasurementAt(*m_Measurement, std::chrono::duration<double>(now - m_MeasurementStart).count()) };
        const bool isNewStep{ !m_MeasurementPoint || m_MeasurementPoint->Step != point.Step };
        if (isNewStep && m_MeasurementPoint && m_MeasurementPoint->Phase == MeasurementPhase::Measuring)
        {
            // The time the maker took to make the ghosts in the step, on its own thread (not in Artemis at Present).
            const std::uint64_t makes{ m_Makes.load(std::memory_order_acquire) - m_MeasuredMakesStart };
            const std::uint64_t nanoseconds{ m_MakeNanoseconds.load(std::memory_order_acquire) - m_MeasuredNanosecondsStart };
            const double makeMilliseconds{ makes == 0 ? 0.0 : static_cast<double>(nanoseconds) / 1'000'000.0 / static_cast<double>(makes) };
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {}: the theater made the ghosts {} times in {} frames, {:.2f} ms each, on a thread of its own.",
                m_MeasurementPoint->Step + 1, steps, makes, m_MeasuredFrames, makeMilliseconds);
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {} ends.", m_MeasurementPoint->Step + 1, steps);
        }

        if (point.Phase == MeasurementPhase::Finished)
        {
            this->EndMeasurement("finished", controls);
            return;
        }

        if (isNewStep)
        {
            const auto runs{ static_cast<std::uint32_t>(m_Library->Runs.size()) };
            const std::uint32_t asked{ m_Measurement->Ghosts[point.Step] };
            controls.Copies = CopiesForGhosts(asked, runs);
            m_TheaterStore.SetControls(controls);
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {}: {} copies of {} runs for {} ghosts asked.", point.Step + 1, steps, controls.Copies, runs,
                asked);
        }

        const bool isMeasuringNow{ point.Phase == MeasurementPhase::Measuring && (isNewStep || m_MeasurementPoint->Phase != MeasurementPhase::Measuring) };
        if (isMeasuringNow)
        {
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {} measured from here: {} ghosts made, label '{}'.", point.Step + 1, steps,
                m_MadeGhosts.load(std::memory_order_relaxed), m_Measurement->Label);
            m_MeasuredFrames = 0;
            m_MeasuredMakesStart = m_Makes.load(std::memory_order_acquire);
            m_MeasuredNanosecondsStart = m_MakeNanoseconds.load(std::memory_order_acquire);
        }

        m_MeasurementPoint = point;
    }

    auto TheaterService::EndMeasurement(std::string_view why, TheaterControls& controls) -> void
    {
        m_Log.Message("[TheaterService] INFO: Measurement {} (label '{}'), copies back to {}.", why, m_Measurement ? m_Measurement->Label : std::string{},
            m_CopiesBeforeMeasurement);
        controls.Copies = m_CopiesBeforeMeasurement;
        m_TheaterStore.SetControls(controls);
        m_Measurement.reset();
        m_MeasurementPoint.reset();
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
            {
                const std::lock_guard<std::mutex> lock{ m_LoadedMutex };
                m_Loaded = std::move(library);
            }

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
        m_Library = std::make_shared<const TheaterLibrary>(std::move(*loaded));
        m_Windows.Begin(m_Library);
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
        m_Windows.End();
        m_Library.reset();
        m_IsWaitingForPoses = false;
        m_IsHoldingClock = false;
        m_PlannedSeconds.reset();
        m_Poses.clear();
        m_PosedSeconds.reset();
        m_Clock = {};
        this->ShowGhosts(false);
        m_TheaterStore.PublishPlayback(TheaterPlayback{});
        m_TheaterStore.PublishStatus(TheaterStatus{});
    }

    auto TheaterService::ShowGhosts(bool isShown) -> void
    {
        if (isShown == m_IsGhostsShown) return;

        m_IsGhostsShown = isShown;
        if (isShown) return;

        // A job of the shown ghosts is dropped, and one the maker holds is not published, before the frame is forgotten.
        {
            const std::lock_guard<std::mutex> lock{ m_MakeMutex };
            ++m_ShownGeneration;
            m_IsJobWaiting = false;
        }
        m_GhostFrameStore.Clear();
    }

    auto TheaterService::AskGhosts(std::uint32_t copies, float spacing) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_MakeMutex };
            // note: The assignment keeps the memory of the poses of the last job.
            m_JobPoses = m_Poses;
            m_JobCopies = copies;
            m_JobSpacing = spacing;
            m_JobSeconds = m_Clock.Seconds;
            m_JobGeneration = m_ShownGeneration;
            m_IsJobWaiting = true;
        }
        m_MakeWake.notify_one();

        if (!m_Maker.joinable()) m_Maker = std::jthread{ [this](std::stop_token stop) { this->MakeGhosts(stop); } };
    }

    auto TheaterService::MakeGhosts(std::stop_token stop) -> void
    {
        std::vector<RunPose> poses{};
        while (!stop.stop_requested())
        {
            std::uint32_t copies{ 1 };
            float spacing{ 0.0f };
            double seconds{ 0.0 };
            std::uint64_t generation{ 0 };
            {
                std::unique_lock<std::mutex> lock{ m_MakeMutex };
                if (!m_MakeWake.wait(lock, stop, [this]() { return m_IsJobWaiting; })) return;

                std::swap(poses, m_JobPoses);
                copies = m_JobCopies;
                spacing = m_JobSpacing;
                seconds = m_JobSeconds;
                generation = m_JobGeneration;
                m_IsJobWaiting = false;
            }

            try
            {
                const auto start{ std::chrono::steady_clock::now() };
                GhostFrame frame{ m_GhostFrameStore.TakeSpare() };
                FillGhostFrame(poses, copies, spacing, frame);
                frame.Seconds = seconds;
                const auto made{ static_cast<std::uint32_t>((std::min)(frame.Ghosts.size(), k_MaxGhosts)) };
                {
                    // Under the lock of the jobs, so the ghosts hidden in between are not shown again.
                    const std::lock_guard<std::mutex> lock{ m_MakeMutex };
                    if (generation != m_ShownGeneration) continue;
                    m_GhostFrameStore.Publish(std::move(frame));
                }

                const auto nanoseconds{ std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count() };
                m_MadeGhosts.store(made, std::memory_order_relaxed);
                m_MakeMicroseconds.store(static_cast<float>(nanoseconds) / 1000.0f, std::memory_order_relaxed);
                m_MakeNanoseconds.fetch_add(static_cast<std::uint64_t>(nanoseconds), std::memory_order_release);
                m_Makes.fetch_add(1, std::memory_order_release);
            }
            catch (const std::exception& exception)
            {
                m_Log.Message("[TheaterService] ERROR: The ghosts could not be made: {}.", exception.what());
            }
        }
    }
}