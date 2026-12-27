module DevTools.Viewer.Theater.System;
import :Timeline;

import Common.Text.System;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Text::System::JsonEscape;
    using DevTools::Viewer::Theater::Type::TimelineImage;
    using DevTools::Viewer::Theater::Type::TimelinePoint;
    using DevTools::Viewer::Theater::Type::VideoTimeline;

    using DevTools::Viewer::Theater::Type::k_MaxTimelinePoints;
    using DevTools::Viewer::Theater::Type::k_TimelineExtension;
    using DevTools::Viewer::Theater::Type::k_TimelineSchema;
    using DevTools::Viewer::Theater::Type::k_TimelineStepSeconds;
    using DevTools::Viewer::Theater::Type::k_VideoClosingSeconds;
}

namespace DevTools::Viewer::Theater::System
{
    auto VideoTimelineRecorder::See(const TimelineImage& image) -> std::optional<VideoTimeline>
    {
        if (image.Seconds <= 0.0)
        {
            // The film waits at its start: the video begins with the last of these images.
            m_Timeline = VideoTimeline{ .MatchFile = image.MatchFile, .Points = { TimelinePoint{ .Video = 0.0, .Tick = image.Tick } } };
            m_Start = image.Now;
            m_LastSeconds = 0.0;
            return std::nullopt;
        }
        if (!m_Timeline) return std::nullopt;

        if (image.Seconds < m_LastSeconds || image.MatchFile != m_Timeline->MatchFile || m_Timeline->Points.size() >= k_MaxTimelinePoints)
        {
            this->Forget();
            return std::nullopt;
        }

        m_LastSeconds = image.Seconds;
        const double video{ std::chrono::duration<double>(image.Now - m_Start).count() };
        const bool isOver{ image.Seconds >= image.Length };
        if (isOver || video - m_Timeline->Points.back().Video >= k_TimelineStepSeconds) m_Timeline->Points.push_back(TimelinePoint{ .Video = video, .Tick = image.Tick });
        if (!isOver) return std::nullopt;

        m_Timeline->ClosingStart = video;
        return std::exchange(m_Timeline, std::nullopt);
    }

    auto VideoTimelineRecorder::Forget() -> void
    {
        m_Timeline.reset();
    }

    auto TimelineFileOf(const std::filesystem::path& matchFile) -> std::filesystem::path
    {
        std::filesystem::path file{ matchFile };
        return file.replace_extension(k_TimelineExtension);
    }

    auto FormatTimeline(const VideoTimeline& timeline) -> std::string
    {
        const std::u8string name{ timeline.MatchFile.filename().u8string() };
        std::string text{ std::format("{{\"schema\": \"{}\", \"match\": \"{}\", \"seconds\": {:.3f}, \"closing_start\": {:.3f}, \"points\": [", k_TimelineSchema,
            JsonEscape(std::string{ name.begin(), name.end() }), timeline.ClosingStart + k_VideoClosingSeconds, timeline.ClosingStart) };
        for (std::size_t point{ 0 }; point < timeline.Points.size(); ++point)
        {
            text += std::format("{}[{:.3f}, {}]", point == 0 ? "" : ", ", timeline.Points[point].Video, timeline.Points[point].Tick);
        }
        return text + "]}\n";
    }
}