#include <gtest/gtest.h>

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Blam.Layout.Object.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import std;

// AN.1, the actors of the Animator: their scenes, where they stand and when they are drawn.

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::State::ActorFrameStore;
    using Engine::Render::DrawCapture::System::ChooseGhostSource;
    using Engine::Render::DrawCapture::System::PlaceRest;
    using Engine::Render::DrawCapture::Type::ActorFrame;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::GhostSource;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using DevTools::Viewer::Animator::State::AnimatorStore;
    using DevTools::Viewer::Animator::System::FindFloor;
    using DevTools::Viewer::Animator::System::FormatScene;
    using DevTools::Viewer::Animator::System::ParseScene;
    using DevTools::Viewer::Animator::System::YawToward;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::PlaceRequest;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Animator::Type::SceneReading;

    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using DevTools::Viewer::Animator::Type::k_MaxActors;

    auto MakeNode(float x, float y, float z) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { x, y, z } };
    }

    // A room with its floor at 0 and a wall at x = 10.
    auto CastRoom(const Vec3& origin, const Vec3& direction, float length) -> std::optional<Vec3>
    {
        float nearest{ length };
        bool isHit{ false };
        if (direction.Z < 0.0f && origin.Z / -direction.Z <= nearest)
        {
            nearest = origin.Z / -direction.Z;
            isHit = true;
        }
        if (direction.X > 0.0f && (10.0f - origin.X) / direction.X <= nearest)
        {
            nearest = (10.0f - origin.X) / direction.X;
            isHit = true;
        }
        if (!isHit) return std::nullopt;

        return Vec3{ origin.X + direction.X * nearest, origin.Y + direction.Y * nearest, origin.Z + direction.Z * nearest };
    }

    constexpr std::string_view k_OneActor{ R"({ "version": 1, "name": "s", "actors": [ { "name": "a" } ] })" };
}

TEST(AnimatorTests, ASceneReadsBackAsWritten)
{
    Scene scene{ .Name = "Six \"and\" \\ \xC3\x91" };
    Actor posed{ .Name = "Uno", .Look = "Noble Six", .Position = { 1.25f, -3.1f, 0.007f }, .YawDegrees = -91.5f, .Team = 1, .IsVisible = false };
    posed.Pose.Kind = PoseKind::SixSeven;
    posed.Pose.HandHeight = 0.3f;
    posed.Pose.Amplitude = 0.7f;
    posed.Pose.HandBendDegrees = -35.5f;
    posed.Pose.HandSideDegrees = 12.25f;
    posed.Motion = ActorMotion::Clip;
    posed.Clip = "calm \"idle\"";
    posed.ClipSpeed = 0.75f;
    posed.Gesture = { .Serial = 3, .Clip = "explain" };
    scene.Actors = { posed, Actor{ .Name = "Dos" } };

    const SceneReading reading{ ParseScene(FormatScene(scene)) };
    ASSERT_TRUE(reading.Read.has_value()) << reading.Problem;
    EXPECT_EQ(reading.Read->Name, scene.Name);
    ASSERT_EQ(reading.Read->Actors.size(), 2u);

    const Actor& read{ reading.Read->Actors[0] };
    EXPECT_EQ(read.Name, posed.Name);
    EXPECT_EQ(read.Look, posed.Look);
    EXPECT_EQ(read.Position.X, posed.Position.X);
    EXPECT_EQ(read.Position.Y, posed.Position.Y);
    EXPECT_EQ(read.Position.Z, posed.Position.Z);
    EXPECT_EQ(read.YawDegrees, posed.YawDegrees);
    EXPECT_EQ(read.Team, posed.Team);
    EXPECT_FALSE(read.IsVisible);
    EXPECT_TRUE(read.Pose == posed.Pose);
    EXPECT_EQ(read.Motion, ActorMotion::Clip);
    EXPECT_EQ(read.Clip, posed.Clip);
    EXPECT_EQ(read.ClipSpeed, posed.ClipSpeed);
    // A gesture is a moment, not part of the scene.
    EXPECT_EQ(read.Gesture.Serial, 0u);
    EXPECT_EQ(reading.Read->Actors[1].Motion, ActorMotion::Pose);

    EXPECT_EQ(reading.Read->Actors[1].Team, k_NoTeam);
    EXPECT_TRUE(reading.Read->Actors[1].IsVisible);
}

TEST(AnimatorTests, AnUnknownFieldIsIgnoredAndAMissingOneKeepsItsDefault)
{
    const SceneReading reading{ ParseScene(R"({ "version": 1, "later": { "a": [1, 2, { "b": null }] }, "actors": [ { "name": "\u00d1\ud83d\ude00", "mood": "calm" } ] })") };
    ASSERT_TRUE(reading.Read.has_value()) << reading.Problem;
    ASSERT_EQ(reading.Read->Actors.size(), 1u);
    EXPECT_EQ(reading.Read->Actors[0].Name, "\xC3\x91\xF0\x9F\x98\x80");
    EXPECT_EQ(reading.Read->Actors[0].Team, k_NoTeam);
    EXPECT_TRUE(reading.Read->Actors[0].IsVisible);
    EXPECT_EQ(reading.Read->Actors[0].Pose.Kind, PoseKind::None);
}

TEST(AnimatorTests, ASceneFromBeforeTheBendsOfTheWristAndTheClipsLoads)
{
    // The pose as the first version wrote it.
    const SceneReading reading{ ParseScene(R"({ "version": 1, "name": "Test", "actors": [ { "name": "Actor 1", "look": "Six", "position": [244.00313, -33.909367, -4.7000003],
        "yaw": 149.87863, "team": null, "visible": true, "pose": { "kind": "sixseven", "handHeight": 0, "handWidth": 0, "handForward": 0, "headTilt": 0, "handRoll": 5,
        "shoulders": 0.25, "cycle": 0.5, "amplitude": 0.35 } } ] })") };
    ASSERT_TRUE(reading.Read.has_value()) << reading.Problem;
    ASSERT_EQ(reading.Read->Actors.size(), 1u);
    EXPECT_TRUE(reading.Read->Actors[0].Pose == (GhostPoseOptions{ .Kind = PoseKind::SixSeven, .HandRollDegrees = 5.0f }));
    EXPECT_EQ(reading.Read->Actors[0].Motion, ActorMotion::Pose);
    EXPECT_TRUE(reading.Read->Actors[0].Clip.empty());
    EXPECT_EQ(reading.Read->Actors[0].ClipSpeed, 1.0f);
}

TEST(AnimatorTests, ABrokenSceneGivesNothingButTheProblem)
{
    ASSERT_TRUE(ParseScene(k_OneActor).Read.has_value());
    for (std::size_t size{ 0 }; size < k_OneActor.size(); ++size) EXPECT_FALSE(ParseScene(k_OneActor.substr(0, size)).Read.has_value()) << size;

    const std::array<std::string_view, 17> broken{
        R"({ "version": 1, "actors": [ { "motion": "walk" } ] })",
        R"({ "version": 1, "actors": [ { "motion": "clip", "clip": 3 } ] })",
        R"({ "version": 1, "actors": [ { "motion": "clip", "speed": -1 } ] })",
        R"([])",
        R"({ "actors": [] })",
        R"({ "version": 2, "actors": [] })",
        R"({ "version": 1 })",
        R"({ "version": 1, "actors": [] } x)",
        R"({ "version": 1, "actors": [ 5 ] })",
        R"({ "version": 1, "actors": [ { "position": [1, 2] } ] })",
        R"({ "version": 1, "actors": [ { "position": [1, 2, 1e300] } ] })",
        R"({ "version": 1, "actors": [ { "yaw": "north" } ] })",
        R"({ "version": 1, "actors": [ { "team": 300 } ] })",
        R"({ "version": 1, "actors": [ { "pose": { "kind": "unknown" } } ] })",
        R"({ "version": 1, "actors": [ { "position": [1, 2, 60000] } ] })",
        R"({ "version": 1, "actors": [ { "pose": { "kind": "braids", "handWidth": 1e38 } } ] })",
        R"({ "version": 1, "actors": [ { "yaw": nan } ] })" };
    for (const std::string_view text : broken)
    {
        const SceneReading reading{ ParseScene(text) };
        EXPECT_FALSE(reading.Read.has_value()) << text;
        EXPECT_FALSE(reading.Problem.empty()) << text;
    }

    EXPECT_FALSE(ParseScene(std::string(100000, '[')).Read.has_value());
}

TEST(AnimatorTests, AnActorAtRestStandsOnItsPlaceTurned)
{
    // The floor of the model, and a node one ahead and two up.
    const std::vector<BoneMatrix> rest{ MakeNode(0.0f, 0.0f, 0.0f), MakeNode(1.0f, 0.0f, 2.0f) };
    const std::vector<BoneMatrix> nodes{ PlaceRest(rest, Vec3{ 10.0f, 20.0f, 5.0f }, 90.0f) };
    ASSERT_EQ(nodes.size(), rest.size());

    EXPECT_NEAR(nodes[0].Translation[0], 10.0f, 1e-5f);
    EXPECT_NEAR(nodes[0].Translation[1], 20.0f, 1e-5f);
    EXPECT_NEAR(nodes[0].Translation[2], 5.0f, 1e-5f);

    EXPECT_NEAR(nodes[1].Translation[0], 10.0f, 1e-5f);
    EXPECT_NEAR(nodes[1].Translation[1], 21.0f, 1e-5f);
    EXPECT_NEAR(nodes[1].Translation[2], 7.0f, 1e-5f);

    // Its forward looks toward +y and its up stays up.
    EXPECT_NEAR(nodes[1].Rotation[0], 0.0f, 1e-5f);
    EXPECT_NEAR(nodes[1].Rotation[1], 1.0f, 1e-5f);
    EXPECT_NEAR(nodes[1].Rotation[8], 1.0f, 1e-5f);
    EXPECT_EQ(nodes[1].Scale, 1.0f);
}

TEST(AnimatorTests, AnActorFacesAPoint)
{
    const Vec3 position{ 1.0f, 1.0f, 0.0f };
    EXPECT_NEAR(YawToward(position, Vec3{ 5.0f, 1.0f, 9.0f }).value(), 0.0f, 1e-4f);
    EXPECT_NEAR(YawToward(position, Vec3{ 1.0f, 4.0f, 0.0f }).value(), 90.0f, 1e-4f);
    EXPECT_NEAR(YawToward(position, Vec3{ 0.0f, 0.0f, 0.0f }).value(), -135.0f, 1e-4f);
    EXPECT_FALSE(YawToward(position, Vec3{ 1.0f, 1.0f, 7.0f }).has_value());
}

TEST(AnimatorTests, TheRayPutsTheFeetOnTheFloor)
{
    const float slope{ std::sqrt(0.5f) };
    const std::optional<Vec3> floor{ FindFloor(CastRoom, PlaceRequest{ .Origin = { 0.0f, 0.0f, 4.0f }, .Direction = { slope, 0.0f, -slope } }) };
    ASSERT_TRUE(floor.has_value());
    EXPECT_NEAR(floor->X, 4.0f, 0.06f);
    EXPECT_NEAR(floor->Z, 0.0f, 1e-4f);

    // On a wall it goes to the floor in front of it, not inside.
    const std::optional<Vec3> wall{ FindFloor(CastRoom, PlaceRequest{ .Origin = { 0.0f, 0.0f, 4.0f }, .Direction = { 1.0f, 0.0f, 0.0f } }) };
    ASSERT_TRUE(wall.has_value());
    EXPECT_NEAR(wall->X, 9.7f, 1e-3f);
    EXPECT_NEAR(wall->Z, 0.0f, 1e-4f);

    EXPECT_FALSE(FindFloor(CastRoom, PlaceRequest{ .Origin = { 0.0f, 0.0f, 4.0f }, .Direction = { 0.0f, 0.0f, 1.0f } }).has_value());
}

TEST(AnimatorTests, TheActorsAreDrawnOnlyWithTheTheaterStopped)
{
    EXPECT_EQ(ChooseGhostSource(false, false, 2), GhostSource::Actors);
    EXPECT_EQ(ChooseGhostSource(false, true, 2), GhostSource::Actors);
    EXPECT_EQ(ChooseGhostSource(true, true, 2), GhostSource::Theater);
    EXPECT_EQ(ChooseGhostSource(true, true, 0), GhostSource::Theater);
    EXPECT_EQ(ChooseGhostSource(true, false, 2), GhostSource::None);
    EXPECT_EQ(ChooseGhostSource(false, true, 0), GhostSource::None);
}

TEST(AnimatorTests, AFrameOfActorsIsSharedOnce)
{
    ActorFrameStore store{};
    EXPECT_EQ(store.ShareIfNewer(0), nullptr);
    EXPECT_FALSE(store.HasActors());

    store.Publish(ActorFrame{ .Actors = { ActorPlacement{} } });
    const std::shared_ptr<const ActorFrame> frame{ store.ShareIfNewer(0) };
    ASSERT_NE(frame, nullptr);
    EXPECT_TRUE(store.HasActors());
    EXPECT_EQ(store.ShareIfNewer(frame->Version), nullptr);

    store.Publish(ActorFrame{});
    EXPECT_FALSE(store.HasActors());
    EXPECT_NE(store.ShareIfNewer(frame->Version), nullptr);
}

TEST(AnimatorTests, AMatchThatEndsTakesTheActorsOffTheStageAndKeepsThem)
{
    AnimatorStore store{};
    const std::uint32_t first{ store.AddActor(Actor{ .Name = "a" }) };
    const std::uint32_t second{ store.AddActor(Actor{ .Name = "b" }) };
    EXPECT_NE(first, second);
    EXPECT_TRUE(store.IsOnStage());

    store.MoveActor(second, Vec3{ 1.0f, 2.0f, 3.0f });
    store.RemoveActor(first);
    // The player goes to the monitor and back: the last one is first and none is twice.
    for (const std::uint32_t definition : { 7u, 7u, 9u, 0u }) store.SetDefinition(definition);
    EXPECT_EQ(store.GetDefinitions(), (std::vector<std::uint32_t>{ 9, 7 }));
    store.SetDefinition(7);
    EXPECT_EQ(store.GetDefinitions(), (std::vector<std::uint32_t>{ 7, 9 }));
    store.RequestPlace(PlaceRequest{ .Actor = second });

    const std::uint64_t revision{ store.GetRevision() };
    store.Cleanup();
    EXPECT_FALSE(store.IsOnStage());
    EXPECT_NE(store.GetRevision(), revision);
    EXPECT_TRUE(store.GetDefinitions().empty());
    EXPECT_FALSE(store.TakePlaceRequest().has_value());
    ASSERT_EQ(store.CopyScene().Actors.size(), 1u);
    EXPECT_EQ(store.CopyScene().Actors[0].Position.Y, 2.0f);

    for (std::size_t added{ 1 }; added < k_MaxActors; ++added) EXPECT_NE(store.AddActor(Actor{}), 0u);
    EXPECT_EQ(store.AddActor(Actor{}), 0u);
}

TEST(AnimatorTests, AnEditKeepsThePlaceAndRefusesWhatCannotBeDrawn)
{
    AnimatorStore store{};
    const std::uint32_t id{ store.AddActor(Actor{ .Name = "a" }) };
    Actor edited{ store.CopyScene().Actors[0] };

    // The AI thread places it while the panel holds a copy.
    store.MoveActor(id, Vec3{ 1.0f, 2.0f, 3.0f });
    edited.YawDegrees = 45.0f;
    store.EditActor(edited);
    EXPECT_EQ(store.CopyScene().Actors[0].YawDegrees, 45.0f);
    EXPECT_EQ(store.CopyScene().Actors[0].Position.Z, 3.0f);

    const float infinite{ std::numeric_limits<float>::infinity() };
    store.MoveActor(id, Vec3{ infinite, 0.0f, 0.0f });
    edited.YawDegrees = infinite;
    store.EditActor(edited);
    edited.YawDegrees = 90.0f;
    edited.Pose.HandBendDegrees = infinite;
    store.EditActor(edited);
    edited.Pose.HandBendDegrees = 0.0f;
    edited.Pose.HandSideDegrees = infinite;
    store.EditActor(edited);
    edited.Pose.HandSideDegrees = 0.0f;
    edited.ClipSpeed = -1.0f;
    store.EditActor(edited);
    EXPECT_EQ(store.CopyScene().Actors[0].Position.X, 1.0f);
    EXPECT_EQ(store.CopyScene().Actors[0].YawDegrees, 45.0f);
}

TEST(AnimatorTests, APlaceNobodyAnswersIsDroppedAndSaysSo)
{
    AnimatorStore store{};
    const std::chrono::steady_clock::time_point start{ std::chrono::steady_clock::now() };
    store.RequestPlace(PlaceRequest{ .Actor = 1, .Stamp = start });
    store.DropOldPlaceRequest(start);
    EXPECT_TRUE(store.GetNote().empty());

    store.DropOldPlaceRequest(start + std::chrono::seconds{ 5 });
    EXPECT_FALSE(store.TakePlaceRequest().has_value());
    EXPECT_FALSE(store.GetNote().empty());
}

TEST(AnimatorTests, TheSkeletonIsAskedOnceAndForgottenWithoutActors)
{
    ActorFrameStore store{};
    store.Publish(ActorFrame{ .Actors = { ActorPlacement{} } });
    store.RequestSkeletonLog();
    EXPECT_TRUE(store.TakeSkeletonLogRequest());
    EXPECT_FALSE(store.TakeSkeletonLogRequest());

    store.RequestSkeletonLog();
    store.Publish(ActorFrame{});
    EXPECT_FALSE(store.TakeSkeletonLogRequest());
}

TEST(AnimatorTests, AnEditOfTheActorKeepsTheGestureItWasAskedFor)
{
    AnimatorStore store{};
    const std::uint32_t id{ store.AddActor(Actor{ .Name = "a" }) };
    Actor edited{ store.CopyScene().Actors[0] };

    const std::uint64_t before{ store.GetRevision() };
    store.PlayGesture(id, "explain");
    EXPECT_GT(store.GetRevision(), before);
    const std::uint64_t first{ store.CopyScene().Actors[0].Gesture.Serial };
    EXPECT_NE(first, 0u);

    // The panel edits the copy it took before the button.
    edited.YawDegrees = 45.0f;
    store.EditActor(edited);
    EXPECT_EQ(store.CopyScene().Actors[0].YawDegrees, 45.0f);
    EXPECT_EQ(store.CopyScene().Actors[0].Gesture.Serial, first);
    EXPECT_EQ(store.CopyScene().Actors[0].Gesture.Clip, "explain");

    // The same gesture again is another request.
    store.PlayGesture(id, "explain");
    EXPECT_NE(store.CopyScene().Actors[0].Gesture.Serial, first);
}