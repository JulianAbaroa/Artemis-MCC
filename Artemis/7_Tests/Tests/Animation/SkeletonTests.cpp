#include <gtest/gtest.h>

import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Tests.Support.Animation;
import std;

// The skeleton of the clips (AN.2): the file of the spartan, a model joined to it by the names of its nodes, and the ones that cannot be posed.

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::NodeRole;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Tests::Support::Animation::LoadedRig;

    using Animation::Skeleton::System::BindSkeleton;
    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Skeleton::System::ParseSkeleton;
    using Animation::Skeleton::Type::k_NoNode;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanDefinition;
    using Tests::Support::Animation::SpartanRig;
}

TEST(AnimationSkeletonTests, ReadsTheFileOfTheSpartan)
{
    const SkeletonDefinition definition{ SpartanDefinition() };
    ASSERT_EQ(definition.Nodes.size(), 82u);
    EXPECT_EQ(definition.Nodes[38].Name, "b_head");
    EXPECT_EQ(definition.Nodes[45].Role, NodeRole::Twist);
    EXPECT_EQ(definition.Humanoid.size(), 52u);
    EXPECT_EQ(definition.Humanoid.at("left_upper_arm"), "b_l_upperarm");
}

TEST(AnimationSkeletonTests, ABrokenFileSaysItsProblem)
{
    for (const std::string_view text : { "{", "[]", R"({"nodes": [], "humanoid": {}})", R"({"nodes": [{"name": "a", "parent": 0, "role": "deform"}], "humanoid": {}})",
        R"({"nodes": [{"name": "a", "parent": -1, "role": "wing"}], "humanoid": {}})", R"({"nodes": [{"name": "a", "parent": -1, "role": "deform"}], "humanoid": {"hips": "b"}})",
        R"({"nodes": [{"name": "a", "parent": -1, "role": "deform"}, {"name": "a", "parent": 0, "role": "deform"}], "humanoid": {}})" })
    {
        EXPECT_FALSE(ParseSkeleton(text).Definition) << text;
        EXPECT_FALSE(ParseSkeleton(text).Problem.empty()) << text;
    }
}

TEST(AnimationSkeletonTests, AModelIsJoinedByNameInAnyOrder)
{
    // The hips after their child, and a node the skeleton does not know.
    const std::vector<std::string> names{ "b_head", "b_pelvis", "antenna" };
    const std::vector<std::int16_t> parents{ 1, -1, 0 };
    const std::vector<BoneMatrix> rest(3, Origin());
    const Rig rig{ BindSkeleton(SpartanDefinition(), names, parents, rest) };

    ASSERT_TRUE(rig.IsValid) << rig.Reason;
    EXPECT_EQ(FindSlot(rig, "head"), 0);
    EXPECT_EQ(FindSlot(rig, "hips"), 1);
    EXPECT_EQ(FindSlot(rig, "left_hand"), k_NoNode);
    EXPECT_EQ(FindNode(rig, "antenna"), 2);
    EXPECT_EQ(rig.Roles[2], NodeRole::Unknown);
    EXPECT_EQ(rig.Order, (std::vector<std::int16_t>{ 1, 0, 2 }));
    EXPECT_EQ(rig.Missing.size(), 80u);
}

TEST(AnimationSkeletonTests, AModelThatCannotBePosedIsRefused)
{
    const SkeletonDefinition definition{ SpartanDefinition() };
    const std::vector<BoneMatrix> rest(2, Origin());
    const auto reasonOf = [&](std::vector<std::string> names, std::vector<std::int16_t> parents) -> std::string
    {
        const Rig rig{ BindSkeleton(definition, names, parents, rest) };
        EXPECT_FALSE(rig.IsValid);
        return rig.Reason;
    };

    EXPECT_FALSE(reasonOf({}, {}).empty());
    EXPECT_FALSE(reasonOf({ "b_pelvis", "b_head", "b_neck0" }, { -1, 0, 0 }).empty());
    EXPECT_FALSE(reasonOf({ "b_pelvis", "b_head" }, { -1, 7 }).empty());
    EXPECT_EQ(reasonOf({ "b_pelvis", "b_head" }, { 1, 0 }), "the parents of the model loop");
    EXPECT_EQ(reasonOf({ "b_neck0", "b_head" }, { -1, 0 }), "the model has no hips node of the skeleton");
}

TEST(AnimationSkeletonTests, TheTwistNodesOfAForearmFollowItsHand)
{
    const Rig rig{ SmallRig() };
    ASSERT_TRUE(rig.IsValid) << rig.Reason;
    ASSERT_EQ(rig.Twists.size(), 2u);
    EXPECT_EQ(rig.Names[rig.Twists[0].Node], "b_l_forearm_fixup");
    EXPECT_EQ(rig.Names[rig.Twists[0].Source], "b_l_hand");
}

TEST(AnimationSkeletonTests, TheSpartanOfTheMapHasEveryNodeOfTheFile)
{
    const LoadedRig& spartan{ SpartanRig() };
    if (!spartan.Reason.empty()) GTEST_SKIP() << spartan.Reason;

    const Rig& rig{ spartan.Body };
    ASSERT_TRUE(rig.IsValid) << rig.Reason;
    EXPECT_EQ(rig.Names.size(), 82u);
    EXPECT_TRUE(rig.Missing.empty());
    EXPECT_EQ(rig.Humanoid.size(), 52u);
    EXPECT_EQ(rig.Twists.size(), 2u);

    // Left is +y and up is +z, as every rotation of a clip takes for granted.
    const auto at = [&](std::string_view slot) -> const BoneMatrix& { return rig.Rest[static_cast<std::size_t>(FindSlot(rig, slot))]; };
    EXPECT_GT(at("left_hand").Translation[1], 0.05f);
    EXPECT_LT(at("right_hand").Translation[1], -0.05f);
    EXPECT_GT(at("head").Translation[2], at("hips").Translation[2]);
    EXPECT_GT(at("left_toes").Translation[0], at("left_foot").Translation[0]);
}