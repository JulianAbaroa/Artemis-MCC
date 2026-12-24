module Animation.Edit.System;
import :Limbs;

import Common.Math.Type;
import Animation.Skeleton.Type;
import Animation.Player.Type;
import Animation.Limb.Type;
import Animation.Limb.System;
import Animation.Edit.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Animation::Skeleton::Type::Rig;
    using Animation::Player::Type::NodePose;
    using Animation::Limb::Type::LimbFrame;
    using Animation::Limb::Type::ModelPose;
    using Animation::Edit::Type::BodySide;
    using Animation::Edit::Type::LimbKind;

    using Animation::Limb::System::FindLimb;
    using Animation::Limb::System::LimbOf;
    using Animation::Limb::System::LocalTurnsOf;
    using Animation::Limb::System::MeasurePose;
    using Animation::Limb::System::ReachLimb;
    using Animation::Limb::System::SwingLimb;
    using Animation::Limb::Type::k_ElbowSide;
    using Animation::Limb::Type::k_KneeSide;
    using Animation::Edit::Type::k_DegreesPerRadian;

    auto NodesOf(const Rig& rig, BodySide side, LimbKind kind) -> std::optional<std::array<std::size_t, 3>>
    {
        const bool isLeft{ side == BodySide::Left };
        if (kind == LimbKind::Arm)
        {
            return isLeft ? FindLimb(rig, { "left_upper_arm", "left_lower_arm", "left_hand" }) : FindLimb(rig, { "right_upper_arm", "right_lower_arm", "right_hand" });
        }
        return isLeft ? FindLimb(rig, { "left_upper_leg", "left_lower_leg", "left_foot" }) : FindLimb(rig, { "right_upper_leg", "right_lower_leg", "right_foot" });
    }

    // Changes a limb in the space of the model and writes its turns back, the hand or the foot turned as it was.
    auto ChangeLimb(const Rig& rig, NodePose& pose, BodySide side, LimbKind kind, const std::function<void(LimbFrame&)>& change) -> void
    {
        const std::optional<std::array<std::size_t, 3>> nodes{ NodesOf(rig, side, kind) };
        const ModelPose measured{ MeasurePose(rig, pose) };
        if (!nodes || measured.Places.empty()) return;

        LimbFrame limb{ LimbOf(rig, measured, *nodes) };
        const std::array<double, 4> end{ limb.Turns[2] };
        change(limb);
        const std::array<std::array<double, 4>, 3> turns{ LocalTurnsOf(limb, end) };
        for (std::size_t joint{ 0 }; joint < turns.size(); ++joint) pose.Turns[(*nodes)[joint]] = turns[joint];
    }
}

namespace Animation::Edit::System
{
    auto HasLimb(const Rig& rig, BodySide side, LimbKind kind) -> bool
    {
        return rig.IsValid && NodesOf(rig, side, kind).has_value();
    }

    auto EndOfLimb(const Rig& rig, const NodePose& pose, BodySide side, LimbKind kind) -> Vec3
    {
        const std::optional<std::array<std::size_t, 3>> nodes{ NodesOf(rig, side, kind) };
        const ModelPose measured{ MeasurePose(rig, pose) };
        return nodes && !measured.Places.empty() ? measured.Places[(*nodes)[2]] : Vec3{};
    }

    auto MoveLimb(const Rig& rig, NodePose& pose, BodySide side, LimbKind kind, const Vec3& target) -> void
    {
        ChangeLimb(rig, pose, side, kind, [&](LimbFrame& limb) { ReachLimb(limb, target, kind == LimbKind::Arm ? k_ElbowSide : k_KneeSide); });
    }

    auto SwingElbow(const Rig& rig, NodePose& pose, BodySide side, LimbKind kind, float degrees) -> void
    {
        // The line goes down, so an elbow behind it goes to the left with a turn that takes a knee ahead of it to the right.
        const double sign{ (side == BodySide::Left) == (kind == LimbKind::Arm) ? 1.0 : -1.0 };
        ChangeLimb(rig, pose, side, kind, [&](LimbFrame& limb) { SwingLimb(limb, sign * degrees / k_DegreesPerRadian); });
    }
}