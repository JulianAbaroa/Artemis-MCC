module DevTools.Viewer.Director.System;
import :Movers;

import Common.Math.Type;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.System;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::ClipBinding;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropMoment;
    using DevTools::Viewer::Animator::Type::PropView;
    using DevTools::Viewer::Director::Type::CameraPose;
    using DevTools::Viewer::Director::Type::MoverFile;
    using DevTools::Viewer::Director::Type::MoverKind;
    using DevTools::Viewer::Director::Type::MoverStage;
    using DevTools::Viewer::Director::Type::MoverTrack;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotChase;
    using DevTools::Viewer::Director::Type::ShotRail;
    using DevTools::Viewer::Director::Type::ShotSubject;

    using Common::Math::System::Add;
    using Common::Math::System::Length;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
    using Engine::Render::DrawCapture::System::PlaceOf;
    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Skeleton::Type::k_NoNode;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::SampleClip;
    using DevTools::Viewer::Animator::System::FindClip;
    using DevTools::Viewer::Animator::System::PlaceProp;
    using DevTools::Viewer::Director::Type::k_ChaseSmooth;
    using DevTools::Viewer::Director::Type::k_MaxChaseDistance;
    using DevTools::Viewer::Director::Type::k_MaxChaseLag;
    using DevTools::Viewer::Director::Type::k_MaxMoverSeconds;
    using DevTools::Viewer::Director::Type::k_MaxPathDistance;
    using DevTools::Viewer::Director::Type::k_MaxRailDistance;
    using DevTools::Viewer::Director::Type::k_MaxRailSmooth;
    using DevTools::Viewer::Director::Type::k_MinChaseDistance;
    using DevTools::Viewer::Director::Type::k_MinRailSmooth;
    using DevTools::Viewer::Director::Type::k_MoverFadeSeconds;
    using DevTools::Viewer::Director::Type::k_MoverLoopGap;
    using DevTools::Viewer::Director::Type::k_MoverRate;

    constexpr std::string_view k_HipsSlot{ "hips" };

    // The share of its distance, along the view and on the level, a chase always keeps to its subject, however fast it comes.
    constexpr float k_NearShare{ 0.4f };

    // How far to a side the subject of a chase may be, for each one of the distance.
    constexpr float k_WideShare{ 3.0f };

    auto Fail(std::string problem) -> MoverFile
    {
        return MoverFile{ .Problem = std::move(problem) };
    }

    auto IsWithin(float value, float low, float high) -> bool
    {
        return value >= low && value <= high;
    }

    auto PositionOf(const BoneMatrix& place) -> Vec3
    {
        return Vec3{ place.Translation[0], place.Translation[1], place.Translation[2] };
    }

    // return: The distance inside its limit: the same near zero, and slower and slower up to the limit.
    auto Brake(float distance, float limit) -> float
    {
        return limit > 0.0f ? limit * std::tanh(distance / limit) : 0.0f;
    }

    // return: How far ahead of the camera of a chase its subject is: as far as it is when it is at the distance or farther, and nearer it goes softly to the least, so
    // one that comes faster than the camera is late never passes it.
    auto KeepAhead(float ahead, float distance) -> float
    {
        const float room{ distance * (1.0f - k_NearShare) };
        return ahead >= distance ? ahead : distance - room * (1.0f - std::exp((ahead - distance) / room));
    }

    // return: The point of a way with an index past its ends: around a loop, else the one of the end.
    auto PointAt(const MoverTrack& track, std::int64_t index) -> const Vec3&
    {
        const std::int64_t count{ static_cast<std::int64_t>(track.Points.size()) };
        if (track.IsLoop && count > 1)
        {
            // note: The last point is the first one again, so a turn has one less.
            const std::int64_t turn{ count - 1 };
            return track.Points[static_cast<std::size_t>(((index % turn) + turn) % turn)];
        }
        return track.Points[static_cast<std::size_t>(std::clamp<std::int64_t>(index, 0, count - 1))];
    }

    // Fills the parts where the subject is not seen, so the way has no jumps.
    // param seen: The points of a way, nothing where the subject is not seen. With one point or more.
    auto FillWay(const std::vector<std::optional<Vec3>>& seen, double step) -> std::vector<Vec3>
    {
        std::vector<Vec3> points(seen.size());
        const auto isSeen{ [&seen](std::size_t index) { return seen[index].has_value(); } };
        std::size_t index{ 0 };
        while (!isSeen(index)) ++index;
        for (std::size_t before{ 0 }; before < index; ++before) points[before] = *seen[index];

        while (index < seen.size())
        {
            if (isSeen(index))
            {
                points[index] = *seen[index];
                ++index;
                continue;
            }

            const std::size_t last{ index - 1 };
            std::size_t next{ index };
            while (next < seen.size() && !isSeen(next)) ++next;

            const Vec3 speed{ last > 0 && isSeen(last - 1) ? Scale(Subtract(*seen[last], *seen[last - 1]), static_cast<float>(1.0 / step)) : Vec3{} };
            for (; index < next; ++index)
            {
                // The speed goes down to nothing in k_MoverFadeSeconds, and this is how far it goes with it.
                const double gone{ static_cast<double>(index - last) * step };
                const double left{ 1.0 - (std::min)(gone / k_MoverFadeSeconds, 1.0) };
                points[index] = Add(*seen[last], Scale(speed, static_cast<float>(k_MoverFadeSeconds * (1.0 - left * left * left) / 3.0)));
                if (next == seen.size()) continue;

                const float share{ static_cast<float>(index - last) / static_cast<float>(next - last) };
                points[index] = Add(points[index], Scale(Subtract(*seen[next], points[index]), share * share * (3.0f - 2.0f * share)));
            }
        }
        return points;
    }

    auto MiddleOf(const std::vector<std::optional<Vec3>>& seen) -> Vec3
    {
        Vec3 sum{};
        float count{ 0.0f };
        for (const std::optional<Vec3>& point : seen)
        {
            if (!point) continue;

            sum = Add(sum, *point);
            count += 1.0f;
        }
        return Scale(sum, 1.0f / count);
    }

    // The clip of an actor on its model, to know where a node is at any second.
    struct ActorWay
    {
        std::shared_ptr<const AnimationClip> Clip{};
        std::shared_ptr<const Rig> Body{};
        ClipBinding Binding{};
        BoneMatrix Root{};
        std::uint32_t Clock{ 0 };
        std::string Problem{};

        // return: The nodes in the world at a second of the clip, or nothing.
        auto NodesAt(double seconds) const -> std::optional<std::vector<BoneMatrix>>
        {
            std::vector<BoneMatrix> nodes(Body->Names.size());
            if (!ComposePose(*Body, SampleClip(*Clip, Binding, *Body, ClipTime(*Clip, seconds, 1.0)), Root, nodes)) return std::nullopt;

            return nodes;
        }
    };

    // return: The clip and the model of an actor, with the problem when something is not there.
    // param clock: The object whose time is asked, 0 for any that goes with the loop of the actor.
    auto WayOf(const Actor& actor, std::uint32_t clock, const MoverStage& stage) -> ActorWay
    {
        ActorWay way{ .Root = PlaceOf(actor.Position, actor.YawDegrees) };
        way.Clip = actor.Motion == ActorMotion::Clip ? FindClip(stage.Clips, actor.Clip) : nullptr;
        if (!way.Clip || !(way.Clip->Duration > 0.0) || way.Clip->Duration > k_MaxMoverSeconds)
        {
            way.Problem = std::format("the actor {} plays no clip that can be read, or one of more than {:.0f} minutes", actor.Name, k_MaxMoverSeconds / 60.0);
            return way;
        }

        for (const Prop& prop : stage.Scene.Props)
        {
            if (prop.Actor != actor.Id || !prop.Gesture.empty() || (clock != 0 && prop.Id != clock)) continue;

            const std::optional<PropMoment> moment{ stage.MomentOf ? stage.MomentOf(prop.Id) : std::nullopt };
            if (!moment || !moment->Body || !moment->Body->IsValid) continue;

            way.Body = moment->Body;
            way.Clock = prop.Id;
            way.Binding = BindClip(*way.Clip, *way.Body);
            return way;
        }

        way.Problem = std::format("the model of the actor {} is not known: it needs an object of the scene that goes with its clip, and both drawn", actor.Name);
        return way;
    }

    // Works out a way from where the subject is at each second.
    auto MakeWay(const ActorWay& way, std::stop_token stop, bool isActor, const std::function<std::optional<Vec3>(double, const std::vector<BoneMatrix>&)>& placeAt) -> MoverFile
    {
        const double length{ way.Clip->Duration };
        const std::size_t steps{ (std::max)(std::size_t{ 1 }, static_cast<std::size_t>(std::lround(length * k_MoverRate))) };
        const double step{ length / static_cast<double>(steps) };

        std::vector<std::optional<Vec3>> seen(steps + 1);
        for (std::size_t index{ 0 }; index <= steps; ++index)
        {
            if (stop.stop_requested()) return Fail("it was not worked out to its end");

            const double seconds{ static_cast<double>(index) * step };
            const std::optional<std::vector<BoneMatrix>> nodes{ way.NodesAt(seconds) };
            if (!nodes) return Fail("the model of the actor cannot take its clip");

            seen[index] = placeAt(seconds, *nodes);
            if (seen[index] && !std::isfinite(Length(*seen[index]))) return Fail("its way has a number that is not one");
        }
        if (std::ranges::none_of(seen, [](const std::optional<Vec3>& point) { return point.has_value(); })) return Fail("it is not seen at any time of the clip");

        MoverTrack track{ .Points = FillWay(seen, step), .Step = step, .Middle = MiddleOf(seen), .Clock = way.Clock };
        track.IsLoop = way.Clip->IsLooping && (isActor || Length(Subtract(track.Points.front(), track.Points.back())) < k_MoverLoopGap);
        return MoverFile{ .Track = std::make_shared<const MoverTrack>(std::move(track)) };
    }

    auto BakeActor(const ShotSubject& subject, const Actor& actor, const MoverStage& stage) -> MoverFile
    {
        const ActorWay way{ WayOf(actor, 0, stage) };
        if (!way.Problem.empty()) return Fail(way.Problem);

        const std::int16_t node{ subject.Node.empty() ? FindSlot(*way.Body, k_HipsSlot) : FindNode(*way.Body, subject.Node) };
        if (node == k_NoNode) return Fail(std::format("the actor {} has no node {}", actor.Name, subject.Node.empty() ? k_HipsSlot : std::string_view{ subject.Node }));

        return MakeWay(way, stage.Stop, true, [node](double, const std::vector<BoneMatrix>& nodes) { return std::optional<Vec3>{ PositionOf(nodes[static_cast<std::size_t>(node)]) }; });
    }

    auto BakeObject(const Prop& prop, const Vec3& eye, const MoverStage& stage) -> MoverFile
    {
        if (!prop.Gesture.empty()) return Fail(std::format("the object {} goes with a gesture, and a camera can only go with one of the clip", prop.Name));

        const auto actor{ std::ranges::find(stage.Scene.Actors, prop.Actor, &Actor::Id) };
        if (prop.Actor == 0 || actor == stage.Scene.Actors.end())
        {
            const auto place{ PlaceProp(prop, PropView{ .Camera = eye }).Place };
            if (!place) return Fail(std::format("the object {} is not seen", prop.Name));

            const Vec3 point{ PositionOf(*place) };
            return MoverFile{ .Track = std::make_shared<const MoverTrack>(MoverTrack{ .Points = { point }, .Step = 1.0 / k_MoverRate, .Middle = point }) };
        }

        const ActorWay way{ WayOf(*actor, prop.Id, stage) };
        if (!way.Problem.empty()) return Fail(way.Problem);

        std::string problem{};
        MoverFile file{ MakeWay(way, stage.Stop, false, [&](double seconds, const std::vector<BoneMatrix>& nodes) -> std::optional<Vec3>
        {
            PropView view{ .Seconds = seconds, .Camera = eye };
            view.NodeAt = [&](std::string_view name, double at) -> std::optional<BoneMatrix>
            {
                const std::int16_t node{ FindNode(*way.Body, name) };
                if (node == k_NoNode) return std::nullopt;
                if (at >= seconds) return nodes[static_cast<std::size_t>(node)];

                const std::optional<std::vector<BoneMatrix>> before{ way.NodesAt(at) };
                return before ? std::optional<BoneMatrix>{ (*before)[static_cast<std::size_t>(node)] } : std::nullopt;
            };

            const auto found{ PlaceProp(prop, view) };
            if (!found.Problem.empty()) problem = found.Problem;
            return found.Place ? std::optional<Vec3>{ PositionOf(*found.Place) } : std::nullopt;
        }) };
        if (!problem.empty()) return Fail(std::format("the object {}: {}", prop.Name, problem));
        return file;
    }

    // Puts what the name does not make clear in the file.
    auto WarnOfTwo(MoverFile file, std::string_view kind, std::string_view name, std::ptrdiff_t count) -> MoverFile
    {
        if (count > 1 && file.Problem.empty()) file.Problem = std::format("the scene has more than one {} {}: the first one is used", kind, name);
        return file;
    }
}

namespace DevTools::Viewer::Director::System
{
    auto MoverKindName(MoverKind kind) -> std::string_view
    {
        return kind == MoverKind::Object ? "object" : "actor";
    }

    auto IsRailValid(const ShotRail& rail) -> bool
    {
        const auto isPlace{ [](const Vec3& place)
        {
            return IsWithin(place.X, -k_MaxPathDistance, k_MaxPathDistance) && IsWithin(place.Y, -k_MaxPathDistance, k_MaxPathDistance) && IsWithin(place.Z, -k_MaxPathDistance, k_MaxPathDistance);
        } };
        return !rail.Subject.Name.empty() && (!rail.Reference || isPlace(*rail.Reference)) && IsWithin(rail.Back, 0.0f, k_MaxRailDistance) &&
            IsWithin(rail.Ahead, 0.0f, k_MaxRailDistance) && IsWithin(rail.SideShare, 0.0f, 1.0f) && IsWithin(rail.UpShare, 0.0f, 1.0f) &&
            IsWithin(rail.MaxSide, 0.0f, k_MaxRailDistance) && IsWithin(rail.MaxUp, 0.0f, k_MaxRailDistance) && IsWithin(rail.Smooth, k_MinRailSmooth, k_MaxRailSmooth);
    }

    auto IsChaseValid(const ShotChase& chase) -> bool
    {
        return !chase.Subject.Name.empty() && IsWithin(chase.Distance, k_MinChaseDistance, k_MaxChaseDistance) && IsWithin(chase.Lag, 0.0f, k_MaxChaseLag);
    }

    auto SubjectOf(const Shot& shot) -> const ShotSubject*
    {
        return shot.Rail ? &shot.Rail->Subject : shot.Chase ? &shot.Chase->Subject : nullptr;
    }

    auto MoverKeyOf(const ShotSubject& subject, const Vec3& eye) -> std::string
    {
        if (subject.Kind == MoverKind::Actor) return std::format("actor|{}|{}", subject.Name, subject.Node);

        return std::format("object|{}|{} {} {}", subject.Name, eye.X, eye.Y, eye.Z);
    }

    auto MoverAt(const MoverTrack& track, double seconds, double smooth) -> Vec3
    {
        if (track.Points.size() == 1 || !std::isfinite(seconds)) return track.Points.front();

        // The weights are a raised cosine, two steps to each side or more, so the way between two points is a curve too.
        const double place{ seconds / track.Step };
        const double reach{ (std::max)(smooth / track.Step / 2.0, 2.0) };
        const std::int64_t first{ static_cast<std::int64_t>(std::ceil(place - reach)) };
        const std::int64_t last{ static_cast<std::int64_t>(std::floor(place + reach)) };
        std::array<double, 3> sum{};
        double total{ 0.0 };
        for (std::int64_t index{ first }; index <= last; ++index)
        {
            const double weight{ 1.0 + std::cos(std::numbers::pi * (static_cast<double>(index) - place) / reach) };
            const Vec3& point{ PointAt(track, index) };
            sum[0] += weight * static_cast<double>(point.X);
            sum[1] += weight * static_cast<double>(point.Y);
            sum[2] += weight * static_cast<double>(point.Z);
            total += weight;
        }
        return Vec3{ static_cast<float>(sum[0] / total), static_cast<float>(sum[1] / total), static_cast<float>(sum[2] / total) };
    }

    auto RailPose(const Shot& shot, const MoverTrack& track, double seconds) -> CameraPose
    {
        const ShotRail& rail{ *shot.Rail };
        const Vec3 moved{ Subtract(MoverAt(track, seconds, static_cast<double>(rail.Smooth)), rail.Reference.value_or(track.Middle)) };
        const Vec3 forward{ std::cos(shot.Yaw), std::sin(shot.Yaw), 0.0f };
        const Vec3 left{ -forward.Y, forward.X, 0.0f };

        const float along{ moved.X * forward.X + moved.Y * forward.Y };
        const float side{ moved.X * left.X + moved.Y * left.Y };
        Vec3 eye{ Add(shot.Eye, Scale(forward, Brake(along, along >= 0.0f ? rail.Ahead : rail.Back))) };
        eye = Add(eye, Scale(left, Brake(side * rail.SideShare, rail.MaxSide)));
        eye.Z += Brake(moved.Z * rail.UpShare, rail.MaxUp);
        return CameraPose{ .Eye = eye, .Yaw = shot.Yaw, .Pitch = shot.Pitch, .FovDegrees = shot.FovDegrees };
    }

    auto ChasePose(const Shot& shot, const MoverTrack& track, double seconds) -> CameraPose
    {
        const ShotChase& chase{ *shot.Chase };
        const Vec3 forward{ std::cos(shot.Yaw), std::sin(shot.Yaw), 0.0f };
        const Vec3 left{ -forward.Y, forward.X, 0.0f };
        const float flat{ (std::max)(std::cos(shot.Pitch), 0.0f) };
        const float steep{ std::sin(shot.Pitch) };
        const Vec3 subject{ MoverAt(track, seconds, k_ChaseSmooth) };
        const Vec3 gone{ Subtract(subject, MoverAt(track, seconds - static_cast<double>(chase.Lag), k_ChaseSmooth)) };
        const float goneAhead{ gone.X * forward.X + gone.Y * forward.Y };

        // From the camera to where the subject is: the distance and what it moved since the place the camera goes to. One that comes along the view never gets nearer
        // than a share of the distance.
        const float along{ goneAhead * flat + gone.Z * steep };
        const float push{ KeepAhead(chase.Distance + along, chase.Distance) - along };

        // note: The same on the level, so the camera never turns around, also when it looks down and its subject goes under it. The steeper it looks the less it goes
        // to a side, and straight down it does not: there a turn would only spin the picture.
        const float level{ chase.Distance * flat };
        const float ahead{ KeepAhead(goneAhead + push * flat, level) };
        const float side{ Brake((gone.X * left.X + gone.Y * left.Y) * flat, k_WideShare * level * flat) };
        Vec3 look{ Add(Scale(forward, ahead), Scale(left, side)) };
        look.Z = gone.Z + push * steep;

        const CameraPose pose{ .Eye = Subtract(subject, look), .Yaw = shot.Yaw + std::atan2(side, ahead), .Pitch = std::atan2(look.Z, std::hypot(ahead, side)),
            .FovDegrees = shot.FovDegrees };
        return pose;
    }

    auto BakeMover(const ShotSubject& subject, const Vec3& eye, const MoverStage& stage) -> MoverFile
    {
        const std::string_view kind{ MoverKindName(subject.Kind) };
        if (subject.Kind == MoverKind::Object)
        {
            const auto prop{ std::ranges::find(stage.Scene.Props, subject.Name, &Prop::Name) };
            if (prop != stage.Scene.Props.end())
            {
                return WarnOfTwo(BakeObject(*prop, eye, stage), kind, subject.Name, std::ranges::count(stage.Scene.Props, subject.Name, &Prop::Name));
            }
        }
        else if (const auto actor{ std::ranges::find(stage.Scene.Actors, subject.Name, &Actor::Name) }; actor != stage.Scene.Actors.end())
        {
            return WarnOfTwo(BakeActor(subject, *actor, stage), kind, subject.Name, std::ranges::count(stage.Scene.Actors, subject.Name, &Actor::Name));
        }

        return Fail(std::format("the {} {} is not in the scene of the Animator", kind, subject.Name));
    }
}