#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Limb.Type;
import Animation.Limb.System;
import Animation.Edit.Type;
import Animation.Edit.System;
import Tests.Support.Animation;
import std;

// The editor of poses (AN.5a): the angles of a bone go where they say, a pose is a clip that reads back the same, and what is undone comes back.

namespace
{
    using Common::Math::Type::TwoBones;
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::ClipReading;
    using Animation::Player::Type::NodePose;
    using Animation::Limb::Type::ModelPose;
    using Animation::Edit::System::PoseHistory;
    using Animation::Edit::Type::BodySide;
    using Animation::Edit::Type::BoneAngles;
    using Animation::Edit::Type::BoneAxes;
    using Animation::Edit::Type::EditBone;
    using Animation::Edit::Type::Finger;
    using Animation::Edit::Type::FingerBend;
    using Animation::Edit::Type::HandShape;
    using Animation::Edit::Type::LimbKind;
    using Tests::Support::Animation::LoadedRig;

    using Common::Math::System::AngleAbout;
    using Common::Math::System::Distance;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::SolveTwoBones;
    using Common::Math::System::Subtract;
    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Clip::System::FormatClip;
    using Animation::Clip::System::ParseClip;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::MakeRestPose;
    using Animation::Player::System::SampleClip;
    using Animation::Limb::System::MeasurePose;
    using Animation::Edit::System::AnglesOf;
    using Animation::Edit::System::AxesOf;
    using Animation::Edit::System::BendFinger;
    using Animation::Edit::System::BendOf;
    using Animation::Edit::System::CopySide;
    using Animation::Edit::System::EndOfLimb;
    using Animation::Edit::System::HasLimb;
    using Animation::Edit::System::MakePoseClip;
    using Animation::Edit::System::MirrorPose;
    using Animation::Edit::System::MoveLimb;
    using Animation::Edit::System::ShapeHand;
    using Animation::Edit::System::SwingElbow;
    using Animation::Edit::System::TurnOf;
    using Animation::Edit::Type::k_EditBones;
    using Animation::Edit::Type::k_FingerCount;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanRig;

    auto BoneOf(std::string_view slot) -> const EditBone&
    {
        return *std::ranges::find(k_EditBones, slot, &EditBone::Slot);
    }

    // return: How far the node of a slot moves from the rest when another one takes some angles.
    auto MoveOf(const Rig& rig, std::string_view turned, const BoneAngles& angles, std::string_view seen) -> Vec3
    {
        NodePose pose{ MakeRestPose(rig) };
        pose.Turns[static_cast<std::size_t>(FindSlot(rig, turned))] = TurnOf(AxesOf(rig, BoneOf(turned)).value(), angles);
        std::vector<BoneMatrix> nodes(rig.Names.size());
        EXPECT_TRUE(ComposePose(rig, pose, Origin(), nodes));
        const auto node{ static_cast<std::size_t>(FindSlot(rig, seen)) };
        return Subtract(PositionOf(nodes[node]), PositionOf(rig.Rest[node]));
    }

    auto ExpectSameTurn(const std::array<double, 4>& a, const std::array<double, 4>& b, double most) -> void
    {
        const double cosine{ std::abs((a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]) + (a[3] * b[3])) };
        EXPECT_NEAR(cosine, 1.0, most);
    }

    // Every node is as far from its parent as in the rest.
    auto ExpectSameLengths(const Rig& rig, const NodePose& pose) -> void
    {
        const ModelPose measured{ MeasurePose(rig, pose) };
        const ModelPose rest{ MeasurePose(rig, MakeRestPose(rig)) };
        const auto hips{ static_cast<std::size_t>(FindSlot(rig, "hips")) };
        for (std::size_t node{ 0 }; node < rig.Parents.size(); ++node)
        {
            if (rig.Parents[node] < 0 || node == hips) continue;

            const auto parent{ static_cast<std::size_t>(rig.Parents[node]) };
            EXPECT_NEAR(Distance(measured.Places[node], measured.Places[parent]), Distance(rest.Places[node], rest.Places[parent]), 1e-5f) << rig.Names[node];
        }
    }
}

TEST(AnimationEditTests, TheAnglesOfABoneReadBack)
{
    const Rig rig{ SmallRig() };
    std::size_t bones{ 0 };
    for (const EditBone& bone : k_EditBones)
    {
        const std::optional<BoneAxes> axes{ AxesOf(rig, bone) };
        if (!axes) continue;

        ++bones;
        for (const BoneAngles& angles : { BoneAngles{}, BoneAngles{ 90.0f, 0.0f, 0.0f }, BoneAngles{ -40.0f, 60.0f, 100.0f }, BoneAngles{ 120.0f, -100.0f, -170.0f } })
        {
            const BoneAngles read{ AnglesOf(*axes, TurnOf(*axes, angles)) };
            EXPECT_NEAR(read.Forward, angles.Forward, 0.01f) << bone.Slot;
            EXPECT_NEAR(read.Sideways, angles.Sideways, 0.01f) << bone.Slot;
            EXPECT_NEAR(read.Twist, angles.Twist, 0.01f) << bone.Slot;
        }
        const std::array<double, 4> turn{ TurnOfDegrees(20.0, -50.0, 70.0) };
        ExpectSameTurn(TurnOf(*axes, AnglesOf(*axes, turn)), turn, 1e-9);
    }
    EXPECT_EQ(bones, k_EditBones.size());
}

TEST(AnimationEditTests, EachAngleMovesTheBoneWhereItSays)
{
    const Rig rig{ SmallRig() };
    const BoneAngles forward{ .Forward = 30.0f };
    EXPECT_GT(MoveOf(rig, "neck", forward, "head").X, 0.005f);
    EXPECT_GT(MoveOf(rig, "left_upper_arm", forward, "left_hand").X, 0.05f);
    EXPECT_GT(MoveOf(rig, "right_upper_leg", forward, "right_foot").X, 0.1f);
    EXPECT_GT(MoveOf(rig, "spine", forward, "head").X, 0.05f);
    EXPECT_TRUE(AxesOf(rig, BoneOf("left_foot"))->IsLevel);
    EXPECT_GT(MoveOf(rig, "left_foot", forward, "left_toes").Z, 0.01f);

    // Away from the body on both sides, and to the right in the middle.
    const BoneAngles sideways{ .Sideways = 20.0f };
    EXPECT_GT(MoveOf(rig, "left_upper_leg", sideways, "left_foot").Y, 0.05f);
    EXPECT_LT(MoveOf(rig, "right_upper_leg", sideways, "right_foot").Y, -0.05f);
    EXPECT_GT(MoveOf(rig, "left_upper_arm", sideways, "left_hand").Y, 0.02f);
    EXPECT_LT(MoveOf(rig, "neck", sideways, "head").Y, -0.005f);

    // The twist leaves the end of the bone where it is. It takes the toes out on both sides, and the front of the body to the right.
    const BoneAngles twist{ .Twist = 60.0f };
    EXPECT_LT(Distance(MoveOf(rig, "left_lower_leg", twist, "left_foot"), Vec3{}), 1e-5f);
    EXPECT_GT(MoveOf(rig, "left_lower_leg", twist, "left_toes").Y, 0.01f);
    EXPECT_LT(MoveOf(rig, "right_lower_leg", twist, "right_toes").Y, -0.01f);
    EXPECT_GT(MoveOf(rig, "hips", twist, "left_hand").X, 0.05f);
}

TEST(AnimationEditTests, TheShouldersOfASpartanGoUpOnBothSides)
{
    const LoadedRig& loaded{ SpartanRig() };
    if (!loaded.Body.IsValid) GTEST_SKIP() << loaded.Reason;

    for (const auto& [shoulder, arm] : { std::pair{ "left_shoulder", "left_upper_arm" }, std::pair{ "right_shoulder", "right_upper_arm" } })
    {
        EXPECT_TRUE(AxesOf(loaded.Body, BoneOf(shoulder))->IsAcross) << shoulder;
        EXPECT_GT(MoveOf(loaded.Body, shoulder, BoneAngles{ .Sideways = 20.0f }, arm).Z, 0.005f) << shoulder;
        EXPECT_GT(MoveOf(loaded.Body, shoulder, BoneAngles{ .Forward = 20.0f }, arm).X, 0.005f) << shoulder;
    }
}

TEST(AnimationEditTests, ASavedPoseReadsBackTheSame)
{
    const Rig rig{ SmallRig() };
    NodePose pose{ MakeRestPose(rig) };
    for (const auto& [name, turn] : { std::pair{ "b_head", TurnOfDegrees(3.0, 21.0, -40.0) }, std::pair{ "b_l_forearm", TurnOfDegrees(80.0, -95.0, 10.0) },
        std::pair{ "b_r_middle2", TurnOfDegrees(65.0, -24.0, 52.0) } }) pose.Turns[static_cast<std::size_t>(FindNode(rig, name))] = turn;
    pose.HipsOffset = Vec3{ 0.01f, -0.02f, -0.1f };

    const AnimationClip clip{ MakePoseClip(rig, pose, "chin", "spartan_reach") };
    EXPECT_EQ(clip.Bones.size(), 3u);
    const ClipReading reading{ ParseClip(FormatClip(clip)) };
    ASSERT_TRUE(reading.Clip.has_value()) << reading.Problem;
    EXPECT_TRUE(reading.Clip->IsLooping);
    EXPECT_EQ(reading.Clip->Name, "chin");
    EXPECT_EQ(reading.Clip->Skeleton, "spartan_reach");
    for (const double time : { 0.0, 0.7 })
    {
        const NodePose read{ SampleClip(*reading.Clip, BindClip(*reading.Clip, rig), rig, time) };
        for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node) ExpectSameTurn(read.Turns[node], pose.Turns[node], 1e-9);
        EXPECT_LT(Distance(read.HipsOffset, pose.HipsOffset), 2e-6f);
    }

    const ClipReading rest{ ParseClip(FormatClip(MakePoseClip(rig, MakeRestPose(rig), "rest", "spartan_reach"))) };
    EXPECT_TRUE(rest.Clip.has_value()) << rest.Problem;
}

TEST(AnimationEditTests, WhatIsUndoneComesBackUntilTheNextChange)
{
    const auto at{ [](float x) { return NodePose{ .HipsOffset = Vec3{ x, 0.0f, 0.0f } }; } };
    PoseHistory history{};
    NodePose pose{ at(0.0f) };
    history.Undo(pose);
    EXPECT_FALSE(history.CanUndo());
    for (const float next : { 1.0f, 2.0f })
    {
        history.Keep(pose);
        pose = at(next);
    }

    history.Undo(pose);
    EXPECT_EQ(pose.HipsOffset.X, 1.0f);
    history.Undo(pose);
    EXPECT_EQ(pose.HipsOffset.X, 0.0f);
    EXPECT_FALSE(history.CanUndo());
    history.Redo(pose);
    history.Redo(pose);
    EXPECT_EQ(pose.HipsOffset.X, 2.0f);
    EXPECT_FALSE(history.CanRedo());

    history.Undo(pose);
    history.Keep(pose);
    EXPECT_FALSE(history.CanRedo());
    for (int change{ 0 }; change < 500; ++change) history.Keep(pose);
    int undone{ 0 };
    for (; history.CanUndo(); ++undone) history.Undo(pose);
    EXPECT_EQ(undone, 100);
}

TEST(AnimationEditTests, TwoBonesReachAndKeepTheirLength)
{
    const Vec3 root{ 0.1f, 0.2f, 0.5f };
    for (const Vec3& target : { Vec3{ 0.3f, 0.2f, 0.4f }, Vec3{ 5.0f, 0.0f, 0.0f }, root, Vec3{ 0.1f, 0.2f, 0.49f } })
    {
        const TwoBones bones{ SolveTwoBones(root, target, Vec3{ 0.0f, 0.0f, -1.0f }, 0.15f, 0.12f, 0.999f) };
        EXPECT_NEAR(Distance(root, bones.Middle), 0.15f, 1e-5f);
        EXPECT_NEAR(Distance(bones.Middle, bones.End), 0.12f, 1e-5f);
    }
    EXPECT_LT(Distance(SolveTwoBones(root, Vec3{ 0.3f, 0.2f, 0.4f }, Vec3{ 0.0f, 0.0f, -1.0f }, 0.15f, 0.12f, 0.999f).End, Vec3{ 0.3f, 0.2f, 0.4f }), 1e-5f);

    const Vec3 up{ 0.0f, 0.0f, 1.0f };
    EXPECT_NEAR(AngleAbout(QuaternionAbout(up, 2.5), up), 2.5, 1e-9);
    EXPECT_NEAR(AngleAbout(QuaternionAbout(up, -3.0), up), -3.0, 1e-9);
    EXPECT_NEAR(AngleAbout(QuaternionAbout(Vec3{ 1.0f, 0.0f, 0.0f }, 1.0), up), 0.0, 1e-9);
}

TEST(AnimationEditTests, TheWristAndTheAnkleGoWhereTheyAreAsked)
{
    const Rig rig{ SmallRig() };
    for (const BodySide side : { BodySide::Left, BodySide::Right })
    {
        const float out{ side == BodySide::Left ? 1.0f : -1.0f };
        for (const auto& [kind, target] : { std::pair{ LimbKind::Arm, Vec3{ 0.10f, out * 0.05f, 0.50f } }, std::pair{ LimbKind::Leg, Vec3{ 0.10f, out * 0.05f, 0.12f } } })
        {
            ASSERT_TRUE(HasLimb(rig, side, kind));
            NodePose pose{ MakeRestPose(rig) };
            pose.HipsOffset = Vec3{ 0.0f, 0.0f, -0.02f };
            const ModelPose before{ MeasurePose(rig, pose) };
            MoveLimb(rig, pose, side, kind, target);
            EXPECT_LT(Distance(EndOfLimb(rig, pose, side, kind), target), 1e-4f);
            ExpectSameLengths(rig, pose);

            // The hand points as it did, and a place too far is only pointed at.
            const std::string end{ std::format("{}_{}", side == BodySide::Left ? "left" : "right", kind == LimbKind::Arm ? "hand" : "foot") };
            const auto hand{ static_cast<std::size_t>(FindSlot(rig, end)) };
            ExpectSameTurn(MeasurePose(rig, pose).Turns[hand], before.Turns[hand], 1e-9);
            MoveLimb(rig, pose, side, kind, Vec3{ 3.0f, 0.0f, 0.3f });
            ExpectSameLengths(rig, pose);

            MoveLimb(rig, pose, side, kind, target);
            const ModelPose bent{ MeasurePose(rig, pose) };
            SwingElbow(rig, pose, side, kind, 50.0f);
            const ModelPose swung{ MeasurePose(rig, pose) };
            const auto elbow{ static_cast<std::size_t>(rig.Parents[hand]) };
            EXPECT_GT(Distance(swung.Places[elbow], bent.Places[elbow]), 0.01f);
            EXPECT_LT(Distance(swung.Places[hand], target), 1e-4f);
            ExpectSameTurn(swung.Turns[hand], before.Turns[hand], 1e-9);
            ExpectSameLengths(rig, pose);
        }
    }

    // A knee ahead and an elbow behind go away from the body.
    for (const BodySide side : { BodySide::Left, BodySide::Right })
    {
        const float out{ side == BodySide::Left ? 1.0f : -1.0f };
        NodePose pose{ MakeRestPose(rig) };
        MoveLimb(rig, pose, side, LimbKind::Leg, Vec3{ 0.0f, out * 0.03f, 0.12f });
        const auto knee{ static_cast<std::size_t>(FindSlot(rig, side == BodySide::Left ? "left_lower_leg" : "right_lower_leg")) };
        const float before{ MeasurePose(rig, pose).Places[knee].Y };
        SwingElbow(rig, pose, side, LimbKind::Leg, 40.0f);
        EXPECT_GT(out * (MeasurePose(rig, pose).Places[knee].Y - before), 0.01f);
    }
}

TEST(AnimationEditTests, AFingerMovesOnlyItsJoints)
{
    const LoadedRig& loaded{ SpartanRig() };
    if (!loaded.Body.IsValid) GTEST_SKIP() << loaded.Reason;

    const Rig& rig{ loaded.Body };
    for (const BodySide side : { BodySide::Left, BodySide::Right })
    {
        for (std::size_t index{ 0 }; index < k_FingerCount; ++index)
        {
            const auto finger{ static_cast<Finger>(index) };
            NodePose pose{ MakeRestPose(rig) };
            ShapeHand(rig, pose, side, HandShape::Relaxed);
            const NodePose before{ pose };
            const FingerBend asked{ .Curl = 0.7f, .Spread = 12.0f, .Cross = finger == Finger::Thumb ? 30.0f : 0.0f };
            BendFinger(rig, pose, side, finger, asked);
            const FingerBend read{ BendOf(rig, pose, side, finger) };
            EXPECT_NEAR(read.Curl, asked.Curl, 1e-4f);
            EXPECT_NEAR(read.Spread, asked.Spread, 1e-2f);
            EXPECT_NEAR(read.Cross, asked.Cross, 0.5f);

            const std::string_view name{ std::array<std::string_view, 5>{ "thumb", "index", "middle", "ring", "pinky" }[index] };
            const std::string prefix{ std::format("b_{}_{}", side == BodySide::Left ? "l" : "r", name) };
            for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node)
            {
                if (!rig.Names[node].starts_with(prefix)) EXPECT_EQ(pose.Turns[node], before.Turns[node]) << rig.Names[node];
                else EXPECT_NE(pose.Turns[node], before.Turns[node]) << rig.Names[node];
            }
        }

        // From the rest, a curl of 1 is the fist, whose fingers read back as one.
        NodePose fist{ MakeRestPose(rig) };
        ShapeHand(rig, fist, side, HandShape::Fist);
        NodePose curled{ MakeRestPose(rig) };
        BendFinger(rig, curled, side, Finger::Ring, FingerBend{ .Curl = 1.0f });
        EXPECT_NEAR(BendOf(rig, fist, side, Finger::Ring).Curl, 1.0f, 1e-4f);
        for (std::size_t node{ 0 }; node < fist.Turns.size(); ++node)
        {
            if (rig.Names[node].contains("ring")) ExpectSameTurn(curled.Turns[node], fist.Turns[node], 1e-9);
        }

        // The index spreads away from the middle finger and the fist closes: its tips are nearer to the wrist.
        const auto tip{ static_cast<std::size_t>(FindSlot(rig, side == BodySide::Left ? "left_index_distal" : "right_index_distal")) };
        const auto wrist{ static_cast<std::size_t>(FindSlot(rig, side == BodySide::Left ? "left_hand" : "right_hand")) };
        const auto middle{ static_cast<std::size_t>(FindSlot(rig, side == BodySide::Left ? "left_middle_distal" : "right_middle_distal")) };
        NodePose spread{ MakeRestPose(rig) };
        BendFinger(rig, spread, side, Finger::Index, FingerBend{ .Spread = 15.0f });
        const ModelPose rest{ MeasurePose(rig, MakeRestPose(rig)) };
        const ModelPose open{ MeasurePose(rig, spread) };
        const ModelPose closed{ MeasurePose(rig, fist) };
        EXPECT_GT(Distance(open.Places[tip], open.Places[middle]), Distance(rest.Places[tip], rest.Places[middle]) + 0.002f);
        EXPECT_LT(Distance(closed.Places[tip], closed.Places[wrist]), Distance(rest.Places[tip], rest.Places[wrist]));
    }
}

TEST(AnimationEditTests, TheMirrorTwiceIsTheSamePose)
{
    const Rig rig{ SmallRig() };
    const auto left{ static_cast<std::size_t>(FindNode(rig, "b_l_upperarm")) };
    const auto right{ static_cast<std::size_t>(FindNode(rig, "b_r_upperarm")) };
    const auto finger{ static_cast<std::size_t>(FindNode(rig, "b_r_middle1")) };
    NodePose pose{ MakeRestPose(rig) };
    pose.Turns[left] = TurnOfDegrees(40.0, -70.0, 15.0);
    pose.Turns[static_cast<std::size_t>(FindNode(rig, "b_l_middle1"))] = TurnOfDegrees(-10.0, 5.0, 20.0);
    pose.Turns[static_cast<std::size_t>(FindNode(rig, "b_head"))] = TurnOfDegrees(5.0, 10.0, 30.0);
    pose.HipsOffset = Vec3{ 0.01f, 0.02f, -0.03f };

    NodePose mirrored{ pose };
    MirrorPose(rig, mirrored);
    const Vec3 hand{ EndOfLimb(rig, pose, BodySide::Left, LimbKind::Arm) };
    const Vec3 other{ EndOfLimb(rig, mirrored, BodySide::Right, LimbKind::Arm) };
    EXPECT_LT(Distance(other, Vec3{ hand.X, -hand.Y, hand.Z }), 1e-5f);
    MirrorPose(rig, mirrored);
    EXPECT_EQ(mirrored.Turns, pose.Turns);
    EXPECT_EQ(mirrored.HipsOffset.Y, pose.HipsOffset.Y);

    // Only the arm, or only the hand, and nothing in the middle.
    NodePose copied{ pose };
    CopySide(rig, copied, BodySide::Left, "hand");
    EXPECT_EQ(copied.Turns[right], pose.Turns[right]);
    ExpectSameTurn(copied.Turns[finger], TurnOfDegrees(10.0, 5.0, -20.0), 1e-9);
    CopySide(rig, copied, BodySide::Left, "shoulder");
    ExpectSameTurn(copied.Turns[right], TurnOfDegrees(-40.0, -70.0, -15.0), 1e-9);
    copied.Turns[right] = pose.Turns[right];
    copied.Turns[finger] = pose.Turns[finger];
    EXPECT_EQ(copied.Turns, pose.Turns);
}