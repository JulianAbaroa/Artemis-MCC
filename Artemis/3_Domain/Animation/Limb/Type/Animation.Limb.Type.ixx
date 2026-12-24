export module Animation.Limb.Type;

import Common.Math.Type;
import std;

export namespace Animation::Limb::Type
{
    // Where a straight limb bends to, in the axes of the model at rest: the knee ahead and the elbow back.
    inline constexpr Common::Math::Type::Vec3 k_KneeSide{ 1.0f, 0.0f, 0.0f };
    inline constexpr Common::Math::Type::Vec3 k_ElbowSide{ -1.0f, 0.0f, 0.0f };

    // A pose in the space of the model: the turn of each node from its rest and where it is. Empty when the pose is not of the rig.
    struct ModelPose
    {
        std::vector<std::array<double, 4>> Turns{};
        std::vector<Common::Math::Type::Vec3> Places{};
    };

    // An arm or a leg in the space of the model: its three joints (shoulder, elbow and wrist, or hip, knee and ankle), their turns from the rest and the turn of
    // the node over them.
    struct LimbFrame
    {
        std::array<Common::Math::Type::Vec3, 3> Places{};
        std::array<std::array<double, 4>, 3> Turns{};
        std::array<double, 4> Above{};
    };
}