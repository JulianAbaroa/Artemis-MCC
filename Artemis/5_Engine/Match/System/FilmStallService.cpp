module Engine.Match.System;
import :FilmStall;

import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::FilmStall::FilmStallKind;
    using Engine::Match::Type::FilmStall::FilmStallProgress;
    using Engine::Match::Type::FilmStall::FrameBeats;
    using Engine::Match::Type::FilmStall::WindowSight;

    using Engine::Match::Type::FilmStall::k_PauseNotice;
    using Engine::Match::Type::FilmStall::k_StallNotice;

    using std::chrono::duration;
    using std::chrono::steady_clock;

    auto ToSeconds(steady_clock::duration time) -> double
    {
        return duration<double>{ time }.count();
    }
}

namespace Engine::Match::System
{
    auto FilmStallService::SetWorld(std::function<FrameBeats()> lookAtBeats, std::function<WindowSight()> lookAtWindow,
        std::function<std::vector<std::string>(std::uint32_t)> readCalls) -> void
    {
        m_LookAtBeats = std::move(lookAtBeats);
        m_LookAtWindow = std::move(lookAtWindow);
        m_ReadCalls = std::move(readCalls);
    }

    auto FilmStallService::ReadBeats(const PresentBeatStore& presentBeatStore) -> FrameBeats
    {
        return FrameBeats{ .PresentFrames = presentBeatStore.GetFrame(), .PresentThread = presentBeatStore.GetThread(),
            .GameFrames = presentBeatStore.GetGameFrame(), .GameThread = presentBeatStore.GetGameThread() };
    }

    auto FilmStallService::Begin(steady_clock::time_point now) -> void
    {
        m_Progress = FilmStallProgress{ .FrameTime = now, .Beats = m_LookAtBeats(), .PresentTime = now, .GameTime = now };
    }

    auto FilmStallService::Decide(std::int32_t frame, const FrameBeats& beats, steady_clock::time_point now, FilmStallProgress& progress) -> FilmStallKind
    {
        if (beats.PresentFrames != progress.Beats.PresentFrames) progress.PresentTime = now;
        if (beats.GameFrames != progress.Beats.GameFrames) progress.GameTime = now;
        progress.Beats = beats;

        if (frame != progress.Frame)
        {
            progress.Frame = frame;
            progress.FrameTime = now;
            return FilmStallKind::None;
        }

        if (now - progress.FrameTime < k_StallNotice) return FilmStallKind::None;
        if (now - progress.PresentTime >= k_StallNotice) return FilmStallKind::NotDrawing;
        if (progress.PresentTime - progress.FrameTime >= k_PauseNotice) return FilmStallKind::Paused;

        // Present stopped with the film, not long enough ago to say it.
        return progress.Kind;
    }

    auto FilmStallService::Update(std::int32_t frame, steady_clock::time_point now) -> void
    {
        const std::int32_t stillFrame{ m_Progress.Frame };
        const steady_clock::time_point stillTime{ m_Progress.FrameTime };
        const steady_clock::time_point presentTime{ m_Progress.PresentTime };

        const FilmStallKind before{ m_Progress.Kind };
        const FilmStallKind kind{ FilmStallService::Decide(frame, m_LookAtBeats(), now, m_Progress) };
        m_Progress.Kind = kind;

        if (kind == before)
        {
            // Whether the user came back to MCC just before it went on is what tells a stop that depends on the window.
            if (kind == FilmStallKind::None) return;
            if (const WindowSight window{ m_LookAtWindow() }; window != m_Progress.Window)
            {
                m_Progress.Window = window;
                m_Log.Message("[FilmStallService] INFO: {:.1f} s after the film stopped, {}.", ToSeconds(now - stillTime), FilmStallService::ToText(window));
            }
            return;
        }

        if (before == FilmStallKind::NotDrawing)
        {
            m_Log.Message("[FilmStallService] INFO: MCC draws again after {:.1f} s without a frame of Present.", ToSeconds(now - presentTime));
        }

        if (kind == FilmStallKind::None)
        {
            m_Log.Message("[FilmStallService] INFO: The film goes on from frame {} to {} after {:.1f} s.", stillFrame, frame, ToSeconds(now - stillTime));
        }
        else if (kind == FilmStallKind::Paused)
        {
            m_Log.Message("[FilmStallService] WARNING: The film is paused: it is still at frame {} for {:.1f} s and MCC draws.", frame, ToSeconds(now - stillTime));
        }
        else
        {
            m_Log.Message("[FilmStallService] WARNING: MCC does not draw: the film is still at frame {} for {:.1f} s and there is no frame of Present for {:.1f} s.",
                frame, ToSeconds(now - stillTime), ToSeconds(now - m_Progress.PresentTime));
        }

        this->TellHost(now);
    }

    auto FilmStallService::TellAgain(steady_clock::time_point now) -> void
    {
        if (m_Progress.Kind == FilmStallKind::None) return;

        m_Log.Message("[FilmStallService] INFO: The film is left after {:.1f} s at frame {}.", ToSeconds(now - m_Progress.FrameTime), m_Progress.Frame);
        this->TellHost(now);
    }

    auto FilmStallService::End(steady_clock::time_point now) -> void
    {
        if (std::exchange(m_Progress.Kind, FilmStallKind::None) == FilmStallKind::None) return;

        const FrameBeats beats{ m_LookAtBeats() };
        m_Log.Message("[FilmStallService] INFO: The film was closed {:.1f} s after it stopped at frame {}. Since the last look there are {} frames of Present and {} of the game.",
            ToSeconds(now - m_Progress.FrameTime), m_Progress.Frame, beats.PresentFrames - m_Progress.Beats.PresentFrames, beats.GameFrames - m_Progress.Beats.GameFrames);
    }

    auto FilmStallService::GetKind() const -> FilmStallKind
    {
        return m_Progress.Kind;
    }

    auto FilmStallService::ToText(const WindowSight& window) -> std::string
    {
        if (window.Thread == 0) return "MCC has no window";
        return std::format("the window of MCC is {}, {} and {}", window.IsForeground ? "in the foreground" : "in the background",
            window.IsMinimized ? "minimized" : "not minimized", window.IsHung ? "does not answer" : "answers");
    }

    auto FilmStallService::TellHost(steady_clock::time_point now) -> void
    {
        const FrameBeats& beats{ m_Progress.Beats };
        m_Progress.Window = m_LookAtWindow();

        m_Log.Message("[FilmStallService] INFO: Now {}. Present: thread {}, last frame {:.1f} s ago. Game: thread {}, last frame {:.1f} s ago. Window: thread {}.",
            FilmStallService::ToText(m_Progress.Window), beats.PresentThread, ToSeconds(now - m_Progress.PresentTime), beats.GameThread,
            ToSeconds(now - m_Progress.GameTime), m_Progress.Window.Thread);

        if (m_Progress.Kind != FilmStallKind::NotDrawing) return;

        std::vector<std::uint32_t> threads{};
        for (const std::uint32_t thread : { beats.PresentThread, beats.GameThread, m_Progress.Window.Thread })
        {
            if (thread == 0 || std::ranges::contains(threads, thread)) continue;
            threads.push_back(thread);

            std::string text{};
            for (const std::string& call : m_ReadCalls(thread)) text += std::format("{}{}", text.empty() ? "" : " < ", call);
            m_Log.Message("[FilmStallService] INFO: Calls of thread {}: {}.", thread, text.empty() ? "it could not be read" : text);
        }
    }
}