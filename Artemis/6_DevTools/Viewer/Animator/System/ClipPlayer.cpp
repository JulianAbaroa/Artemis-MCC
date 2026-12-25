module DevTools.Viewer.Animator.System;
import :ClipPlayer;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Correction.Type;
import Animation.Correction.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::BodyPart;
    using Animation::Player::Type::ClipBinding;
    using Animation::Player::Type::NodePose;
    using Animation::Correction::Type::BoundCorrections;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using DevTools::Viewer::Animator::Type::ActorClock;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ActorModel;
    using DevTools::Viewer::Animator::Type::ActorPlayer;
    using DevTools::Viewer::Animator::Type::BoundClip;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::ClipRig;
    using DevTools::Viewer::Animator::Type::ClipSection;
    using DevTools::Viewer::Animator::Type::CorrectionFile;
    using DevTools::Viewer::Animator::Type::CorrectionLibrary;
    using DevTools::Viewer::Animator::Type::CorrectionsByClip;
    using DevTools::Viewer::Animator::Type::PlayedGesture;

    using DevTools::Viewer::Animator::Type::k_MinSection;
    using Animation::Skeleton::System::BindSkeleton;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::BlendPoses;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::MakeMask;
    using Animation::Player::System::MakeRestPose;
    using Animation::Player::System::SampleClip;
    using Animation::Correction::System::BindCorrections;
    using Animation::Correction::System::CorrectPose;

    // return: How far something that takes some seconds is, from 0 to 1, slow at both ends. Something that takes none is done from its start.
    auto Ease(double seconds, double length) -> float
    {
        if (length <= 0.0) return seconds >= 0.0 ? 1.0f : 0.0f;

        const double share{ std::clamp(seconds / length, 0.0, 1.0) };
        return static_cast<float>(share * share * (3.0 - (2.0 * share)));
    }

    // return: The second inside the part that is repeated: the same one, or its start for one that is before it. A part the clip does not have is not repeated.
    auto RepeatedTime(const AnimationClip& clip, const ClipSection& section, double seconds) -> double
    {
        // note: The file of the clip can be a shorter one by now.
        const double last{ (std::min)(section.Last, clip.Duration) };
        if (last - section.First < k_MinSection) return seconds;

        const double now{ ClipTime(clip, seconds, 1.0) };
        if (now < section.First) return section.First;
        return now < last ? now : section.First + std::fmod(now - section.First, last - section.First);
    }

    // Puts a gesture at the end of the ones an actor played.
    auto Remember(ActorPlayer& player, const PlayedGesture& played) -> void
    {
        std::erase_if(player.Played, [&played](const PlayedGesture& kept) { return kept.Name == played.Name; });
        player.Played.push_back(played);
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

    auto CorrectionsOf(const ClipLibrary& library, const CorrectionLibrary& corrections) -> CorrectionsByClip
    {
        CorrectionsByClip byClip{};
        for (const CorrectionFile& file : corrections.Files)
        {
            const std::shared_ptr<const AnimationClip> clip{ file.List && !file.List->Items.empty() ? FindClip(library, file.Clip) : nullptr };
            if (clip) byClip.emplace(clip.get(), file.List);
        }
        return byClip;
    }

    auto BindOnce(ClipRig& rig, const std::shared_ptr<const AnimationClip>& clip) -> BoundClip
    {
        if (!clip) return BoundClip{};

        const auto bound{ std::ranges::find(rig.Bound, clip, &BoundClip::Clip) };
        if (bound != rig.Bound.end()) return *bound;

        BoundClip joined{ .Clip = clip, .Binding = std::make_shared<const ClipBinding>(BindClip(*clip, *rig.Body)) };
        if (rig.Corrections)
        {
            if (const auto list{ rig.Corrections->find(clip.get()) }; list != rig.Corrections->end())
            {
                joined.List = list->second;
                joined.Corrections = std::make_shared<const BoundCorrections>(BindCorrections(*joined.List, *rig.Body));
            }
        }
        return rig.Bound.emplace_back(std::move(joined));
    }

    auto PoseOfClip(const Rig& body, const BoundClip& clip, double seconds) -> NodePose
    {
        if (!clip.Clip || !clip.Binding) return MakeRestPose(body);

        const double time{ ClipTime(*clip.Clip, seconds, 1.0) };
        NodePose pose{ SampleClip(*clip.Clip, *clip.Binding, body, time) };
        if (clip.Corrections) CorrectPose(body, *clip.Corrections, *clip.Clip, time, pose);
        return pose;
    }

    auto NodesAt(const ActorModel& model, double seconds) -> std::vector<BoneMatrix>
    {
        std::vector<BoneMatrix> nodes(model.Body->Names.size());
        ComposePose(*model.Body, PoseOfClip(*model.Body, model.Clip, seconds), model.Root, nodes);
        return nodes;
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
        if (player.Section) player.ClipSeconds = RepeatedTime(*clip, *player.Section, player.ClipSeconds);
        player.GestureSeconds += seconds;
        for (PlayedGesture& played : player.Played) played.Seconds += seconds;

        const bool isAsked{ actor.Gesture.Serial != player.Serial };
        player.Serial = actor.Gesture.Serial;
        if (isAsked && gesture)
        {
            player.From = player.Gesture ? std::optional{ player.Last } : std::nullopt;
            player.Gesture = gesture;
            player.GestureSeconds = 0.0;
            player.Blend = blend;
            Remember(player, PlayedGesture{ .Name = actor.Gesture.Clip, .Clip = gesture, .Blend = blend });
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

        NodePose pose{ PoseOfClip(*rig.Body, BindOnce(rig, clip), player.ClipSeconds) };
        if (player.Gesture)
        {
            const float in{ Ease(player.GestureSeconds, player.Blend.EnterSeconds) };
            const float out{ Ease(length - player.GestureSeconds, player.Blend.ExitSeconds) };
            const std::span<const float> mask{ player.Blend.IsWaistUp ? std::span<const float>{ rig.WaistUp } : std::span<const float>{} };
            pose = BlendPoses(*rig.Body, pose, PoseOfClip(*rig.Body, BindOnce(rig, player.Gesture), player.GestureSeconds), player.From ? out : (std::min)(in, out), mask);
            if (player.From) pose = BlendPoses(*rig.Body, *player.From, pose, in, {});
            if (in >= 1.0f) player.From.reset();
        }

        player.Last = std::move(pose);
        return player.Last;
    }

    auto StartActor(ActorPlayer& player, double seconds) -> void
    {
        player.ClipSeconds = seconds;
        player.Gesture.reset();
        player.From.reset();
        player.Played.clear();
    }

    auto HoldActor(ActorPlayer& player, const ActorHold& hold, const std::shared_ptr<const AnimationClip>& gesture, const ActorPlacement& actor, const GestureBlend& blend) -> void
    {
        // note: A gesture asked while the time is held is not played after it.
        player.Serial = actor.Gesture.Serial;
        player.From.reset();
        if (hold.Gesture.empty())
        {
            StartActor(player, hold.Seconds);
            return;
        }

        // note: The panel holds it with a float, which can be a little over the end.
        const double seconds{ gesture ? (std::min)(static_cast<double>(hold.Seconds), gesture->Duration) : 0.0 };
        player.Gesture = gesture;
        player.GestureSeconds = seconds;
        player.Blend = blend;
        if (gesture) Remember(player, PlayedGesture{ .Name = hold.Gesture, .Clip = gesture, .Seconds = seconds, .Blend = blend });
    }

    auto ClockOf(const ActorPlayer& player, const AnimationClip* clip, std::string_view gesture) -> ActorClock
    {
        if (gesture.empty())
        {
            if (clip == nullptr) return ActorClock{};

            // note: A loop starts again, and what is not one goes on past its end, so what was thrown near it gets where it goes.
            const double seconds{ ClipTime(*clip, player.ClipSeconds, 1.0) };
            return ActorClock{ .Seconds = seconds, .Length = clip->Duration, .Elapsed = clip->IsLooping ? seconds : player.ClipSeconds };
        }

        const auto played{ std::ranges::find(player.Played, gesture, &PlayedGesture::Name) };
        if (played == player.Played.end()) return ActorClock{};
        return ActorClock{ .Seconds = (std::min)(played->Seconds, played->Clip->Duration), .Length = played->Clip->Duration, .Elapsed = played->Seconds };
    }

    auto PoseBefore(const ActorPlayer& player, ClipRig& rig, const std::shared_ptr<const AnimationClip>& clip, std::string_view gesture, double speed, double seconds) -> NodePose
    {
        const ActorClock clock{ ClockOf(player, clip.get(), gesture) };
        const double back{ (std::max)(clock.Elapsed - seconds, 0.0) };
        // note: The time of the clip goes at its speed, and the one of the gestures does not.
        const double clipBack{ gesture.empty() ? back : back * speed };
        const double gestureBack{ gesture.empty() ? (speed > 0.0 ? back / speed : 0.0) : back };

        NodePose pose{ PoseOfClip(*rig.Body, BindOnce(rig, clip), player.ClipSeconds - clipBack) };
        const auto played{ gesture.empty() ? (player.Played.empty() ? player.Played.end() : player.Played.end() - 1) :
            std::ranges::find(player.Played, gesture, &PlayedGesture::Name) };
        if (played == player.Played.end()) return pose;

        const double then{ played->Seconds - gestureBack };
        const double length{ played->Clip->Duration };
        if (then < 0.0 || then >= length) return pose;

        const float share{ (std::min)(Ease(then, played->Blend.EnterSeconds), Ease(length - then, played->Blend.ExitSeconds)) };
        const std::span<const float> mask{ played->Blend.IsWaistUp ? std::span<const float>{ rig.WaistUp } : std::span<const float>{} };
        return BlendPoses(*rig.Body, pose, PoseOfClip(*rig.Body, BindOnce(rig, played->Clip), then), share, mask);
    }
}