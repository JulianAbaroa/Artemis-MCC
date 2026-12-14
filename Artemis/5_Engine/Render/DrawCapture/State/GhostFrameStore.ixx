export module Engine.Render.DrawCapture.State:Ghost;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::State
{
    // The ghosts of the theater (P6, Diseno/27) the player gives the recipe emission: whether the emission draws them in place of the copies of the clone, and the
    // last frame of poses. The player writes on the thread of Present, the recipe reads at its frame boundary on the same thread, but neither assumes it.
    // note: Active is an atomic, the frame has a mutex. Nothing here is saved in the settings.
    class GhostFrameStore
    {
    private:
        using GhostFrame = Engine::Render::DrawCapture::Type::GhostFrame;

    public:
        GhostFrameStore() = default;
        ~GhostFrameStore() = default;

        GhostFrameStore(const GhostFrameStore&) = delete;
        auto operator=(const GhostFrameStore&) -> GhostFrameStore& = delete;

        // Makes the recipe draw the ghosts of the frames (true) or the copies of the clone with their offset (false, as before the theater).
        auto SetActive(bool isActive) -> void;
        auto IsActive() const -> bool;

        // Keeps a frame as the last one, its Version replaced by the next number. Ghosts past k_MaxGhosts are dropped.
        auto Publish(GhostFrame frame) -> void;

        // Copies the last frame into output when it is not the one seen (its Version differs). A version of 0 is never published, so 0 asks for any frame.
        // return: Whether output was written.
        auto CopyIfNewer(std::uint64_t seen, GhostFrame& output) const -> bool;

        // Forgets the last frame: the next copy gives an empty one.
        auto Clear() -> void;

        // TEMPORAL RE-H1: whether the render entries draw the ghosts (the injection is on with the theater as its source). The recipe then draws none, so a
        // ghost is not drawn twice. Written by the injection on the render thread at each call of the pass list.
        auto SetDrawnByEntries(bool isDrawnByEntries) -> void;
        auto IsDrawnByEntries() const -> bool;

    private:
        std::atomic<bool> m_IsActive{ false };
        std::atomic<bool> m_IsDrawnByEntries{ false };

        mutable std::mutex m_Mutex{};
        GhostFrame m_Frame{};
        std::uint64_t m_NextVersion{ 1 };
    };
}