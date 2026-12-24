#include <gtest/gtest.h>

import Blam.Layout.Object.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

// POSE.1, custom poses of the ghosts: the rest pose from the inverses, the rig found on a hand-made skeleton (a clavicle, a twist bone off the arm, two fingers
// per hand) and refused on broken ones, the braids pose (bones keep their lengths and their axes stay a rotation, the wrists end beside the head, the elbows out, the
// fingers up) and the 67 animation (the hands go up and down in turns, fingers forward and palms up).

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Engine::Render::DrawCapture::System::ApplyGhostPose;
    using Engine::Render::DrawCapture::System::ComposeSkin;
    using Engine::Render::DrawCapture::System::DescribeSkeleton;
    using Engine::Render::DrawCapture::System::FindPoseRig;
    using Engine::Render::DrawCapture::System::IsAnimatedPose;
    using Engine::Render::DrawCapture::System::RestPose;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using Engine::Render::DrawCapture::Type::PoseRig;
    using Engine::Render::DrawCapture::Type::PoseRole;
    using Engine::Render::DrawCapture::Type::k_NoPoseNode;
    using Engine::Render::DrawCapture::Type::k_PoseRoleCount;

    constexpr float k_Near{ 1.0e-4f };
    constexpr std::array<std::int16_t, k_PoseRoleCount> k_NoForced{ k_NoPoseNode, k_NoPoseNode, k_NoPoseNode, k_NoPoseNode, k_NoPoseNode, k_NoPoseNode,
        k_NoPoseNode, k_NoPoseNode };

    // A node turned 0.5 rad about up (so the axes of the nodes are not the ones of the model) at a place.
    auto Turned(float x, float y, float z) -> BoneMatrix
    {
        const float c{ std::cos(0.5f) };
        const float s{ std::sin(0.5f) };
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { c, s, 0, -s, c, 0, 0, 0, 1 }, .Translation = { x, y, z } };
    }

    // The inverse of a node matrix with scale 1: the transposed rotation and the position taken back through it.
    auto Inverse(const BoneMatrix& node) -> BoneMatrix
    {
        const auto& r{ node.Rotation };
        const auto& t{ node.Translation };
        BoneMatrix inverse{ .Scale = 1.0f, .Rotation = { r[0], r[3], r[6], r[1], r[4], r[7], r[2], r[5], r[8] } };
        for (std::size_t row{ 0 }; row < 3; ++row) inverse.Translation[row] = -(r[row * 3] * t[0] + r[(row * 3) + 1] * t[1] + r[(row * 3) + 2] * t[2]);
        return inverse;
    }

    struct Skeleton
    {
        std::vector<std::int16_t> Parents{};
        std::vector<BoneMatrix> Rest{};

        auto Add(std::int16_t parent, float x, float y, float z) -> std::int16_t
        {
            Parents.push_back(parent);
            Rest.push_back(Turned(x, y, z));
            return static_cast<std::int16_t>(Parents.size() - 1);
        }
    };

    // Root 0, pelvis 1, legs 2 to 7, spine 8, chest 9, neck 10, head 11, then each arm (left first): clavicle, upper arm, twist (a leaf), forearm, hand and two
    // fingers. The arms are out to the sides as in a T pose.
    auto MakeSkeleton() -> Skeleton
    {
        Skeleton skeleton{};
        skeleton.Add(-1, 0.0f, 0.0f, 0.0f);
        skeleton.Add(0, 0.0f, 0.0f, 0.10f);
        skeleton.Add(1, 0.0f, 0.02f, 0.10f);
        skeleton.Add(1, 0.0f, -0.02f, 0.10f);
        skeleton.Add(2, 0.0f, 0.02f, 0.05f);
        skeleton.Add(3, 0.0f, -0.02f, 0.05f);
        skeleton.Add(4, 0.0f, 0.02f, 0.005f);
        skeleton.Add(5, 0.0f, -0.02f, 0.005f);
        skeleton.Add(1, 0.0f, 0.0f, 0.12f);
        skeleton.Add(8, 0.0f, 0.0f, 0.15f);
        skeleton.Add(9, 0.0f, 0.0f, 0.18f);
        skeleton.Add(10, 0.0f, 0.0f, 0.19f);
        for (const float side : { 1.0f, -1.0f })
        {
            const std::int16_t clavicle{ skeleton.Add(9, 0.0f, side * 0.01f, 0.165f) };
            const std::int16_t upper{ skeleton.Add(clavicle, 0.0f, side * 0.04f, 0.165f) };
            skeleton.Add(upper, 0.0f, side * 0.055f, 0.165f);
            const std::int16_t fore{ skeleton.Add(upper, 0.0f, side * 0.07f, 0.165f) };
            const std::int16_t hand{ skeleton.Add(fore, 0.0f, side * 0.10f, 0.165f) };
            skeleton.Add(hand, 0.0f, side * 0.115f, 0.165f);
            skeleton.Add(hand, 0.01f, side * 0.11f, 0.165f);
        }
        return skeleton;
    }

    auto PositionOf(const BoneMatrix& node) -> std::array<float, 3>
    {
        return node.Translation;
    }

    auto Distance(const std::array<float, 3>& a, const std::array<float, 3>& b) -> float
    {
        return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
    }

    // The point of world space in the frame of a placement with scale 1 (its transposed rotation).
    auto IntoPlace(const BoneMatrix& place, const std::array<float, 3>& point) -> std::array<float, 3>
    {
        const std::array<float, 3> offset{ point[0] - place.Translation[0], point[1] - place.Translation[1], point[2] - place.Translation[2] };
        std::array<float, 3> local{};
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            local[axis] = place.Rotation[axis * 3] * offset[0] + place.Rotation[(axis * 3) + 1] * offset[1] + place.Rotation[(axis * 3) + 2] * offset[2];
        }
        return local;
    }

    // The skeleton placed in the world: a quarter turn about up at (5, 5, 1).
    auto Place() -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 0, 1, 0, -1, 0, 0, 0, 0, 1 }, .Translation = { 5.0f, 5.0f, 1.0f } };
    }

    auto PlaceAll(const std::vector<BoneMatrix>& rest) -> std::vector<BoneMatrix>
    {
        const BoneMatrix place{ Place() };
        std::vector<BoneMatrix> nodes{};
        for (const BoneMatrix& node : rest)
        {
            BoneMatrix placed{ .Scale = 1.0f };
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                for (std::size_t lane{ 0 }; lane < 3; ++lane)
                {
                    placed.Rotation[(axis * 3) + lane] = place.Rotation[lane] * node.Rotation[axis * 3] + place.Rotation[3 + lane] * node.Rotation[(axis * 3) + 1] +
                        place.Rotation[6 + lane] * node.Rotation[(axis * 3) + 2];
                }
                placed.Translation[axis] = place.Rotation[axis] * node.Translation[0] + place.Rotation[3 + axis] * node.Translation[1] +
                    place.Rotation[6 + axis] * node.Translation[2] + place.Translation[axis];
            }
            nodes.push_back(placed);
        }
        return nodes;
    }

    auto Unit(const std::array<float, 3>& vector) -> std::array<float, 3>
    {
        const float length{ std::hypot(vector[0], vector[1], vector[2]) };
        return { vector[0] / length, vector[1] / length, vector[2] / length };
    }

    // The direction of the fingers of a hand in the frame of the placement: from the hand to the middle of its two fingers.
    auto FingersOf(const std::vector<BoneMatrix>& nodes, std::size_t hand) -> std::array<float, 3>
    {
        const BoneMatrix place{ Place() };
        const std::array<float, 3> wrist{ IntoPlace(place, PositionOf(nodes[hand])) };
        const std::array<float, 3> first{ IntoPlace(place, PositionOf(nodes[hand + 1])) };
        const std::array<float, 3> second{ IntoPlace(place, PositionOf(nodes[hand + 2])) };
        return Unit({ (first[0] + second[0]) * 0.5f - wrist[0], (first[1] + second[1]) * 0.5f - wrist[1], (first[2] + second[2]) * 0.5f - wrist[2] });
    }

    auto RestOf(const Skeleton& skeleton) -> std::vector<BoneMatrix>
    {
        std::vector<BoneMatrix> inverses{};
        for (const BoneMatrix& node : skeleton.Rest) inverses.push_back(Inverse(node));
        return RestPose(inverses);
    }
}

TEST(GhostPoseTests, RestPoseInvertsTheInverses)
{
    const Skeleton skeleton{ MakeSkeleton() };
    std::vector<BoneMatrix> inverses{};
    for (const BoneMatrix& node : skeleton.Rest) inverses.push_back(Inverse(node));

    const std::vector<BoneMatrix> rest{ RestPose(inverses) };
    ASSERT_EQ(rest.size(), skeleton.Rest.size());
    for (std::size_t index{ 0 }; index < rest.size(); ++index)
    {
        const std::array<float, 12> skin{ ComposeSkin(rest[index], inverses[index]) };
        const std::array<float, 12> identity{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
        for (std::size_t value{ 0 }; value < skin.size(); ++value) EXPECT_NEAR(skin[value], identity[value], k_Near) << "node " << index << " float " << value;
    }
}

TEST(GhostPoseTests, RigFindsArmsNeckAndHead)
{
    const Skeleton skeleton{ MakeSkeleton() };
    const PoseRig rig{ FindPoseRig(skeleton.Parents, RestOf(skeleton), k_NoForced) };

    ASSERT_TRUE(rig.IsValid) << rig.Reason;
    EXPECT_EQ(rig.Chest, 9);
    const std::array<std::int16_t, k_PoseRoleCount> expected{ 13, 15, 16, 20, 22, 23, 10, 11 };
    EXPECT_EQ(rig.Nodes, expected);
}

TEST(GhostPoseTests, RigTakesForcedNodes)
{
    const Skeleton skeleton{ MakeSkeleton() };
    std::array<std::int16_t, k_PoseRoleCount> forced{ k_NoForced };
    forced[static_cast<std::size_t>(PoseRole::Head)] = 10;
    const PoseRig rig{ FindPoseRig(skeleton.Parents, RestOf(skeleton), forced) };

    ASSERT_TRUE(rig.IsValid) << rig.Reason;
    EXPECT_EQ(rig.Nodes[static_cast<std::size_t>(PoseRole::Head)], 10);

    forced[static_cast<std::size_t>(PoseRole::Head)] = 99;
    EXPECT_FALSE(FindPoseRig(skeleton.Parents, RestOf(skeleton), forced).IsValid);
}

TEST(GhostPoseTests, RigRefusesBrokenSkeletons)
{
    Skeleton skeleton{ MakeSkeleton() };
    std::vector<BoneMatrix> rest{ RestOf(skeleton) };

    std::vector<std::int16_t> looping{ skeleton.Parents };
    looping[1] = 9;
    EXPECT_FALSE(FindPoseRig(looping, rest, k_NoForced).IsValid);

    std::vector<std::int16_t> outOfRange{ skeleton.Parents };
    outOfRange[4] = 200;
    EXPECT_FALSE(FindPoseRig(outOfRange, rest, k_NoForced).IsValid);

    rest.pop_back();
    EXPECT_FALSE(FindPoseRig(skeleton.Parents, rest, k_NoForced).IsValid);
}

TEST(GhostPoseTests, BraidsPutsTheWristsBesideTheHead)
{
    const Skeleton skeleton{ MakeSkeleton() };
    const std::vector<BoneMatrix> rest{ RestOf(skeleton) };
    const PoseRig rig{ FindPoseRig(skeleton.Parents, rest, k_NoForced) };
    ASSERT_TRUE(rig.IsValid) << rig.Reason;

    const std::vector<BoneMatrix> before{ PlaceAll(rest) };
    std::vector<BoneMatrix> nodes{ before };
    const GhostPoseOptions options{ .Kind = PoseKind::Braids };
    ApplyGhostPose(rig, skeleton.Parents, rest, options, 0.0, nodes);

    // Every bone keeps its length and every node a rotation (orthonormal, not mirrored).
    for (std::size_t index{ 1 }; index < nodes.size(); ++index)
    {
        const auto parent{ static_cast<std::size_t>(skeleton.Parents[index]) };
        EXPECT_NEAR(Distance(PositionOf(nodes[index]), PositionOf(nodes[parent])), Distance(PositionOf(before[index]), PositionOf(before[parent])), k_Near);

        const auto& r{ nodes[index].Rotation };
        EXPECT_NEAR(r[0] * r[3] + r[1] * r[4] + r[2] * r[5], 0.0f, k_Near);
        EXPECT_NEAR(r[0] * r[6] + r[1] * r[7] + r[2] * r[8], 0.0f, k_Near);
        const float facing{ (r[1] * r[5] - r[2] * r[4]) * r[6] + (r[2] * r[3] - r[0] * r[5]) * r[7] + (r[0] * r[4] - r[1] * r[3]) * r[8] };
        EXPECT_NEAR(facing, 1.0f, k_Near);
    }

    // The legs, the spine and the joints of the clavicles do not move. The shoulders rise with the clavicles.
    for (const std::size_t still : { 0, 1, 4, 6, 9, 12, 19 }) EXPECT_NEAR(Distance(PositionOf(nodes[still]), PositionOf(before[still])), 0.0f, k_Near) << still;
    EXPECT_GT(PositionOf(nodes[13])[2] - PositionOf(before[13])[2], 0.0f);

    // The wrists at the target: over the head joint, a little forward, out by 0.6 of the half shoulder width (0.04), the elbows out past the shoulders and up.
    const BoneMatrix place{ Place() };
    const std::array<float, 3> leftWrist{ IntoPlace(place, PositionOf(nodes[16])) };
    const std::array<float, 3> rightWrist{ IntoPlace(place, PositionOf(nodes[23])) };
    EXPECT_NEAR(leftWrist[0], 0.003f, k_Near);
    EXPECT_NEAR(leftWrist[1], 0.024f, k_Near);
    EXPECT_NEAR(leftWrist[2], 0.1945f, k_Near);
    EXPECT_NEAR(rightWrist[1], -0.024f, k_Near);
    EXPECT_NEAR(rightWrist[2], 0.1945f, k_Near);

    const std::array<float, 3> leftElbow{ IntoPlace(place, PositionOf(nodes[15])) };
    const std::array<float, 3> rightElbow{ IntoPlace(place, PositionOf(nodes[22])) };
    EXPECT_GT(leftElbow[1], 0.04f);
    EXPECT_LT(rightElbow[1], -0.04f);
    EXPECT_GT(leftElbow[2], 0.165f);

    // The head turned up: the head joint went back a little and up stays up.
    EXPECT_LT(IntoPlace(place, PositionOf(nodes[11]))[0], 0.0f);

    // The fingers point up.
    EXPECT_GT(FingersOf(nodes, 16)[2], 0.8f);
    EXPECT_GT(FingersOf(nodes, 23)[2], 0.8f);
}

TEST(GhostPoseTests, SixSevenMovesTheHandsInTurns)
{
    const Skeleton skeleton{ MakeSkeleton() };
    const std::vector<BoneMatrix> rest{ RestOf(skeleton) };
    const PoseRig rig{ FindPoseRig(skeleton.Parents, rest, k_NoForced) };
    ASSERT_TRUE(rig.IsValid) << rig.Reason;
    EXPECT_TRUE(IsAnimatedPose(PoseKind::SixSeven));
    EXPECT_FALSE(IsAnimatedPose(PoseKind::Braids));

    const GhostPoseOptions options{ .Kind = PoseKind::SixSeven, .ClavicleShare = 0.0f };
    const BoneMatrix place{ Place() };
    const auto heightsAt = [&](double seconds) -> std::array<float, 2>
    {
        std::vector<BoneMatrix> nodes{ PlaceAll(rest) };
        ApplyGhostPose(rig, skeleton.Parents, rest, options, seconds, nodes);
        return { IntoPlace(place, PositionOf(nodes[16]))[2], IntoPlace(place, PositionOf(nodes[23]))[2] };
    };

    // A quarter of the cycle: the left hand up by the amplitude (0.35 forearms of 0.03) and the right one down by as much. Three quarters: the other way round.
    const std::array<float, 2> quarter{ heightsAt(options.CycleSeconds * 0.25) };
    EXPECT_NEAR(quarter[0] - quarter[1], 2.0f * 0.35f * 0.03f, k_Near);
    const std::array<float, 2> threeQuarters{ heightsAt(options.CycleSeconds * 0.75) };
    EXPECT_NEAR(threeQuarters[1] - threeQuarters[0], 2.0f * 0.35f * 0.03f, k_Near);
    const std::array<float, 2> start{ heightsAt(0.0) };
    EXPECT_NEAR(start[0], start[1], k_Near);

    // Hands in front of the body below the shoulders, fingers forward, palms up.
    std::vector<BoneMatrix> nodes{ PlaceAll(rest) };
    ApplyGhostPose(rig, skeleton.Parents, rest, options, 0.0, nodes);
    const std::array<float, 3> wrist{ IntoPlace(place, PositionOf(nodes[16])) };
    EXPECT_GT(wrist[0], 0.02f);
    EXPECT_LT(wrist[2], 0.165f);
    EXPECT_GT(FingersOf(nodes, 16)[0], 0.9f);

    // The palm of the rest pose (inward, across the fingers) taken through the turn of the hand points up.
    const std::array<float, 3> restFingers{ Unit({ 0.005f, 0.0125f, 0.0f }) };
    const std::array<float, 3> restPalm{ Unit({ restFingers[1] * restFingers[0], -1.0f + restFingers[1] * restFingers[1], 0.0f }) };
    const BoneMatrix& hand{ nodes[16] };
    const BoneMatrix& handRest{ rest[16] };
    std::array<float, 3> local{};
    for (std::size_t axis{ 0 }; axis < 3; ++axis)
    {
        local[axis] = handRest.Rotation[axis * 3] * restPalm[0] + handRest.Rotation[(axis * 3) + 1] * restPalm[1] + handRest.Rotation[(axis * 3) + 2] * restPalm[2];
    }
    std::array<float, 3> palm{};
    for (std::size_t lane{ 0 }; lane < 3; ++lane)
    {
        palm[lane] = hand.Rotation[lane] * local[0] + hand.Rotation[3 + lane] * local[1] + hand.Rotation[6 + lane] * local[2];
    }
    EXPECT_GT(palm[2], 0.9f);
}

TEST(GhostPoseTests, NoneAndInvalidRigLeaveTheNodes)
{
    const Skeleton skeleton{ MakeSkeleton() };
    const std::vector<BoneMatrix> rest{ RestOf(skeleton) };
    const PoseRig rig{ FindPoseRig(skeleton.Parents, rest, k_NoForced) };
    const std::vector<BoneMatrix> before{ PlaceAll(rest) };

    std::vector<BoneMatrix> nodes{ before };
    ApplyGhostPose(rig, skeleton.Parents, rest, GhostPoseOptions{}, 0.0, nodes);
    for (std::size_t index{ 0 }; index < nodes.size(); ++index) EXPECT_EQ(PositionOf(nodes[index]), PositionOf(before[index]));

    ApplyGhostPose(PoseRig{}, skeleton.Parents, rest, GhostPoseOptions{ .Kind = PoseKind::Braids }, 0.0, nodes);
    for (std::size_t index{ 0 }; index < nodes.size(); ++index) EXPECT_EQ(PositionOf(nodes[index]), PositionOf(before[index]));
}

TEST(GhostPoseTests, SkeletonLinesNameTheRig)
{
    const Skeleton skeleton{ MakeSkeleton() };
    const std::vector<BoneMatrix> rest{ RestOf(skeleton) };
    const PoseRig rig{ FindPoseRig(skeleton.Parents, rest, k_NoForced) };
    const std::vector<std::uint32_t> names(skeleton.Parents.size(), 0x12345678u);

    const std::vector<std::string> lines{ DescribeSkeleton(skeleton.Parents, names, rest, rig) };
    ASSERT_EQ(lines.size(), skeleton.Parents.size() + 1);
    EXPECT_NE(lines[16].find("left hand"), std::string::npos);
    EXPECT_NE(lines[16].find("12345678"), std::string::npos);
    EXPECT_NE(lines.back().find("valid"), std::string::npos);
}

TEST(GhostPoseTests, SkeletonLinesHaveTheNamesThatResolve)
{
    const Skeleton skeleton{ MakeSkeleton() };
    const std::vector<BoneMatrix> rest{ RestOf(skeleton) };
    const PoseRig rig{ FindPoseRig(skeleton.Parents, rest, k_NoForced) };
    const std::vector<std::uint32_t> names{ 0x000014ACu, 0x0000598Eu };
    const auto resolve{ [](std::uint32_t stringId) { return stringId == 0x000014ACu ? std::string{ "pelvis" } : std::string{}; } };

    const std::vector<std::string> lines{ DescribeSkeleton(skeleton.Parents, names, rest, rig, resolve) };
    ASSERT_EQ(lines.size(), skeleton.Parents.size() + 1);
    EXPECT_NE(lines[0].find(" name pelvis rest "), std::string::npos);
    EXPECT_EQ(lines[0].find("000014AC"), std::string::npos);
    EXPECT_NE(lines[1].find(" name 0000598E rest "), std::string::npos);

    // A node past the end of the names has none to resolve.
    EXPECT_NE(lines[2].find(" name 00000000 rest "), std::string::npos);
}