export module DevTools.Viewer.Theater.System:Timeline;

import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // Watches the images of the video of a film and keeps when each came out (BOT8 1). Second 0 is the last image at the start of the film, and the time is the real one,
    // so a video the game made longer says so.
    // note: Not thread-safe: the owner calls it under its mutex.
    class VideoTimelineRecorder
    {
    private:
        using TimelineImage = DevTools::Viewer::Theater::Type::TimelineImage;
        using VideoTimeline = DevTools::Viewer::Theater::Type::VideoTimeline;

    public:
        VideoTimelineRecorder() = default;
        ~VideoTimelineRecorder() = default;

        VideoTimelineRecorder(const VideoTimelineRecorder&) = delete;
        auto operator=(const VideoTimelineRecorder&) -> VideoTimelineRecorder& = delete;

        // The next image of the game on screen while a video goes.
        // return: The map of the video, once, with the first image at the end of the film. None for a video that was not seen from its start, or that went back.
        auto See(const TimelineImage& image) -> std::optional<VideoTimeline>;

        // No video goes: what was seen of one is dropped.
        auto Forget() -> void;

    private:
        // None while no video was seen from its start.
        std::optional<VideoTimeline> m_Timeline{};
        std::chrono::steady_clock::time_point m_Start{};
        double m_LastSeconds{ 0.0 };
    };

    // return: The file of the map of a video: next to the .gmatch, with its name and k_TimelineExtension.
    auto TimelineFileOf(const std::filesystem::path& matchFile) -> std::filesystem::path;

    // return: The text of that file, which the music of the video reads (reach-video-timeline/1). It has the name of the .gmatch and not its folder.
    auto FormatTimeline(const DevTools::Viewer::Theater::Type::VideoTimeline& timeline) -> std::string;
}