module Animation.Edit.System;
import :Hands;

import Common.Math.Type;
import Common.Math.System;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Edit.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Animation::Skeleton::Type::Rig;
    using Animation::Player::Type::NodePose;
    using Animation::Edit::Type::BodySide;
    using Animation::Edit::Type::Finger;
    using Animation::Edit::Type::FingerBend;
    using Animation::Edit::Type::HandShape;

    using Common::Math::System::AngleAbout;
    using Common::Math::System::Cross;
    using Common::Math::System::Dot;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Normalize;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Skeleton::Type::k_NoNode;
    using Animation::Edit::Type::k_DegreesPerRadian;
    using Animation::Edit::Type::k_FingerCount;
    using Animation::Edit::Type::k_FingerJoints;
    using Animation::Edit::Type::k_HandShapes;

    constexpr std::array<std::string_view, k_FingerCount> k_FingerSlots{ "thumb", "index", "middle", "ring", "little" };
    constexpr std::array<std::string_view, k_FingerJoints> k_JointSlots{ "proximal", "intermediate", "distal" };
    constexpr std::string_view k_LeftPrefix{ "left_" };

    // The joints of a finger in the rig and what they turn about, in the axes of the model at rest.
    struct FingerRig
    {
        std::array<std::size_t, k_FingerJoints> Nodes{};

        // The axis of each joint and its angle in a fist, in radians.
        std::array<Vec3, k_FingerJoints> Axes{};
        std::array<double, k_FingerJoints> Angles{};

        // Across the finger and the axis of its first joint, so neither changes what the other one reads.
        Vec3 Spread{};
    };

    // return: What a turn is seen in a mirror that swaps left and right.
    auto MirrorTurn(const std::array<double, 4>& turn) -> std::array<double, 4>
    {
        return { -turn[0], turn[1], -turn[2], turn[3] };
    }

    auto SideText(BodySide side) -> std::string_view
    {
        return side == BodySide::Left ? "left" : "right";
    }

    auto JointOf(const Rig& rig, BodySide side, Finger finger, std::size_t joint) -> std::int16_t
    {
        return FindSlot(rig, std::format("{}_{}_{}", SideText(side), k_FingerSlots[static_cast<std::size_t>(finger)], k_JointSlots[joint]));
    }

    auto TurnOfShape(BodySide side, HandShape shape, Finger finger, std::size_t joint) -> std::array<double, 4>
    {
        const auto& degrees{ k_HandShapes[static_cast<std::size_t>(shape)][static_cast<std::size_t>(finger)][joint] };
        const std::array<double, 4> turn{ TurnOfDegrees(degrees[0], degrees[1], degrees[2]) };
        return side == BodySide::Left ? MirrorTurn(turn) : turn;
    }

    auto RestOf(const Rig& rig, std::int16_t node) -> Vec3
    {
        const std::array<float, 3>& place{ rig.Rest[static_cast<std::size_t>(node)].Translation };
        return Vec3{ place[0], place[1], place[2] };
    }

    // return: A finger of the rig, or nothing when one of its joints, or the one beside it, is not in the model.
    auto FindFinger(const Rig& rig, BodySide side, Finger finger) -> std::optional<FingerRig>
    {
        if (!rig.IsValid) return std::nullopt;

        FingerRig found{};
        for (std::size_t joint{ 0 }; joint < k_FingerJoints; ++joint)
        {
            const std::int16_t node{ JointOf(rig, side, finger, joint) };
            if (node == k_NoNode) return std::nullopt;

            found.Nodes[joint] = static_cast<std::size_t>(node);
            const std::array<double, 4> fist{ TurnOfShape(side, HandShape::Fist, finger, joint) };
            found.Axes[joint] = Normalize(Vec3{ static_cast<float>(fist[0]), static_cast<float>(fist[1]), static_cast<float>(fist[2]) });
            found.Angles[joint] = AngleAbout(fist, found.Axes[joint]);
        }

        // Away from the finger beside it.
        const bool isThumb{ finger == Finger::Thumb };
        const std::int16_t first{ JointOf(rig, side, finger, 0) };
        const std::int16_t second{ JointOf(rig, side, finger, 1) };
        const std::int16_t index{ JointOf(rig, side, Finger::Index, 0) };
        const std::int16_t middle{ JointOf(rig, side, Finger::Middle, 0) };
        if (index == k_NoNode || middle == k_NoNode) return std::nullopt;

        Vec3 away{ Subtract(RestOf(rig, first), RestOf(rig, middle)) };
        if (isThumb) away = Subtract(RestOf(rig, second), RestOf(rig, index));
        else if (finger == Finger::Middle) away = Subtract(RestOf(rig, index), RestOf(rig, middle));

        const Vec3 along{ Normalize(Subtract(RestOf(rig, second), RestOf(rig, first))) };
        found.Spread = Normalize(Cross(along, found.Axes[0]));
        if (Dot(Cross(found.Spread, along), away) < 0.0f) found.Spread = Scale(found.Spread, -1.0f);
        return found;
    }

    // return: The slot on the other side, or empty for one in the middle.
    auto OtherSlot(std::string_view slot) -> std::string
    {
        if (slot.starts_with(k_LeftPrefix)) return std::format("right_{}", slot.substr(k_LeftPrefix.size()));

        constexpr std::string_view k_RightPrefix{ "right_" };
        return slot.starts_with(k_RightPrefix) ? std::format("left_{}", slot.substr(k_RightPrefix.size())) : std::string{};
    }

    auto IsUnder(const Rig& rig, std::int16_t node, std::int16_t root) -> bool
    {
        while (node != k_NoNode && node != root) node = rig.Parents[static_cast<std::size_t>(node)];
        return node == root;
    }
}

namespace Animation::Edit::System
{
    auto BendOf(const Rig& rig, const NodePose& pose, BodySide side, Finger finger) -> FingerBend
    {
        const std::optional<FingerRig> found{ FindFinger(rig, side, finger) };
        if (!found) return {};

        const std::array<double, 4>& first{ pose.Turns[found->Nodes[0]] };
        FingerBend bend{ .Curl = static_cast<float>(AngleAbout(pose.Turns[found->Nodes[1]], found->Axes[1]) / found->Angles[1]),
            .Spread = static_cast<float>(AngleAbout(first, found->Spread) * k_DegreesPerRadian) };
        if (finger == Finger::Thumb) bend.Cross = static_cast<float>(AngleAbout(first, found->Axes[0]) * k_DegreesPerRadian);
        return bend;
    }

    auto BendFinger(const Rig& rig, NodePose& pose, BodySide side, Finger finger, const FingerBend& bend) -> void
    {
        const std::optional<FingerRig> found{ FindFinger(rig, side, finger) };
        if (!found) return;

        const FingerBend now{ BendOf(rig, pose, side, finger) };
        const bool isThumb{ finger == Finger::Thumb };
        for (std::size_t joint{ 0 }; joint < k_FingerJoints; ++joint)
        {
            const double curl{ (static_cast<double>(bend.Curl) - now.Curl) * found->Angles[joint] };
            const double angle{ isThumb && joint == 0 ? (static_cast<double>(bend.Cross) - now.Cross) / k_DegreesPerRadian : curl };
            std::array<double, 4>& turn{ pose.Turns[found->Nodes[joint]] };
            turn = MultiplyQuaternions(turn, QuaternionAbout(found->Axes[joint], angle));
        }

        std::array<double, 4>& first{ pose.Turns[found->Nodes[0]] };
        first = MultiplyQuaternions(QuaternionAbout(found->Spread, (bend.Spread / k_DegreesPerRadian) - AngleAbout(first, found->Spread)), first);
    }

    auto ShapeHand(const Rig& rig, NodePose& pose, BodySide side, HandShape shape) -> void
    {
        for (std::size_t finger{ 0 }; finger < k_FingerCount; ++finger)
        {
            for (std::size_t joint{ 0 }; joint < k_FingerJoints; ++joint)
            {
                const std::int16_t node{ JointOf(rig, side, static_cast<Finger>(finger), joint) };
                if (node != k_NoNode) pose.Turns[static_cast<std::size_t>(node)] = TurnOfShape(side, shape, static_cast<Finger>(finger), joint);
            }
        }
    }

    auto CopySide(const Rig& rig, NodePose& pose, BodySide from, std::string_view slot) -> void
    {
        const std::int16_t root{ FindSlot(rig, std::format("{}_{}", SideText(from), slot)) };
        if (root == k_NoNode) return;

        for (const auto& [name, node] : rig.Humanoid)
        {
            const std::int16_t other{ IsUnder(rig, node, root) ? FindSlot(rig, OtherSlot(name)) : k_NoNode };
            if (other != k_NoNode) pose.Turns[static_cast<std::size_t>(other)] = MirrorTurn(pose.Turns[static_cast<std::size_t>(node)]);
        }
    }

    auto MirrorPose(const Rig& rig, NodePose& pose) -> void
    {
        const NodePose before{ pose };
        for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node) pose.Turns[node] = MirrorTurn(before.Turns[node]);
        for (const auto& [name, node] : rig.Humanoid)
        {
            const std::int16_t other{ FindSlot(rig, OtherSlot(name)) };
            if (node != k_NoNode && other != k_NoNode) pose.Turns[static_cast<std::size_t>(node)] = MirrorTurn(before.Turns[static_cast<std::size_t>(other)]);
        }
        pose.HipsOffset.Y = -pose.HipsOffset.Y;
    }
}