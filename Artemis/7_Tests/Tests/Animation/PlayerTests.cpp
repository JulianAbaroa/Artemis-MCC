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
import Tests.Support.Animation;
import std;

// The player of the clips (AN.2): the time of a loop, the curves, the blend with its mask and the nodes in world space, on a small body made by hand and on the
// 82 nodes of the spartan.

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::TrackCurve;
    using Animation::Player::Type::BodyPart;
    using Animation::Player::Type::ClipBinding;
    using Animation::Player::Type::NodePose;
    using Tests::Support::Animation::LoadedRig;

    using Common::Math::System::Distance;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::RotationOfQuaternion;
    using Animation::Skeleton::System::FindNode;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::BlendPoses;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::MakeMask;
    using Animation::Player::System::MakeRestPose;
    using Animation::Player::System::SampleClip;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanRig;

    constexpr float k_Near{ 1e-5f };

    auto IndexOf(const Rig& rig, std::string_view name) -> std::size_t
    {
        return static_cast<std::size_t>(FindNode(rig, name));
    }

    auto Compose(const Rig& rig, const NodePose& pose, const BoneMatrix& root = Origin()) -> std::vector<BoneMatrix>
    {
        std::vector<BoneMatrix> nodes(rig.Names.size());
        EXPECT_TRUE(ComposePose(rig, pose, root, nodes));
        return nodes;
    }

    auto PoseWith(const Rig& rig, std::string_view node, const std::array<double, 4>& turn) -> NodePose
    {
        NodePose pose{ MakeRestPose(rig) };
        pose.Turns[IndexOf(rig, node)] = turn;
        return pose;
    }

    // A clip that turns the head about up by some degrees at some times.
    auto HeadClip(TrackCurve curve, bool isLooping, double duration, std::vector<double> times, const std::vector<double>& degrees) -> AnimationClip
    {
        AnimationClip clip{ .IsLooping = isLooping, .Duration = duration, .Bones = { BoneTrack{ .Node = "b_head", .Turns = { .Curve = curve, .Times = std::move(times) } } } };
        for (const double angle : degrees) clip.Bones[0].Turns.Values.push_back(TurnOfDegrees(0, 0, angle));
        return clip;
    }

    // return: The turn of the head about up in degrees at a time.
    auto HeadAt(const AnimationClip& clip, double seconds) -> double
    {
        const Rig rig{ SmallRig() };
        const NodePose pose{ SampleClip(clip, BindClip(clip, rig), rig, ClipTime(clip, seconds, 1.0)) };
        const std::array<double, 4> turn{ pose.Turns[IndexOf(rig, "b_head")] };
        return 2.0 * std::atan2(turn[2], turn[3]) * 180.0 / std::numbers::pi;
    }

    auto ExpectSameNodes(const std::vector<BoneMatrix>& actual, const std::vector<BoneMatrix>& expected, float near) -> void
    {
        ASSERT_EQ(actual.size(), expected.size());
        for (std::size_t node{ 0 }; node < actual.size(); ++node)
        {
            EXPECT_NEAR(actual[node].Scale, expected[node].Scale, near) << node;
            for (std::size_t index{ 0 }; index < 9; ++index) EXPECT_NEAR(actual[node].Rotation[index], expected[node].Rotation[index], near) << node;
            for (std::size_t index{ 0 }; index < 3; ++index) EXPECT_NEAR(actual[node].Translation[index], expected[node].Translation[index], near) << node;
        }
    }
}

TEST(AnimationPlayerTests, TheRestPoseIsTheRestBitByBit)
{
    const Rig rig{ SmallRig() };
    const std::vector<BoneMatrix> nodes{ Compose(rig, MakeRestPose(rig)) };
    ExpectSameNodes(nodes, rig.Rest, 0.0f);

    // A clip without tracks is the rest too.
    const AnimationClip empty{ .Duration = 1.0 };
    ExpectSameNodes(Compose(rig, SampleClip(empty, BindClip(empty, rig), rig, 0.5)), rig.Rest, 0.0f);
}

TEST(AnimationPlayerTests, TheTimeGoesAroundALoopAndStaysAtTheEnds)
{
    const AnimationClip loop{ .IsLooping = true, .Duration = 2.0 };
    EXPECT_DOUBLE_EQ(ClipTime(loop, 5.0, 1.0), 1.0);
    EXPECT_DOUBLE_EQ(ClipTime(loop, 1.5, 2.0), 1.0);
    EXPECT_DOUBLE_EQ(ClipTime(loop, 0.5, -1.0), 1.5);
    EXPECT_DOUBLE_EQ(ClipTime(loop, 2.0, 1.0), 0.0);

    const AnimationClip once{ .Duration = 2.0 };
    EXPECT_DOUBLE_EQ(ClipTime(once, 5.0, 1.0), 2.0);
    EXPECT_DOUBLE_EQ(ClipTime(once, 0.5, -1.0), 1.5);
    EXPECT_DOUBLE_EQ(ClipTime(once, -1.0, 1.0), 0.0);
    EXPECT_DOUBLE_EQ(ClipTime(once, std::numeric_limits<double>::infinity(), 1.0), 0.0);
}

TEST(AnimationPlayerTests, EachCurveGoesThroughItsKeys)
{
    for (const TrackCurve curve : { TrackCurve::Linear, TrackCurve::Smooth, TrackCurve::Cubic })
    {
        const AnimationClip clip{ HeadClip(curve, false, 4.0, { 0.5, 1.0, 3.0 }, { 0.0, 40.0, 10.0 }) };
        EXPECT_NEAR(HeadAt(clip, 0.0), 0.0, 1e-6);
        EXPECT_NEAR(HeadAt(clip, 0.5), 0.0, 1e-6);
        EXPECT_NEAR(HeadAt(clip, 1.0), 40.0, 1e-6);
        EXPECT_NEAR(HeadAt(clip, 3.0), 10.0, 1e-6);
        EXPECT_NEAR(HeadAt(clip, 4.0), 10.0, 1e-6);
    }

    // A quarter of the way: at a constant pace, and slow at the start.
    EXPECT_NEAR(HeadAt(HeadClip(TrackCurve::Linear, false, 1.0, { 0.0, 1.0 }, { 0.0, 40.0 }), 0.25), 10.0, 1e-6);
    EXPECT_NEAR(HeadAt(HeadClip(TrackCurve::Smooth, false, 1.0, { 0.0, 1.0 }, { 0.0, 40.0 }), 0.25), 40.0 * 0.15625, 1e-6);

    // The cubic one keeps its pace through keys in a line, where the smooth one stops.
    const AnimationClip line{ HeadClip(TrackCurve::Cubic, false, 3.0, { 0.0, 1.0, 2.0, 3.0 }, { 0.0, 10.0, 20.0, 30.0 }) };
    EXPECT_NEAR(HeadAt(line, 1.5), 15.0, 0.05);
    EXPECT_NEAR(HeadAt(line, 1.1) - HeadAt(line, 0.9), 2.0, 0.05);
}

TEST(AnimationPlayerTests, ALoopHasNoJump)
{
    constexpr double k_Step{ 1e-4 };
    for (const TrackCurve curve : { TrackCurve::Linear, TrackCurve::Smooth, TrackCurve::Cubic })
    {
        // The first key is not at 0, so the segment that closes the loop goes over the seam.
        const AnimationClip clip{ HeadClip(curve, true, 2.0, { 0.2, 0.8, 1.5 }, { -20.0, 25.0, 5.0 }) };
        for (const double around : { 0.0, 0.2, 0.8, 1.5, 2.0 })
        {
            EXPECT_NEAR(HeadAt(clip, 2.0 + around - k_Step), HeadAt(clip, 2.0 + around + k_Step), 0.05) << around;
        }
    }

    AnimationClip sampled{ HeadClip(TrackCurve::Linear, true, 0.3, {}, { 0.0, 10.0, 5.0 }) };
    sampled.Fps = 10.0;
    sampled.Bones[0].Turns.IsSampled = true;
    EXPECT_NEAR(HeadAt(sampled, 0.1), 10.0, 1e-6);
    EXPECT_NEAR(HeadAt(sampled, 0.25), 2.5, 1e-6);
    EXPECT_NEAR(HeadAt(sampled, 0.3 - k_Step), HeadAt(sampled, 0.3 + k_Step), 0.05);
}

TEST(AnimationPlayerTests, ABoneTheModelDoesNotHaveIsSaidAndTheRestPlays)
{
    const Rig rig{ SmallRig() };
    AnimationClip clip{ HeadClip(TrackCurve::Linear, false, 1.0, { 0.0 }, { 30.0 }) };
    clip.Bones.insert(clip.Bones.begin(), BoneTrack{ .Node = "b_tail", .Turns = { .Times = { 0.0 }, .Values = { TurnOfDegrees(90, 0, 0) } } });

    const ClipBinding binding{ BindClip(clip, rig) };
    EXPECT_EQ(binding.Missing, std::vector<std::string>{ "b_tail" });
    ExpectSameNodes(Compose(rig, SampleClip(clip, binding, rig, 0.0)), Compose(rig, PoseWith(rig, "b_head", TurnOfDegrees(0, 0, 30))), 0.0f);
}

TEST(AnimationPlayerTests, ATurnTakesTheBranchAboutItsJointInTheAxesOfTheModel)
{
    const Rig rig{ SmallRig() };
    // The left arm is 45 degrees down: 45 degrees about x (forward) lift it level with the shoulder.
    const std::vector<BoneMatrix> nodes{ Compose(rig, PoseWith(rig, "b_l_upperarm", TurnOfDegrees(45, 0, 0))) };
    const Vec3 shoulder{ PositionOf(rig.Rest[IndexOf(rig, "b_l_upperarm")]) };
    const Vec3 hand{ PositionOf(nodes[IndexOf(rig, "b_l_hand")]) };
    EXPECT_NEAR(hand.Z, shoulder.Z, k_Near);
    EXPECT_NEAR(hand.Y - shoulder.Y, 0.13f * std::numbers::sqrt2_v<float>, k_Near);
    EXPECT_NEAR(PositionOf(nodes[IndexOf(rig, "b_r_hand")]).Z, PositionOf(rig.Rest[IndexOf(rig, "b_r_hand")]).Z, 0.0f);

    // Every bone keeps its length and every node a rotation.
    for (std::size_t node{ 1 }; node < nodes.size(); ++node)
    {
        const auto parent{ static_cast<std::size_t>(rig.Parents[node]) };
        EXPECT_NEAR(Distance(PositionOf(nodes[node]), PositionOf(nodes[parent])), Distance(PositionOf(rig.Rest[node]), PositionOf(rig.Rest[parent])), k_Near);
    }
}

TEST(AnimationPlayerTests, TheHipsTakeTheWholeBodyAndTheRootPlacesIt)
{
    const Rig rig{ SmallRig() };
    NodePose pose{ MakeRestPose(rig) };
    pose.HipsOffset = Vec3{ 0.01f, 0.02f, -0.03f };
    const BoneMatrix root{ .Scale = 2.0f, .Rotation = { 0, 1, 0, -1, 0, 0, 0, 0, 1 }, .Translation = { 5.0f, 6.0f, 7.0f } };
    const std::vector<BoneMatrix> nodes{ Compose(rig, pose, root) };

    // The head from (0, 0, 0.60): moved, turned to the left (x to y), twice as big and placed.
    const BoneMatrix& head{ nodes[IndexOf(rig, "b_head")] };
    EXPECT_NEAR(head.Translation[0], 5.0f - 0.04f, k_Near);
    EXPECT_NEAR(head.Translation[1], 6.0f + 0.02f, k_Near);
    EXPECT_NEAR(head.Translation[2], 7.0f + 1.14f, k_Near);
    EXPECT_FLOAT_EQ(head.Scale, 2.0f);
    EXPECT_NEAR(nodes[0].Translation[2], 7.0f, k_Near);
}

TEST(AnimationPlayerTests, TheTwistNodeTakesHalfOfTheTwistOfTheHand)
{
    const Rig rig{ SmallRig() };
    const std::size_t twist{ IndexOf(rig, "b_l_forearm_fixup") };
    const Vec3 along{ 0.0f, 1.0f, -1.0f };
    const std::vector<BoneMatrix> nodes{ Compose(rig, PoseWith(rig, "b_l_hand", QuaternionAbout(along, 1.0))) };
    NodePose half{ PoseWith(rig, "b_l_forearm_fixup", QuaternionAbout(along, 0.5)) };
    const std::vector<BoneMatrix> expected{ Compose(rig, half) };
    for (std::size_t index{ 0 }; index < 9; ++index) EXPECT_NEAR(nodes[twist].Rotation[index], expected[twist].Rotation[index], k_Near);

    // A bend of the wrist is not a twist.
    const std::vector<BoneMatrix> bent{ Compose(rig, PoseWith(rig, "b_l_hand", QuaternionAbout(Vec3{ 1.0f, 0.0f, 0.0f }, 1.0))) };
    for (std::size_t index{ 0 }; index < 9; ++index) EXPECT_NEAR(bent[twist].Rotation[index], rig.Rest[twist].Rotation[index], k_Near);
}

TEST(AnimationPlayerTests, ABlendGoesFromOnePoseToTheOther)
{
    const Rig rig{ SmallRig() };
    NodePose a{ PoseWith(rig, "b_head", TurnOfDegrees(0, 0, 20)) };
    NodePose b{ PoseWith(rig, "b_head", TurnOfDegrees(0, 0, 60)) };
    a.HipsOffset = Vec3{ 0.0f, 0.0f, 0.1f };
    b.HipsOffset = Vec3{ 0.0f, 0.0f, 0.3f };

    ExpectSameNodes(Compose(rig, BlendPoses(rig, a, b, 0.0f, {})), Compose(rig, a), 0.0f);
    ExpectSameNodes(Compose(rig, BlendPoses(rig, a, b, 1.0f, {})), Compose(rig, b), 0.0f);

    NodePose middle{ PoseWith(rig, "b_head", TurnOfDegrees(0, 0, 40)) };
    middle.HipsOffset = Vec3{ 0.0f, 0.0f, 0.2f };
    ExpectSameNodes(Compose(rig, BlendPoses(rig, a, b, 0.5f, {})), Compose(rig, middle), k_Near);
}

TEST(AnimationPlayerTests, TheWaistUpMaskLeavesTheLegsAndTheHips)
{
    const Rig rig{ SmallRig() };
    const std::vector<float> mask{ MakeMask(rig, BodyPart::WaistUp) };
    EXPECT_EQ(mask[IndexOf(rig, "b_pelvis")], 0.0f);
    EXPECT_EQ(mask[IndexOf(rig, "b_l_foot")], 0.0f);
    EXPECT_EQ(mask[IndexOf(rig, "b_spine1")], 1.0f);
    EXPECT_EQ(mask[IndexOf(rig, "b_l_forearm_fixup")], 1.0f);
    EXPECT_FALSE(std::ranges::contains(MakeMask(rig, BodyPart::Whole), 0.0f));

    const NodePose rest{ MakeRestPose(rig) };
    NodePose moved{ PoseWith(rig, "b_head", TurnOfDegrees(0, 0, 60)) };
    moved.Turns[IndexOf(rig, "b_l_thigh")] = TurnOfDegrees(0, 40, 0);
    moved.HipsOffset = Vec3{ 0.0f, 0.0f, 0.3f };
    ExpectSameNodes(Compose(rig, BlendPoses(rig, rest, moved, 1.0f, mask)), Compose(rig, PoseWith(rig, "b_head", TurnOfDegrees(0, 0, 60))), 0.0f);
}

TEST(AnimationPlayerTests, WrongSizesWriteNothing)
{
    const Rig rig{ SmallRig() };
    std::vector<BoneMatrix> few(3);
    EXPECT_FALSE(ComposePose(rig, MakeRestPose(rig), Origin(), few));
    std::vector<BoneMatrix> nodes(rig.Names.size());
    EXPECT_FALSE(ComposePose(rig, NodePose{}, Origin(), nodes));
    EXPECT_FALSE(ComposePose(Rig{}, NodePose{}, Origin(), {}));
}

TEST(AnimationPlayerTests, TheSpartanRestsAndTurnsItsHead)
{
    const LoadedRig& spartan{ SpartanRig() };
    if (!spartan.Reason.empty()) GTEST_SKIP() << spartan.Reason;

    const Rig& rig{ spartan.Body };
    ExpectSameNodes(Compose(rig, MakeRestPose(rig)), rig.Rest, 0.0f);

    // The helmet goes with the head and nothing under the neck moves.
    const std::array<double, 4> turn{ TurnOfDegrees(0, 0, 50) };
    const std::vector<BoneMatrix> nodes{ Compose(rig, PoseWith(rig, "b_head", turn)) };
    const std::array<float, 9> expected{ RotationOfQuaternion(turn) };
    for (const std::string_view name : { "b_head", "b_helmet" })
    {
        const BoneMatrix& rest{ rig.Rest[IndexOf(rig, name)] };
        const BoneMatrix& node{ nodes[IndexOf(rig, name)] };
        EXPECT_NEAR(node.Rotation[0], (expected[0] * rest.Rotation[0]) + (expected[3] * rest.Rotation[1]) + (expected[6] * rest.Rotation[2]), k_Near);
    }
    for (std::size_t node{ 0 }; node < nodes.size(); ++node)
    {
        std::int16_t above{ static_cast<std::int16_t>(node) };
        while (above >= 0 && rig.Names[static_cast<std::size_t>(above)] != "b_head") above = rig.Parents[static_cast<std::size_t>(above)];
        if (above < 0) EXPECT_EQ(nodes[node].Rotation, rig.Rest[node].Rotation) << rig.Names[node];
    }
}