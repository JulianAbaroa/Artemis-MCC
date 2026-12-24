export module Animation.Edit.System:Hands;

import Animation.Skeleton.Type;
import Animation.Player.Type;
import Animation.Edit.Type;
import std;

export namespace Animation::Edit::System
{
    // return: How a finger is bent now. Zeros when the model does not have it.
    auto BendOf(const Animation::Skeleton::Type::Rig& rig, const Animation::Player::Type::NodePose& pose, Animation::Edit::Type::BodySide side,
        Animation::Edit::Type::Finger finger) -> Animation::Edit::Type::FingerBend;

    // Bends a finger so BendOf gives this. Only its joints move, and what a clip did to them besides stays.
    auto BendFinger(const Animation::Skeleton::Type::Rig& rig, Animation::Player::Type::NodePose& pose, Animation::Edit::Type::BodySide side,
        Animation::Edit::Type::Finger finger, const Animation::Edit::Type::FingerBend& bend) -> void;

    // Gives every finger of a hand the turns of a shape.
    auto ShapeHand(const Animation::Skeleton::Type::Rig& rig, Animation::Player::Type::NodePose& pose, Animation::Edit::Type::BodySide side,
        Animation::Edit::Type::HandShape shape) -> void;

    // Copies the bones of a side to the other one, mirrored: the one a slot hangs from and everything under it.
    // param slot: The slot without its side ("shoulder" for an arm with its hand, "hand", "upper_leg").
    auto CopySide(const Animation::Skeleton::Type::Rig& rig, Animation::Player::Type::NodePose& pose, Animation::Edit::Type::BodySide from, std::string_view slot) -> void;

    // Turns the whole pose into its mirror: what the left side did the right one does. Twice gives the same pose.
    auto MirrorPose(const Animation::Skeleton::Type::Rig& rig, Animation::Player::Type::NodePose& pose) -> void;
}