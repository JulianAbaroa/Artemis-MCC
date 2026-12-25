module DevTools.Viewer.Animator.System;
import :ClipPlayerService;
import :ClipPlayer;
import :PropPlacing;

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
    using Engine::Render::DrawCapture::Type::ActorClipRequest;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::PropPlace;
    using Engine::Render::DrawCapture::Type::PropRequest;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::NodePose;
    using DevTools::Viewer::Animator::Type::ActorClock;
    using DevTools::Viewer::Animator::Type::ActorModel;
    using DevTools::Viewer::Animator::Type::ActorPlayer;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::ClipMoment;
    using DevTools::Viewer::Animator::Type::ClipRig;
    using DevTools::Viewer::Animator::Type::CorrectionLibrary;
    using DevTools::Viewer::Animator::Type::CorrectionsByClip;
    using DevTools::Viewer::Animator::Type::PoseEdit;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropMoment;
    using DevTools::Viewer::Animator::Type::PropView;
    using DevTools::Viewer::Animator::Type::TimeRequest;

    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::Type::k_NoNode;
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

        ClipRig& rig{ *this->RigOf(request) };
        if (!rig.Body->IsValid) return std::format("biped {:08X} cannot play clips: {}", request.Definition, rig.Body->Reason);

        // note: The actor that is edited holds its pose, and its clip waits.
        const ActorPlacement& actor{ request.Actor };
        const std::shared_ptr<const PoseEdit> edit{ m_EditStore.Share() };
        const std::shared_ptr<const AnimationClip> clip{ actor.Motion == ActorMotion::Clip ? FindClip(*m_Library, actor.Clip) : nullptr };
        m_ModelStore.Publish(ActorModel{ .Actor = actor.Id, .Body = rig.Body, .Clip = BindOnce(rig, clip), .Root = request.Root });
        if (actor.Motion != ActorMotion::Clip) return {};

        if (edit && edit->Actor == actor.Id)
        {
            // note: Its time stops too, so the objects that go with it stay where they are, and a gesture asked meanwhile is not played after.
            ActorPlayer& player{ PlayerOf(m_Players, actor, request.Frame) };
            player.Serial = actor.Gesture.Serial;
            this->MoveTime(player, request, clip.get());
            std::optional<ClipMoment> moment{};
            if (clip)
            {
                // note: The time can have just been put at another second, and the pose that is edited is the one of that second.
                if (!edit->Pose) AdvanceActor(player, rig, clip, nullptr, actor, request.Blend, 0.0);
                const ActorClock clock{ ClockOf(player, clip.get(), {}) };
                m_ClockStore.SetClock(actor.Id, clock);
                if (!player.Gesture) moment = ClipMoment{ .Clip = actor.Clip, .Seconds = clock.Seconds };
            }
            return this->HoldPose(*edit, rig, request, std::move(moment), nodes);
        }

        if (!clip) return actor.Clip.empty() ? std::string{ "an actor has no clip" } : std::format("there is no clip '{}' that can be read", actor.Clip);

        ActorPlayer& player{ PlayerOf(m_Players, actor, request.Frame) };
        const bool isPut{ this->MoveTime(player, request, clip.get()) };
        const NodePose& pose{ AdvanceActor(player, rig, clip, FindClip(*m_Library, actor.Gesture.Clip), actor, request.Blend,
            isPut ? 0.0 : (std::min)(request.Seconds, k_MaxClipStep)) };
        m_ClockStore.SetClock(actor.Id, ClockOf(player, clip.get(), {}));
        if (ComposePose(*rig.Body, pose, request.Root, nodes)) return {};

        return std::format("biped {:08X} has {} nodes and its model {}", request.Definition, nodes.size(), rig.Body->Names.size());
    }

    auto ClipPlayerService::MoveTime(ActorPlayer& player, const ActorClipRequest& request, const AnimationClip* clip) -> bool
    {
        // note: Another clip starts from its start. A file that is read again has the same name and goes on.
        const ActorPlacement& actor{ request.Actor };
        if (std::exchange(player.Clip, actor.Clip) != actor.Clip) player.ClipSeconds = 0.0;

        TimeRequest time{ m_ClockStore.TakeRequest(actor.Id, actor.Clip) };
        player.Section = time.Hold ? std::nullopt : time.Section;
        if (time.Start) StartActor(player, *time.Start);
        if (!time.Hold) return time.Start.has_value();

        // note: The panel holds it with a float, which can be a little over the end.
        if (time.Hold->Gesture.empty() && clip != nullptr) time.Hold->Seconds = (std::min)(time.Hold->Seconds, clip->Duration);
        HoldActor(player, *time.Hold, FindClip(*m_Library, time.Hold->Gesture), actor, request.Blend);
        return true;
    }

    auto ClipPlayerService::RigOf(const ActorClipRequest& request) -> ClipRig*
    {
        if (!m_Library->Skeleton) return nullptr;

        const auto [found, isNew]{ m_Rigs.try_emplace(request.Definition) };
        ClipRig& rig{ found->second };
        if (isNew)
        {
            std::vector<std::string> names{};
            for (const std::uint32_t name : request.Names) names.push_back(request.ResolveName ? request.ResolveName(name) : std::string{});
            rig = MakeClipRig(*m_Library->Skeleton, names, request.Parents, request.Rest);
            rig.Corrections = m_CorrectionsByClip;
            m_Log.Message("[ClipPlayerService] INFO: Biped {:08X} joined to the skeleton of the clips: {}, {} nodes of the skeleton are not in the model.",
                request.Definition, rig.Body->IsValid ? "valid" : rig.Body->Reason, rig.Body->Missing.size());
        }
        return &rig;
    }

    auto ClipPlayerService::Place(const PropRequest& request) -> PropPlace
    {
        const std::shared_ptr<const std::vector<Prop>> props{ m_PropStore.Share() };
        const auto prop{ std::ranges::find(*props, request.Prop, &Prop::Id) };
        if (prop == props->end()) return PropPlace{};

        PropMoment moment{ .Prop = prop->Id };
        PropView view{ .Camera = request.Camera };
        if (request.Actor == nullptr)
        {
            PropPlace found{ PlaceProp(*prop, view) };
            moment.Place = found.Place;
            m_PropStore.SetMoment(std::move(moment));
            return found;
        }

        const ActorClipRequest& body{ *request.Actor };
        this->Refresh(body.Match);
        ClipRig* const rig{ this->RigOf(body) };
        const auto player{ std::ranges::find(m_Players, body.Actor.Id, &ActorPlayer::Actor) };
        const bool isMoved{ player != m_Players.end() && player->Frame == body.Frame };
        const std::shared_ptr<const AnimationClip> clip{ FindClip(*m_Library, body.Actor.Clip) };
        if (isMoved) moment.Clock = ClockOf(*player, clip.get(), prop->Gesture);
        if (rig != nullptr && rig->Body->Names.size() == request.Nodes.size())
        {
            moment.Body = rig->Body;
            moment.Nodes.assign(request.Nodes.begin(), request.Nodes.end());
        }

        // note: The time goes on after a gesture ends, so what was thrown near its end gets where it goes.
        view.Seconds = moment.Clock.Elapsed;
        view.NodeAt = [&](std::string_view name, double seconds) -> std::optional<BoneMatrix>
        {
            const std::int16_t node{ moment.Body ? FindNode(*moment.Body, name) : k_NoNode };
            if (node == k_NoNode) return std::nullopt;

            // note: Now is the pose that is drawn, also the one that is edited. Before is the one of the clips.
            const auto index{ static_cast<std::size_t>(node) };
            if (seconds >= view.Seconds || !isMoved || !clip || !rig->Body->IsValid) return moment.Nodes[index];

            std::vector<BoneMatrix> before(moment.Nodes.size());
            if (!ComposePose(*rig->Body, PoseBefore(*player, *rig, clip, prop->Gesture, body.Actor.ClipSpeed, seconds), body.Root, before)) return std::nullopt;
            return before[index];
        };

        PropPlace found{ PlaceProp(*prop, view) };
        moment.Place = found.Place;
        m_PropStore.SetMoment(std::move(moment));
        return found;
    }

    auto ClipPlayerService::HoldPose(const PoseEdit& edit, const ClipRig& rig, const ActorClipRequest& request, std::optional<ClipMoment> moment,
        std::span<BoneMatrix> nodes) -> std::string
    {
        const std::size_t count{ rig.Body->Names.size() };
        NodePose pose{ MakeRestPose(*rig.Body) };
        if (edit.Pose) pose = *edit.Pose;
        else
        {
            // An actor that was playing a clip in the last frame stops where it was, with its gesture.
            const auto player{ std::ranges::find(m_Players, request.Actor.Id, &ActorPlayer::Actor) };
            if (player != m_Players.end() && player->Frame + 1 >= request.Frame && player->Last.Turns.size() == count) pose = player->Last;
            m_EditStore.Freeze(request.Actor.Id, pose, std::move(moment));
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
            m_ModelStore.Clear();
        }

        std::shared_ptr<const ClipLibrary> library{ m_Store.Share() };
        std::shared_ptr<const CorrectionLibrary> corrections{ m_CorrectionStore.Share() };
        if (library == m_Library && corrections == m_Corrections) return;

        // note: A clip that changed is another object, so the old one is only let go.
        if (library->Skeleton != m_Library->Skeleton) m_Rigs.clear();
        m_Library = std::move(library);
        m_Corrections = std::move(corrections);
        m_CorrectionsByClip = std::make_shared<const CorrectionsByClip>(CorrectionsOf(*m_Library, *m_Corrections));
        for (auto& rig : m_Rigs)
        {
            rig.second.Bound.clear();
            rig.second.Corrections = m_CorrectionsByClip;
        }
    }
}