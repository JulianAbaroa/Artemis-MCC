export module Animation.Retarget.System;

import Common.Math.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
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
    // rest poses (a T pose against the A pose of the spartan). The feet are taken as flat on the floor in both. The clip starts over the origin of the model
    // and looks forward: on average when the performer keeps facing one way, or in its first frame when it turns around. Its lowest foot is on the floor.
    auto Retarget(const Animation::Bvh::Type::BvhMotion& motion, std::span<const Animation::Retarget::Type::NameConvention> conventions,
        const Animation::Skeleton::Type::Rig& rig, const Animation::Retarget::Type::RetargetOptions& options) -> Animation::Retarget::Type::RetargetResult;

    // Takes the steady travel out of the hips of a sampled clip, so a walk stays in its place and can loop. How they sway around it, and their height, stay.
    // return: The travel in world units per second in the axes of the model: what the actor has to move so the feet do not slide.
    auto RemoveTravel(Animation::Clip::Type::AnimationClip& clip) -> Common::Math::Type::Vec3;

    // Shares out along a sampled loop what its last frame lacks to go on in the first one at the speed it had: the turns and the height of the hips. The two
    // steps a performer takes are never the same.
    // note: The travel of the hips is left as it is: RemoveTravel closes it. The feet move a little too, so PlantFeet goes after.
    auto CloseLoop(Animation::Clip::Type::AnimationClip& clip) -> void;
}