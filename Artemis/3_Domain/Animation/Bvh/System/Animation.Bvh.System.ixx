export module Animation.Bvh.System;

import Animation.Bvh.Type;
import std;

export namespace Animation::Bvh::System
{
    // Reads the text of a .bvh file: HIERARCHY with one root, OFFSET and CHANNELS in any order, and MOTION.
    // return: The motion, or only the problem with its line. A file cut in the middle is a problem, never a shorter motion.
    auto ParseBvh(std::string_view text) -> Animation::Bvh::Type::BvhReading;

    // return: The pose of the offsets alone, every channel at zero.
    auto OffsetPose(const Animation::Bvh::Type::BvhMotion& motion) -> Animation::Bvh::Type::BvhPose;

    // return: The pose of a frame of the motion.
    auto FramePose(const Animation::Bvh::Type::BvhMotion& motion, std::size_t frame) -> Animation::Bvh::Type::BvhPose;
}