module Engine.Render.DrawCapture.System;
import :GhostPose;

import Common.Math.Type;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using Engine::Render::DrawCapture::Type::PoseRig;
    using Engine::Render::DrawCapture::Type::PoseRole;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    using Common::Math::System::Add;
    using Common::Math::System::Cross;
    using Common::Math::System::Dot;
    using Common::Math::System::Length;
    using Common::Math::System::Normalize;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
    using Engine::Render::DrawCapture::Type::k_NoPoseNode;
    using Engine::Render::DrawCapture::Type::k_PoseRoleCount;

    // The fewest nodes a skeleton with a chest and two arms can have.
    constexpr std::size_t k_MinPoseNodes{ 8 };
    constexpr float k_PoseEpsilon{ 1.0e-5f };
    // A joint of the arm closer than this share of the arm to the next one means the rig took the wrong nodes.
    constexpr float k_MinLimbShare{ 0.2f };
    // The share of the head tilt turned at the neck, the rest is turned at the head.
    constexpr float k_NeckTiltShare{ 0.4f };
    // Where the elbow points in the frame of the chest for the left arm (y is negated for the right one): out to its side and a little forward, the low pole keeps it near the height of the shoulder (as in the image of the test).
    constexpr Vec3 k_ElbowPole{ 0.05f, 1.0f, -0.5f };
    // An arm is never stretched past this share of its length, so the elbow keeps a direction.
    constexpr float k_MaxReach{ 0.999f };
    // Without a neck or a head, the head joint is taken this many upper arms above the chest.
    constexpr float k_HeadAboveChest{ 1.2f };
    constexpr float k_DegreesToRadians{ std::numbers::pi_v<float> / 180.0f };

    auto RoleIndex(PoseRole role) -> std::size_t
    {
        return static_cast<std::size_t>(role);
    }

    // return: Axis 0 (forward), 1 (left) or 2 (up) of a node matrix.
    auto AxisOf(const BoneMatrix& matrix, std::size_t axis) -> Vec3
    {
        return Vec3{ matrix.Rotation[axis * 3], matrix.Rotation[(axis * 3) + 1], matrix.Rotation[(axis * 3) + 2] };
    }

    auto SetAxis(BoneMatrix& matrix, std::size_t axis, const Vec3& value) -> void
    {
        matrix.Rotation[axis * 3] = value.X;
        matrix.Rotation[(axis * 3) + 1] = value.Y;
        matrix.Rotation[(axis * 3) + 2] = value.Z;
    }

    auto PositionOf(const BoneMatrix& matrix) -> Vec3
    {
        return Vec3{ matrix.Translation[0], matrix.Translation[1], matrix.Translation[2] };
    }

    auto SetPosition(BoneMatrix& matrix, const Vec3& value) -> void
    {
        matrix.Translation = { value.X, value.Y, value.Z };
    }

    // return: A vector of the space of the matrix turned into the space it is in, without the scale.
    auto Turn(const BoneMatrix& matrix, const Vec3& vector) -> Vec3
    {
        return Add(Add(Scale(AxisOf(matrix, 0), vector.X), Scale(AxisOf(matrix, 1), vector.Y)), Scale(AxisOf(matrix, 2), vector.Z));
    }

    // return: A point of the space of the matrix in the space it is in (the arithmetic of the engine: s * R * v + t).
    auto MovePoint(const BoneMatrix& matrix, const Vec3& point) -> Vec3
    {
        return Add(Scale(Turn(matrix, point), matrix.Scale), PositionOf(matrix));
    }

    // return: The matrix of b taken through a (a after b, as ComposeSkin composes a node and its inverse).
    auto Compose(const BoneMatrix& a, const BoneMatrix& b) -> BoneMatrix
    {
        BoneMatrix composed{};
        composed.Scale = a.Scale * b.Scale;
        for (std::size_t axis{ 0 }; axis < 3; ++axis) SetAxis(composed, axis, Turn(a, AxisOf(b, axis)));
        SetPosition(composed, MovePoint(a, PositionOf(b)));
        return composed;
    }

    auto Invert(const BoneMatrix& matrix) -> BoneMatrix
    {
        const Vec3 forward{ AxisOf(matrix, 0) };
        const Vec3 left{ AxisOf(matrix, 1) };
        const Vec3 up{ AxisOf(matrix, 2) };
        const float inverseScale{ std::abs(matrix.Scale) > k_PoseEpsilon ? 1.0f / matrix.Scale : 1.0f };

        BoneMatrix inverse{};
        inverse.Scale = inverseScale;
        SetAxis(inverse, 0, Vec3{ forward.X, left.X, up.X });
        SetAxis(inverse, 1, Vec3{ forward.Y, left.Y, up.Y });
        SetAxis(inverse, 2, Vec3{ forward.Z, left.Z, up.Z });
        const Vec3 position{ PositionOf(matrix) };
        SetPosition(inverse, Scale(Vec3{ Dot(forward, position), Dot(left, position), Dot(up, position) }, -inverseScale));
        return inverse;
    }

    // return: The vector turned by an angle about a unit axis (Rodrigues).
    auto RotateAbout(const Vec3& vector, const Vec3& axis, float angle) -> Vec3
    {
        const float cosine{ std::cos(angle) };
        const float sine{ std::sin(angle) };
        return Add(Add(Scale(vector, cosine), Scale(Cross(axis, vector), sine)), Scale(axis, Dot(axis, vector) * (1.0f - cosine)));
    }

    // return: Whether the node is the root of the branch or under it.
    auto IsUnder(std::span<const std::int16_t> parents, std::int16_t node, std::int16_t root) -> bool
    {
        std::int16_t current{ node };
        for (std::size_t step{ 0 }; step <= parents.size() && current >= 0 && static_cast<std::size_t>(current) < parents.size(); ++step)
        {
            if (current == root) return true;
            current = parents[static_cast<std::size_t>(current)];
        }
        return false;
    }

    // Turns the branch under a node (the node included) about a pivot: axes and positions.
    auto TurnBranch(std::span<BoneMatrix> nodes, std::span<const std::int16_t> parents, std::int16_t root, const Vec3& pivot, const Vec3& axis, float angle) -> void
    {
        if (std::abs(angle) < k_PoseEpsilon) return;

        for (std::size_t index{ 0 }; index < nodes.size(); ++index)
        {
            if (!IsUnder(parents, static_cast<std::int16_t>(index), root)) continue;

            BoneMatrix& node{ nodes[index] };
            for (std::size_t each{ 0 }; each < 3; ++each) SetAxis(node, each, RotateAbout(AxisOf(node, each), axis, angle));
            SetPosition(node, Add(pivot, RotateAbout(Subtract(PositionOf(node), pivot), axis, angle)));
        }
    }

    // Turns the branch under a node about a pivot by the shortest turn that takes one direction to another.
    auto SwingBranch(std::span<BoneMatrix> nodes, std::span<const std::int16_t> parents, std::int16_t root, const Vec3& pivot, const Vec3& from, const Vec3& to) -> void
    {
        const Vec3 crossed{ Cross(from, to) };
        const float sine{ Length(crossed) };
        const float cosine{ Dot(from, to) };
        if (sine < k_PoseEpsilon)
        {
            if (cosine > 0.0f) return;

            // Opposite directions: half a turn about any axis across them.
            const Vec3 across{ Normalize(Cross(from, Vec3{ 0.0f, 0.0f, 1.0f }), Normalize(Cross(from, Vec3{ 1.0f, 0.0f, 0.0f }))) };
            TurnBranch(nodes, parents, root, pivot, across, std::numbers::pi_v<float>);
            return;
        }

        TurnBranch(nodes, parents, root, pivot, Scale(crossed, 1.0f / sine), std::atan2(sine, cosine));
    }

    // return: The nodes from the root down to the node.
    auto PathTo(std::span<const std::int16_t> parents, std::int16_t node) -> std::vector<std::int16_t>
    {
        std::vector<std::int16_t> path{};
        std::int16_t current{ node };
        while (current >= 0 && path.size() <= parents.size())
        {
            path.push_back(current);
            current = parents[static_cast<std::size_t>(current)];
        }
        std::ranges::reverse(path);
        return path;
    }

    auto Fail(PoseRig rig, std::string reason) -> PoseRig
    {
        rig.IsValid = false;
        rig.Reason = std::move(reason);
        return rig;
    }

    auto IsNode(std::int16_t node, std::size_t count) -> bool
    {
        return node >= 0 && static_cast<std::size_t>(node) < count;
    }

    auto RoleName(std::size_t role) -> std::string_view
    {
        static constexpr std::array<std::string_view, k_PoseRoleCount> k_Names{ "left upper arm", "left forearm", "left hand", "right upper arm", "right forearm",
            "right hand", "neck", "head" };
        return role < k_Names.size() ? k_Names[role] : std::string_view{ "?" };
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto RestPose(std::span<const BoneMatrix> inverses) -> std::vector<BoneMatrix>
    {
        std::vector<BoneMatrix> rest{};
        rest.reserve(inverses.size());
        for (const BoneMatrix& inverse : inverses) rest.push_back(Invert(inverse));
        return rest;
    }

    auto FindPoseRig(std::span<const std::int16_t> parents, std::span<const BoneMatrix> rest, const std::array<std::int16_t, k_PoseRoleCount>& forced) -> PoseRig
    {
        PoseRig rig{};
        const std::size_t count{ parents.size() };
        if (count < k_MinPoseNodes) return Fail(rig, std::format("the model has {} nodes, too few for two arms", count));
        if (rest.size() != count) return Fail(rig, "the rest pose and the parents have different counts");

        std::vector<std::uint32_t> children(count, 0);
        for (std::size_t index{ 0 }; index < count; ++index)
        {
            const std::int16_t parent{ parents[index] };
            if (parent == k_NoPoseNode) continue;
            if (!IsNode(parent, count) || static_cast<std::size_t>(parent) == index) return Fail(rig, std::format("node {} has the parent {}", index, parent));
            ++children[static_cast<std::size_t>(parent)];
        }
        for (std::size_t index{ 0 }; index < count; ++index)
        {
            if (PathTo(parents, static_cast<std::int16_t>(index)).size() > count) return Fail(rig, std::format("the parents of node {} loop", index));
        }

        // The tip of each arm: the leaf farthest to its side (y is left in the engine).
        const auto findTip = [&](float side) -> std::int16_t
        {
            std::int16_t tip{ k_NoPoseNode };
            float farthest{ k_PoseEpsilon };
            for (std::size_t index{ 0 }; index < count; ++index)
            {
                const float reach{ side * rest[index].Translation[1] };
                if (children[index] != 0 || reach <= farthest) continue;
                farthest = reach;
                tip = static_cast<std::int16_t>(index);
            }
            return tip;
        };

        const std::array<std::int16_t, 2> tips{ findTip(1.0f), findTip(-1.0f) };
        if (tips[0] == k_NoPoseNode || tips[1] == k_NoPoseNode) return Fail(rig, "no leaf node on one side of the rest pose");

        const std::array<std::vector<std::int16_t>, 2> paths{ PathTo(parents, tips[0]), PathTo(parents, tips[1]) };
        if (paths[0].front() != paths[1].front()) return Fail(rig, "the two arms hang from different roots");

        std::size_t chestAt{ 0 };
        while (chestAt + 1 < paths[0].size() && chestAt + 1 < paths[1].size() && paths[0][chestAt + 1] == paths[1][chestAt + 1]) ++chestAt;
        rig.Chest = paths[0][chestAt];

        const auto restAt = [&](std::int16_t node) -> Vec3 { return PositionOf(rest[static_cast<std::size_t>(node)]); };

        std::array<std::int16_t, 2> armRoots{ k_NoPoseNode, k_NoPoseNode };
        for (std::size_t side{ 0 }; side < 2; ++side)
        {
            const std::vector<std::int16_t> arm(paths[side].begin() + static_cast<std::ptrdiff_t>(chestAt) + 1, paths[side].end());
            if (arm.size() < 3) return Fail(rig, std::format("the {} arm has {} nodes after the chest", side == 0 ? "left" : "right", arm.size()));
            armRoots[side] = arm.front();

            // With a clavicle the upper arm is the second node after the chest.
            const std::size_t upperAt{ arm.size() >= 4 ? std::size_t{ 1 } : std::size_t{ 0 } };
            std::size_t handAt{ arm.size() - 1 };
            for (std::size_t at{ upperAt + 2 }; at + 1 < arm.size(); ++at)
            {
                if (children[static_cast<std::size_t>(arm[at])] >= 2) handAt = at;
            }
            if (handAt < upperAt + 2) return Fail(rig, std::format("the {} arm has no node between the upper arm and the hand", side == 0 ? "left" : "right"));

            const Vec3 middle{ Scale(Add(restAt(arm[upperAt]), restAt(arm[handAt])), 0.5f) };
            std::size_t foreAt{ upperAt + 1 };
            for (std::size_t at{ upperAt + 1 }; at < handAt; ++at)
            {
                if (Length(Subtract(restAt(arm[at]), middle)) < Length(Subtract(restAt(arm[foreAt]), middle))) foreAt = at;
            }

            const std::size_t first{ side == 0 ? RoleIndex(PoseRole::LeftUpperArm) : RoleIndex(PoseRole::RightUpperArm) };
            rig.Nodes[first] = arm[upperAt];
            rig.Nodes[first + 1] = arm[foreAt];
            rig.Nodes[first + 2] = arm[handAt];
        }

        // The head: the highest node under the chest that is not in an arm.
        std::int16_t top{ k_NoPoseNode };
        for (std::size_t index{ 0 }; index < count; ++index)
        {
            const auto node{ static_cast<std::int16_t>(index) };
            if (node == rig.Chest || !IsUnder(parents, node, rig.Chest) || IsUnder(parents, node, armRoots[0]) || IsUnder(parents, node, armRoots[1])) continue;
            if (top == k_NoPoseNode || rest[index].Translation[2] > rest[static_cast<std::size_t>(top)].Translation[2]) top = node;
        }
        if (top != k_NoPoseNode)
        {
            const std::vector<std::int16_t> path{ PathTo(parents, top) };
            const auto chest{ std::ranges::find(path, rig.Chest) };
            if (chest != path.end() && chest + 1 != path.end()) rig.Nodes[RoleIndex(PoseRole::Neck)] = *(chest + 1);
            rig.Nodes[RoleIndex(PoseRole::Head)] = top;
        }

        for (std::size_t role{ 0 }; role < k_PoseRoleCount; ++role)
        {
            if (forced[role] == k_NoPoseNode) continue;
            if (!IsNode(forced[role], count)) return Fail(rig, std::format("the forced node {} of the {} is not in the model", forced[role], RoleName(role)));
            rig.Nodes[role] = forced[role];
        }

        for (const std::size_t first : { RoleIndex(PoseRole::LeftUpperArm), RoleIndex(PoseRole::RightUpperArm) })
        {
            const Vec3 upper{ restAt(rig.Nodes[first]) };
            const Vec3 fore{ restAt(rig.Nodes[first + 1]) };
            const Vec3 hand{ restAt(rig.Nodes[first + 2]) };
            const float arm{ Length(Subtract(hand, upper)) };
            if (arm < k_PoseEpsilon || Length(Subtract(fore, upper)) < k_MinLimbShare * arm || Length(Subtract(hand, fore)) < k_MinLimbShare * arm)
            {
                return Fail(rig, std::format("the joints of the {} do not look like an arm (nodes {}, {}, {})", first == 0 ? "left arm" : "right arm", rig.Nodes[first],
                    rig.Nodes[first + 1], rig.Nodes[first + 2]));
            }
        }

        rig.IsValid = true;
        return rig;
    }

    auto ApplyGhostPose(const PoseRig& rig, std::span<const std::int16_t> parents, std::span<const BoneMatrix> rest, const GhostPoseOptions& options,
        std::span<BoneMatrix> nodes) -> void
    {
        const std::size_t count{ nodes.size() };
        if (!rig.IsValid || options.Kind == PoseKind::None || parents.size() != count || rest.size() != count || !IsNode(rig.Chest, count)) return;
        for (std::size_t role{ 0 }; role < RoleIndex(PoseRole::Neck); ++role)
        {
            if (!IsNode(rig.Nodes[role], count)) return;
        }

        if (options.IsFromRest)
        {
            const BoneMatrix place{ Compose(nodes[0], Invert(rest[0])) };
            for (std::size_t index{ 0 }; index < count; ++index) nodes[index] = Compose(place, rest[index]);
        }

        const auto chest{ static_cast<std::size_t>(rig.Chest) };
        const auto restAt = [&](std::int16_t node) -> Vec3 { return PositionOf(rest[static_cast<std::size_t>(node)]); };
        const auto nodeOf = [&](PoseRole role) -> std::int16_t
        {
            const std::int16_t node{ rig.Nodes[RoleIndex(role)] };
            return IsNode(node, count) ? node : k_NoPoseNode;
        };

        // The frame of the model as the chest carries it now: what the targets, given in the rest pose, are measured in.
        const BoneMatrix chestFrame{ Compose(nodes[chest], Invert(rest[chest])) };
        const Vec3 chestLeft{ Normalize(Turn(chestFrame, Vec3{ 0.0f, 1.0f, 0.0f }), Vec3{ 0.0f, 1.0f, 0.0f }) };

        const std::int16_t neck{ nodeOf(PoseRole::Neck) };
        const std::int16_t head{ nodeOf(PoseRole::Head) };
        const float tilt{ -options.HeadTiltDegrees * k_DegreesToRadians };
        if (neck != k_NoPoseNode)
        {
            const bool isHeadApart{ head != k_NoPoseNode && head != neck };
            TurnBranch(nodes, parents, neck, PositionOf(nodes[static_cast<std::size_t>(neck)]), chestLeft, isHeadApart ? tilt * k_NeckTiltShare : tilt);
            if (isHeadApart) TurnBranch(nodes, parents, head, PositionOf(nodes[static_cast<std::size_t>(head)]), chestLeft, tilt * (1.0f - k_NeckTiltShare));
        }

        const std::int16_t leftUpper{ nodeOf(PoseRole::LeftUpperArm) };
        const std::int16_t rightUpper{ nodeOf(PoseRole::RightUpperArm) };
        const float shoulderHalf{ 0.5f * (std::abs(restAt(leftUpper).Y - restAt(rig.Chest).Y) + std::abs(restAt(rightUpper).Y - restAt(rig.Chest).Y)) };
        const std::int16_t anchor{ head != k_NoPoseNode ? head : neck };
        const Vec3 headJoint{ anchor != k_NoPoseNode ? restAt(anchor)
            : Add(restAt(rig.Chest), Vec3{ 0.0f, 0.0f, k_HeadAboveChest * Length(Subtract(restAt(nodeOf(PoseRole::LeftForearm)), restAt(leftUpper))) }) };
        const float scale{ std::abs(chestFrame.Scale) };

        for (const float side : { 1.0f, -1.0f })
        {
            const bool isLeft{ side > 0.0f };
            const std::int16_t upper{ nodeOf(isLeft ? PoseRole::LeftUpperArm : PoseRole::RightUpperArm) };
            const std::int16_t fore{ nodeOf(isLeft ? PoseRole::LeftForearm : PoseRole::RightForearm) };
            const std::int16_t hand{ nodeOf(isLeft ? PoseRole::LeftHand : PoseRole::RightHand) };
            const float foreRest{ Length(Subtract(restAt(hand), restAt(fore))) };
            const float upperLength{ Length(Subtract(restAt(fore), restAt(upper))) * scale };
            const float foreLength{ foreRest * scale };

            const Vec3 wrist{ MovePoint(chestFrame, Add(headJoint, Vec3{ options.HandForward * foreRest, side * options.HandWidth * shoulderHalf,
                options.HandHeight * foreRest })) };
            const Vec3 pole{ Normalize(Turn(chestFrame, Vec3{ k_ElbowPole.X, side * k_ElbowPole.Y, k_ElbowPole.Z }), chestLeft) };

            // Two bone inverse kinematics: the elbow on the circle where both limbs meet, on the side of the pole.
            const Vec3 shoulder{ PositionOf(nodes[static_cast<std::size_t>(upper)]) };
            const Vec3 direction{ Normalize(Subtract(wrist, shoulder), pole) };
            const float distance{ std::clamp(Length(Subtract(wrist, shoulder)), std::abs(upperLength - foreLength) + k_PoseEpsilon,
                (std::max)((upperLength + foreLength) * k_MaxReach, std::abs(upperLength - foreLength) + (2.0f * k_PoseEpsilon))) };
            const float along{ ((upperLength * upperLength) - (foreLength * foreLength) + (distance * distance)) / (2.0f * distance) };
            const float out{ std::sqrt((std::max)((upperLength * upperLength) - (along * along), 0.0f)) };
            const Vec3 bend{ Normalize(Subtract(pole, Scale(direction, Dot(pole, direction))), chestLeft) };
            const Vec3 elbow{ Add(Add(shoulder, Scale(direction, along)), Scale(bend, out)) };

            const Vec3 elbowBefore{ PositionOf(nodes[static_cast<std::size_t>(fore)]) };
            SwingBranch(nodes, parents, upper, shoulder, Normalize(Subtract(elbowBefore, shoulder), direction), Normalize(Subtract(elbow, shoulder), direction));

            const Vec3 elbowNow{ PositionOf(nodes[static_cast<std::size_t>(fore)]) };
            const Vec3 wristNow{ PositionOf(nodes[static_cast<std::size_t>(hand)]) };
            SwingBranch(nodes, parents, fore, elbowNow, Normalize(Subtract(wristNow, elbowNow), direction), Normalize(Subtract(wrist, elbowNow), direction));
        }
    }

    auto DescribeSkeleton(std::span<const std::int16_t> parents, std::span<const std::uint32_t> names, std::span<const BoneMatrix> rest, const PoseRig& rig)
        -> std::vector<std::string>
    {
        std::vector<std::string> lines{};
        const std::size_t count{ parents.size() };
        std::vector<std::uint32_t> children(count, 0);
        for (const std::int16_t parent : parents)
        {
            if (IsNode(parent, count)) ++children[static_cast<std::size_t>(parent)];
        }

        for (std::size_t index{ 0 }; index < count; ++index)
        {
            std::string roles{};
            if (rig.Chest == static_cast<std::int16_t>(index)) roles += " chest";
            for (std::size_t role{ 0 }; role < k_PoseRoleCount; ++role)
            {
                if (rig.Nodes[role] == static_cast<std::int16_t>(index)) roles += std::format(" {}", RoleName(role));
            }

            const Vec3 position{ index < rest.size() ? PositionOf(rest[index]) : Vec3{} };
            lines.push_back(std::format("node {} parent {} children {} name {:08X} rest ({:.3f}, {:.3f}, {:.3f}){}", index, parents[index], children[index],
                index < names.size() ? names[index] : 0u, position.X, position.Y, position.Z, roles));
        }

        std::string nodes{};
        for (std::size_t role{ 0 }; role < k_PoseRoleCount; ++role) nodes += std::format("{}{}", role == 0 ? "" : " ", rig.Nodes[role]);
        lines.push_back(std::format("rig {}: chest {}, nodes {} (left upper arm, forearm, hand, right upper arm, forearm, hand, neck, head){}", rig.IsValid ? "valid" :
            "not valid", rig.Chest, nodes, rig.Reason.empty() ? std::string{} : std::format(", {}", rig.Reason)));
        return lines;
    }
}