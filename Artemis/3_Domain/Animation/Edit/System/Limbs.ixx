export module Animation.Edit.System:Limbs;

import Common.Math.Type;
import Animation.Skeleton.Type;
import Animation.Player.Type;
import Animation.Edit.Type;
import std;

export namespace Animation::Edit::System
{
    // The arms and the legs by their ends: the wrist or the ankle goes to a place and the rest of the limb follows. The hand or the foot keeps the way it points.

    // return: Whether the model has the limb, so the functions below do something.
    auto HasLimb(const Animation::Skeleton::Type::Rig& rig, Animation::Edit::Type::BodySide side, Animation::Edit::Type::LimbKind kind) -> bool;

    // return: Where the wrist or the ankle is, in the space of the model (forward, left, up from the floor under it).
    auto EndOfLimb(const Animation::Skeleton::Type::Rig& rig, const Animation::Player::Type::NodePose& pose, Animation::Edit::Type::BodySide side,
        Animation::Edit::Type::LimbKind kind) -> Common::Math::Type::Vec3;

    // Puts the wrist or the ankle in a place, or as near as the limb reaches.
    auto MoveLimb(const Animation::Skeleton::Type::Rig& rig, Animation::Player::Type::NodePose& pose, Animation::Edit::Type::BodySide side,
        Animation::Edit::Type::LimbKind kind, const Common::Math::Type::Vec3& target) -> void;

    // Turns the elbow or the knee about the line from the shoulder to the wrist, or from the hip to the ankle, with both ends still. Positive is away from the body
    // on both sides, for an elbow behind the arm or a knee ahead of the leg.
    auto SwingElbow(const Animation::Skeleton::Type::Rig& rig, Animation::Player::Type::NodePose& pose, Animation::Edit::Type::BodySide side,
        Animation::Edit::Type::LimbKind kind, float degrees) -> void;
}