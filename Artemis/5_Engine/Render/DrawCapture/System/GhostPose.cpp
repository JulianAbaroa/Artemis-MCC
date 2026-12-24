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
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using Engine::Render::DrawCapture::Type::PoseRig;
    using Engine::Render::DrawCapture::Type::PoseRole;
    using Engine::Render::DrawCapture::Type::ResolveNameFunction;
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
    // An arm is never stretched past this share of its length, so the elbow keeps a bend and a hinge.
    constexpr float k_MaxReach{ 0.999f };
    // Without a neck or a head, the head joint is taken this many upper arms above the chest.
    constexpr float k_HeadAboveChest{ 1.2f };
    // Under this sine the rest pose has no bend at the elbow, and the hinge is taken across the arm and forward (a straight T pose).
    constexpr float k_MinRestBend{ 0.08f };
    // The leaves under a hand closer to it than this share of the forearm (markers on the hand) are not fingers.
    constexpr float k_FingerShare{ 0.3f };
    // The share of the twist of the hand the twist bones of the forearm take.
    constexpr float k_TwistShare{ 0.5f };
    constexpr float k_DegreesToRadians{ std::numbers::pi_v<float> / 180.0f };
    constexpr float k_TwoPi{ 2.0f * std::numbers::pi_v<float> };

    // The braids pose, for the left arm in the frame of the model (y is negated for the right one): the wrist over the head joint (forward and up in forearm
    // lengths, out in half shoulder widths), the elbow out and level with the shoulder, the fingers up and the palm toward the head.
    constexpr Vec3 k_BraidsWrist{ 0.1f, 0.6f, 0.15f };
    constexpr Vec3 k_BraidsPole{ 0.05f, 1.0f, -0.5f };
    constexpr Vec3 k_BraidsFingers{ 0.1f, -0.25f, 1.0f };
    constexpr Vec3 k_BraidsPalm{ 0.2f, -1.0f, 0.0f };
    constexpr float k_BraidsTiltDegrees{ 25.0f };

    // The 67 pose: the wrist from the shoulder (forward in forearm lengths, out in half shoulder widths, up in upper arm lengths), the elbow down by the side,
    // the fingers forward and the palm up. The hands go up and down in turns by the amplitude, and the head nods twice per cycle.
    constexpr Vec3 k_SixSevenWrist{ 0.95f, -0.1f, -0.8f };
    constexpr Vec3 k_SixSevenPole{ -0.4f, 0.6f, -1.0f };
    constexpr Vec3 k_SixSevenFingers{ 1.0f, -0.15f, 0.05f };
    constexpr Vec3 k_SixSevenPalm{ 0.0f, 0.0f, 1.0f };
    constexpr float k_SixSevenNodDegrees{ 3.0f };

    // A rotation as its three axes (the images of x, y and z).
    struct Basis
    {
        Vec3 X{ 1.0f, 0.0f, 0.0f };
        Vec3 Y{ 0.0f, 1.0f, 0.0f };
        Vec3 Z{ 0.0f, 0.0f, 1.0f };
    };

    // Where a hand looks: the direction of its fingers and of its palm.
    struct HandGoal
    {
        Vec3 Fingers{};
        Vec3 Palm{};
    };

    // Where an arm goes, in the frame of the model: the wrist, the direction of the elbow, the hand, and the hand before it bends at the wrist (the one the
    // forearm twists with).
    struct ArmGoal
    {
        Vec3 Wrist{};
        Vec3 Pole{};
        HandGoal Hand{};
        HandGoal Straight{};
    };

    struct PoseGoal
    {
        float TiltDegrees{ 0.0f };
        std::array<ArmGoal, 2> Arms{};
    };

    // The measures of the rest pose the goals are given in: the head joint, the shoulders (the upper arms, left first) and the lengths.
    struct Proportions
    {
        Vec3 HeadJoint{};
        std::array<Vec3, 2> Shoulders{};
        float ShoulderHalf{ 0.0f };
        float Upper{ 0.0f };
        float Fore{ 0.0f };
    };

    // An arm in the rest pose, in the frame of the model: its bones, the hinge of its elbow, its fingers and palm, its clavicle and the twist bones of its forearm.
    struct ArmRest
    {
        Vec3 Upper{};
        Vec3 Fore{};
        Vec3 Hinge{};
        Vec3 Fingers{};
        Vec3 Palm{};
        std::int16_t Clavicle{ k_NoPoseNode };
        std::vector<std::int16_t> UpperLeaves{};
        std::vector<std::int16_t> Twists{};
        std::vector<std::int16_t> HandBranch{};
    };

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

    auto BasisOf(const BoneMatrix& matrix) -> Basis
    {
        return Basis{ .X = AxisOf(matrix, 0), .Y = AxisOf(matrix, 1), .Z = AxisOf(matrix, 2) };
    }

    auto Apply(const Basis& basis, const Vec3& vector) -> Vec3
    {
        return Add(Add(Scale(basis.X, vector.X), Scale(basis.Y, vector.Y)), Scale(basis.Z, vector.Z));
    }

    // return: a after b.
    auto Multiply(const Basis& a, const Basis& b) -> Basis
    {
        return Basis{ .X = Apply(a, b.X), .Y = Apply(a, b.Y), .Z = Apply(a, b.Z) };
    }

    auto Transpose(const Basis& basis) -> Basis
    {
        return Basis{ .X = Vec3{ basis.X.X, basis.Y.X, basis.Z.X }, .Y = Vec3{ basis.X.Y, basis.Y.Y, basis.Z.Y }, .Z = Vec3{ basis.X.Z, basis.Y.Z, basis.Z.Z } };
    }

    // return: The vector turned by an angle about a unit axis (Rodrigues).
    auto RotateAbout(const Vec3& vector, const Vec3& axis, float angle) -> Vec3
    {
        const float cosine{ std::cos(angle) };
        const float sine{ std::sin(angle) };
        return Add(Add(Scale(vector, cosine), Scale(Cross(axis, vector), sine)), Scale(axis, Dot(axis, vector) * (1.0f - cosine)));
    }

    auto Rotation(const Vec3& axis, float angle) -> Basis
    {
        return Basis{ .X = RotateAbout(Vec3{ 1.0f, 0.0f, 0.0f }, axis, angle), .Y = RotateAbout(Vec3{ 0.0f, 1.0f, 0.0f }, axis, angle),
            .Z = RotateAbout(Vec3{ 0.0f, 0.0f, 1.0f }, axis, angle) };
    }

    // return: The frame whose first axis is along first and whose second axis is the part of second across it.
    auto FrameOf(const Vec3& first, const Vec3& second) -> Basis
    {
        const Vec3 x{ Normalize(first, Vec3{ 1.0f, 0.0f, 0.0f }) };
        Vec3 across{ Subtract(second, Scale(x, Dot(second, x))) };
        if (Length(across) < k_PoseEpsilon) across = Cross(Vec3{ 0.0f, 0.0f, 1.0f }, x);
        if (Length(across) < k_PoseEpsilon) across = Cross(Vec3{ 0.0f, 1.0f, 0.0f }, x);
        const Vec3 y{ Normalize(across, Vec3{ 0.0f, 1.0f, 0.0f }) };
        return Basis{ .X = x, .Y = y, .Z = Cross(x, y) };
    }

    // return: The rotation that takes the frame of two directions to the frame of two others.
    auto Between(const Vec3& fromFirst, const Vec3& fromSecond, const Vec3& toFirst, const Vec3& toSecond) -> Basis
    {
        return Multiply(FrameOf(toFirst, toSecond), Transpose(FrameOf(fromFirst, fromSecond)));
    }

    // return: The angle of the twist about a unit axis inside a rotation (its quaternion split into a twist about the axis and a swing), in (-pi, pi].
    auto TwistAbout(const Basis& rotation, const Vec3& axis) -> float
    {
        const float m00{ rotation.X.X };
        const float m11{ rotation.Y.Y };
        const float m22{ rotation.Z.Z };
        const float m01{ rotation.Y.X };
        const float m02{ rotation.Z.X };
        const float m10{ rotation.X.Y };
        const float m12{ rotation.Z.Y };
        const float m20{ rotation.X.Z };
        const float m21{ rotation.Y.Z };
        const float trace{ m00 + m11 + m22 };
        float w{ 1.0f };
        Vec3 v{};
        if (trace > 0.0f)
        {
            const float s{ std::sqrt(trace + 1.0f) * 2.0f };
            w = 0.25f * s;
            v = Vec3{ (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s };
        }
        else if (m00 > m11 && m00 > m22)
        {
            const float s{ std::sqrt(1.0f + m00 - m11 - m22) * 2.0f };
            w = (m21 - m12) / s;
            v = Vec3{ 0.25f * s, (m01 + m10) / s, (m02 + m20) / s };
        }
        else if (m11 > m22)
        {
            const float s{ std::sqrt(1.0f + m11 - m00 - m22) * 2.0f };
            w = (m02 - m20) / s;
            v = Vec3{ (m01 + m10) / s, 0.25f * s, (m12 + m21) / s };
        }
        else
        {
            const float s{ std::sqrt(1.0f + m22 - m00 - m11) * 2.0f };
            w = (m10 - m01) / s;
            v = Vec3{ (m02 + m20) / s, (m12 + m21) / s, 0.25f * s };
        }

        float angle{ 2.0f * std::atan2(Dot(v, axis), w) };
        if (angle > std::numbers::pi_v<float>) angle -= k_TwoPi;
        if (angle <= -std::numbers::pi_v<float>) angle += k_TwoPi;
        return angle;
    }

    // return: The matrix of b taken through a (a after b, as ComposeSkin composes a node and its inverse).
    auto Compose(const BoneMatrix& a, const BoneMatrix& b) -> BoneMatrix
    {
        BoneMatrix composed{};
        composed.Scale = a.Scale * b.Scale;
        const Basis turn{ BasisOf(a) };
        for (std::size_t axis{ 0 }; axis < 3; ++axis) SetAxis(composed, axis, Apply(turn, AxisOf(b, axis)));
        SetPosition(composed, Add(Scale(Apply(turn, PositionOf(b)), a.Scale), PositionOf(a)));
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

    // return: A point of the space of the matrix in the space it is in (the arithmetic of the engine: s * R * v + t).
    auto MovePoint(const BoneMatrix& matrix, const Vec3& point) -> Vec3
    {
        return Add(Scale(Apply(BasisOf(matrix), point), matrix.Scale), PositionOf(matrix));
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
    auto TurnBranch(std::span<BoneMatrix> nodes, std::span<const std::int16_t> parents, std::int16_t root, const Vec3& pivot, const Basis& turn) -> void
    {
        for (std::size_t index{ 0 }; index < nodes.size(); ++index)
        {
            if (!IsUnder(parents, static_cast<std::int16_t>(index), root)) continue;

            BoneMatrix& node{ nodes[index] };
            for (std::size_t axis{ 0 }; axis < 3; ++axis) SetAxis(node, axis, Apply(turn, AxisOf(node, axis)));
            SetPosition(node, Add(pivot, Apply(turn, Subtract(PositionOf(node), pivot))));
        }
    }

    // Gives a node the axes asked, turning its branch about its own position.
    auto SetBranch(std::span<BoneMatrix> nodes, std::span<const std::int16_t> parents, std::int16_t node, const Basis& wanted) -> void
    {
        const BoneMatrix& current{ nodes[static_cast<std::size_t>(node)] };
        TurnBranch(nodes, parents, node, PositionOf(current), Multiply(wanted, Transpose(BasisOf(current))));
    }

    // Puts a node where the rest pose has it from its parent (position and axes), its branch left as it is.
    auto PlaceAtRest(std::span<BoneMatrix> nodes, std::span<const BoneMatrix> rest, std::int16_t parent, std::int16_t node) -> void
    {
        const auto from{ static_cast<std::size_t>(parent) };
        nodes[static_cast<std::size_t>(node)] = Compose(Compose(nodes[from], Invert(rest[from])), rest[static_cast<std::size_t>(node)]);
    }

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

    // return: The arm of one side in the rest pose (side 1 left, -1 right).
    auto RestOfArm(std::span<const std::int16_t> parents, std::span<const BoneMatrix> rest, std::int16_t chest, std::int16_t upper, std::int16_t fore,
        std::int16_t hand, float side) -> ArmRest
    {
        const auto restAt = [&](std::int16_t node) -> Vec3 { return PositionOf(rest[static_cast<std::size_t>(node)]); };
        const std::size_t count{ parents.size() };
        std::vector<bool> isLeaf(count, true);
        for (const std::int16_t parent : parents)
        {
            if (IsNode(parent, count)) isLeaf[static_cast<std::size_t>(parent)] = false;
        }

        ArmRest arm{};
        arm.Upper = Subtract(restAt(fore), restAt(upper));
        arm.Fore = Subtract(restAt(hand), restAt(fore));
        const Vec3 bend{ Cross(Normalize(arm.Upper), Normalize(arm.Fore)) };
        arm.Hinge = Length(bend) > k_MinRestBend ? Normalize(bend) : Normalize(Cross(arm.Upper, Vec3{ 1.0f, 0.0f, 0.0f }), Vec3{ 0.0f, 0.0f, -side });

        Vec3 tips{};
        std::size_t fingers{ 0 };
        const float foreLength{ Length(arm.Fore) };
        for (std::size_t index{ 0 }; index < count; ++index)
        {
            const auto node{ static_cast<std::int16_t>(index) };
            if (node == hand || !IsUnder(parents, node, hand)) continue;
            arm.HandBranch.push_back(node);
            if (!isLeaf[index] || Length(Subtract(restAt(node), restAt(hand))) < k_FingerShare * foreLength) continue;
            tips = Add(tips, restAt(node));
            ++fingers;
        }
        arm.Fingers = fingers == 0 ? Normalize(arm.Fore) : Normalize(Subtract(Scale(tips, 1.0f / static_cast<float>(fingers)), restAt(hand)), Normalize(arm.Fore));
        // The palm faces the body in the rest pose (measured on the spartan of Reach: the fingers spread forward and back, the thumb on the inner side).
        const Vec3 inward{ 0.0f, -side, 0.0f };
        arm.Palm = Normalize(Subtract(inward, Scale(arm.Fingers, Dot(inward, arm.Fingers))), Vec3{ 1.0f, 0.0f, 0.0f });
        // Parents come before children in the branch, so a finger is placed after the joint it hangs from.
        std::ranges::stable_sort(arm.HandBranch, std::less{}, [&](std::int16_t node) { return PathTo(parents, node).size(); });

        const std::int16_t clavicle{ parents[static_cast<std::size_t>(upper)] };
        if (IsNode(clavicle, count) && clavicle != chest) arm.Clavicle = clavicle;
        for (std::size_t index{ 0 }; index < count; ++index)
        {
            const auto node{ static_cast<std::int16_t>(index) };
            if (!isLeaf[index]) continue;
            if (parents[index] == upper && node != fore) arm.UpperLeaves.push_back(node);
            if (parents[index] == fore && node != hand) arm.Twists.push_back(node);
        }
        return arm;
    }

    // return: The hand bent at the wrist toward its palm and then tilted toward its thumb, each about the axes the hand has by then.
    // param side: 1 for the left hand and -1 for the right one, whose thumb is on the other side of the same palm and fingers.
    auto BendHand(const HandGoal& hand, float side, float bend, float tilt) -> HandGoal
    {
        if (bend == 0.0f && tilt == 0.0f) return hand;

        const Basis frame{ FrameOf(hand.Fingers, hand.Palm) };
        const Vec3 fingers{ Add(Scale(frame.X, std::cos(bend)), Scale(frame.Y, std::sin(bend))) };
        const Vec3 palm{ Subtract(Scale(frame.Y, std::cos(bend)), Scale(frame.X, std::sin(bend))) };
        const Vec3 thumb{ Scale(Cross(palm, fingers), side) };
        return HandGoal{ .Fingers = Add(Scale(fingers, std::cos(tilt)), Scale(thumb, std::sin(tilt))), .Palm = palm };
    }

    // return: Where the arms and the head go for the pose at a time, in the frame of the model.
    auto GoalOf(const GhostPoseOptions& options, const Proportions& measures, double seconds) -> PoseGoal
    {
        PoseGoal goal{};
        double cycles{ 0.0 };
        if (options.CycleSeconds > k_PoseEpsilon) cycles = seconds / static_cast<double>(options.CycleSeconds);
        const float phase{ static_cast<float>(cycles - std::floor(cycles)) * k_TwoPi };
        const float roll{ options.HandRollDegrees * k_DegreesToRadians };

        for (std::size_t index{ 0 }; index < 2; ++index)
        {
            const float side{ index == 0 ? 1.0f : -1.0f };
            const auto mirror = [&](const Vec3& value) -> Vec3 { return Vec3{ value.X, side * value.Y, value.Z }; };
            ArmGoal& arm{ goal.Arms[index] };
            if (options.Kind == PoseKind::SixSeven)
            {
                const float lift{ side * options.Amplitude * measures.Fore * std::sin(phase) };
                arm.Wrist = Add(measures.Shoulders[index], Vec3{ k_SixSevenWrist.X * measures.Fore, side * k_SixSevenWrist.Y * measures.ShoulderHalf,
                    (k_SixSevenWrist.Z * measures.Upper) + lift });
                arm.Pole = mirror(k_SixSevenPole);
                arm.Straight.Fingers = mirror(k_SixSevenFingers);
                arm.Straight.Palm = mirror(k_SixSevenPalm);
            }
            else
            {
                arm.Wrist = Add(measures.HeadJoint, Vec3{ k_BraidsWrist.X * measures.Fore, side * k_BraidsWrist.Y * measures.ShoulderHalf,
                    k_BraidsWrist.Z * measures.Fore });
                arm.Pole = mirror(k_BraidsPole);
                arm.Straight.Fingers = mirror(k_BraidsFingers);
                arm.Straight.Palm = mirror(k_BraidsPalm);
            }

            arm.Wrist = Add(arm.Wrist, Vec3{ options.HandForward * measures.Fore, side * options.HandWidth * measures.ShoulderHalf,
                options.HandHeight * measures.Fore });
            arm.Straight.Fingers = Normalize(arm.Straight.Fingers);
            arm.Straight.Palm = RotateAbout(arm.Straight.Palm, arm.Straight.Fingers, side * roll);
            arm.Hand = BendHand(arm.Straight, side, options.HandBendDegrees * k_DegreesToRadians, options.HandSideDegrees * k_DegreesToRadians);
        }

        goal.TiltDegrees = options.HeadTiltDegrees + (options.Kind == PoseKind::SixSeven ? k_SixSevenNodDegrees * std::sin(2.0f * phase) : k_BraidsTiltDegrees);
        return goal;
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

    auto PlaceOf(const Vec3& position, float yawDegrees) -> BoneMatrix
    {
        const float yaw{ yawDegrees * k_DegreesToRadians };
        BoneMatrix place{ .Scale = 1.0f };
        SetAxis(place, 0, Vec3{ std::cos(yaw), std::sin(yaw), 0.0f });
        SetAxis(place, 1, Vec3{ -std::sin(yaw), std::cos(yaw), 0.0f });
        SetAxis(place, 2, Vec3{ 0.0f, 0.0f, 1.0f });
        SetPosition(place, position);
        return place;
    }

    auto PlaceRest(std::span<const BoneMatrix> rest, const Vec3& position, float yawDegrees) -> std::vector<BoneMatrix>
    {
        const BoneMatrix place{ PlaceOf(position, yawDegrees) };
        std::vector<BoneMatrix> nodes{};
        nodes.reserve(rest.size());
        for (const BoneMatrix& node : rest) nodes.push_back(Compose(place, node));
        return nodes;
    }

    auto FindPoseRig(std::span<const std::int16_t> parents, std::span<const BoneMatrix> rest) -> PoseRig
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

    auto IsAnimatedPose(PoseKind kind) -> bool
    {
        return kind == PoseKind::SixSeven;
    }

    auto NeedsPosing(std::span<const ActorPlacement> actors, bool isLoggingSkeleton) -> bool
    {
        return isLoggingSkeleton ||
            std::ranges::any_of(actors, [](const ActorPlacement& actor) { return actor.Motion == ActorMotion::Clip || actor.Pose.Kind != PoseKind::None; });
    }

    auto ApplyGhostPose(const PoseRig& rig, std::span<const std::int16_t> parents, std::span<const BoneMatrix> rest, const GhostPoseOptions& options,
        double seconds, std::span<BoneMatrix> nodes) -> void
    {
        const std::size_t count{ nodes.size() };
        if (!rig.IsValid || options.Kind == PoseKind::None || parents.size() != count || rest.size() != count || !IsNode(rig.Chest, count)) return;
        for (std::size_t role{ 0 }; role < RoleIndex(PoseRole::Neck); ++role)
        {
            if (!IsNode(rig.Nodes[role], count)) return;
        }

        const auto restAt = [&](std::int16_t node) -> Vec3 { return PositionOf(rest[static_cast<std::size_t>(node)]); };
        const auto nodeOf = [&](PoseRole role) -> std::int16_t
        {
            const std::int16_t node{ rig.Nodes[RoleIndex(role)] };
            return IsNode(node, count) ? node : k_NoPoseNode;
        };

        // The frame of the model as the chest carries it now: the goals, given in the rest pose, are measured in it, and a joint set by the pose gets its rest
        // axes taken through it and then turned (Wanted).
        const BoneMatrix chestFrame{ Compose(nodes[static_cast<std::size_t>(rig.Chest)], Invert(rest[static_cast<std::size_t>(rig.Chest)])) };
        const Basis chestTurn{ BasisOf(chestFrame) };
        const float scale{ std::abs(chestFrame.Scale) };
        const auto wanted = [&](std::int16_t node, const Basis& turn) -> Basis { return Multiply(turn, Multiply(chestTurn, BasisOf(rest[static_cast<std::size_t>(node)]))); };
        const auto world = [&](const Vec3& direction) -> Vec3 { return Apply(chestTurn, direction); };
        const Vec3 chestLeft{ Normalize(world(Vec3{ 0.0f, 1.0f, 0.0f }), Vec3{ 0.0f, 1.0f, 0.0f }) };

        const std::array<std::array<std::int16_t, 3>, 2> arms{ { { nodeOf(PoseRole::LeftUpperArm), nodeOf(PoseRole::LeftForearm), nodeOf(PoseRole::LeftHand) },
            { nodeOf(PoseRole::RightUpperArm), nodeOf(PoseRole::RightForearm), nodeOf(PoseRole::RightHand) } } };
        const std::int16_t neck{ nodeOf(PoseRole::Neck) };
        const std::int16_t head{ nodeOf(PoseRole::Head) };
        const std::int16_t anchor{ head != k_NoPoseNode ? head : neck };

        Proportions measures{};
        measures.Shoulders = { restAt(arms[0][0]), restAt(arms[1][0]) };
        measures.ShoulderHalf = 0.5f * (std::abs(measures.Shoulders[0].Y - restAt(rig.Chest).Y) + std::abs(measures.Shoulders[1].Y - restAt(rig.Chest).Y));
        measures.Upper = Length(Subtract(restAt(arms[0][1]), restAt(arms[0][0])));
        measures.Fore = Length(Subtract(restAt(arms[0][2]), restAt(arms[0][1])));
        measures.HeadJoint = anchor != k_NoPoseNode ? restAt(anchor) : Add(restAt(rig.Chest), Vec3{ 0.0f, 0.0f, k_HeadAboveChest * measures.Upper });
        const PoseGoal goal{ GoalOf(options, measures, seconds) };

        const float tilt{ -goal.TiltDegrees * k_DegreesToRadians };
        if (neck != k_NoPoseNode)
        {
            const bool isHeadApart{ head != k_NoPoseNode && head != neck };
            SetBranch(nodes, parents, neck, wanted(neck, Rotation(chestLeft, isHeadApart ? tilt * k_NeckTiltShare : tilt)));
            if (isHeadApart) SetBranch(nodes, parents, head, wanted(head, Rotation(chestLeft, tilt)));
        }

        for (std::size_t index{ 0 }; index < 2; ++index)
        {
            const float side{ index == 0 ? 1.0f : -1.0f };
            const auto [upper, fore, hand] { arms[index] };
            const ArmRest armRest{ RestOfArm(parents, rest, rig.Chest, upper, fore, hand, side) };
            const ArmGoal& armGoal{ goal.Arms[index] };

            // The clavicle takes a share of the turn from the arm of the rest pose to the arm of the goal, so the shoulder rises with the hand.
            if (armRest.Clavicle != k_NoPoseNode)
            {
                const Vec3 from{ Normalize(Subtract(restAt(hand), restAt(upper))) };
                const Vec3 to{ Normalize(Subtract(armGoal.Wrist, restAt(upper))) };
                const Vec3 crossed{ Cross(from, to) };
                const float sine{ Length(crossed) };
                const Basis turn{ sine > k_PoseEpsilon ? Rotation(Normalize(world(Scale(crossed, 1.0f / sine))), std::atan2(sine, Dot(from, to)) * options.ClavicleShare)
                    : Basis{} };
                SetBranch(nodes, parents, armRest.Clavicle, wanted(armRest.Clavicle, turn));
            }

            // Two bone inverse kinematics: the elbow on the circle where both bones meet, on the side of the pole.
            const float upperLength{ Length(armRest.Upper) * scale };
            const float foreLength{ Length(armRest.Fore) * scale };
            const Vec3 shoulder{ PositionOf(nodes[static_cast<std::size_t>(upper)]) };
            const Vec3 wrist{ MovePoint(chestFrame, armGoal.Wrist) };
            const Vec3 pole{ Normalize(world(armGoal.Pole), chestLeft) };
            const Vec3 direction{ Normalize(Subtract(wrist, shoulder), pole) };
            const float shortest{ std::abs(upperLength - foreLength) + k_PoseEpsilon };
            const float distance{ std::clamp(Length(Subtract(wrist, shoulder)), shortest, (std::max)((upperLength + foreLength) * k_MaxReach, shortest + k_PoseEpsilon)) };
            const float along{ ((upperLength * upperLength) - (foreLength * foreLength) + (distance * distance)) / (2.0f * distance) };
            const float out{ std::sqrt((std::max)((upperLength * upperLength) - (along * along), 0.0f)) };
            const Vec3 bend{ Normalize(Subtract(pole, Scale(direction, Dot(pole, direction))), chestLeft) };
            const Vec3 elbow{ Add(Add(shoulder, Scale(direction, along)), Scale(bend, out)) };

            // The upper arm and the forearm keep the elbow bending about its own hinge: each bone gets the frame of its direction and the hinge.
            const Vec3 restHinge{ world(armRest.Hinge) };
            const Vec3 upperTo{ Subtract(elbow, shoulder) };
            const Vec3 hinge{ Normalize(Cross(upperTo, Subtract(wrist, elbow)), restHinge) };
            SetBranch(nodes, parents, upper, wanted(upper, Between(world(armRest.Upper), restHinge, upperTo, hinge)));
            for (const std::int16_t leaf : armRest.UpperLeaves) PlaceAtRest(nodes, rest, upper, leaf);

            const Vec3 elbowNow{ PositionOf(nodes[static_cast<std::size_t>(fore)]) };
            const Vec3 foreTo{ Subtract(wrist, elbowNow) };
            const Vec3 foreHinge{ Normalize(Cross(Subtract(elbowNow, shoulder), foreTo), hinge) };
            SetBranch(nodes, parents, fore, wanted(fore, Between(world(armRest.Fore), restHinge, foreTo, foreHinge)));

            // The hand to its fingers and palm. The twist bones of the forearm take half of the twist about the forearm of the hand before it bends, so bending
            // the wrist never turns them.
            const auto handOf = [&](const HandGoal& goalOfHand) -> Basis
            {
                return wanted(hand, Between(world(armRest.Fingers), world(armRest.Palm), world(goalOfHand.Fingers), world(goalOfHand.Palm)));
            };
            const Basis foreTurn{ Multiply(BasisOf(nodes[static_cast<std::size_t>(fore)]), Transpose(BasisOf(rest[static_cast<std::size_t>(fore)]))) };
            const Basis handKept{ Multiply(foreTurn, BasisOf(rest[static_cast<std::size_t>(hand)])) };
            const Vec3 foreAxis{ Normalize(Subtract(PositionOf(nodes[static_cast<std::size_t>(hand)]), elbowNow), Normalize(foreTo)) };
            const float twist{ TwistAbout(Multiply(handOf(armGoal.Straight), Transpose(handKept)), foreAxis) };
            for (const std::int16_t leaf : armRest.Twists)
            {
                PlaceAtRest(nodes, rest, fore, leaf);
                TurnBranch(nodes, parents, leaf, PositionOf(nodes[static_cast<std::size_t>(leaf)]), Rotation(foreAxis, twist * k_TwistShare));
            }

            SetBranch(nodes, parents, hand, handOf(armGoal.Hand));
            // The fingers open as in the rest pose.
            for (const std::int16_t finger : armRest.HandBranch) PlaceAtRest(nodes, rest, parents[static_cast<std::size_t>(finger)], finger);
        }
    }

    auto DescribeSkeleton(std::span<const std::int16_t> parents, std::span<const std::uint32_t> names, std::span<const BoneMatrix> rest, const PoseRig& rig,
        const ResolveNameFunction& resolveName) -> std::vector<std::string>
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

            const std::uint32_t stringId{ index < names.size() ? names[index] : 0u };
            std::string name{};
            if (resolveName && index < names.size()) name = resolveName(stringId);
            if (name.empty()) name = std::format("{:08X}", stringId);

            const Vec3 position{ index < rest.size() ? PositionOf(rest[index]) : Vec3{} };
            lines.push_back(std::format("node {} parent {} children {} name {} rest ({:.3f}, {:.3f}, {:.3f}){}", index, parents[index], children[index],
                name, position.X, position.Y, position.Z, roles));
        }

        std::string nodes{};
        for (std::size_t role{ 0 }; role < k_PoseRoleCount; ++role) nodes += std::format("{}{}", role == 0 ? "" : " ", rig.Nodes[role]);
        lines.push_back(std::format("rig {}: chest {}, nodes {} (left upper arm, forearm, hand, right upper arm, forearm, hand, neck, head){}", rig.IsValid ? "valid" :
            "not valid", rig.Chest, nodes, rig.Reason.empty() ? std::string{} : std::format(", {}", rig.Reason)));
        return lines;
    }
}