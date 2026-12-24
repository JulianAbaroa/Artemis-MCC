export module DevTools.Viewer.Animator.State:Clip;

import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::State
{
    // The clips the actors of the Animator can play (AN.2b), read from disk by ClipReaderService on its own thread and taken by ClipPlayerService on the render thread.
    // note: Behind a mutex that is held only to change or copy a pointer. A library never changes once it is here.
    class ClipStore
    {
    private:
        using ClipLibrary = DevTools::Viewer::Animator::Type::ClipLibrary;

    public:
        ClipStore() = default;
        ~ClipStore() = default;

        ClipStore(const ClipStore&) = delete;
        auto operator=(const ClipStore&) -> ClipStore& = delete;

        // Keeps a library as the last one, its Version replaced by the next number.
        auto Publish(ClipLibrary library) -> void;

        // return: The last library, an empty one of version 0 before the first. Never null.
        auto Share() const -> std::shared_ptr<const ClipLibrary>;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const ClipLibrary> m_Library{ std::make_shared<const ClipLibrary>() };
        std::uint64_t m_NextVersion{ 1 };
    };
}