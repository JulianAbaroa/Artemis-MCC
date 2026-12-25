export module DevTools.Workbench.Animator.System:Time;

import Animation.Clip.Type;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Workbench::Animator::System
{
    // Draws the time of an actor (AN.5b): the second it is at, the box that stops it, the slider and the frame by frame, and the part of its clip that is repeated.
    // The panel of the actor and the one of the objects show the same time.
    // note: Render thread. It keeps nothing: the time is in ClockStore.
    class TimeUIService
    {
    private:
        using AnimationClip = Animation::Clip::Type::AnimationClip;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;

    public:
        explicit TimeUIService(ClockStore& clockStore) : m_ClockStore(clockStore) {}
        ~TimeUIService() = default;

        TimeUIService(const TimeUIService&) = delete;
        auto operator=(const TimeUIService&) -> TimeUIService& = delete;

        // param gesture: The name of the gesture whose time it is, empty for the clip of the actor.
        // param clip: The gesture or the clip.
        // param now: The second it is at.
        auto Draw(std::uint32_t actor, const std::string& gesture, const AnimationClip& clip, double now) -> void;

    private:
        ClockStore& m_ClockStore;

        auto DrawSection(std::uint32_t actor, const AnimationClip& clip, double now) -> void;
    };
}