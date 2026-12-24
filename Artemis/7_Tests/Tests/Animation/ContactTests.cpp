#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Contact.Type;
import Animation.Contact.System;
import Tests.Support.Animation;
import std;

// The contacts between the parts of a body (AN.3f), on boxes made by hand and on the mesh of the spartan (skipped without its map).
namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Player::Type::NodePose;
    using Animation::Contact::Type::ContactBody;
    using Animation::Contact::Type::ContactReading;
    using Animation::Contact::Type::PartContact;
    using Animation::Contact::Type::SkinVertex;
    using Animation::Contact::Type::SolidPart;

    using Common::Math::System::Add;
    using Common::Math::System::QuaternionAbout;
    using Animation::Skeleton::System::FindNode;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::MakeRestPose;
    using Animation::Contact::System::FindContacts;
    using Animation::Contact::System::MakeContactBody;
    using Animation::Contact::System::PartOf;
    using Animation::Contact::System::SkinMesh;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanBody;
    using Tests::Support::Animation::SpartanRig;

    struct Mesh
    {
        std::vector<SkinVertex> Vertices{};
        std::vector<std::array<std::uint32_t, 3>> Triangles{};
    };

    // A box carried by a node, around a place at rest.
    auto AddBox(Mesh& mesh, const Rig& rig, std::string_view node, const Vec3& middle, float half) -> void
    {
        const auto first{ static_cast<std::uint32_t>(mesh.Vertices.size()) };
        for (std::uint32_t corner{ 0 }; corner < 8; ++corner)
        {
            const Vec3 away{ (corner & 1) != 0 ? half : -half, (corner & 2) != 0 ? half : -half, (corner & 4) != 0 ? half : -half };
            mesh.Vertices.push_back(SkinVertex{ .Position = Add(middle, away), .Nodes = { static_cast<std::uint8_t>(FindNode(rig, node)) }, .Weights = { 1.0f } });
        }
        constexpr std::array<std::array<std::uint32_t, 4>, 6> k_Sides{ { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } } };
        for (const auto& [a, b, c, d] : k_Sides)
        {
            mesh.Triangles.push_back({ first + a, first + b, first + c });
            mesh.Triangles.push_back({ first + a, first + c, first + d });
        }
    }

    // return: What touches with a node turned about an axis.
    auto Read(const Rig& rig, const ContactBody& body, std::string_view node, const Vec3& axis, double degrees) -> ContactReading
    {
        NodePose pose{ MakeRestPose(rig) };
        if (!node.empty()) pose.Turns[static_cast<std::size_t>(FindNode(rig, node))] = QuaternionAbout(axis, degrees * std::numbers::pi / 180.0);
        std::vector<BoneMatrix> nodes(rig.Names.size());
        EXPECT_TRUE(ComposePose(rig, pose, Origin(), nodes));
        return FindContacts(rig, body, nodes);
    }
}

TEST(AnimationContactTests, ANodeGoesWithThePartItHangsFrom)
{
    const Rig rig{ SmallRig() };
    EXPECT_EQ(PartOf(rig, FindNode(rig, "b_helmet")), SolidPart::Head);
    EXPECT_EQ(PartOf(rig, FindNode(rig, "b_l_clav")), SolidPart::Chest);
    EXPECT_EQ(PartOf(rig, FindNode(rig, "b_r_forearm_fixup")), SolidPart::RightForearm);
    EXPECT_EQ(PartOf(rig, FindNode(rig, "b_l_middle2")), SolidPart::LeftHand);
    EXPECT_EQ(PartOf(rig, FindNode(rig, "b_pedestal")), SolidPart::None);
}

TEST(AnimationContactTests, SaysHowDeepAPartGoesIntoAnotherAndNothingAtRest)
{
    // A box in the left hand (0, 0.20, 0.41) and one in the pelvis, a gap of 0.12 between them at rest.
    const Rig rig{ SmallRig() };
    Mesh mesh{};
    AddBox(mesh, rig, "b_l_hand", { 0.0f, 0.20f, 0.41f }, 0.02f);
    AddBox(mesh, rig, "b_pelvis", { 0.0f, 0.0f, 0.40f }, 0.06f);
    const ContactBody body{ MakeContactBody(rig, mesh.Vertices, mesh.Triangles) };
    ASSERT_EQ(body.Solids.size(), 2u);
    EXPECT_TRUE(Read(rig, body, "", {}, 0.0).Contacts.empty());

    // The arm hangs from (0, 0.07, 0.54), 0.184 long at 45 degrees. Turned until it hangs straight down only the corner of the box of the hand goes in.
    const ContactReading down{ Read(rig, body, "b_l_upperarm", { 1.0f, 0.0f, 0.0f }, -45.0) };
    for (const PartContact& contact : down.Contacts) EXPECT_LT(contact.Depth, 0.025f);

    // Further in, it is inside.
    const ContactReading in{ Read(rig, body, "b_l_upperarm", { 1.0f, 0.0f, 0.0f }, -60.0) };
    ASSERT_EQ(in.Contacts.size(), 1u);
    EXPECT_EQ(in.Contacts.front().First, SolidPart::Hips);
    EXPECT_EQ(in.Contacts.front().Second, SolidPart::LeftHand);
    EXPECT_GT(in.Contacts.front().Depth, 0.03f);
    EXPECT_LT(in.Contacts.front().Depth, 0.07f);
    EXPECT_TRUE(std::ranges::any_of(in.TriangleDepths, [](float depth) { return depth > 0.02f; }));
}

TEST(AnimationContactTests, PartsThatAJointJoinsAndWhatIsInsideAtRestAreNotContacts)
{
    const Rig rig{ SmallRig() };
    Mesh mesh{};
    AddBox(mesh, rig, "b_l_forearm", { 0.0f, 0.17f, 0.44f }, 0.03f);
    AddBox(mesh, rig, "b_l_hand", { 0.0f, 0.19f, 0.42f }, 0.03f);
    AddBox(mesh, rig, "b_head", { 0.0f, 0.0f, 0.60f }, 0.04f);
    AddBox(mesh, rig, "b_spine3", { 0.0f, 0.0f, 0.54f }, 0.04f);
    const ContactBody body{ MakeContactBody(rig, mesh.Vertices, mesh.Triangles) };
    EXPECT_TRUE(Read(rig, body, "", {}, 0.0).Contacts.empty());
    EXPECT_TRUE(Read(rig, body, "b_l_hand", { 1.0f, 0.0f, 0.0f }, 40.0).Contacts.empty());

    // The chin goes deeper into the chest than it was.
    const ContactReading nod{ Read(rig, body, "b_head", { 0.0f, 1.0f, 0.0f }, 30.0) };
    ASSERT_EQ(nod.Contacts.size(), 1u);
    EXPECT_EQ(nod.Contacts.front().Second, SolidPart::Chest);
    EXPECT_GT(nod.Contacts.front().Depth, 0.005f);
    EXPECT_LT(nod.Contacts.front().Depth, 0.03f);
}

TEST(AnimationContactTests, TheHollowOfAPartIsNotInsideIt)
{
    // The chest is two boxes with the head between them: inside the shape around both, in the surface of none.
    const Rig rig{ SmallRig() };
    Mesh mesh{};
    AddBox(mesh, rig, "b_spine3", { 0.10f, 0.0f, 0.60f }, 0.03f);
    AddBox(mesh, rig, "b_spine3", { -0.10f, 0.0f, 0.60f }, 0.03f);
    AddBox(mesh, rig, "b_head", { 0.0f, 0.0f, 0.70f }, 0.01f);
    const ContactBody body{ MakeContactBody(rig, mesh.Vertices, mesh.Triangles) };

    // Turned upside down the head comes to the height of the boxes, and with a right angle it reaches the one ahead.
    EXPECT_TRUE(Read(rig, body, "b_head", { 0.0f, 1.0f, 0.0f }, 170.0).Contacts.empty());
    const ContactReading ahead{ Read(rig, body, "b_head", { 0.0f, 1.0f, 0.0f }, 90.0) };
    ASSERT_EQ(ahead.Contacts.size(), 1u);
    EXPECT_NEAR(ahead.Contacts.front().Depth, 0.02f, 0.001f);
}

TEST(AnimationContactTests, TheMeshOfTheSpartanStandsOnTheFloorAndTouchesNothingAtRest)
{
    if (!SpartanRig().Reason.empty()) GTEST_SKIP() << SpartanRig().Reason;

    const Rig& rig{ SpartanRig().Body };
    const ContactBody& body{ SpartanBody() };
    ASSERT_GT(body.Triangles.size(), 10000u);
    for (const SkinVertex& vertex : body.Vertices) ASSERT_NEAR(vertex.Weights[0] + vertex.Weights[1] + vertex.Weights[2] + vertex.Weights[3], 1.0f, 1e-4f);

    std::vector<BoneMatrix> nodes(rig.Names.size());
    ASSERT_TRUE(ComposePose(rig, MakeRestPose(rig), Origin(), nodes));
    const std::vector<Vec3> places{ SkinMesh(rig, body.Vertices, nodes) };
    const auto [lowest, highest]{ std::ranges::minmax(places, {}, &Vec3::Z) };
    EXPECT_NEAR(lowest.Z, 0.0f, 0.004f);
    EXPECT_NEAR(highest.Z, 0.67f, 0.01f);
    for (const PartContact& contact : FindContacts(rig, body, nodes).Contacts) EXPECT_LT(contact.Depth, 1e-4f);
}