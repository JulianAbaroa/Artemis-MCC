module DevTools.Viewer.Director.State;
import :Paths;

import std;

namespace DevTools::Viewer::Director::State
{
    auto PathStore::Publish(PathLibrary library) -> void
    {
        std::shared_ptr<const PathLibrary> shared{ std::make_shared<const PathLibrary>(std::move(library)) };
        std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Library = std::move(shared);
    }

    auto PathStore::Share() const -> std::shared_ptr<const PathLibrary>
    {
        std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Library;
    }
}