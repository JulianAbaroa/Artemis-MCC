export module Animation.Player.Type;

import Common.Math.Type;
import std;

export namespace Animation::Player::Type
{
    // The nodes of the tracks of a clip in a rig.
    struct ClipBinding
    {
        // One per bone track, k_NoNode for a bone the rig does not have.
        std::vector<std::int16_t> Nodes{};

        // The names of those bones. Their tracks are not played.
        std::vector<std::string> Missing{};
    };

    // A pose between the clip and the world: the turn of each node of the rig from its rest, relative to its parent, in the axes of the model.
    struct NodePose
    {
        std::vector<std::array<double, 4>> Turns{};
        Common::Math::Type::Vec3 HipsOffset{};
    };

    enum class BodyPart : std::uint8_t
    {
        Whole,

        // The spine and everything that hangs from it.
        WaistUp
    };
}