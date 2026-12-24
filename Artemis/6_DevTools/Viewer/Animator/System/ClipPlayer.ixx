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
    // AN.2b: the clip an actor plays in a loop and the gestures over it. Everything here is pure: the caller keeps the players and gives the seconds.

    // return: The clip with a name, null when there is none or it never could be read.
    auto FindClip(const Animator::Type::ClipLibrary& library, std::string_view name) -> std::shared_ptr<const Animation::Clip::Type::AnimationClip>;

    // return: The model joined to the skeleton. Once per model. Body.IsValid is false, with the reason, when it cannot play clips.
    auto MakeClipRig(const Animation::Skeleton::Type::SkeletonDefinition& definition, std::span<const std::string> names, std::span<const std::int16_t> parents,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest) -> Animator::Type::ClipRig;

    // return: The player of an actor, a new one when there is none or it was not moved in the frame before. A new one takes the last request of a gesture as already
    // seen, so an actor that comes back to the stage does not repeat its last gesture.
    // param frame: The number of this frame, one more than the one before.
    auto PlayerOf(std::vector<Animator::Type::ActorPlayer>& players, const Engine::Render::DrawCapture::Type::ActorPlacement& actor,
        std::uint64_t frame) -> Animator::Type::ActorPlayer&;

    // Moves an actor some seconds on and gives its pose: its clip and, over it, the gesture it was last asked for. A gesture comes in and goes out in the seconds of
    // the blend and is over by its own end. One asked while another runs starts from the pose there is, so nothing jumps.
    // return: The pose, kept in the player until the next call.
    // param clip: The clip of the actor, not null.
    // param gesture: The clip of its request, null when there is none.
    auto AdvanceActor(Animator::Type::ActorPlayer& player, Animator::Type::ClipRig& rig,
        const std::shared_ptr<const Animation::Clip::Type::AnimationClip>& clip, const std::shared_ptr<const Animation::Clip::Type::AnimationClip>& gesture,
        const Engine::Render::DrawCapture::Type::ActorPlacement& actor, const Engine::Render::DrawCapture::Type::GestureBlend& blend, double seconds)
        -> const Animation::Player::Type::NodePose&;
}