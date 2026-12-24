export module Animation.Bvh.Type;

import Common.Math.Type;
import std;

export namespace Animation::Bvh::Type
{
    enum class BvhChannel : std::uint8_t
    {
        XPosition,
        YPosition,
        ZPosition,
        XRotation,
        YRotation,
        ZRotation
    };

    struct BvhJoint
    {
        // Empty for an end site.
        std::string Name{};
        std::int32_t Parent{ -1 };

        // From its parent, in the units and axes of the file.
        Common::Math::Type::Vec3 Offset{};

        // In the order of the file, which is the order the turns are applied in.
        std::vector<BvhChannel> Channels{};

        // The place of its first channel in a frame.
        std::size_t FirstChannel{ 0 };
    };

    // A BVH file: its joints, each one after its parent, and the values of every channel.
    struct BvhMotion
    {
        std::vector<BvhJoint> Joints{};
        std::size_t ChannelCount{ 0 };
        std::size_t FrameCount{ 0 };
        double FrameSeconds{ 0.0 };

        // The channels of a frame one after the other, frame by frame. Angles in degrees.
        std::vector<float> Values{};
    };

    struct BvhReading
    {
        std::optional<BvhMotion> Motion{};

        // What is wrong and in which line.
        std::string Problem{};
    };

    // Where every joint is in one frame, in the axes of the file.
    struct BvhPose
    {
        std::vector<Common::Math::Type::Vec3> Positions{};

        // The turn of each joint from the pose of the offsets, in the axes of the file.
        std::vector<std::array<double, 4>> Turns{};
    };
}