module DevTools.Viewer.Animator.System;
import :ClipPlayerService;
import :ClipPlayer;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ActorClipRequest;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::NodePose;
    using DevTools::Viewer::Animator::Type::ActorPlayer;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::ClipRig;
    using DevTools::Viewer::Animator::Type::PoseEdit;

    using Animation::Player::System::ComposePose;
    using Animation::Player::System::MakeRestPose;
    using DevTools::Viewer::Animator::Type::k_MaxClipStep;
}

namespace DevTools::Viewer::Animator::System
{
    auto ClipPlayerService::Play(const ActorClipRequest& request, std::span<BoneMatrix> nodes) -> std::string
    {
        this->Refresh(request.Match);

        const std::string& problem{ m_Library->SkeletonProblem };
        if (!m_Library->Skeleton) return std::format("no clip can be played: {}", problem.empty() ? "the clips are not read yet" : problem);

        const auto [found, isNew]{ m_Rigs.try_emplace(request.Definition) };
        ClipRig& rig{ found->second };
        if (isNew)
        {
            std::vector<std::string> names{};
            for (const std::uint32_t name : request.Names) names.push_back(request.ResolveName ? request.ResolveName(name) : std::string{});
            rig = MakeClipRig(*m_Library->Skeleton, names, request.Parents, request.Rest);
            m_Log.Message("[ClipPlayerService] INFO: Biped {:08X} joined to the skeleton of the clips: {}, {} nodes of the skeleton are not in the model.",
                request.Definition, rig.Body->IsValid ? "valid" : rig.Body->Reason, rig.Body->Missing.size());
        }
        if (!rig.Body->IsValid) return std::format("biped {:08X} cannot play clips: {}", request.Definition, rig.Body->Reason);

        // note: The actor that is edited holds its pose, and its clip waits.
        const ActorPlacement& actor{ request.Actor };
        const std::shared_ptr<const PoseEdit> edit{ m_EditStore.Share() };
        if (edit && edit->Actor == actor.Id) return this->HoldPose(*edit, rig, request, nodes);

        const std::shared_ptr<const AnimationClip> clip{ FindClip(*m_Library, actor.Clip) };
        if (!clip) return actor.Clip.empty() ? std::string{ "an actor has no clip" } : std::format("there is no clip '{}' that can be read", actor.Clip);

        const NodePose& pose{ AdvanceActor(PlayerOf(m_Players, actor, request.Frame), rig, clip, FindClip(*m_Library, actor.Gesture.Clip), actor, request.Blend,
            (std::min)(request.Seconds, k_MaxClipStep)) };
        if (ComposePose(*rig.Body, pose, request.Root, nodes)) return {};

        return std::format("biped {:08X} has {} nodes and its model {}", request.Definition, nodes.size(), rig.Body->Names.size());
    }

    auto ClipPlayerService::HoldPose(const PoseEdit& edit, const ClipRig& rig, const ActorClipRequest& request, std::span<BoneMatrix> nodes) -> std::string
    {
        const std::size_t count{ rig.Body->Names.size() };
        NodePose pose{ MakeRestPose(*rig.Body) };
        if (edit.Pose) pose = *edit.Pose;
        else
        {
            // An actor that was playing a clip in the last frame stops where it was, with its gesture.
            const auto player{ std::ranges::find(m_Players, request.Actor.Id, &ActorPlayer::Actor) };
            if (player != m_Players.end() && player->Frame + 1 >= request.Frame && player->Last.Turns.size() == count) pose = player->Last;
            m_EditStore.Freeze(request.Actor.Id, pose);
        }

        if (pose.Turns.size() != count)
        {
            // note: Without a model the panel waits, and does not mark a bone of the one there was.
            m_EditStore.PlaceModel(nullptr, request.Root);
            return "the pose that is edited is of another model";
        }

        m_EditStore.PlaceModel(rig.Body, request.Root);
        if (ComposePose(*rig.Body, pose, request.Root, nodes)) return {};

        return std::format("biped {:08X} has {} nodes and its model {}", request.Definition, nodes.size(), count);
    }

    auto ClipPlayerService::Refresh(std::uint32_t match) -> void
    {
        if (std::exchange(m_Match, match) != match)
        {
            m_Rigs.clear();
            m_Players.clear();
        }

        std::shared_ptr<const ClipLibrary> library{ m_Store.Share() };
        if (library == m_Library) return;

        // note: A clip that changed is another object, so the old one is only let go.
        if (library->Skeleton != m_Library->Skeleton) m_Rigs.clear();
        for (auto& rig : m_Rigs) rig.second.Bound.clear();
        m_Library = std::move(library);
    }
}