export module Engine.Render.DrawCapture.State:Ghost;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::State
{
    // The ghosts of the theater (P6, Diseno/27) the player gives the engine path (EntryInjectionService): the last frame of poses. The player writes on the
    // thread of Present, the injection reads on the render thread.
    // GR0 R3: a frame is shared, not copied. The reader holds the frame it was given while it draws from it, and a frame nobody holds any more goes back to
    // a list of spares with its memory, so the player fills the next one without allocating (4096 ghosts are about 20000 vectors).
    // note: The frame and the spares have a mutex. Nothing here is saved in the settings.
    class GhostFrameStore
    {
    private:
        using GhostFrame = Engine::Render::DrawCapture::Type::GhostFrame;
        using GhostFrameSpares = Engine::Render::DrawCapture::Type::GhostFrameSpares;

    public:
        GhostFrameStore() = default;
        ~GhostFrameStore() = default;

        GhostFrameStore(const GhostFrameStore&) = delete;
        auto operator=(const GhostFrameStore&) -> GhostFrameStore& = delete;

        // A frame to fill: a spare with the memory of an old frame, or an empty one. Its content is stale, so whoever fills it sets every ghost.
        auto TakeSpare() -> GhostFrame;

        // Keeps a frame as the last one, its Version replaced by the next number. Ghosts past k_MaxGhosts are dropped.
        auto Publish(GhostFrame frame) -> void;

        // The last frame when it is not the one seen (its Version differs), or none. A version of 0 is never published, so 0 asks for any frame.
        // note: The frame stays valid while the pointer is held.
        auto ShareIfNewer(std::uint64_t seen) const -> std::shared_ptr<const GhostFrame>;

        // Copies the last frame into output when it is not the one seen, as ShareIfNewer.
        // return: Whether output was written.
        auto CopyIfNewer(std::uint64_t seen, GhostFrame& output) const -> bool;

        // Forgets the last frame: the next copy gives an empty one.
        auto Clear() -> void;

        // Whether the theater has runs loaded, also while it has no ghost to show (between two loops, or with its ghosts off). The actors of the Animator wait for it.
        auto SetTheaterLoaded(bool isTheaterLoaded) -> void;
        auto IsTheaterLoaded() const -> bool;

        // The frames waiting to be filled again (for the tests).
        auto CountSpares() const -> std::size_t;

    private:
        auto Share(GhostFrame frame) -> std::shared_ptr<const GhostFrame>;

        mutable std::mutex m_Mutex{};
        std::shared_ptr<GhostFrameSpares> m_Spares{ std::make_shared<GhostFrameSpares>() };
        std::shared_ptr<const GhostFrame> m_Frame{};
        std::uint64_t m_NextVersion{ 1 };
        std::atomic<bool> m_IsTheaterLoaded{ false };
    };
}