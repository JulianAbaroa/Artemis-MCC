export module Animation.Feet.System;

import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Feet.Type;
import std;

export namespace Animation::Feet::System
{
    // Holds the feet of a sampled clip still while they stand and keeps them over the floor: the leg bends to reach (inverse kinematics of its two bones), the
    // knee stays on the side it was, and the foot keeps its turn. The hips do not move.
    // return: The clip with new turns in both legs, or the problem when it is not sampled or does not move both legs of the rig.
    // note: It is done once, when the clip is imported: the player knows nothing of it. In a loop a stand goes on past the end.
    auto PlantFeet(const Animation::Clip::Type::AnimationClip& clip, const Animation::Skeleton::Type::Rig& rig, const Animation::Feet::Type::PlantOptions& options)
        -> Animation::Feet::Type::PlantResult;
}