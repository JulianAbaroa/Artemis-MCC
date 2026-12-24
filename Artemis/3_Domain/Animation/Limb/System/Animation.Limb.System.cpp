module Animation.Limb.System;

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Limb.Type;
import std;

namespace
{
    using Common::Math::Type::TwoBones;
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Player::Type::NodePose;
    using Animation::Limb::Type::LimbFrame;
    using Animation::Limb::Type::ModelPose;

    using Common::Math::System::Add;
    using Common::Math::System::Distance;
    using Common::Math::System::Dot;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::Length;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Normalize;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::QuaternionBetween;
    using Common::Math::System::Scale;
    using Common::Math::System::SolveTwoBones;
    using Common::Math::System::Subtract;
    using Common::Math::System::Turn;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Player::System::ComposePose;
    using Animation::Skeleton::Type::k_NoNode;

    // Shorter than this a direction means nothing.
    constexpr float k_ShortestSide{ 1e-5f };

    // A limb is never quite straight, so its elbow or knee has a side to bend to.
    constexpr float k_MaxStretch{ 0.9999f };

    // return: The part of a vector across an axis of length 1.
    auto Across(const Vec3& v, const Vec3& axis) -> Vec3
    {
        return Subtract(v, Scale(axis, Dot(v, axis)));
    }

    // Moves the middle and the end of a limb, turning its bones the least.
    auto MoveJoints(LimbFrame& limb, const Vec3& middle, const Vec3& end) -> void
    {
        const auto& [root, oldMiddle, oldEnd]{ limb.Places };
        limb.Turns[0] = MultiplyQuaternions(QuaternionBetween(Normalize(Subtract(oldMiddle, root)), Normalize(Subtract(middle, root))), limb.Turns[0]);
        limb.Turns[1] = MultiplyQuaternions(QuaternionBetween(Normalize(Subtract(oldEnd, oldMiddle)), Normalize(Subtract(end, middle))), limb.Turns[1]);
        limb.Places = { root, middle, end };
    }
}

namespace Animation::Limb::System
{
    auto FindLimb(const Rig& rig, const std::array<std::string_view, 3>& slots) -> std::optional<std::array<std::size_t, 3>>
    {
        std::array<std::size_t, 3> limb{};
        for (std::size_t joint{ 0 }; joint < slots.size(); ++joint)
        {
            const std::int16_t node{ FindSlot(rig, slots[joint]) };
            if (node == k_NoNode) return std::nullopt;

            limb[joint] = static_cast<std::size_t>(node);
            if (joint > 0 && rig.Parents[limb[joint]] != static_cast<std::int16_t>(limb[joint - 1])) return std::nullopt;
        }
        return limb;
    }

    auto MeasurePose(const Rig& rig, const NodePose& pose) -> ModelPose
    {
        const BoneMatrix origin{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f } };
        std::vector<BoneMatrix> nodes(rig.Names.size());
        if (!ComposePose(rig, pose, origin, nodes)) return {};

        ModelPose measured{ .Turns = pose.Turns, .Places = std::vector<Vec3>(nodes.size()) };
        for (const std::int16_t index : rig.Order)
        {
            const auto node{ static_cast<std::size_t>(index) };
            const std::int16_t parent{ rig.Parents[node] };
            if (parent != k_NoNode) measured.Turns[node] = MultiplyQuaternions(measured.Turns[static_cast<std::size_t>(parent)], pose.Turns[node]);
            const std::array<float, 3>& place{ nodes[node].Translation };
            measured.Places[node] = Vec3{ place[0], place[1], place[2] };
        }
        return measured;
    }

    auto LimbOf(const Rig& rig, const ModelPose& pose, const std::array<std::size_t, 3>& limb) -> LimbFrame
    {
        LimbFrame frame{ .Above = { 0.0, 0.0, 0.0, 1.0 } };
        const std::int16_t above{ rig.Parents[limb[0]] };
        if (above != k_NoNode) frame.Above = pose.Turns[static_cast<std::size_t>(above)];
        for (std::size_t joint{ 0 }; joint < limb.size(); ++joint)
        {
            frame.Places[joint] = pose.Places[limb[joint]];
            frame.Turns[joint] = pose.Turns[limb[joint]];
        }
        return frame;
    }

    auto ReachLimb(LimbFrame& limb, const Vec3& target, const Vec3& front) -> void
    {
        const auto& [root, middle, end]{ limb.Places };
        const Vec3 before{ Normalize(Subtract(end, root)) };
        const Vec3 way{ Normalize(Subtract(target, root), before) };

        // The side of the elbow or the knee goes with the limb.
        Vec3 side{ Across(Subtract(middle, root), before) };
        if (Length(side) < k_ShortestSide) side = Turn(limb.Turns[0], front);
        const TwoBones bones{ SolveTwoBones(root, target, Across(Turn(QuaternionBetween(before, way), side), way), Distance(root, middle), Distance(middle, end),
            k_MaxStretch) };
        MoveJoints(limb, bones.Middle, bones.End);
    }

    auto SwingLimb(LimbFrame& limb, double radians) -> void
    {
        const auto& [root, middle, end]{ limb.Places };
        const std::array<double, 4> turn{ QuaternionAbout(Subtract(end, root), radians) };
        limb.Turns[0] = MultiplyQuaternions(turn, limb.Turns[0]);
        limb.Turns[1] = MultiplyQuaternions(turn, limb.Turns[1]);
        limb.Places[1] = Add(root, Turn(turn, Subtract(middle, root)));
    }

    auto LocalTurnsOf(const LimbFrame& limb, const std::array<double, 4>& end) -> std::array<std::array<double, 4>, 3>
    {
        return { MultiplyQuaternions(InverseQuaternion(limb.Above), limb.Turns[0]), MultiplyQuaternions(InverseQuaternion(limb.Turns[0]), limb.Turns[1]),
            MultiplyQuaternions(InverseQuaternion(limb.Turns[1]), end) };
    }
}