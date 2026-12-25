export module DevTools.Viewer.Animator.System:ClipPlayer;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // AN.2b: the clip an actor plays and the gestures over it. Everything here is pure: the caller keeps the players and gives the seconds.

    // return: The clip with a name, null when there is none or it never could be read.
    auto FindClip(const Animator::Type::ClipLibrary& library, std::string_view name) -> std::shared_ptr<const Animation::Clip::Type::AnimationClip>;

    // return: The model joined to the skeleton. Once per model. Body.IsValid is false, with the reason, when it cannot play clips.
    auto MakeClipRig(const Animation::Skeleton::Type::SkeletonDefinition& definition, std::span<const std::string> names, std::span<const std::int16_t> parents,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest) -> Animator::Type::ClipRig;

    // return: The corrections of each clip of a library that has some (AN.5b).
    auto CorrectionsOf(const Animator::Type::ClipLibrary& library, const Animator::Type::CorrectionLibrary& corrections) -> Animator::Type::CorrectionsByClip;

    // return: A clip joined to a model with its corrections, once per clip and model. Nothing for a null clip.
    auto BindOnce(Animator::Type::ClipRig& rig, const std::shared_ptr<const Animation::Clip::Type::AnimationClip>& clip) -> Animator::Type::BoundClip;

    // return: The pose of a clip some seconds after its start, corrected, or the rest without one. What is drawn, the objects and the cameras all ask
    // here, so they always agree. Only the editor reads a clip by itself, to start a pose from it.
    auto PoseOfClip(const Animation::Skeleton::Type::Rig& body, const Animator::Type::BoundClip& clip, double seconds) -> Animation::Player::Type::NodePose;

    // AN.5b: the nodes of an actor in the world at a second of its clip, in the order of Body->Names. It is what is drawn there while no gesture runs and its pose is
    // not edited. An actor that is moved by a pose and not by a clip is given at rest.
    // note: Pure, so it can be called from any thread with a model of ActorModelStore. The second goes as in the clip: a loop starts again and what is not one stays at
    // its end.
    auto NodesAt(const Animator::Type::ActorModel& model, double seconds) -> std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix>;

    // return: The player of an actor, a new one when there is none or it was not moved in the frame before. A new one takes the last request of a gesture as already
    // seen, so an actor that comes back to the stage does not repeat its last gesture.
    // param frame: The number of this frame, one more than the one before.
    auto PlayerOf(std::vector<Animator::Type::ActorPlayer>& players, const Engine::Render::DrawCapture::Type::ActorPlacement& actor,
        std::uint64_t frame) -> Animator::Type::ActorPlayer&;

    // Moves an actor some seconds on and gives its pose: its clip and, over it, the gesture it was last asked for. A gesture comes in and goes out in the seconds of
    // the blend and is over by its own end. One asked while another runs starts from the pose there is, so nothing jumps. A clip that is not a loop stays at its end,
    // and the part the player repeats, when it has one, goes back to its start.
    // return: The pose, kept in the player until the next call.
    // param clip: The clip of the actor, not null.
    // param gesture: The clip of its request, null when there is none.
    auto AdvanceActor(Animator::Type::ActorPlayer& player, Animator::Type::ClipRig& rig,
        const std::shared_ptr<const Animation::Clip::Type::AnimationClip>& clip, const std::shared_ptr<const Animation::Clip::Type::AnimationClip>& gesture,
        const Engine::Render::DrawCapture::Type::ActorPlacement& actor, const Engine::Render::DrawCapture::Type::GestureBlend& blend, double seconds)
        -> const Animation::Player::Type::NodePose&;

    // AN.5b: puts an actor at a second of its clip, with no gesture. AdvanceActor with no seconds then gives its pose there.
    auto StartActor(Animator::Type::ActorPlayer& player, double seconds) -> void;

    // AN.3e: puts an actor at the second of its clip, or of a gesture when the hold has one. AdvanceActor with no seconds then gives its pose there.
    // param gesture: The clip of the gesture of the hold, null when it has none.
    auto HoldActor(Animator::Type::ActorPlayer& player, const Animator::Type::ActorHold& hold, const std::shared_ptr<const Animation::Clip::Type::AnimationClip>& gesture,
        const Engine::Render::DrawCapture::Type::ActorPlacement& actor, const Engine::Render::DrawCapture::Type::GestureBlend& blend) -> void;

    // return: The time of the actor in its clip, or in a gesture, at 0 until it is played and at its end after it.
    // param clip: The clip, null when there is none.
    // param gesture: The name of the gesture, empty for the clip.
    auto ClockOf(const Animator::Type::ActorPlayer& player, const Animation::Clip::Type::AnimationClip* clip, std::string_view gesture) -> Animator::Type::ActorClock;

    // return: The pose the actor had when that time was at an earlier second.
    // param speed: The one of the clip.
    // note: The way in from another gesture is left out, so an object let go in it can be a little off.
    auto PoseBefore(const Animator::Type::ActorPlayer& player, Animator::Type::ClipRig& rig, const std::shared_ptr<const Animation::Clip::Type::AnimationClip>& clip,
        std::string_view gesture, double speed, double seconds) -> Animation::Player::Type::NodePose;
}