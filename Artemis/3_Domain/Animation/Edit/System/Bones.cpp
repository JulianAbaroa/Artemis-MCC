module Animation.Edit.System;
import :Bones;

import Common.Math.Type;
import Common.Math.System;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Edit.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Animation::Skeleton::Type::Rig;
    using Animation::Edit::Type::BoneAngles;
    using Animation::Edit::Type::BoneAxes;
    using Animation::Edit::Type::EditBone;

    using Common::Math::System::Add;
    using Common::Math::System::AngleAbout;
    using Common::Math::System::Cross;
    using Common::Math::System::Dot;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::Length;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Normalize;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
    using Animation::Skeleton::System::FindSlot;
    using Common::Math::Type::k_WorldUp;
    using Animation::Skeleton::Type::k_NoNode;

    constexpr Vec3 k_Ahead{ 1.0f, 0.0f, 0.0f };
    constexpr Vec3 k_ToLeft{ 0.0f, 1.0f, 0.0f };
    constexpr double k_DegreesPerRadian{ 180.0 / std::numbers::pi };

    // A bone that points this much ahead or to a side does not move its end that way, but up.
    constexpr float k_LevelShare{ 0.8f };

    // The most the end of a bone turns from its rest, in degrees. At half a turn every way to it is the same place.
    constexpr float k_MaxSwing{ 179.0f };
    constexpr double k_TinyTurn{ 1e-9 };

    auto RestOf(const Rig& rig, std::int16_t node) -> Vec3
    {
        const std::array<float, 3>& place{ rig.Rest[static_cast<std::size_t>(node)].Translation };
        return Vec3{ place[0], place[1], place[2] };
    }
}

namespace Animation::Edit::System
{
    auto AxesOf(const Rig& rig, const EditBone& bone) -> std::optional<BoneAxes>
    {
        const std::int16_t node{ rig.IsValid ? FindSlot(rig, bone.Slot) : k_NoNode };
        if (node == k_NoNode) return std::nullopt;

        const bool isLeft{ bone.Slot.starts_with("left_") };
        const bool isRight{ bone.Slot.starts_with("right_") };
        const std::int16_t next{ FindSlot(rig, bone.Next) };
        const std::int16_t parent{ rig.Parents[static_cast<std::size_t>(node)] };
        Vec3 along{ k_WorldUp };
        if (next != k_NoNode) along = Normalize(Subtract(RestOf(rig, next), RestOf(rig, node)));
        else if ((isLeft || isRight) && parent != k_NoNode) along = Normalize(Subtract(RestOf(rig, node), RestOf(rig, parent)));

        // A turn about the axis moves the end of the bone the way asked: the axis is across both.
        BoneAxes axes{ .IsLevel = std::abs(Dot(along, k_Ahead)) > k_LevelShare, .IsAcross = std::abs(Dot(along, k_ToLeft)) > k_LevelShare };
        axes.Forward = Normalize(Cross(along, axes.IsLevel ? k_WorldUp : k_Ahead), k_ToLeft);
        axes.Sideways = Cross(along, axes.Forward);
        const Vec3 out{ axes.IsAcross ? k_WorldUp : (isLeft ? k_ToLeft : Scale(k_ToLeft, -1.0f)) };
        if (Dot(Cross(axes.Sideways, along), out) < 0.0f) axes.Sideways = Scale(axes.Sideways, -1.0f);

        // A turn to the left about a bone that goes up is one to the right about the same bone going down.
        axes.Twist = Scale(along, (along.Z < 0.0f && !axes.IsAcross ? -1.0f : 1.0f) * (isLeft ? 1.0f : -1.0f));
        return axes;
    }

    auto AnglesOf(const BoneAxes& axes, const std::array<double, 4>& turn) -> BoneAngles
    {
        const double twist{ AngleAbout(turn, axes.Twist) };
        std::array<double, 4> swing{ MultiplyQuaternions(turn, InverseQuaternion(QuaternionAbout(axes.Twist, twist))) };
        if (swing[3] < 0.0)
        {
            for (double& component : swing) component = -component;
        }

        const double sine{ std::hypot(swing[0], swing[1], swing[2]) };
        const double scale{ sine < k_TinyTurn ? 0.0 : 2.0 * std::atan2(sine, swing[3]) / sine * k_DegreesPerRadian };
        const auto about = [&](const Vec3& axis) -> float
        {
            return static_cast<float>(((swing[0] * axis.X) + (swing[1] * axis.Y) + (swing[2] * axis.Z)) * scale);
        };
        return BoneAngles{ .Forward = about(axes.Forward), .Sideways = about(axes.Sideways), .Twist = static_cast<float>(twist * k_DegreesPerRadian) };
    }

    auto TurnOf(const BoneAxes& axes, const BoneAngles& angles) -> std::array<double, 4>
    {
        const Vec3 swing{ Add(Scale(axes.Forward, angles.Forward), Scale(axes.Sideways, angles.Sideways)) };
        const std::array<double, 4> swung{ QuaternionAbout(swing, (std::min)(Length(swing), k_MaxSwing) / k_DegreesPerRadian) };
        return MultiplyQuaternions(swung, QuaternionAbout(axes.Twist, angles.Twist / k_DegreesPerRadian));
    }
}