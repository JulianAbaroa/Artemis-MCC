export module DevTools.Viewer.Animator.State:Clock;

import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::State
{
    // The time of each actor in its clip (AN.5b), one per actor: who wants it stopped, started again or repeated asks here, and ClipPlayerService does it in the next
    // frame the actor is drawn in and says where it is. Of this session, not of the scene. An actor is named by its id, which is another one when a scene is loaded.
    // note: Behind a mutex, so it can be asked from any thread.
    class ClockStore
    {
    private:
        using ActorClock = DevTools::Viewer::Animator::Type::ActorClock;
        using ActorHold = DevTools::Viewer::Animator::Type::ActorHold;
        using ClipSection = DevTools::Viewer::Animator::Type::ClipSection;
        using TimeRequest = DevTools::Viewer::Animator::Type::TimeRequest;

    public:
        ClockStore() = default;
        ~ClockStore() = default;

        ClockStore(const ClockStore&) = delete;
        auto operator=(const ClockStore&) -> ClockStore& = delete;

        // Plays the clip of an actor from a second on. It lets go a time that is held, the part that was repeated and the gesture that ran, so the same call gives the
        // same motion each time. A gesture asked for since the last frame still plays.
        // param clip: The clip it is a second of, to wait for it when the actor was just given another one. Empty for the one the actor plays.
        auto PlayFrom(std::uint32_t actor, double seconds, std::string clip = {}) -> void;

        // return: Where the actor is in its clip: in the last frame it was drawn in, or what PlayFrom asked for since. Nothing before the first of both.
        auto GetClock(std::uint32_t actor) const -> std::optional<ActorClock>;

        // Holds an actor at a second until GoOn, which goes on from there.
        auto Stop(const ActorHold& hold) -> void;
        auto GoOn(std::uint32_t actor) -> void;
        auto GetHold(std::uint32_t actor) const -> std::optional<ActorHold>;

        // Repeats a part of the clip, or all of it without one. A part shorter than k_MinSection is not taken.
        auto SetSection(std::uint32_t actor, const std::optional<ClipSection>& section) -> void;
        auto GetSection(std::uint32_t actor) const -> std::optional<ClipSection>;

        // return: What there is to do with the time of an actor now. Its Start is given once, and not while it is of another clip.
        // param clip: The clip the actor plays.
        auto TakeRequest(std::uint32_t actor, std::string_view clip) -> TimeRequest;

        // Says where an actor is. Nothing while a PlayFrom waits, or for an actor Keep did not have.
        auto SetClock(std::uint32_t actor, const ActorClock& clock) -> void;

        // Forgets the actors that are not in a list, also when they are drawn a last time after it.
        auto Keep(std::span<const std::uint32_t> actors) -> void;

    private:
        mutable std::mutex m_Mutex{};
        std::map<std::uint32_t, TimeRequest> m_Requests{};
        std::map<std::uint32_t, ActorClock> m_Clocks{};
        std::optional<std::vector<std::uint32_t>> m_Kept{};
    };
}