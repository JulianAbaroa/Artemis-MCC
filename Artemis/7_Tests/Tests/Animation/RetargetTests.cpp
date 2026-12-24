#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.System;
import Animation.Bvh.Type;
import Animation.Bvh.System;
import Animation.Retarget.Type;
import Animation.Retarget.System;
import Tests.Support.Animation;
import std;

// From a .bvh to a clip (AN.3): the names of the joints, a T pose against the A pose of the model, the sides, the axes and the units of the file. The files are
// written here: a performer in a T pose, looking at +z with y up, in centimeters.

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Skeleton::Type::Rig;
    using Animation::Bvh::Type::BvhReading;
    using Animation::Retarget::Type::NamesReading;
    using Animation::Retarget::Type::RetargetOptions;
    using Animation::Retarget::Type::RetargetResult;
    using Animation::Retarget::Type::UpAxis;
    using Tests::Support::Animation::LoadedRig;

    using Common::Math::System::Dot;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Normalize;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::Subtract;
    using Common::Math::System::Turn;
    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Clip::System::FormatClip;
    using Animation::Clip::System::ParseClip;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::SampleClip;
    using Animation::Bvh::System::ParseBvh;
    using Animation::Retarget::System::CloseLoop;
    using Animation::Retarget::System::ParseNames;
    using Animation::Retarget::System::RemoveTravel;
    using Animation::Retarget::System::Retarget;
    using Tests::Support::Animation::DataFolder;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::ReadText;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanRig;

    // A position in world units and the cosine of a direction (half a degree).
    constexpr float k_Near{ 1e-4f };
    constexpr float k_SameWay{ 0.99996f };

    struct Joint
    {
        std::string_view Name{};
        std::string_view Parent{};
        Vec3 Offset{};
    };

    // The performer in a T pose, with the names of Mixamo. Its legs are 80 long and its ankles 8 over the floor.
    constexpr std::array<Joint, 20> k_Performer{ {
        { "Hips", "", { 0, 90, 0 } },
        { "Spine", "Hips", { 0, 10, 0 } },
        { "Spine1", "Spine", { 0, 12, 0 } },
        { "Spine2", "Spine1", { 0, 12, 0 } },
        { "Neck", "Spine2", { 0, 18, 0 } },
        { "Head", "Neck", { 0, 10, 0 } },
        { "LeftShoulder", "Spine2", { 5, 14, 0 } },
        { "LeftArm", "LeftShoulder", { 12, 0, 0 } },
        { "LeftForeArm", "LeftArm", { 28, 0, 0 } },
        { "LeftHand", "LeftForeArm", { 26, 0, 0 } },
        { "RightShoulder", "Spine2", { -5, 14, 0 } },
        { "RightArm", "RightShoulder", { -12, 0, 0 } },
        { "RightForeArm", "RightArm", { -28, 0, 0 } },
        { "RightHand", "RightForeArm", { -26, 0, 0 } },
        { "LeftUpLeg", "Hips", { 9, -2, 0 } },
        { "LeftLeg", "LeftUpLeg", { 0, -40, 0 } },
        { "LeftFoot", "LeftLeg", { 0, -40, 0 } },
        { "RightUpLeg", "Hips", { -9, -2, 0 } },
        { "RightLeg", "RightUpLeg", { 0, -40, 0 } },
        { "RightFoot", "RightLeg", { 0, -40, 0 } } } };

    // The turns of a joint in one frame, in degrees about the axes of the file (z, then x, then y, as most files write them).
    struct JointTurn
    {
        std::string_view Name{};
        Vec3 Degrees{};
    };

    struct Frame
    {
        Vec3 Hips{ 0, 90, 0 };
        std::vector<JointTurn> Turns{};
    };

    // How a file writes the same performer.
    struct FileStyle
    {
        std::function<std::string(std::string_view)> Rename{};
        bool IsZUp{ false };
        float Unit{ 1.0f };
    };

    // return: A vector or the axes of a turn in the axes of the file. With z up the performer looks at -y.
    auto InFile(const Vec3& v, const FileStyle& style) -> Vec3
    {
        return style.IsZUp ? Vec3{ v.X, -v.Z, v.Y } : v;
    }

    auto WriteBvh(const std::vector<Frame>& frames, const FileStyle& style = {}) -> std::string
    {
        std::string text{ "HIERARCHY\n" };
        const auto place = [&](const Vec3& v) -> std::string
        {
            const Vec3 written{ InFile(v, style) };
            return std::format("{} {} {}", written.X * style.Unit, written.Y * style.Unit, written.Z * style.Unit);
        };
        const auto write = [&](this const auto& self, const Joint& joint) -> void
        {
            const bool isRoot{ joint.Parent.empty() };
            text += std::format("{} {}\n{{\nOFFSET {}\nCHANNELS {}{}\n", isRoot ? "ROOT" : "JOINT", style.Rename ? style.Rename(joint.Name) : std::string{ joint.Name },
                place(joint.Offset), isRoot ? "6 Xposition Yposition Zposition " : "3 ", style.IsZUp ? "Yrotation Xrotation Zrotation" : "Zrotation Xrotation Yrotation");
            bool isLeaf{ true };
            for (const Joint& child : k_Performer)
            {
                if (child.Parent != joint.Name) continue;
                isLeaf = false;
                self(child);
            }
            if (isLeaf) text += "End Site\n{\nOFFSET 0 0 0\n}\n";
            text += "}\n";
        };
        write(k_Performer[0]);

        // The channels go in the order the joints were written: depth first, as k_Performer is.
        text += std::format("MOTION\nFrames: {}\nFrame Time: 0.0333333\n", frames.size());
        for (const Frame& frame : frames)
        {
            text += place(frame.Hips);
            for (const Joint& joint : k_Performer)
            {
                const auto turn{ std::ranges::find(frame.Turns, joint.Name, &JointTurn::Name) };
                const Vec3 degrees{ turn != frame.Turns.end() ? turn->Degrees : Vec3{} };
                // z of the performer is -y of a file with z up.
                text += std::format(" {} {} {}", style.IsZUp ? -degrees.Z : degrees.Z, degrees.X, degrees.Y);
            }
            text += "\n";
        }
        return text;
    }

    // The arms from the T pose to 45 degrees down.
    auto ArmsDown() -> std::vector<JointTurn>
    {
        return { { "LeftArm", { 0, 0, -45 } }, { "RightArm", { 0, 0, 45 } } };
    }

    auto Import(const std::string& text, const Rig& rig, const RetargetOptions& options = {}) -> RetargetResult
    {
        const BvhReading reading{ ParseBvh(text) };
        EXPECT_TRUE(reading.Motion) << reading.Problem;
        const NamesReading names{ ParseNames(ReadText(DataFolder("Skeletons") / "humanoid_names.json")) };
        EXPECT_EQ(names.Conventions.size(), 4u) << names.Problem;
        return reading.Motion ? Retarget(*reading.Motion, names.Conventions, rig, options) : RetargetResult{};
    }

    // return: The nodes of a frame of the clip with the model at the origin.
    auto NodesAt(const RetargetResult& result, const Rig& rig, std::size_t frame) -> std::vector<BoneMatrix>
    {
        std::vector<BoneMatrix> nodes(rig.Names.size());
        EXPECT_TRUE(result.Clip) << result.Problem;
        if (result.Clip) EXPECT_TRUE(ComposePose(rig, SampleClip(*result.Clip, BindClip(*result.Clip, rig), rig, static_cast<double>(frame) / result.Clip->Fps), Origin(), nodes));
        return nodes;
    }

    // return: The direction from one slot to another.
    auto Way(const std::vector<BoneMatrix>& nodes, const Rig& rig, std::string_view from, std::string_view to) -> Vec3
    {
        return Normalize(Subtract(PositionOf(nodes[static_cast<std::size_t>(FindSlot(rig, to))]), PositionOf(nodes[static_cast<std::size_t>(FindSlot(rig, from))])));
    }

    auto ExpectWay(const Vec3& actual, const Vec3& expected) -> void
    {
        EXPECT_GT(Dot(actual, Normalize(expected)), k_SameWay) << actual.X << ", " << actual.Y << ", " << actual.Z;
    }
}

TEST(AnimationRetargetTests, ATPoseStaysATPoseAndItsArmsDownAreTheRestOfTheModel)
{
    const Rig rig{ SmallRig() };
    const RetargetResult result{ Import(WriteBvh({ Frame{}, Frame{ .Turns = ArmsDown() } }), rig) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Convention, "mixamo");
    EXPECT_NEAR(result.Clip->Fps, 30.0, 1e-3);

    // The offsets are a T pose: the arms of the model go level, although its rest has them down.
    const std::vector<BoneMatrix> open{ NodesAt(result, rig, 0) };
    ExpectWay(Way(open, rig, "left_upper_arm", "left_hand"), Vec3{ 0, 1, 0 });
    ExpectWay(Way(open, rig, "right_upper_arm", "right_hand"), Vec3{ 0, -1, 0 });

    // The legs of the small body are not quite straight and the ones of the performer are, so only the upper body is compared.
    // They stand a little higher.
    const std::vector<BoneMatrix> down{ NodesAt(result, rig, 1) };
    const auto hips{ static_cast<std::size_t>(FindSlot(rig, "hips")) };
    const float lift{ down[hips].Translation[2] - rig.Rest[hips].Translation[2] };
    for (const std::string_view name : { "b_l_upperarm", "b_l_forearm", "b_l_hand", "b_l_middle2", "b_r_upperarm", "b_r_hand", "b_head", "b_l_forearm_fixup" })
    {
        const auto node{ static_cast<std::size_t>(FindNode(rig, name)) };
        for (std::size_t index{ 0 }; index < 9; ++index) EXPECT_NEAR(down[node].Rotation[index], rig.Rest[node].Rotation[index], 1e-3f) << name;
        for (std::size_t axis{ 0 }; axis < 3; ++axis) EXPECT_NEAR(down[node].Translation[axis] - (axis == 2 ? lift : 0.0f), rig.Rest[node].Translation[axis], k_Near) << name;
    }
}

TEST(AnimationRetargetTests, EachSideMovesItsOwnSide)
{
    const Rig rig{ SmallRig() };
    // The left forearm of the performer (+x) bends forward (+z), the right leg lifts forward, and the head turns to the left.
    const RetargetResult result{ Import(WriteBvh({ Frame{ .Turns = { { "LeftForeArm", { 0, -90, 0 } }, { "RightUpLeg", { -90, 0, 0 } }, { "Head", { 0, 90, 0 } } } } }), rig) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    const std::vector<BoneMatrix> nodes{ NodesAt(result, rig, 0) };
    ExpectWay(Way(nodes, rig, "left_upper_arm", "left_lower_arm"), Vec3{ 0, 1, 0 });
    ExpectWay(Way(nodes, rig, "left_lower_arm", "left_hand"), Vec3{ 1, 0, 0 });
    ExpectWay(Way(nodes, rig, "right_lower_arm", "right_hand"), Vec3{ 0, -1, 0 });
    ExpectWay(Way(nodes, rig, "right_upper_leg", "right_lower_leg"), Vec3{ 1, 0, 0 });
    ExpectWay(Way(nodes, rig, "left_upper_leg", "left_lower_leg"), Vec3{ 0, 0, -1 });

    // What pointed forward in the head of the rest points to the left.
    const auto head{ static_cast<std::size_t>(FindSlot(rig, "head")) };
    EXPECT_NEAR(nodes[head].Rotation[1], rig.Rest[head].Rotation[0], k_Near);
}

TEST(AnimationRetargetTests, TheSameMotionInOtherAxesAndUnitsIsTheSameClip)
{
    const Rig rig{ SmallRig() };
    const std::vector<Frame> frames{ Frame{}, Frame{ .Hips = { 4, 80, 10 }, .Turns = { { "LeftArm", { 20, 0, 0 } }, { "Spine", { 0, 30, 0 } }, { "RightLeg", { 40, 0, 0 } }, { "Neck", { 0, 0, 25 } } } } };
    const RetargetResult expected{ Import(WriteBvh(frames), rig) };
    const RetargetResult actual{ Import(WriteBvh(frames, FileStyle{ .IsZUp = true, .Unit = 0.01f }), rig) };
    ASSERT_TRUE(expected.Clip && actual.Clip) << actual.Problem;
    EXPECT_NEAR(actual.Scale, expected.Scale * 100.0, 1e-3);
    for (const std::size_t frame : { 0u, 1u })
    {
        const std::vector<BoneMatrix> a{ NodesAt(actual, rig, frame) };
        const std::vector<BoneMatrix> b{ NodesAt(expected, rig, frame) };
        for (std::size_t node{ 0 }; node < a.size(); ++node)
        {
            for (std::size_t axis{ 0 }; axis < 3; ++axis) EXPECT_NEAR(a[node].Translation[axis], b[node].Translation[axis], k_Near) << frame << " " << rig.Names[node];
        }
    }

    // The axis can be given instead of found.
    EXPECT_EQ(Import(WriteBvh(frames), rig, RetargetOptions{ .Up = UpAxis::Y }).Clip->Hips.Values, expected.Clip->Hips.Values);
}

TEST(AnimationRetargetTests, TheHipsMoveByTheLengthOfTheLegs)
{
    const Rig rig{ SmallRig() };
    // The performer goes 40 forward and 8 to its left, and then crouches 20 with the feet where they were.
    const RetargetResult result{ Import(WriteBvh({ Frame{ .Hips = { 3, 90, 5 } }, Frame{ .Hips = { 11, 90, 45 } }, Frame{ .Hips = { 3, 95, 5 } } }), rig) };
    ASSERT_TRUE(result.Clip) << result.Problem;

    // Two bones of 0.15005 against 80.
    EXPECT_NEAR(result.Scale, 0.3001 / 80.0, 1e-6);
    const std::vector<std::array<double, 3>>& hips{ result.Clip->Hips.Values };
    ASSERT_EQ(hips.size(), 3u);
    EXPECT_NEAR(hips[0][0], 0.0, 1e-6);
    // The legs of the performer are straight and the ones of the small body are not quite.
    EXPECT_NEAR(hips[0][2], 0.0, 2e-4);
    EXPECT_NEAR(hips[1][0], 40.0 * result.Scale, 1e-6);
    EXPECT_NEAR(hips[1][1], 8.0 * result.Scale, 1e-6);
    EXPECT_NEAR(hips[2][2] - hips[0][2], 5.0 * result.Scale, 1e-6);
}

TEST(AnimationRetargetTests, EveryConventionIsRecognized)
{
    const Rig rig{ SmallRig() };
    const std::map<std::string_view, std::string_view> biped{ { "Hips", "Pelvis" }, { "LeftShoulder", "L Clavicle" }, { "LeftArm", "L UpperArm" },
        { "LeftForeArm", "L Forearm" }, { "LeftHand", "L Hand" }, { "RightShoulder", "R Clavicle" }, { "RightArm", "R UpperArm" }, { "RightForeArm", "R Forearm" },
        { "RightHand", "R Hand" }, { "LeftUpLeg", "L Thigh" }, { "LeftLeg", "L Calf" }, { "LeftFoot", "L Foot" }, { "RightUpLeg", "R Thigh" }, { "RightLeg", "R Calf" },
        { "RightFoot", "R Foot" } };
    const std::map<std::string_view, std::string_view> cmu{ { "Spine", "LowerBack" }, { "Spine1", "Spine" }, { "Spine2", "Spine1" } };
    const std::map<std::string_view, std::string_view> poser{ { "Spine", "Chest" }, { "Spine1", "Chest2" }, { "Spine2", "Chest3" }, { "LeftShoulder", "LeftCollar" },
        { "LeftArm", "LeftShoulder" }, { "LeftForeArm", "LeftElbow" }, { "LeftHand", "LeftWrist" }, { "RightShoulder", "RightCollar" }, { "RightArm", "RightShoulder" },
        { "RightForeArm", "RightElbow" }, { "RightHand", "RightWrist" }, { "LeftUpLeg", "LeftHip" }, { "LeftLeg", "LeftKnee" }, { "LeftFoot", "LeftAnkle" },
        { "RightUpLeg", "RightHip" }, { "RightLeg", "RightKnee" }, { "RightFoot", "RightAnkle" } };
    const auto styleOf = [](const std::map<std::string_view, std::string_view>& names, std::string prefix) -> FileStyle
    {
        return FileStyle{ .Rename = [names, prefix](std::string_view name) {
            const auto found{ names.find(name) };
            return prefix + std::string{ found != names.end() ? found->second : name };
        } };
    };

    const std::vector<Frame> frames{ Frame{ .Turns = ArmsDown() } };
    const std::vector<BoneMatrix> expected{ NodesAt(Import(WriteBvh(frames), rig), rig, 0) };
    const std::array<std::pair<std::string_view, FileStyle>, 5> styles{ std::pair{ std::string_view{ "mixamo" }, styleOf({}, "mixamorig:") },
        std::pair{ std::string_view{ "mixamo" }, styleOf({}, "mixamorig_") }, std::pair{ std::string_view{ "cmu" }, styleOf(cmu, "") },
        std::pair{ std::string_view{ "biped" }, styleOf(biped, "Bip01 ") }, std::pair{ std::string_view{ "poser" }, styleOf(poser, "") } };
    for (const auto& [name, style] : styles)
    {
        const RetargetResult result{ Import(WriteBvh(frames, style), rig) };
        ASSERT_TRUE(result.Clip) << name << ": " << result.Problem;
        EXPECT_EQ(result.Convention, name);
        EXPECT_TRUE(result.IgnoredJoints.empty()) << name << ": " << result.IgnoredJoints.front();
        const std::vector<BoneMatrix> nodes{ NodesAt(result, rig, 0) };
        for (std::size_t node{ 0 }; node < nodes.size(); ++node) EXPECT_NEAR(nodes[node].Translation[2], expected[node].Translation[2], k_Near) << name;
    }
}

TEST(AnimationRetargetTests, WhatDoesNotMatchIsSaid)
{
    const Rig rig{ SmallRig() };
    const auto renamed = [&](std::string_view joint, std::string_view name) -> RetargetResult
    {
        return Import(WriteBvh({ Frame{} }, FileStyle{ .Rename = [=](std::string_view old) { return std::string{ old == joint ? name : old }; } }), rig);
    };

    const RetargetResult tail{ renamed("Head", "Antenna") };
    ASSERT_TRUE(tail.Clip) << tail.Problem;
    EXPECT_EQ(tail.IgnoredJoints, std::vector<std::string>{ "Antenna" });
    EXPECT_TRUE(std::ranges::contains(tail.EmptySlots, "head"));
    EXPECT_FALSE(std::ranges::contains(tail.Clip->Bones, "b_head", &BoneTrack::Node));

    const RetargetResult legless{ renamed("LeftLeg", "Pogo") };
    EXPECT_FALSE(legless.Clip);
    EXPECT_NE(legless.Problem.find("left_lower_leg"), std::string::npos) << legless.Problem;

    EXPECT_FALSE(Import(WriteBvh({ Frame{} }), rig, RetargetOptions{ .RestFrame = 5 }).Clip);
    EXPECT_FALSE(Import(WriteBvh({ Frame{} }), rig, RetargetOptions{ .FirstFrame = 5 }).Clip);
    EXPECT_FALSE(Import(WriteBvh({ Frame{} }), Rig{}).Clip);
}

TEST(AnimationRetargetTests, ARestFrameTakesThePlaceOfTheOffsets)
{
    const Rig rig{ SmallRig() };
    // The same T pose in the first frame, but as the arms down of a file taken for its rest: the second frame lifts them from there.
    const RetargetResult result{ Import(WriteBvh({ Frame{ .Turns = ArmsDown() }, Frame{} }), rig, RetargetOptions{ .RestFrame = 0, .FirstFrame = 0 }) };
    const std::vector<BoneMatrix> down{ NodesAt(result, rig, 0) };
    ExpectWay(Way(down, rig, "left_upper_arm", "left_hand"), Vec3{ 0, 1, -1 });
    ExpectWay(Way(NodesAt(result, rig, 1), rig, "left_upper_arm", "left_hand"), Vec3{ 0, 1, 0 });
}

TEST(AnimationRetargetTests, ALoneFingerDoesNotHideTheConventionOfTheBody)
{
    // The files of CMU name the first finger as Mixamo does, and the bones of the back in another way.
    const Rig rig{ SmallRig() };
    const FileStyle style{ .Rename = [](std::string_view name) {
        const std::map<std::string_view, std::string_view> names{ { "Spine", "LowerBack" }, { "Spine1", "Spine" }, { "Spine2", "Spine1" }, { "Neck", "LeftHandIndex1" } };
        const auto found{ names.find(name) };
        return std::string{ found != names.end() ? found->second : name };
    } };
    const RetargetResult result{ Import(WriteBvh({ Frame{} }, style), rig) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Convention, "cmu");
    EXPECT_EQ(result.IgnoredJoints, std::vector<std::string>{ "LeftHandIndex1" });
}

TEST(AnimationRetargetTests, TheFrameAConventionAddsIsTheRestAndNotPartOfTheClip)
{
    const Rig rig{ SmallRig() };
    const FileStyle style{ .Rename = [](std::string_view name) {
        return std::string{ name == "Spine" ? "LowerBack" : (name == "Spine1" ? "Spine" : (name == "Spine2" ? "Spine1" : name)) };
    } };
    // The head of the offsets looks 30 degrees down when it is straight in the added frame.
    const JointTurn straight{ "Head", { -30, 0, 0 } };
    const RetargetResult result{ Import(WriteBvh({ Frame{ .Turns = { straight } }, Frame{ .Turns = { straight } }, Frame{ .Turns = { straight } } }, style), rig) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_EQ(result.Clip->Hips.Values.size(), 2u);
    const auto head{ static_cast<std::size_t>(FindSlot(rig, "head")) };
    const std::vector<BoneMatrix> nodes{ NodesAt(result, rig, 0) };
    for (std::size_t index{ 0 }; index < 9; ++index) EXPECT_NEAR(nodes[head].Rotation[index], rig.Rest[head].Rotation[index], 1e-3f);

    EXPECT_EQ(Import(WriteBvh({ Frame{}, Frame{}, Frame{} }, style), rig, RetargetOptions{ .FirstFrame = 0 }).Clip->Hips.Values.size(), 3u);
}

TEST(AnimationRetargetTests, TheClipLooksForwardWhateverWayThePerformerFaced)
{
    const Rig rig{ SmallRig() };
    const auto walk = [&](float degrees, float swing) -> std::string
    {
        std::vector<Frame> frames{};
        for (std::size_t frame{ 0 }; frame < 3; ++frame)
        {
            const auto step{ static_cast<float>(frame) };
            const float radians{ degrees * std::numbers::pi_v<float> / 180.0f };
            frames.push_back(Frame{ .Hips = { 50.0f + (10.0f * step * std::sin(radians)), 90.0f, 10.0f * step * std::cos(radians) },
                .Turns = { { "Hips", { 0, degrees + (swing * (step - 1.0f)), 0 } } } });
        }
        return WriteBvh(frames);
    };

    // The hips swing 10 degrees to each side of the way of the walk, which is the one that has to be forward.
    for (const float degrees : { 0.0f, 90.0f, 180.0f, -130.0f })
    {
        const RetargetResult result{ Import(walk(degrees, 10.0f), rig) };
        ASSERT_TRUE(result.Clip) << result.Problem;
        EXPECT_NEAR(result.Clip->Hips.Values[2][0], 20.0 * result.Scale, 1e-5) << degrees;
        EXPECT_NEAR(result.Clip->Hips.Values[2][1], 0.0, 1e-5) << degrees;
        ExpectWay(Way(NodesAt(result, rig, 1), rig, "right_upper_leg", "left_upper_leg"), Vec3{ 0, 1, 0 });
    }

    // One that turns around starts looking forward.
    ExpectWay(Way(NodesAt(Import(walk(0.0f, 120.0f), rig), rig, 0), rig, "right_upper_leg", "left_upper_leg"), Vec3{ 0, 1, 0 });
}

TEST(AnimationRetargetTests, TheFeetAreOnTheFloorWithARestOfLegsApart)
{
    const Rig rig{ SmallRig() };
    const Frame apart{ .Turns = { { "LeftUpLeg", { 0, 0, 25 } }, { "RightUpLeg", { 0, 0, -25 } } } };
    const RetargetResult result{ Import(WriteBvh({ apart, Frame{} }), rig, RetargetOptions{ .RestFrame = 0, .FirstFrame = 1 }) };
    const std::vector<BoneMatrix> nodes{ NodesAt(result, rig, 0) };
    for (const std::string_view name : { "b_l_foot", "b_r_foot" }) EXPECT_GE(nodes[static_cast<std::size_t>(FindNode(rig, name))].Translation[2], 0.02f - k_Near) << name;
    float lowest{ 1.0f };
    for (const std::string_view name : { "b_l_foot", "b_r_foot", "b_l_toe", "b_r_toe" })
    {
        const auto node{ static_cast<std::size_t>(FindNode(rig, name)) };
        lowest = (std::min)(lowest, nodes[node].Translation[2] - rig.Rest[node].Translation[2]);
    }
    EXPECT_NEAR(lowest, 0.0f, k_Near);
}

TEST(AnimationRetargetTests, AWalkInItsPlaceKeepsItsSwayAndItsHeight)
{
    const Rig rig{ SmallRig() };
    std::vector<Frame> frames{};
    for (std::size_t frame{ 0 }; frame <= 30; ++frame)
    {
        const double phase{ static_cast<double>(frame) * std::numbers::pi / 15.0 };
        frames.push_back(Frame{ .Hips = { static_cast<float>(3.0 * std::sin(phase)), static_cast<float>(90.0 + (2.0 * std::sin(phase))), 5.0f * static_cast<float>(frame) } });
    }
    RetargetResult result{ Import(WriteBvh(frames), rig, RetargetOptions{ .IsLooping = true }) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    const std::vector<std::array<double, 3>> before{ result.Clip->Hips.Values };
    const Vec3 travel{ RemoveTravel(*result.Clip) };
    EXPECT_NEAR(travel.X, 5.0 * result.Scale * 30.0, 1e-3);
    EXPECT_NEAR(travel.Y, 0.0, 1e-5);
    for (std::size_t frame{ 0 }; frame < before.size(); ++frame)
    {
        EXPECT_NEAR(result.Clip->Hips.Values[frame][0], 0.0, 1e-5) << frame;
        EXPECT_NEAR(result.Clip->Hips.Values[frame][1], before[frame][1], 1e-5) << frame;
        EXPECT_EQ(result.Clip->Hips.Values[frame][2], before[frame][2]) << frame;
    }
}

TEST(AnimationRetargetTests, WhatTheEndOfALoopLacksIsSharedOutAlongIt)
{
    // A head that swings and ends 12 degrees away and hips that end 4 units higher than where the next turn begins.
    const Rig rig{ SmallRig() };
    constexpr std::size_t k_Frames{ 30 };
    std::vector<Frame> frames{};
    for (std::size_t frame{ 0 }; frame < k_Frames; ++frame)
    {
        const double share{ static_cast<double>(frame) / static_cast<double>(k_Frames) };
        const double swing{ std::sin(share * 2.0 * std::numbers::pi) };
        frames.push_back(Frame{ .Hips = { 0.0f, static_cast<float>(90.0 + (4.0 * share)), 0.0f },
            .Turns = { { "Head", { 0, static_cast<float>((10.0 * swing) + (12.0 * share)), 0 } } } });
    }
    const std::string text{ WriteBvh(frames) };

    const auto degreesBetween = [](const std::array<double, 4>& a, const std::array<double, 4>& b) -> double
    {
        const double dot{ std::abs((a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]) + (a[3] * b[3])) };
        return 2.0 * std::acos((std::min)(dot, 1.0)) * 180.0 / std::numbers::pi;
    };
    const auto headOf = [](const AnimationClip& clip) -> const std::vector<std::array<double, 4>>&
    {
        return std::ranges::find(clip.Bones, "b_head", &BoneTrack::Node)->Turns.Values;
    };

    RetargetResult loop{ Import(text, rig, RetargetOptions{ .IsLooping = true }) };
    ASSERT_TRUE(loop.Clip) << loop.Problem;
    const AnimationClip before{ *loop.Clip };
    ASSERT_GT(degreesBetween(headOf(before).back(), headOf(before).front()), 9.0);
    CloseLoop(*loop.Clip);

    const std::vector<std::array<double, 4>>& head{ headOf(*loop.Clip) };
    double fastest{ 0.0 };
    for (std::size_t frame{ 0 }; frame + 1 < head.size(); ++frame) fastest = (std::max)(fastest, degreesBetween(head[frame], head[frame + 1]));
    EXPECT_LT(degreesBetween(head.back(), head.front()), fastest + 0.1);
    for (std::size_t frame{ 0 }; frame < head.size(); ++frame) EXPECT_LT(degreesBetween(head[frame], headOf(before)[frame]), 6.5) << frame;

    const std::vector<std::array<double, 3>>& hips{ loop.Clip->Hips.Values };
    EXPECT_NEAR(hips.back()[2], hips.front()[2], 1e-3);

    RetargetResult once{ Import(text, rig) };
    const std::vector<std::array<double, 4>> untouched{ headOf(*once.Clip) };
    CloseLoop(*once.Clip);
    EXPECT_EQ(headOf(*once.Clip), untouched);
}

TEST(AnimationRetargetTests, AFastFileKeepsOneFrameOutOfSomeAndTheClipCanBeWritten)
{
    const Rig rig{ SmallRig() };
    std::string text{ WriteBvh(std::vector<Frame>(9)) };
    text.replace(text.find("0.0333333"), 9, "0.0083333");
    const RetargetResult result{ Import(text, rig, RetargetOptions{ .Name = "still", .Skeleton = "spartan_reach", .FirstFrame = 1, .LastFrame = 5 }) };
    ASSERT_TRUE(result.Clip) << result.Problem;
    EXPECT_NEAR(result.Clip->Fps, 30.0, 0.01);
    EXPECT_EQ(result.Clip->Hips.Values.size(), 2u);

    const auto reading{ ParseClip(FormatClip(*result.Clip)) };
    ASSERT_TRUE(reading.Clip) << reading.Problem;
    EXPECT_EQ(reading.Clip->Bones.size(), result.Clip->Bones.size());
}

TEST(AnimationRetargetTests, TheSpartanTakesATPoseAndItsOwnRest)
{
    const LoadedRig& spartan{ SpartanRig() };
    if (!spartan.Reason.empty()) GTEST_SKIP() << spartan.Reason;

    const Rig& rig{ spartan.Body };
    const RetargetResult open{ Import(WriteBvh({ Frame{} }), rig) };
    ASSERT_TRUE(open.Clip) << open.Problem;
    const std::vector<BoneMatrix> level{ NodesAt(open, rig, 0) };
    ExpectWay(Way(level, rig, "left_upper_arm", "left_lower_arm"), Vec3{ 0, 1, 0 });
    ExpectWay(Way(level, rig, "left_lower_arm", "left_hand"), Vec3{ 0, 1, 0 });
    ExpectWay(Way(level, rig, "right_lower_arm", "right_hand"), Vec3{ 0, -1, 0 });
    ExpectWay(Way(level, rig, "left_upper_leg", "left_foot"), Vec3{ 0, 0, -1 });

    // From its T pose the performer puts each arm bone the way the A pose of the spartan has it: the arms come back to the rest of the spartan.
    Frame lowered{};
    for (const auto& [side, joint, sign] : { std::tuple{ std::string{ "left_" }, std::string_view{ "LeftArm" }, 1.0f }, std::tuple{ std::string{ "right_" }, std::string_view{ "RightArm" }, -1.0f } })
    {
        std::array<double, 4> above{ 0.0, 0.0, 0.0, 1.0 };
        const std::array<std::string, 3> slots{ side + "upper_arm", side + "lower_arm", side + "hand" };
        const std::array<std::string_view, 2> joints{ joint, joint == "LeftArm" ? "LeftForeArm" : "RightForeArm" };
        for (std::size_t bone{ 0 }; bone < 2; ++bone)
        {
            // In the axes of the file (x left, y up, z forward) and inside the bone above, as the turn about z and then y that takes the T pose there.
            const Vec3 way{ Way(rig.Rest, rig, slots[bone], slots[bone + 1]) };
            const Vec3 local{ Turn(InverseQuaternion(above), Vec3{ way.Y * sign, way.Z * sign, way.X * sign }) };
            const double aboutZ{ std::atan2(local.Y, local.X) };
            const double aboutY{ -std::asin(local.Z) };
            lowered.Turns.push_back({ joints[bone], Vec3{ 0.0f, static_cast<float>(aboutY * 180.0 / std::numbers::pi), static_cast<float>(aboutZ * 180.0 / std::numbers::pi) } });
            above = MultiplyQuaternions(above, MultiplyQuaternions(QuaternionAbout(Vec3{ 0, 0, 1 }, aboutZ), QuaternionAbout(Vec3{ 0, 1, 0 }, aboutY)));
        }
    }
    const std::vector<BoneMatrix> down{ NodesAt(Import(WriteBvh({ lowered }), rig), rig, 0) };
    const auto hips{ static_cast<std::size_t>(FindSlot(rig, "hips")) };
    const float lift{ down[hips].Translation[2] - rig.Rest[hips].Translation[2] };
    for (const std::string_view slot : { "left_lower_arm", "left_hand", "right_lower_arm", "right_hand" })
    {
        const auto node{ static_cast<std::size_t>(FindSlot(rig, slot)) };
        for (std::size_t axis{ 0 }; axis < 3; ++axis) EXPECT_NEAR(down[node].Translation[axis] - (axis == 2 ? lift : 0.0f), rig.Rest[node].Translation[axis], 1e-3f) << slot;
    }
}