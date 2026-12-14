export module Engine.Render.DrawCapture.State:Ghost;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::State
{
    // The ghosts of the theater (P6, Diseno/27) the player gives the engine path (EntryInjectionService): the last frame of poses. The player writes on the
    // thread of Present, the injection reads on the render thread.
    // note: The frame has a mutex. Nothing here is saved in the settings.
    class GhostFrameStore
    {
    private:
        using GhostFrame = Engine::Render::DrawCapture::Type::GhostFrame;

    public:
        GhostFrameStore() = default;
        ~GhostFrameStore() = default;

        GhostFrameStore(const GhostFrameStore&) = delete;
        auto operator=(const GhostFrameStore&) -> GhostFrameStore& = delete;

        // Keeps a frame as the last one, its Version replaced by the next number. Ghosts past k_MaxGhosts are dropped.
        auto Publish(GhostFrame frame) -> void;

        // Copies the last frame into output when it is not the one seen (its Version differs). A version of 0 is never published, so 0 asks for any frame.
        // return: Whether output was written.
        auto CopyIfNewer(std::uint64_t seen, GhostFrame& output) const -> bool;

        // Forgets the last frame: the next copy gives an empty one.
        auto Clear() -> void;

    private:
        mutable std::mutex m_Mutex{};
        GhostFrame m_Frame{};
        std::uint64_t m_NextVersion{ 1 };
    };
}