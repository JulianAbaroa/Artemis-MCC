module Animation.Player.System;

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::TwistLink;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::ClipTrack;
    using Animation::Clip::Type::TrackCurve;
    using Animation::Player::Type::BodyPart;
    using Animation::Player::Type::ClipBinding;
    using Animation::Player::Type::NodePose;

    using Common::Math::System::Add;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Normalize;
    using Common::Math::System::RotationOfQuaternion;
    using Common::Math::System::Scale;
    using Common::Math::System::Slerp;
    using Common::Math::System::Subtract;
    using Common::Math::System::Turn;
    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Skeleton::Type::k_NoNode;
    using Animation::Skeleton::Type::k_NoTurn;

    // The share of the twist of a hand that the twist nodes of its forearm take.
    constexpr double k_TwistShare{ 0.5 };
    constexpr double k_MinNorm{ 1e-9 };

    // The two values around a time and how far it is from the first to the second.
    struct Segment
    {
        std::size_t From{};
        std::size_t To{};
        double Fraction{};

        // Seconds from one to the other.
        double Length{};
    };

    // return: The time of a value of a track.
    template <std::size_t N>
    auto TimeOf(const AnimationClip& clip, const ClipTrack<N>& track, std::size_t index) -> double
    {
        return track.IsSampled ? static_cast<double>(index) / clip.Fps : track.Times[index];
    }

    template <std::size_t N>
    auto FindSegment(const AnimationClip& clip, const ClipTrack<N>& track, double time) -> Segment
    {
        const std::size_t count{ track.Values.size() };
        const std::size_t last{ count - 1 };
        const double first{ TimeOf(clip, track, 0) };
        const double end{ TimeOf(clip, track, last) };
        if (count == 1 || (!clip.IsLooping && time <= first)) return Segment{};
        if (!clip.IsLooping && time >= end) return Segment{ .From = last, .To = last };

        // Past the last value, or before the first one, a loop goes from the last to the first.
        if (time < first || time >= end)
        {
            const double length{ clip.Duration - end + first };
            const double done{ time >= end ? time - end : time + clip.Duration - end };
            return Segment{ .From = last, .To = 0, .Fraction = length > 0.0 ? done / length : 0.0, .Length = length };
        }

        const std::size_t next{ track.IsSampled ? std::clamp<std::size_t>(static_cast<std::size_t>(time * clip.Fps) + 1, 1, last)
            : static_cast<std::size_t>(std::ranges::upper_bound(track.Times, time) - track.Times.begin()) };
        const double from{ TimeOf(clip, track, next - 1) };
        const double length{ TimeOf(clip, track, next) - from };
        return Segment{ .From = next - 1, .To = next, .Fraction = std::clamp((time - from) / length, 0.0, 1.0), .Length = length };
    }

    // return: The value with the sign of its quaternion on the side of another, so a blend by components takes the shorter arc. An offset is left as it is.
    template <std::size_t N>
    auto OnTheSideOf(const std::array<double, N>& reference, std::array<double, N> value) -> std::array<double, N>
    {
        if constexpr (N == 4)
        {
            if (std::inner_product(value.begin(), value.end(), reference.begin(), 0.0) < 0.0)
            {
                for (double& component : value) component = -component;
            }
        }
        return value;
    }

    // Goes through the values of the segment with the slope of their neighbours (Hermite with Catmull-Rom tangents for keys at any distance).
    template <std::size_t N>
    auto BlendCubic(const AnimationClip& clip, const ClipTrack<N>& track, const Segment& segment) -> std::array<double, N>
    {
        const std::size_t count{ track.Values.size() };
        const auto gap = [&](std::size_t from, std::size_t to) -> double
        {
            const double seconds{ TimeOf(clip, track, to) - TimeOf(clip, track, from) };
            return seconds > 0.0 ? seconds : seconds + clip.Duration;
        };

        const std::array<double, N> from{ track.Values[segment.From] };
        const std::array<double, N> to{ OnTheSideOf(from, track.Values[segment.To]) };
        const bool hasBefore{ clip.IsLooping || segment.From > 0 };
        const bool hasAfter{ clip.IsLooping || segment.To + 1 < count };
        const std::size_t before{ (segment.From + count - 1) % count };
        const std::size_t after{ (segment.To + 1) % count };
        const std::array<double, N> earlier{ hasBefore ? OnTheSideOf(from, track.Values[before]) : from };
        const std::array<double, N> later{ hasAfter ? OnTheSideOf(to, track.Values[after]) : to };
        const double span{ segment.Length };
        const double spanFrom{ span + (hasBefore ? gap(before, segment.From) : 0.0) };
        const double spanTo{ span + (hasAfter ? gap(segment.To, after) : 0.0) };

        const double t{ segment.Fraction };
        const double t2{ t * t };
        const double t3{ t2 * t };
        std::array<double, N> blended{};
        for (std::size_t index{ 0 }; index < N; ++index)
        {
            const double slopeFrom{ (to[index] - earlier[index]) / spanFrom * span };
            const double slopeTo{ (later[index] - from[index]) / spanTo * span };
            blended[index] = (((2.0 * t3) - (3.0 * t2) + 1.0) * from[index]) + ((t3 - (2.0 * t2) + t) * slopeFrom) + (((3.0 * t2) - (2.0 * t3)) * to[index]) +
                ((t3 - t2) * slopeTo);
        }

        if constexpr (N == 4)
        {
            const double norm{ std::sqrt(std::inner_product(blended.begin(), blended.end(), blended.begin(), 0.0)) };
            if (norm < k_MinNorm) return from;
            for (double& component : blended) component /= norm;
        }
        return blended;
    }

    // param track: With at least one value.
    template <std::size_t N>
    auto SampleTrack(const AnimationClip& clip, const ClipTrack<N>& track, double time) -> std::array<double, N>
    {
        const Segment segment{ FindSegment(clip, track, time) };
        const std::array<double, N>& from{ track.Values[segment.From] };
        if (segment.From == segment.To || segment.Fraction <= 0.0) return from;
        if (track.Curve == TrackCurve::Cubic) return BlendCubic(clip, track, segment);

        const double t{ segment.Fraction };
        const double fraction{ track.Curve == TrackCurve::Smooth ? t * t * (3.0 - (2.0 * t)) : t };
        const std::array<double, N>& to{ track.Values[segment.To] };
        if constexpr (N == 4) return Slerp(from, to, fraction);
        else
        {
            std::array<double, N> blended{};
            for (std::size_t index{ 0 }; index < N; ++index) blended[index] = std::lerp(from[index], to[index], fraction);
            return blended;
        }
    }

    auto PositionOf(const BoneMatrix& matrix) -> Vec3
    {
        return Vec3{ matrix.Translation[0], matrix.Translation[1], matrix.Translation[2] };
    }

    // return: The vector turned by a rotation given by its three basis vectors one after the other.
    auto Apply(const std::array<float, 9>& rotation, const Vec3& v) -> Vec3
    {
        return Vec3{ (rotation[0] * v.X) + (rotation[3] * v.Y) + (rotation[6] * v.Z), (rotation[1] * v.X) + (rotation[4] * v.Y) + (rotation[7] * v.Z),
            (rotation[2] * v.X) + (rotation[5] * v.Y) + (rotation[8] * v.Z) };
    }

    // return: b taken through a.
    auto Apply(const std::array<float, 9>& a, const std::array<float, 9>& b) -> std::array<float, 9>
    {
        std::array<float, 9> product{};
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            const Vec3 turned{ Apply(a, Vec3{ b[axis * 3], b[(axis * 3) + 1], b[(axis * 3) + 2] }) };
            product[axis * 3] = turned.X;
            product[(axis * 3) + 1] = turned.Y;
            product[(axis * 3) + 2] = turned.Z;
        }
        return product;
    }

    // return: The part of a turn about an axis.
    auto TwistAbout(const std::array<double, 4>& turn, const Vec3& axis) -> std::array<double, 4>
    {
        const double along{ (turn[0] * axis.X) + (turn[1] * axis.Y) + (turn[2] * axis.Z) };
        const double norm{ std::sqrt((along * along) + (turn[3] * turn[3])) };
        if (norm < k_MinNorm) return k_NoTurn;
        return { axis.X * along / norm, axis.Y * along / norm, axis.Z * along / norm, turn[3] / norm };
    }
}

namespace Animation::Player::System
{
    auto BindClip(const AnimationClip& clip, const Rig& rig) -> ClipBinding
    {
        ClipBinding binding{};
        for (const BoneTrack& bone : clip.Bones)
        {
            binding.Nodes.push_back(FindNode(rig, bone.Node));
            if (binding.Nodes.back() == k_NoNode) binding.Missing.push_back(bone.Node);
        }
        return binding;
    }

    auto ClipTime(const AnimationClip& clip, double seconds, double speed) -> double
    {
        const double time{ seconds * speed };
        if (!std::isfinite(time) || clip.Duration <= 0.0) return 0.0;
        if (!clip.IsLooping) return std::clamp(speed < 0.0 ? clip.Duration + time : time, 0.0, clip.Duration);

        const double inside{ time - (std::floor(time / clip.Duration) * clip.Duration) };
        return inside >= 0.0 && inside < clip.Duration ? inside : 0.0;
    }

    auto MakeRestPose(const Rig& rig) -> NodePose
    {
        return NodePose{ .Turns = std::vector<std::array<double, 4>>(rig.Names.size(), k_NoTurn) };
    }

    auto SampleClip(const AnimationClip& clip, const ClipBinding& binding, const Rig& rig, double time) -> NodePose
    {
        NodePose pose{ MakeRestPose(rig) };
        for (std::size_t bone{ 0 }; bone < (std::min)(clip.Bones.size(), binding.Nodes.size()); ++bone)
        {
            const std::int16_t node{ binding.Nodes[bone] };
            const ClipTrack<4>& turns{ clip.Bones[bone].Turns };
            if (node < 0 || static_cast<std::size_t>(node) >= pose.Turns.size() || turns.Values.empty()) continue;
            pose.Turns[static_cast<std::size_t>(node)] = SampleTrack(clip, turns, time);
        }

        if (!clip.Hips.Values.empty())
        {
            const std::array<double, 3> offset{ SampleTrack(clip, clip.Hips, time) };
            pose.HipsOffset = Vec3{ static_cast<float>(offset[0]), static_cast<float>(offset[1]), static_cast<float>(offset[2]) };
        }
        return pose;
    }

    auto MakeMask(const Rig& rig, BodyPart part) -> std::vector<float>
    {
        std::vector<float> mask(rig.Names.size(), part == BodyPart::Whole ? 1.0f : 0.0f);
        const std::int16_t spine{ FindSlot(rig, "spine") };
        if (part == BodyPart::Whole || spine == k_NoNode) return mask;

        for (const std::int16_t node : rig.Order)
        {
            const std::int16_t parent{ rig.Parents[static_cast<std::size_t>(node)] };
            if (node == spine || (parent != k_NoNode && mask[static_cast<std::size_t>(parent)] > 0.0f)) mask[static_cast<std::size_t>(node)] = 1.0f;
        }
        return mask;
    }

    auto BlendPoses(const Rig& rig, const NodePose& a, const NodePose& b, float weight, std::span<const float> mask) -> NodePose
    {
        NodePose pose{ a };
        if (a.Turns.size() != b.Turns.size() || (!mask.empty() && mask.size() != a.Turns.size())) return pose;

        const auto shareOf = [&](std::size_t node) -> float { return std::clamp(mask.empty() ? weight : weight * mask[node], 0.0f, 1.0f); };
        for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node)
        {
            const float share{ shareOf(node) };
            if (share >= 1.0f) pose.Turns[node] = b.Turns[node];
            else if (share > 0.0f) pose.Turns[node] = Slerp(a.Turns[node], b.Turns[node], share);
        }

        const std::int16_t hips{ FindSlot(rig, "hips") };
        const float share{ hips != k_NoNode && static_cast<std::size_t>(hips) < pose.Turns.size() ? shareOf(static_cast<std::size_t>(hips)) : 0.0f };
        pose.HipsOffset = share >= 1.0f ? b.HipsOffset : Add(a.HipsOffset, Scale(Subtract(b.HipsOffset, a.HipsOffset), share));
        return pose;
    }

    auto ComposePose(const Rig& rig, const NodePose& pose, const BoneMatrix& root, std::span<BoneMatrix> nodes) -> bool
    {
        const std::size_t count{ rig.Names.size() };
        if (!rig.IsValid || pose.Turns.size() != count || nodes.size() != count) return false;

        std::vector<std::array<double, 4>> locals{ pose.Turns };
        for (const TwistLink& link : rig.Twists)
        {
            const auto source{ static_cast<std::size_t>(link.Source) };
            const auto limb{ static_cast<std::size_t>(rig.Parents[source]) };
            const Vec3 axis{ Normalize(Subtract(PositionOf(rig.Rest[source]), PositionOf(rig.Rest[limb]))) };
            std::array<double, 4>& turn{ locals[static_cast<std::size_t>(link.Node)] };
            turn = MultiplyQuaternions(turn, Slerp(k_NoTurn, TwistAbout(pose.Turns[source], axis), k_TwistShare));
        }

        // What takes each node from its rest to the pose, both in model space: a turn about the origin and then a move. At rest it is nothing, exactly.
        std::vector<std::array<double, 4>> turns(count, k_NoTurn);
        std::vector<Vec3> moves(count);
        const std::int16_t hips{ FindSlot(rig, "hips") };
        for (const std::int16_t index : rig.Order)
        {
            const auto node{ static_cast<std::size_t>(index) };
            const std::int16_t parent{ rig.Parents[node] };
            const Vec3 rest{ PositionOf(rig.Rest[node]) };
            Vec3 position{ rest };
            turns[node] = locals[node];
            if (parent != k_NoNode)
            {
                const auto above{ static_cast<std::size_t>(parent) };
                position = Add(Turn(turns[above], rest), moves[above]);
                turns[node] = MultiplyQuaternions(turns[above], locals[node]);
            }
            if (index == hips) position = Add(position, pose.HipsOffset);
            moves[node] = Subtract(position, Turn(turns[node], rest));

            BoneMatrix& out{ nodes[node] };
            const Vec3 placed{ Add(Scale(Apply(root.Rotation, position), root.Scale), PositionOf(root)) };
            out.Scale = root.Scale * rig.Rest[node].Scale;
            out.Rotation = Apply(root.Rotation, Apply(RotationOfQuaternion(turns[node]), rig.Rest[node].Rotation));
            out.Translation = { placed.X, placed.Y, placed.Z };
        }
        return true;
    }
}