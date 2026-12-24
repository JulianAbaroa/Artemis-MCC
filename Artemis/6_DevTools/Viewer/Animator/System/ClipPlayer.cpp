module DevTools.Viewer.Animator.System;
import :ClipPlayer;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::BodyPart;
    using Animation::Player::Type::NodePose;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using DevTools::Viewer::Animator::Type::ActorPlayer;
    using DevTools::Viewer::Animator::Type::BoundClip;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::ClipRig;

    using Animation::Skeleton::System::BindSkeleton;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::BlendPoses;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::MakeMask;
    using Animation::Player::System::SampleClip;

    // return: The pose of a clip some seconds after its start, bound to the rig the first time.
    auto Sample(ClipRig& rig, const std::shared_ptr<const AnimationClip>& clip, double seconds) -> NodePose
    {
        auto bound{ std::ranges::find(rig.Bound, clip, &BoundClip::Clip) };
        if (bound == rig.Bound.end()) bound = rig.Bound.insert(rig.Bound.end(), BoundClip{ .Clip = clip, .Binding = BindClip(*clip, *rig.Body) });
        return SampleClip(*clip, bound->Binding, *rig.Body, ClipTime(*clip, seconds, 1.0));
    }

    // return: How far something that takes some seconds is, from 0 to 1, slow at both ends. Something that takes none is done from its start.
    auto Ease(double seconds, double length) -> float
    {
        if (length <= 0.0) return seconds >= 0.0 ? 1.0f : 0.0f;

        const double share{ std::clamp(seconds / length, 0.0, 1.0) };
        return static_cast<float>(share * share * (3.0 - (2.0 * share)));
    }
}

namespace DevTools::Viewer::Animator::System
{
    auto FindClip(const ClipLibrary& library, std::string_view name) -> std::shared_ptr<const AnimationClip>
    {
        const auto file{ std::ranges::find(library.Files, name, &ClipFile::Name) };
        return file != library.Files.end() ? file->Clip : nullptr;
    }

    auto MakeClipRig(const SkeletonDefinition& definition, std::span<const std::string> names, std::span<const std::int16_t> parents,
        std::span<const BoneMatrix> rest) -> ClipRig
    {
        ClipRig rig{ .Body = std::make_shared<const Rig>(BindSkeleton(definition, names, parents, rest)) };
        if (rig.Body->IsValid) rig.WaistUp = MakeMask(*rig.Body, BodyPart::WaistUp);
        return rig;
    }

    auto PlayerOf(std::vector<ActorPlayer>& players, const ActorPlacement& actor, std::uint64_t frame) -> ActorPlayer&
    {
        std::erase_if(players, [frame](const ActorPlayer& player) { return player.Frame + 1 < frame; });

        auto kept{ std::ranges::find(players, actor.Id, &ActorPlayer::Actor) };
        if (kept == players.end()) kept = players.insert(players.end(), ActorPlayer{ .Actor = actor.Id, .Serial = actor.Gesture.Serial });
        kept->Frame = frame;
        return *kept;
    }

    auto AdvanceActor(ActorPlayer& player, ClipRig& rig, const std::shared_ptr<const AnimationClip>& clip, const std::shared_ptr<const AnimationClip>& gesture,
        const ActorPlacement& actor, const GestureBlend& blend, double seconds) -> const NodePose&
    {
        player.ClipSeconds += seconds * actor.ClipSpeed;
        player.GestureSeconds += seconds;

        const bool isAsked{ actor.Gesture.Serial != player.Serial };
        player.Serial = actor.Gesture.Serial;
        if (isAsked && gesture)
        {
            player.From = player.Gesture ? std::optional{ player.Last } : std::nullopt;
            player.Gesture = gesture;
            player.GestureSeconds = 0.0;
            player.Blend = blend;
        }
        // note: The look of the actor can change to another model in the middle of a gesture.
        if (player.From && player.From->Turns.size() != rig.Body->Names.size()) player.From.reset();

        // note: A gesture shorter than its way in is only over when the pose it started from is gone.
        const double length{ player.Gesture ? player.Gesture->Duration : 0.0 };
        if (player.Gesture && player.GestureSeconds >= (player.From ? (std::max)(length, static_cast<double>(player.Blend.EnterSeconds)) : length))
        {
            player.Gesture.reset();
            player.From.reset();
        }

        NodePose pose{ Sample(rig, clip, player.ClipSeconds) };
        if (player.Gesture)
        {
            const float in{ Ease(player.GestureSeconds, player.Blend.EnterSeconds) };
            const float out{ Ease(length - player.GestureSeconds, player.Blend.ExitSeconds) };
            const std::span<const float> mask{ player.Blend.IsWaistUp ? std::span<const float>{ rig.WaistUp } : std::span<const float>{} };
            pose = BlendPoses(*rig.Body, pose, Sample(rig, player.Gesture, player.GestureSeconds), player.From ? out : (std::min)(in, out), mask);
            if (player.From) pose = BlendPoses(*rig.Body, *player.From, pose, in, {});
            if (in >= 1.0f) player.From.reset();
        }

        player.Last = std::move(pose);
        return player.Last;
    }
}