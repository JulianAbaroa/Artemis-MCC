export module DevTools.Viewer.Director.System:SceneClock;

import Animation.Clip.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // The time of a shot that goes by the clip of an actor of the scene of the Animator (ShotScene, CAM.5): the camera, the actor and its objects have one time, so a
    // take is the same one each time. It finds the actor, puts it at the second the shot starts at, counts the seconds of its clip since then and leaves it still at
    // the end of a retake. It only asks: the player of the clips is who moves the actor.
    // note: Of the thread of the director.
    class SceneClock
    {
    private:
        using AnimationClip = Animation::Clip::Type::AnimationClip;
        using ActorModelStore = DevTools::Viewer::Animator::State::ActorModelStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using DirectorInput = DevTools::Viewer::Director::Type::DirectorInput;
        using SceneStart = DevTools::Viewer::Director::Type::SceneStart;
        using Shot = DevTools::Viewer::Director::Type::Shot;

    public:
        SceneClock(ClockStore& clockStore, const ActorModelStore& modelStore) : m_ClockStore(clockStore), m_ModelStore(modelStore) {}
        ~SceneClock() = default;

        SceneClock(const SceneClock&) = delete;
        auto operator=(const SceneClock&) -> SceneClock& = delete;

        // Lets go the actor of the shot before, for a shot that begins or a playback that ends.
        auto Reset() -> void;

        // Forgets where the shots started, for a file with other ids.
        auto Forget() -> void;

        // Looks for the actor of the shot, each frame. One that is there and has no model with its clip is waited for k_PathWaitSeconds, not counting a match that
        // loads. After that the shot goes by its usual time until there is one.
        // return: Whether the time of the shot is another one now, because its actor was found, left, is another one or plays another clip.
        auto Ask(const Shot& shot, const DirectorInput& input) -> bool;

        // return: Whether the shot goes by its actor, or waits for it. With neither it goes by its usual time.
        auto IsOn() const -> bool;
        auto IsWaiting() const -> bool;

        // return: The id of the actor, 0 without one.
        auto GetActor() const -> std::uint32_t;

        // return: What is not as the shot says, empty when all is well.
        auto GetProblem() const -> const std::string&;

        // return: The second of the clip the shot has to be put at, or nothing for one that goes on from where the actor is. A retake of one of those is put where the
        // shot started the last time.
        auto FindStart(const Shot& shot, bool isRetake) const -> std::optional<double>;

        // Puts the actor at a second, in a loop the one inside it. It is called every frame it has to be still there, so it is right for the clip the model has by then.
        auto PutAt(double seconds) -> void;

        // The shot starts where the actor is now.
        // param late: The seconds of the clip it is past the start, for a shot that starts where the one before ended.
        auto Start(std::uint32_t shotId, std::chrono::steady_clock::time_point now, double late = 0.0) -> void;

        // Takes where the actor is in this frame. A loop of the clip, or of the part of it that is repeated, goes on counting, and an actor that is put before the start
        // starts the shot there. One that stands still for k_SceneStillSeconds, and nobody holds, is said in the problem.
        auto Step(std::chrono::steady_clock::time_point now) -> void;

        // return: The seconds of the clip since the start, as of the last Step.
        auto GetElapsed() const -> double;

        // Leaves the actor still some seconds after the start, until Reset. The end of a loop is just before it, and not its first second. An actor that is past the
        // end of its clip is still already and is not held, so what it threw goes on.
        // return: The second of the clip that is.
        auto HoldAt(double elapsed) -> double;

    private:
        ClockStore& m_ClockStore;
        const ActorModelStore& m_ModelStore;

        // The actor of the shot by its id and the clip it plays, and since when it is waited for.
        std::uint32_t m_Actor{ 0 };
        std::string m_Clip{};
        bool m_IsOn{ false };
        bool m_IsWaiting{ false };
        // The clip the model had when the actor was given another one, which is the one it still has until the actor is drawn again.
        std::shared_ptr<const AnimationClip> m_OldClip{};
        std::chrono::steady_clock::time_point m_Since{};
        std::string m_Problem{};

        // In seconds of the clip: where the shot started, where the actor was in the last Step and what the loops since the start took from it.
        std::uint32_t m_ShotId{ 0 };
        double m_Start{ 0.0 };
        double m_Last{ 0.0 };
        double m_Looped{ 0.0 };
        std::chrono::steady_clock::time_point m_MovedAt{};

        // Where each shot started the last time, by its id, and the second the actor is held at.
        std::map<std::uint32_t, SceneStart> m_Starts{};
        std::optional<double> m_Held{};

        // return: The clip the actor plays, null while there is no model of it that has one.
        auto FindClip() const -> std::shared_ptr<const AnimationClip>;

        // return: The second inside the clip, for one that a loop took past its end or a late start before its first second.
        auto Wrap(double seconds) const -> double;

        // Keeps where the shot started.
        auto KeepStart() -> void;
    };
}