export module DevTools.Viewer.Director.State:Paths;

import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::State
{
    // The files of the paths of the camera as last read (CAM.1).
    // note: Thread-safe. The reader publishes, the render thread and the panel look. Who needs the files as they are now asks (Ask) and looks once the reader answered
    // (Answer): a pass that was going on when it asked does not count.
    class PathStore
    {
    private:
        using PathLibrary = DevTools::Viewer::Director::Type::PathLibrary;

    public:
        PathStore() = default;
        ~PathStore() = default;

        PathStore(const PathStore&) = delete;
        auto operator=(const PathStore&) -> PathStore& = delete;

        auto Publish(PathLibrary library) -> void;

        // Asks for another look at the files, and wakes the reader.
        // return: The number of the question.
        auto Ask() -> std::uint64_t;
        auto GetAsked() const -> std::uint64_t;

        // Says that the files were looked at after the question with the number.
        auto Answer(std::uint64_t question) -> void;
        auto GetAnswered() const -> std::uint64_t;

        // Waits until there is a question after the one with the number, the pause is over or the thread is asked to stop.
        auto WaitForQuestion(std::stop_token stop, std::uint64_t question, std::chrono::milliseconds pause) -> void;

        // return: What the folder had the last time, never null. A file that is not in it was not looked at yet.
        auto Share() const -> std::shared_ptr<const PathLibrary>;

    private:
        mutable std::mutex m_Mutex{};
        std::condition_variable_any m_Wake{};
        std::uint64_t m_Asked{ 0 };
        std::uint64_t m_Answered{ 0 };
        std::shared_ptr<const PathLibrary> m_Library{ std::make_shared<const PathLibrary>() };
    };
}