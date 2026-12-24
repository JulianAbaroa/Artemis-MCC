export module Engine.Render.DrawCapture.State:Actor;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::State
{
    // The actors of the Animator (AN.1) for the engine path (EntryInjectionService): the last frame of placements and what became of it. It is apart from
    // GhostFrameStore, the one of the theater: the two meet only in EntryInjectionService::CountGhosts.
    // note: The Animator writes on the thread of Present, the injection reads on the render thread. Everything is behind a mutex but HasActors and the request.
    class ActorFrameStore
    {
    private:
        using ActorFrame = Engine::Render::DrawCapture::Type::ActorFrame;
        using ActorStatus = Engine::Render::DrawCapture::Type::ActorStatus;

    public:
        ActorFrameStore() = default;
        ~ActorFrameStore() = default;

        ActorFrameStore(const ActorFrameStore&) = delete;
        auto operator=(const ActorFrameStore&) -> ActorFrameStore& = delete;

        // Keeps a frame as the last one, its Version replaced by the next number. Actors past k_MaxGhosts are dropped. A frame
        // with no actor and no prop clears the status and the request of the skeleton.
        auto Publish(ActorFrame frame) -> void;

        // The last frame when it is not the one seen (its Version differs), or null. A version of 0 is never published, so 0 asks for any frame.
        // note: The frame stays valid while the pointer is held.
        auto ShareIfNewer(std::uint64_t seen) const -> std::shared_ptr<const ActorFrame>;

        // return: Whether the last frame has actors or props. Read at every pass of the engine, without the mutex.
        auto HasActors() const -> bool;

        // Asks the engine path to write the skeleton of the first actor (nodes, parents, names, rest pose, rig) to the log once, in any pose.
        auto RequestSkeletonLog() -> void;
        auto TakeSkeletonLogRequest() -> bool;

        auto SetStatus(ActorStatus status) -> void;
        auto GetStatus() const -> ActorStatus;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const ActorFrame> m_Frame{};
        std::uint64_t m_NextVersion{ 1 };
        ActorStatus m_Status{};
        std::atomic<bool> m_IsPopulated{ false };
        std::atomic<bool> m_IsSkeletonLogRequested{ false };
    };
}