#include <gtest/gtest.h>

import Common.Log.System;
import Common.Math.Type;
import Common.Math.System;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Edit.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import Tests.Support.Animation;
import Tests.Support.Log;
import std;

// AN.5a in the Viewer: the actor that is edited holds its pose, and a saved pose is one more clip of the folder.

namespace
{
    using Common::Log::System::Log;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::Type::ActorClipRequest;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Player::Type::NodePose;
    using DevTools::Viewer::Animator::State::ClipStore;
    using DevTools::Viewer::Animator::State::ActorModelStore;
    using DevTools::Viewer::Animator::State::ClockStore;
    using DevTools::Viewer::Animator::State::CorrectionStore;
    using DevTools::Viewer::Animator::State::PoseEditStore;
    using DevTools::Viewer::Animator::State::PropStore;
    using DevTools::Viewer::Animator::System::ClipFolder;
    using DevTools::Viewer::Animator::System::ClipPlayerService;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using Tests::Support::Log::CollectingSink;

    using Common::Math::System::Distance;
    using Animation::Skeleton::System::FindNode;
    using Animation::Clip::System::FormatClip;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Player::System::MakeRestPose;
    using Animation::Edit::System::MakePoseClip;
    using DevTools::Viewer::Animator::System::FirstLoopOf;
    using DevTools::Viewer::Animator::System::PixelOf;
    using DevTools::Viewer::Animator::System::PoseNameOf;
    using DevTools::Viewer::Animator::System::PoseOfMoment;
    using DevTools::Viewer::Animator::System::SavedNameOf;
    using DevTools::Viewer::Animator::System::SavePose;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanDefinition;

    // A clip that takes a bone from its rest to a turn in a second and back in another.
    auto MakeSway(std::string name, std::string node, bool isLooping) -> AnimationClip
    {
        return AnimationClip{ .Name = std::move(name), .Skeleton = "spartan_reach", .IsLooping = isLooping, .Duration = 2.0,
            .Bones = { BoneTrack{ .Node = std::move(node), .Turns = { .Times = { 0.0, 1.0 }, .Values = { TurnOfDegrees(0.0, 0.0, 0.0), TurnOfDegrees(0.0, 50.0, 0.0) } } } } };
    }
}

TEST(AnimatorPoseEditTests, TheActorThatIsEditedHoldsItsPose)
{
    CollectingSink sink{};
    Log log{ sink };
    ClipStore store{};
    store.Publish(ClipLibrary{ .Skeleton = std::make_shared<const SkeletonDefinition>(SpartanDefinition()),
        .Files = { ClipFile{ .Name = "sway", .Clip = std::make_shared<const AnimationClip>(MakeSway("sway", "b_neck0", true)) } } });
    PoseEditStore edits{};
    PropStore props{};
    ClockStore clocks{};
    ActorModelStore models{};
    CorrectionStore corrections{};
    ClipPlayerService service{ log, store, edits, props, clocks, models, corrections };

    const Rig small{ SmallRig() };
    std::vector<std::uint32_t> ids(small.Names.size());
    std::iota(ids.begin(), ids.end(), 0u);
    const GestureBlend blend{};
    std::uint64_t frame{ 0 };
    const auto headOf{ [&](std::uint32_t id, std::string clip) -> Vec3 {
        std::vector<BoneMatrix> nodes(small.Rest);
        const ActorPlacement actor{ .Id = id, .Motion = ActorMotion::Clip, .Clip = std::move(clip) };
        EXPECT_EQ(service.Play(ActorClipRequest{ .Actor = actor, .Blend = blend, .Match = 1, .Frame = frame, .Seconds = 0.05, .Definition = 7, .Names = ids,
            .Parents = small.Parents, .Rest = small.Rest, .ResolveName = [&small](std::uint32_t name) { return small.Names[name]; }, .Root = Origin() }, nodes), "");
        return PositionOf(nodes[static_cast<std::size_t>(FindNode(small, "b_head"))]);
    } };

    Vec3 last{};
    for (frame = 1; frame < 12; ++frame) last = headOf(1, "sway");
    EXPECT_GT(Distance(last, PositionOf(small.Rest[static_cast<std::size_t>(FindNode(small, "b_head"))])), 0.001f);

    // It stops where it was, and the others go on.
    edits.Begin(1);
    EXPECT_FALSE(edits.Share()->Pose.has_value());
    for (; frame < 20; ++frame)
    {
        EXPECT_LT(Distance(headOf(1, "sway"), last), 1e-6f);
        headOf(2, "sway");
    }
    ASSERT_TRUE(edits.Share()->Pose.has_value());
    ASSERT_TRUE(edits.GetModel().Body);
    EXPECT_EQ(edits.GetModel().Body->Names, small.Names);

    // What the panel sets is what is drawn, also without a clip.
    edits.SetPose(MakeRestPose(small));
    EXPECT_LT(Distance(headOf(1, ""), PositionOf(small.Rest[static_cast<std::size_t>(FindNode(small, "b_head"))])), 1e-6f);
    const float infinite{ std::numeric_limits<float>::infinity() };
    NodePose broken{ MakeRestPose(small) };
    broken.Turns[3][1] = std::numeric_limits<double>::quiet_NaN();
    edits.SetPose(broken);
    edits.SetPose(NodePose{ .Turns = MakeRestPose(small).Turns, .HipsOffset = Vec3{ 0.0f, infinite, 0.0f } });
    EXPECT_EQ(edits.Share()->Pose->Turns, MakeRestPose(small).Turns);
    EXPECT_EQ(edits.Share()->Pose->HipsOffset.Y, 0.0f);
    edits.SetPose(NodePose{});
    std::vector<BoneMatrix> nodes(small.Rest);
    const ActorPlacement actor{ .Id = 1, .Motion = ActorMotion::Clip };
    EXPECT_NE(service.Play(ActorClipRequest{ .Actor = actor, .Blend = blend, .Match = 1, .Frame = ++frame, .Seconds = 0.05, .Definition = 7, .Names = ids,
        .Parents = small.Parents, .Rest = small.Rest, .ResolveName = [&small](std::uint32_t name) { return small.Names[name]; }, .Root = Origin() }, nodes), "");
    EXPECT_FALSE(edits.GetModel().Body);

    // An actor that played no clip starts from the rest.
    edits.Begin(5);
    ++frame;
    headOf(5, "");
    ASSERT_TRUE(edits.Share()->Pose.has_value());
    EXPECT_EQ(edits.Share()->Pose->Turns, MakeRestPose(small).Turns);
    edits.End();
    EXPECT_EQ(edits.GetActor(), 0u);
    EXPECT_FALSE(edits.GetModel().Body);
}

TEST(AnimatorPoseEditTests, ASavedPoseIsAClipOfItsOwnFolder)
{
    EXPECT_EQ(PoseNameOf("  chin rest-2 "), "chin rest-2");
    EXPECT_EQ(PoseNameOf("..\\Clips/idle"), "___Clips_idle");
    EXPECT_EQ(PoseNameOf("   "), "");

    const std::filesystem::path disk{ std::filesystem::temp_directory_path() / std::format("artemis_poses_{}", std::chrono::steady_clock::now().time_since_epoch().count()) };
    std::filesystem::create_directories(disk / "Clips");
    { std::ofstream{ disk / "Clips" / "chin.gclip", std::ios::binary } << FormatClip(MakeSway("chin", "b_head", true)); }

    const Rig rig{ SmallRig() };
    NodePose pose{ MakeRestPose(rig) };
    const auto head{ static_cast<std::size_t>(FindNode(rig, "b_head")) };
    pose.Turns[head] = TurnOfDegrees(0.0, 30.0, 0.0);
    EXPECT_NE(SavePose(disk, MakePoseClip(rig, pose, " ", "spartan_reach")), "");
    EXPECT_EQ(SavePose(disk, MakePoseClip(rig, pose, "chin", "spartan_reach")), "");
    pose.Turns[head] = TurnOfDegrees(0.0, 45.0, 0.0);
    EXPECT_EQ(SavePose(disk, MakePoseClip(rig, pose, "chin", "spartan_reach")), "");

    ClipFolder folder{};
    const std::optional<ClipLibrary> library{ folder.Read(disk) };
    ASSERT_TRUE(library.has_value());
    ASSERT_EQ(library->Files.size(), 2u);
    EXPECT_EQ(library->Files[0].Name, "Poses\\chin");
    EXPECT_EQ(library->Files[1].Name, "chin");
    EXPECT_EQ(library->Files[1].Clip->Duration, 2.0);
    ASSERT_TRUE(library->Files[0].Clip);
    const NodePose read{ PoseOfMoment(rig, library->Files[0].Clip.get(), 0.0, nullptr, 0.0, true) };
    EXPECT_NEAR(read.Turns[head][1], pose.Turns[head][1], 1e-6);
    EXPECT_FALSE(folder.Read(disk).has_value());

    std::error_code error{};
    std::filesystem::remove_all(disk, error);
}

TEST(AnimatorPoseEditTests, APoseIsNotTheFirstLoopAndItsNameHasNoCapitals)
{
    const auto file{ [](std::string name, bool isLooping) { return ClipFile{ .Name = name, .Clip = std::make_shared<const AnimationClip>(MakeSway(name, "b_head", isLooping)) }; } };
    ClipLibrary library{ .Files = { file("Poses\\Chin", true), file("explain", false) } };
    EXPECT_EQ(FirstLoopOf(library), "Poses\\Chin");
    library.Files.push_back(file("idle", true));
    EXPECT_EQ(FirstLoopOf(library), "idle");
    EXPECT_EQ(FirstLoopOf(ClipLibrary{}), "");

    EXPECT_EQ(SavedNameOf(library, "chin"), "Chin");
    EXPECT_EQ(SavedNameOf(library, "idle"), "");
    EXPECT_EQ(SavedNameOf(library, ""), "");
}

TEST(AnimatorPoseEditTests, AMomentIsAClipWithAGestureOverIt)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeSway("base", "b_l_thigh", true) };
    const AnimationClip gesture{ MakeSway("gesture", "b_head", false) };
    const auto head{ static_cast<std::size_t>(FindNode(rig, "b_head")) };
    const auto thigh{ static_cast<std::size_t>(FindNode(rig, "b_l_thigh")) };
    const double full{ TurnOfDegrees(0.0, 50.0, 0.0)[1] };

    const NodePose both{ PoseOfMoment(rig, &clip, 1.0, &gesture, 1.0, true) };
    EXPECT_NEAR(both.Turns[head][1], full, 1e-9);
    EXPECT_NEAR(both.Turns[thigh][1], full, 1e-9);
    EXPECT_NEAR(PoseOfMoment(rig, &clip, 1.0, &gesture, 1.0, false).Turns[thigh][1], 0.0, 1e-9);
    EXPECT_EQ(PoseOfMoment(rig, nullptr, 1.0, nullptr, 0.0, true).Turns, MakeRestPose(rig).Turns);
}

TEST(AnimatorPoseEditTests, APointAheadIsInTheMiddleOfTheScreen)
{
    const GameCamera camera{ .Position = Vec3{ 1.0f, 0.0f, 0.0f }, .Right = Vec3{ 0.0f, -1.0f, 0.0f }, .Up = Vec3{ 0.0f, 0.0f, 1.0f }, .Forward = Vec3{ 1.0f, 0.0f, 0.0f },
        .M00 = 1.0f, .M11 = 2.0f };
    const Vec2 size{ 200.0f, 100.0f };
    const std::optional<Vec2> middle{ PixelOf(camera, size, Vec3{ 3.0f, 0.0f, 0.0f }) };
    ASSERT_TRUE(middle.has_value());
    EXPECT_NEAR(middle->X, 100.0f, 1e-3f);
    EXPECT_NEAR(middle->Y, 50.0f, 1e-3f);
    const std::optional<Vec2> corner{ PixelOf(camera, size, Vec3{ 3.0f, 2.0f, 1.0f }) };
    ASSERT_TRUE(corner.has_value());
    EXPECT_NEAR(corner->X, 0.0f, 1e-3f);
    EXPECT_NEAR(corner->Y, 0.0f, 1e-3f);
    EXPECT_FALSE(PixelOf(camera, size, Vec3{ 0.0f, 0.0f, 0.0f }).has_value());
}