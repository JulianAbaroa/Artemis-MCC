export module Animation.Limb.System;

import Common.Math.Type;
import Animation.Skeleton.Type;
import Animation.Player.Type;
import Animation.Limb.Type;
import std;

export namespace Animation::Limb::System
{
    // The two bone inverse kinematics of the arms and the legs, for the feet of an imported clip and for the editor of poses.

    // return: The nodes of a limb by their humanoid slots, or nothing when one is not there or does not hang from the one before.
    auto FindLimb(const Animation::Skeleton::Type::Rig& rig, const std::array<std::string_view, 3>& slots) -> std::optional<std::array<std::size_t, 3>>;

    // return: Every node of a pose in the space of the model.
    auto MeasurePose(const Animation::Skeleton::Type::Rig& rig, const Animation::Player::Type::NodePose& pose) -> Animation::Limb::Type::ModelPose;

    // return: A limb of a pose given by MeasurePose, not empty.
    auto LimbOf(const Animation::Skeleton::Type::Rig& rig, const Animation::Limb::Type::ModelPose& pose, const std::array<std::size_t, 3>& limb)
        -> Animation::Limb::Type::LimbFrame;

    // Bends a limb so its end gets to a place, or as near as it reaches. The bones keep their length and the elbow or the knee goes with the limb.
    // param front: Where a straight limb bends to, in the axes of the model at rest (k_KneeSide, k_ElbowSide).
    auto ReachLimb(Animation::Limb::Type::LimbFrame& limb, const Common::Math::Type::Vec3& target, const Common::Math::Type::Vec3& front) -> void;

    // Turns the elbow or the knee about the line from the first joint to the last, which stay where they are.
    auto SwingLimb(Animation::Limb::Type::LimbFrame& limb, double radians) -> void;

    // return: The turns of the three joints relative to their parents, as a NodePose carries them.
    // param end: The turn the last joint has in the space of the model, so a hand or a foot can keep the way it points.
    auto LocalTurnsOf(const Animation::Limb::Type::LimbFrame& limb, const std::array<double, 4>& end) -> std::array<std::array<double, 4>, 3>;
}