#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.System;
import Animation.Feet.Type;
import Animation.Feet.System;
import Tests.Support.Animation;
import std;

// The feet of an imported clip (AN.3): still while they stand, never under the floor, and the rest of the clip as it was.

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::TrackCurve;
    using Animation::Feet::Type::PlantResult;

    using Common::Math::System::Distance;
    using Animation::Skeleton::System::FindNode;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::SampleClip;
    using Animation::Feet::System::PlantFeet;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::SmallRig;

    constexpr float k_Near{ 2e-4f };

    // The turn of the left thigh and the offset of the hips in a frame.
    struct Step
    {
        double ThighDegrees{ 0.0 };
        std::array<double, 3> Hips{};
    };

    // A sampled clip of 30 frames per second with the legs at rest, but for what each frame says.
    auto MakeClip(std::size_t frames, bool isLooping, const std::function<Step(std::size_t)>& stepOf) -> AnimationClip
    {
        AnimationClip clip{ .Name = "feet", .IsLooping = isLooping, .Duration = static_cast<double>(isLooping ? frames : frames - 1) / 30.0, .Fps = 30.0 };
        for (const std::string_view name : { "b_l_thigh", "b_l_calf", "b_l_foot", "b_r_thigh", "b_r_calf", "b_r_foot" })
        {
            clip.Bones.push_back(BoneTrack{ .Node = std::string{ name }, .Turns = { .Curve = TrackCurve::Linear, .IsSampled = true } });
        }
        clip.Hips = { .Curve = TrackCurve::Linear, .IsSampled = true };
        for (std::size_t frame{ 0 }; frame < frames; ++frame)
        {
            const Step step{ stepOf(frame) };
            for (BoneTrack& bone : clip.Bones) bone.Turns.Values.push_back(TurnOfDegrees(0.0, bone.Node == "b_l_thigh" ? step.ThighDegrees : 0.0, 0.0));
            clip.Hips.Values.push_back(step.Hips);
        }
        return clip;
    }

    // return: A node of the model in every frame.
    auto Follow(const AnimationClip& clip, const Rig& rig, std::string_view name) -> std::vector<BoneMatrix>
    {
        std::vector<BoneMatrix> path{};
        std::vector<BoneMatrix> nodes(rig.Names.size());
        for (std::size_t frame{ 0 }; frame < clip.Hips.Values.size(); ++frame)
        {
            EXPECT_TRUE(ComposePose(rig, SampleClip(clip, BindClip(clip, rig), rig, static_cast<double>(frame) / clip.Fps), Origin(), nodes));
            path.push_back(nodes[static_cast<std::size_t>(FindNode(rig, name))]);
        }
        return path;
    }
}

TEST(AnimationFeetTests, TheFeetStayWhileTheHipsSway)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeClip(60, true, [](std::size_t frame) {
        return Step{ .Hips = { 0.0, 0.01 * std::sin(static_cast<double>(frame) * std::numbers::pi / 30.0), -0.02 } };
    }) };
    const PlantResult result{ PlantFeet(clip, rig, {}) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Stands, 2u);

    for (const std::string_view name : { "b_l_foot", "b_r_foot" })
    {
        const BoneMatrix& rest{ rig.Rest[static_cast<std::size_t>(FindNode(rig, name))] };
        for (const BoneMatrix& foot : Follow(*result.Clip, rig, name))
        {
            EXPECT_LT(Distance(PositionOf(foot), PositionOf(rest)), k_Near) << name;
            for (std::size_t index{ 0 }; index < 9; ++index) EXPECT_NEAR(foot.Rotation[index], rest.Rotation[index], 1e-4f) << name;
        }
    }

    // The hips are lower than at rest: the knees go to the front, and the hips stay where the clip has them.
    for (const BoneMatrix& knee : Follow(*result.Clip, rig, "b_l_calf")) EXPECT_GT(knee.Translation[0], 0.02f);
    EXPECT_EQ(result.Clip->Hips.Values, clip.Hips.Values);
}

TEST(AnimationFeetTests, AFootThatGoesUnderTheFloorIsLifted)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeClip(10, false, [](std::size_t frame) { return Step{ .Hips = { 0.02 * static_cast<double>(frame), 0.0, -0.03 } }; }) };
    const PlantResult result{ PlantFeet(clip, rig, {}) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Stands, 0u);
    EXPECT_EQ(result.Lifted, 20u);
    for (const std::string_view name : { "b_l_foot", "b_r_foot" })
    {
        const std::vector<BoneMatrix> before{ Follow(clip, rig, name) };
        const std::vector<BoneMatrix> after{ Follow(*result.Clip, rig, name) };
        for (std::size_t frame{ 0 }; frame < after.size(); ++frame)
        {
            EXPECT_NEAR(after[frame].Translation[2], 0.02f, k_Near) << name;
            EXPECT_NEAR(after[frame].Translation[0], before[frame].Translation[0], k_Near) << name;
        }
    }
}

TEST(AnimationFeetTests, AFootLeavesAndComesBackWithoutAJump)
{
    const Rig rig{ SmallRig() };
    // The hips drift forward all the time. The left foot stands, swings back up to 40 degrees and stands again.
    const AnimationClip clip{ MakeClip(60, false, [](std::size_t frame) {
        const double swing{ frame > 20 && frame < 40 ? std::sin(static_cast<double>(frame - 20) * std::numbers::pi / 20.0) : 0.0 };
        return Step{ .ThighDegrees = 40.0 * swing, .Hips = { 0.0005 * static_cast<double>(frame), 0.0, -0.01 } };
    }) };
    const PlantResult result{ PlantFeet(clip, rig, {}) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Stands, 3u);

    const std::vector<BoneMatrix> before{ Follow(clip, rig, "b_l_foot") };
    const std::vector<BoneMatrix> after{ Follow(*result.Clip, rig, "b_l_foot") };
    EXPECT_LT(Distance(PositionOf(after[2]), PositionOf(after[17])), k_Near);
    EXPECT_LT(Distance(PositionOf(after[45]), PositionOf(after[58])), k_Near);
    EXPECT_LT(Distance(PositionOf(after[30]), PositionOf(before[30])), k_Near);
    float fastest{ 0.0f };
    for (std::size_t frame{ 1 }; frame < before.size(); ++frame) fastest = (std::max)(fastest, Distance(PositionOf(before[frame]), PositionOf(before[frame - 1])));
    for (std::size_t frame{ 1 }; frame < after.size(); ++frame)
    {
        EXPECT_LT(Distance(PositionOf(after[frame]), PositionOf(after[frame - 1])), fastest * 1.5f) << frame;
        EXPECT_GT(after[frame].Translation[2], 0.02f - k_Near) << frame;
    }
}

TEST(AnimationFeetTests, ALoopThatTravelsDoesNotTakeAFootBackToItsStart)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeClip(60, true, [](std::size_t frame) {
        return Step{ .Hips = { 0.02 * static_cast<double>(std::clamp<std::size_t>(frame, 20, 40) - 20), 0.0, -0.01 } };
    }) };
    const PlantResult result{ PlantFeet(clip, rig, {}) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Stands, 4u);
    const std::vector<BoneMatrix> foot{ Follow(*result.Clip, rig, "b_l_foot") };
    EXPECT_NEAR(foot.front().Translation[0], 0.0f, k_Near);
    EXPECT_NEAR(foot.back().Translation[0], 0.4f, k_Near);
}

TEST(AnimationFeetTests, AFootOnItsToesDoesNotPutThemUnderTheFloor)
{
    const Rig rig{ SmallRig() };
    AnimationClip clip{ MakeClip(20, false, [](std::size_t) { return Step{ .Hips = { 0.0, 0.0, -0.01 } }; }) };
    for (BoneTrack& bone : clip.Bones)
    {
        if (bone.Node == "b_l_foot") std::ranges::fill(bone.Turns.Values, TurnOfDegrees(0.0, 30.0, 0.0));
    }
    const PlantResult result{ PlantFeet(clip, rig, {}) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Stands, 2u);
    for (const std::string_view name : { "b_l_toe", "b_r_toe" })
    {
        const float rest{ rig.Rest[static_cast<std::size_t>(FindNode(rig, name))].Translation[2] };
        for (const BoneMatrix& toe : Follow(*result.Clip, rig, name)) EXPECT_NEAR(toe.Translation[2], rest, k_Near) << name;
    }
}

TEST(AnimationFeetTests, WhatCannotBePlantedIsSaid)
{
    const Rig rig{ SmallRig() };
    AnimationClip clip{ MakeClip(10, false, [](std::size_t) { return Step{}; }) };
    EXPECT_TRUE(PlantFeet(clip, rig, {}).Clip);
    EXPECT_FALSE(PlantFeet(clip, Rig{}, {}).Clip);

    AnimationClip keyed{ clip };
    keyed.Bones.front().Turns.IsSampled = false;
    EXPECT_NE(PlantFeet(keyed, rig, {}).Problem.find("sampled"), std::string::npos);

    clip.Bones.pop_back();
    EXPECT_NE(PlantFeet(clip, rig, {}).Problem.find("legs"), std::string::npos);
}