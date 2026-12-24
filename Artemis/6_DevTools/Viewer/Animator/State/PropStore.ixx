export module DevTools.Viewer.Animator.State:Props;

import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::State
{
    // The objects that are drawn now (AN.3e), where each one was in the last frame, and the actor whose time is held.
    // note: Behind a mutex. AnimatorService and the panel run on the thread of Present, ClipPlayerService inside the hook of the pass list.
    class PropStore
    {
    private:
        using ActorHold = DevTools::Viewer::Animator::Type::ActorHold;
        using Prop = DevTools::Viewer::Animator::Type::Prop;
        using PropMoment = DevTools::Viewer::Animator::Type::PropMoment;

    public:
        PropStore() = default;
        ~PropStore() = default;

        PropStore(const PropStore&) = delete;
        auto operator=(const PropStore&) -> PropStore& = delete;

        // Replaces the objects, and forgets where the ones that are gone were.
        auto Publish(std::vector<Prop> props) -> void;

        // return: Never null. A list never changes once it is here.
        auto Share() const -> std::shared_ptr<const std::vector<Prop>>;

        // Nothing when the object is not one of the last list.
        auto SetMoment(PropMoment moment) -> void;
        auto GetMoment(std::uint32_t prop) const -> std::optional<PropMoment>;

        auto SetHold(std::optional<ActorHold> hold) -> void;
        auto GetHold() const -> std::optional<ActorHold>;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const std::vector<Prop>> m_Props{ std::make_shared<const std::vector<Prop>>() };
        std::map<std::uint32_t, PropMoment> m_Moments{};
        std::optional<ActorHold> m_Hold{};
    };
}