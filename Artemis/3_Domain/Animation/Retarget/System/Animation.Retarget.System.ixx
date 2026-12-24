export module Animation.Retarget.System;

import Animation.Skeleton.Type;
import Animation.Bvh.Type;
import Animation.Retarget.Type;
import std;

export namespace Animation::Retarget::System
{
    // Reads the table of joint names (Data/Skeletons/humanoid_names.json).
    auto ParseNames(std::string_view text) -> Animation::Retarget::Type::NamesReading;

    // Makes the clip that moves a model as a motion moves its performer.
    // return: The clip, sampled, or the problem when the file does not have the hips and both legs or does not stand in its rest pose. What the file has and the
    // model does not, or the other way round, is listed and never made up.
    // note: The turn of each joint from the rest of the file goes to the axes of the model. A limb also gets the turn between the direction of its bone in both
    // rest poses (a T pose against the A pose of the spartan). The feet are taken as flat on the floor in both. The clip starts over the origin of the model,
    // and the lowest foot of the motion is on its floor.
    auto Retarget(const Animation::Bvh::Type::BvhMotion& motion, std::span<const Animation::Retarget::Type::NameConvention> conventions,
        const Animation::Skeleton::Type::Rig& rig, const Animation::Retarget::Type::RetargetOptions& options) -> Animation::Retarget::Type::RetargetResult;
}