export module DevTools.Viewer.Animator.State:ActorModel;

import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::State
{
    // The model of each actor that was drawn in this match (AN.5b), with objects or without, to ask for its pose at any second (NodesAt).
    // note: Behind a mutex that is held only to change or copy a pointer, and a model never changes once it is here, so any thread can ask. ClipPlayerService writes it.
    class ActorModelStore
    {
    private:
        using ActorModel = DevTools::Viewer::Animator::Type::ActorModel;

    public:
        ActorModelStore() = default;
        ~ActorModelStore() = default;

        ActorModelStore(const ActorModelStore&) = delete;
        auto operator=(const ActorModelStore&) -> ActorModelStore& = delete;

        // Keeps the model of an actor with a new Stamp, or nothing when it is the one there is or of an actor Keep did not have.
        auto Publish(ActorModel model) -> void;

        // return: The last model of an actor, null before it was drawn.
        auto Find(std::uint32_t actor) const -> std::shared_ptr<const ActorModel>;

        // Forgets the actors that are not in a list, also when they are drawn a last time after it.
        auto Keep(std::span<const std::uint32_t> actors) -> void;
        auto Clear() -> void;

    private:
        mutable std::mutex m_Mutex{};
        std::map<std::uint32_t, std::shared_ptr<const ActorModel>> m_Models{};
        std::optional<std::vector<std::uint32_t>> m_Kept{};
        std::uint64_t m_NextStamp{ 1 };
    };
}