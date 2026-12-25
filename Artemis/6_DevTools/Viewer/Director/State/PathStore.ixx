export module DevTools.Viewer.Director.State:Paths;

import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::State
{
    // The files of the paths of the camera as last read (CAM.1).
    // note: Thread-safe. The reader publishes, the render thread and the panel look.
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

        // return: What the folder had the last time, never null. A file that is not in it was not looked at yet.
        auto Share() const -> std::shared_ptr<const PathLibrary>;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const PathLibrary> m_Library{ std::make_shared<const PathLibrary>() };
    };
}