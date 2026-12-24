export module Animation.Edit.System:Bones;

import Animation.Skeleton.Type;
import Animation.Edit.Type;
import std;

export namespace Animation::Edit::System
{
    // return: What the angles of a bone turn about, from where it points in the rest of the rig, or nothing when the model does not have it.
    auto AxesOf(const Animation::Skeleton::Type::Rig& rig, const Animation::Edit::Type::EditBone& bone) -> std::optional<Animation::Edit::Type::BoneAxes>;

    // return: The angles of a turn. TurnOf gives the turn back.
    // note: The end of the bone goes on a map around its rest, forward one way and sideways the other, so no angle jumps when an arm is level.
    auto AnglesOf(const Animation::Edit::Type::BoneAxes& axes, const std::array<double, 4>& turn) -> Animation::Edit::Type::BoneAngles;

    // return: The turn of some angles. The end of the bone never goes past the back of its rest: more than half a turn is taken as that.
    auto TurnOf(const Animation::Edit::Type::BoneAxes& axes, const Animation::Edit::Type::BoneAngles& angles) -> std::array<double, 4>;
}