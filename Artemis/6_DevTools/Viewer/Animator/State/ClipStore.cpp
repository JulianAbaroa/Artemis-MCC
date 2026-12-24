module DevTools.Viewer.Animator.State;
import :Clip;

import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using DevTools::Viewer::Animator::Type::ClipLibrary;
}

namespace DevTools::Viewer::Animator::State
{
    auto ClipStore::Publish(ClipLibrary library) -> void
    {
        auto shared{ std::make_shared<ClipLibrary>(std::move(library)) };

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        shared->Version = m_NextVersion++;
        m_Library = std::move(shared);
    }

    auto ClipStore::Share() const -> std::shared_ptr<const ClipLibrary>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Library;
    }
}