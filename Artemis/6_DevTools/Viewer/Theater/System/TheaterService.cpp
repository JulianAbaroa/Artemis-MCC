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

    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::k_PosesFolderName;

    // The longest step of the clock in one frame: a hitch (a load, a breakpoint) does not jump the runs forward.
    constexpr double k_MaxFrameSeconds{ 0.25 };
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
        if (std::optional<double> seek{ m_TheaterStore.TakeSeekRequest() }) m_Clock = Blam::Runtime::Theater::System::Seek(m_Clock, *seek);

        m_Clock.IsPaused = controls.IsPaused;
        m_Clock.Speed = std::clamp(static_cast<double>(controls.Speed), static_cast<double>(k_MinSpeed), static_cast<double>(k_MaxSpeed));
        // note: A seek moves the clock while the game waits too, so the ghosts can be placed before the match starts.
        m_Clock = WrapClock(Blam::Runtime::Theater::System::Advance(m_Clock, isGameTicking ? realSeconds : 0.0), length, controls.IsLoop);

        // The poses are taken again only when the clock moved (or the ghosts were off): a paused run keeps the frame the engine path already has.
        // note: Switching real time on or off moves every run, so it takes the poses again too.
        const bool isNew{ !m_PosedSeconds || *m_PosedSeconds != m_Clock.Seconds || !m_IsGhostsShown || m_IsPosedRealTime != controls.IsRealTime };
        if (isNew)
        {
            // In real time a run that has not started yet has no pose and no ghost.
            m_Poses.clear();
            m_Waiting = 0;
            const auto& runs{ m_Library->Summary.Runs };
            for (std::size_t i{ 0 }; i < m_Library->Recordings.size(); ++i)
            {
                const double start{ i < runs.size() ? runs[i].StartSeconds : 0.0 };
                const std::optional<double> seconds{ RunSecondsAt(m_Clock.Seconds, start, controls.IsRealTime) };
                if (!seconds)
                {
                    ++m_Waiting;
                    continue;
                }

                m_Poses.push_back(Blam::Runtime::Theater::System::PoseAt(m_Library->Recordings[i], *seconds));
            }

            m_PosedSeconds = m_Clock.Seconds;
            m_IsPosedRealTime = controls.IsRealTime;
        }

        // The ghosts are made again with new poses or when the copies of the test of performance change.
        const bool isCopiesChanged{ controls.Copies != m_MadeCopies || controls.CopySpacing != m_MadeSpacing };
        if (controls.IsShowGhosts && (isNew || isCopiesChanged))
        {
            const auto start{ std::chrono::steady_clock::now() };
            // GR0 R3: the frame is a spare of the store, filled where it is, so the ghosts are made without allocating.
            GhostFrame frame{ m_GhostFrameStore.TakeSpare() };
            FillGhostFrame(m_Poses, std::clamp(controls.Copies, std::uint32_t{ 1 }, k_MaxCopies), controls.CopySpacing, frame);
            m_MadeGhosts = static_cast<std::uint32_t>((std::min)(frame.Ghosts.size(), k_MaxGhosts));
            m_GhostFrameStore.Publish(std::move(frame));
            m_MakeMicroseconds = std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - start).count();
            m_MadeCopies = controls.Copies;
            m_MadeSpacing = controls.CopySpacing;
            if (m_MeasurementPoint && m_MeasurementPoint->Phase == MeasurementPhase::Measuring)
            {
                ++m_MeasuredMakes;
                m_MeasuredMakeMicroseconds += m_MakeMicroseconds;
            }
        }
        if (m_MeasurementPoint && m_MeasurementPoint->Phase == MeasurementPhase::Measuring) ++m_MeasuredFrames;

        TheaterPlayback playback{ CountPlayback(m_Poses) };
        playback.Waiting = m_Waiting;
        playback.Seconds = m_Clock.Seconds;
        playback.Length = length;
        playback.IsWaitingForGame = !isGameTicking;
        playback.Ghosts = controls.IsShowGhosts ? m_MadeGhosts : 0;
        playback.MakeMicroseconds = m_MakeMicroseconds;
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
                    "ghosts {}.", m_Measurement->Label, counts, m_Library->Recordings.size(), controls.CopySpacing, m_Measurement->SettleSeconds,
                    m_Measurement->HoldSeconds, controls.IsShowGhosts ? "shown" : "hidden");
            }
        }

        if (!m_Measurement) return;

        const std::size_t steps{ m_Measurement->Ghosts.size() };
        const MeasurementPoint point{ MeasurementAt(*m_Measurement, std::chrono::duration<double>(now - m_MeasurementStart).count()) };
        const bool isNewStep{ !m_MeasurementPoint || m_MeasurementPoint->Step != point.Step };
        if (isNewStep && m_MeasurementPoint && m_MeasurementPoint->Phase == MeasurementPhase::Measuring)
        {
            // The time the theater took to make the ghosts in the step, part of Artemis at Present in the timings of the injection.
            const double makeMilliseconds{ m_MeasuredMakes == 0 ? 0.0 : m_MeasuredMakeMicroseconds / 1000.0 / static_cast<double>(m_MeasuredMakes) };
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {}: the theater made the ghosts {} times in {} frames, {:.2f} ms each.",
                m_MeasurementPoint->Step + 1, steps, m_MeasuredMakes, m_MeasuredFrames, makeMilliseconds);
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {} ends.", m_MeasurementPoint->Step + 1, steps);
        }

        if (point.Phase == MeasurementPhase::Finished)
        {
            this->EndMeasurement("finished", controls);
            return;
        }

        if (isNewStep)
        {
            const auto runs{ static_cast<std::uint32_t>(m_Library->Recordings.size()) };
            const std::uint32_t asked{ m_Measurement->Ghosts[point.Step] };
            controls.Copies = CopiesForGhosts(asked, runs);
            m_TheaterStore.SetControls(controls);
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {}: {} copies of {} runs for {} ghosts asked.", point.Step + 1, steps, controls.Copies, runs,
                asked);
        }

        const bool isMeasuringNow{ point.Phase == MeasurementPhase::Measuring && (isNewStep || m_MeasurementPoint->Phase != MeasurementPhase::Measuring) };
        if (isMeasuringNow)
        {
            m_Log.Message("[TheaterService] INFO: Measurement step {} of {} measured from here: {} ghosts made, label '{}'.", point.Step + 1, steps, m_MadeGhosts,
                m_Measurement->Label);
            m_MeasuredMakes = 0;
            m_MeasuredFrames = 0;
            m_MeasuredMakeMicroseconds = 0.0;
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
            TheaterLibrary library{ LoadLibrary(request, poses) };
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
        m_Library = std::move(loaded);
        m_Clock = {};
        m_PosedSeconds.reset();
        m_IsFailed = false;
    }

    auto TheaterService::Unload() -> void
    {
        m_Library.reset();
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
        if (!isShown) m_GhostFrameStore.Clear();
    }
}