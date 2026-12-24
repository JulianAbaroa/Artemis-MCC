module Animation.Feet.System;

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Feet.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Player::Type::ClipBinding;
    using Animation::Player::Type::NodePose;
    using Animation::Feet::Type::PlantOptions;
    using Animation::Feet::Type::PlantResult;

    using Common::Math::System::Add;
    using Common::Math::System::Distance;
    using Common::Math::System::Dot;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::Length;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Normalize;
    using Common::Math::System::QuaternionBetween;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
    using Common::Math::System::Turn;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::SampleClip;
    using Animation::Skeleton::Type::k_NoNode;
    using Animation::Skeleton::Type::k_NoTurn;

    // Shorter than this a direction means nothing.
    constexpr float k_Tiny{ 1e-5f };

    // A leg is never quite straight, so its knee has a side to bend to.
    constexpr float k_MaxStretch{ 0.9999f };

    // World units between the ends of a loop that stays in its place, at most.
    constexpr double k_MaxSeam{ 0.05 };

    // The three joints of a leg and their tracks in the clip.
    struct Leg
    {
        std::array<std::size_t, 3> Nodes{};
        std::array<std::size_t, 3> Tracks{};

        // The toes of a model without them are its ankle.
        std::size_t Toes{};
    };

    // Where a leg is in a frame, in the space of the model: its joints, their turns from the rest and the turn of the node over it.
    struct LegFrame
    {
        std::array<Vec3, 3> Places{};
        std::array<std::array<double, 4>, 3> Turns{};
        std::array<double, 4> Above{};

        // The height of the ankle with the foot on the floor, turned as it is: on its heel, or on its toes when they point down.
        float Floor{};
    };

    // Frames in a row with the foot in one place, seen from above. In a loop the first can be near the end and the last past it.
    struct Stand
    {
        std::size_t First{};
        std::size_t Count{};
        Vec3 Place{};
    };

    // return: True when the end of a loop goes on in its beginning. The hips of a walk that travels end far from where they started: its ends are not joined.
    auto IsClosed(const AnimationClip& clip) -> bool
    {
        if (!clip.IsLooping || clip.Hips.Values.empty()) return clip.IsLooping;
        const std::array<double, 3>& first{ clip.Hips.Values.front() };
        const std::array<double, 3>& last{ clip.Hips.Values.back() };
        return std::hypot(last[0] - first[0], last[1] - first[1]) < k_MaxSeam;
    }

    auto FindLeg(const AnimationClip& clip, const Rig& rig, std::string_view side) -> std::optional<Leg>
    {
        Leg leg{};
        constexpr std::array<std::string_view, 3> k_Parts{ "upper_leg", "lower_leg", "foot" };
        for (std::size_t joint{ 0 }; joint < k_Parts.size(); ++joint)
        {
            const std::int16_t node{ FindSlot(rig, std::format("{}_{}", side, k_Parts[joint])) };
            if (node == k_NoNode) return std::nullopt;
            leg.Nodes[joint] = static_cast<std::size_t>(node);
            const auto track{ std::ranges::find(clip.Bones, rig.Names[leg.Nodes[joint]], &BoneTrack::Node) };
            if (track == clip.Bones.end() || (joint > 0 && rig.Parents[leg.Nodes[joint]] != static_cast<std::int16_t>(leg.Nodes[joint - 1]))) return std::nullopt;
            leg.Tracks[joint] = static_cast<std::size_t>(track - clip.Bones.begin());
        }
        const std::int16_t toes{ FindSlot(rig, std::format("{}_toes", side)) };
        leg.Toes = toes != k_NoNode ? static_cast<std::size_t>(toes) : leg.Nodes[2];
        return leg;
    }

    // return: The leg in every frame of the clip.
    auto FollowLeg(const AnimationClip& clip, const Rig& rig, const Leg& leg, std::size_t frames) -> std::vector<LegFrame>
    {
        const ClipBinding binding{ BindClip(clip, rig) };
        const BoneMatrix origin{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f } };
        std::vector<BoneMatrix> nodes(rig.Names.size());
        std::vector<std::array<double, 4>> turns(rig.Names.size(), k_NoTurn);
        std::vector<LegFrame> path(frames);
        for (std::size_t frame{ 0 }; frame < frames; ++frame)
        {
            const NodePose pose{ SampleClip(clip, binding, rig, static_cast<double>(frame) / clip.Fps) };
            if (!ComposePose(rig, pose, origin, nodes)) return {};
            for (const std::int16_t index : rig.Order)
            {
                const auto node{ static_cast<std::size_t>(index) };
                const std::int16_t parent{ rig.Parents[node] };
                turns[node] = parent == k_NoNode ? pose.Turns[node] : MultiplyQuaternions(turns[static_cast<std::size_t>(parent)], pose.Turns[node]);
            }

            const std::int16_t above{ rig.Parents[leg.Nodes[0]] };
            path[frame].Above = above == k_NoNode ? k_NoTurn : turns[static_cast<std::size_t>(above)];
            for (std::size_t joint{ 0 }; joint < leg.Nodes.size(); ++joint)
            {
                const std::array<float, 3>& place{ nodes[leg.Nodes[joint]].Translation };
                path[frame].Places[joint] = Vec3{ place[0], place[1], place[2] };
                path[frame].Turns[joint] = turns[leg.Nodes[joint]];
            }
            const float drop{ path[frame].Places[2].Z - nodes[leg.Toes].Translation[2] };
            path[frame].Floor = (std::max)(rig.Rest[leg.Nodes[2]].Translation[2], rig.Rest[leg.Toes].Translation[2] + drop);
        }
        return path;
    }

    auto FindStands(const AnimationClip& clip, const std::vector<LegFrame>& path, const PlantOptions& options) -> std::vector<Stand>
    {
        const bool isClosed{ IsClosed(clip) };
        const std::size_t frames{ path.size() };
        const auto placeOf = [&](std::size_t frame) -> Vec3 { return path[frame].Places[2]; };
        const auto stands = [&](std::size_t frame) -> bool
        {
            const std::size_t before{ frame > 0 ? frame - 1 : (isClosed ? frames - 1 : 0) };
            const std::size_t after{ frame + 1 < frames ? frame + 1 : (isClosed ? 0 : frame) };
            const Vec3 moved{ Subtract(placeOf(after), placeOf(before)) };
            const double seconds{ (after == frame || before == frame ? 1.0 : 2.0) / clip.Fps };
            return placeOf(frame).Z - path[frame].Floor <= options.MaxLift && std::hypot(moved.X, moved.Y) / seconds <= options.MaxSpeed;
        };

        std::vector<bool> isStanding(frames);
        for (std::size_t frame{ 0 }; frame < frames; ++frame) isStanding[frame] = stands(frame);

        // A loop is read from a frame where the foot is in the air, so no stand is cut in two.
        const auto lifted{ std::ranges::find(isStanding, false) };
        const std::size_t start{ isClosed && lifted != isStanding.end() ? static_cast<std::size_t>(lifted - isStanding.begin()) : 0 };
        const auto shortest{ static_cast<std::size_t>((std::max)(std::ceil(options.MinStand * clip.Fps), 1.0)) };
        std::vector<Stand> found{};
        Stand stand{};
        for (std::size_t step{ 0 }; step <= frames; ++step)
        {
            const std::size_t frame{ (start + step) % frames };
            if (step < frames && isStanding[frame])
            {
                if (stand.Count == 0) stand = Stand{ .First = start + step };
                ++stand.Count;
                stand.Place = Add(stand.Place, placeOf(frame));
                continue;
            }
            if (stand.Count >= shortest)
            {
                stand.Place = Scale(stand.Place, 1.0f / static_cast<float>(stand.Count));
                found.push_back(stand);
            }
            stand = Stand{};
        }
        return found;
    }

    // return: How much a frame is held by a stand: 1 inside, going down to 0 in the frames next to it.
    auto ShareOf(const AnimationClip& clip, const Stand& stand, std::size_t frame, std::size_t frames, double ease) -> float
    {
        const auto first{ static_cast<double>(stand.First) };
        const double last{ first + static_cast<double>(stand.Count) - 1.0 };
        double away{ std::numeric_limits<double>::infinity() };
        for (const double turn : { 0.0, 1.0, -1.0 })
        {
            if (turn != 0.0 && !IsClosed(clip)) continue;
            const double at{ static_cast<double>(frame) + (turn * static_cast<double>(frames)) };
            away = (std::min)(away, (std::max)({ first - at, at - last, 0.0 }));
        }

        const double share{ std::clamp(1.0 - (away / ((ease * clip.Fps) + 1.0)), 0.0, 1.0) };
        return static_cast<float>(share * share * (3.0 - (2.0 * share)));
    }

    // Bends a leg so its ankle gets to a place, or as near as the leg reaches.
    auto Reach(LegFrame& leg, const Vec3& target) -> void
    {
        const auto& [hip, knee, ankle]{ leg.Places };
        const float upper{ Distance(hip, knee) };
        const float lower{ Distance(knee, ankle) };
        const Vec3 before{ Normalize(Subtract(ankle, hip)) };
        const Vec3 way{ Normalize(Subtract(target, hip), before) };
        const float reach{ std::clamp(Distance(hip, target), std::abs(upper - lower) + k_Tiny, (upper + lower) * k_MaxStretch) };

        // The side of the knee goes with the leg. A straight leg bends to its front.
        const auto across = [](const Vec3& v, const Vec3& axis) -> Vec3 { return Subtract(v, Scale(axis, Dot(v, axis))); };
        Vec3 side{ across(Subtract(knee, hip), before) };
        if (Length(side) < k_Tiny) side = Turn(leg.Turns[0], Vec3{ 1.0f, 0.0f, 0.0f });
        side = Normalize(across(Turn(QuaternionBetween(before, way), side), way));

        const float along{ ((upper * upper) - (lower * lower) + (reach * reach)) / (2.0f * reach) };
        const float out{ std::sqrt((std::max)((upper * upper) - (along * along), 0.0f)) };
        const Vec3 newKnee{ Add(hip, Add(Scale(way, along), Scale(side, out))) };
        const Vec3 newAnkle{ Add(hip, Scale(way, reach)) };
        leg.Turns[0] = MultiplyQuaternions(QuaternionBetween(Normalize(Subtract(knee, hip)), Normalize(Subtract(newKnee, hip))), leg.Turns[0]);
        leg.Turns[1] = MultiplyQuaternions(QuaternionBetween(Normalize(Subtract(ankle, knee)), Normalize(Subtract(newAnkle, newKnee))), leg.Turns[1]);
        leg.Places = { hip, newKnee, newAnkle };
    }
}

namespace Animation::Feet::System
{
    auto PlantFeet(const AnimationClip& clip, const Rig& rig, const PlantOptions& options) -> PlantResult
    {
        const std::optional<Leg> left{ FindLeg(clip, rig, "left") };
        const std::optional<Leg> right{ FindLeg(clip, rig, "right") };
        if (!rig.IsValid || !left || !right) return PlantResult{ .Problem = "the clip does not move both legs of the model" };

        const std::size_t frames{ clip.Bones[left->Tracks[0]].Turns.Values.size() };
        const auto isWhole = [&](std::size_t track) -> bool { return clip.Bones[track].Turns.IsSampled && clip.Bones[track].Turns.Values.size() == frames; };
        if (frames == 0 || clip.Fps <= 0.0 || !std::ranges::all_of(left->Tracks, isWhole) || !std::ranges::all_of(right->Tracks, isWhole))
        {
            return PlantResult{ .Problem = "only a sampled clip, as the imported ones are, can have its feet planted" };
        }

        PlantResult result{ .Clip = clip };
        for (const Leg& leg : { *left, *right })
        {
            std::vector<LegFrame> path{ FollowLeg(clip, rig, leg, frames) };
            if (path.empty()) return PlantResult{ .Problem = "the clip cannot be posed on the model" };

            const std::vector<Stand> stands{ FindStands(clip, path, options) };
            result.Stands += stands.size();
            for (std::size_t frame{ 0 }; frame < frames; ++frame)
            {
                const Vec3 ankle{ path[frame].Places[2] };
                const float floor{ path[frame].Floor };
                Vec3 target{ ankle };
                float most{ 0.0f };
                for (const Stand& stand : stands)
                {
                    const float share{ ShareOf(clip, stand, frame, frames, options.Ease) };
                    if (share <= most) continue;
                    most = share;
                    target = Add(ankle, Scale(Subtract(Vec3{ stand.Place.X, stand.Place.Y, floor }, ankle), share));
                }
                if (target.Z < floor)
                {
                    target.Z = floor;
                    if (ankle.Z < floor - k_Tiny) ++result.Lifted;
                }
                if (Distance(target, ankle) < k_Tiny) continue;

                const std::array<double, 4> foot{ path[frame].Turns[2] };
                Reach(path[frame], target);
                std::vector<BoneTrack>& bones{ result.Clip->Bones };
                bones[leg.Tracks[0]].Turns.Values[frame] = MultiplyQuaternions(InverseQuaternion(path[frame].Above), path[frame].Turns[0]);
                bones[leg.Tracks[1]].Turns.Values[frame] = MultiplyQuaternions(InverseQuaternion(path[frame].Turns[0]), path[frame].Turns[1]);
                bones[leg.Tracks[2]].Turns.Values[frame] = MultiplyQuaternions(InverseQuaternion(path[frame].Turns[1]), foot);
            }
        }
        return result;
    }
}