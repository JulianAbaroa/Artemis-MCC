#include <gtest/gtest.h>

import Common.Log.System;
import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Correction.Type;
import Animation.Correction.System;
import Services.Settings.State;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import Tests.Support.Log;
import std;

// The cameras that go with an actor or an object of the Animator (CAM.4): the way of the subject, the rail, the chase, their lines and the playback.

namespace
{
    using std::chrono::steady_clock;

    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Skeleton::Type::SkeletonReading;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::TrackCurve;
    using DevTools::Viewer::Animator::Type::Actor;
    using Animation::Correction::Type::BoundCorrections;
    using Animation::Correction::Type::ClipCorrection;
    using Animation::Correction::Type::CorrectionKey;
    using Animation::Correction::Type::CorrectionList;
    using Animation::Correction::Type::CorrectionSpan;
    using DevTools::Viewer::Animator::Type::ActorClock;
    using DevTools::Viewer::Animator::Type::ActorModel;
    using DevTools::Viewer::Animator::Type::ClipRig;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropStretch;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Animator::Type::StretchKind;
    using Services::Settings::State::SettingsStore;
    using DevTools::Viewer::Camera::State::CameraStore;
    using DevTools::Viewer::Animator::State::AnimatorStore;
    using DevTools::Viewer::Animator::State::ActorModelStore;
    using DevTools::Viewer::Animator::State::ClockStore;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::PathStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::Type::CameraPose;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFrame;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::MoverFile;
    using DevTools::Viewer::Director::Type::MoverKind;
    using DevTools::Viewer::Director::Type::MoverLibrary;
    using DevTools::Viewer::Director::Type::MoverTrack;
    using DevTools::Viewer::Director::Type::MoverStage;
    using DevTools::Viewer::Director::Type::ParsedDirector;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotChase;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotRail;
    using DevTools::Viewer::Director::Type::ShotSubject;
    using DevTools::Viewer::Director::Type::StageActor;
    using Tests::Support::Log::CollectingSink;
    using namespace DevTools::Viewer::Director::System;

    using Animation::Skeleton::System::BindSkeleton;
    using Animation::Skeleton::System::ParseSkeleton;
    using Animation::Correction::System::BindCorrections;
    using DevTools::Viewer::Animator::System::BindOnce;

    constexpr float k_HalfTurn{ std::numbers::pi_v<float> };

    // return: The way of a subject that goes along x at a speed for some seconds, 30 points each.
    auto LineWay(float speed, double seconds, bool isLoop = false) -> MoverTrack
    {
        MoverTrack track{ .Step = 1.0 / 30.0, .IsLoop = isLoop };
        for (int index{ 0 }; index <= static_cast<int>(seconds * 30.0); ++index) track.Points.push_back(Vec3{ speed * static_cast<float>(index) / 30.0f, 0.0f, 1.0f });
        track.Middle = Vec3{ speed * static_cast<float>(seconds) / 2.0f, 0.0f, 1.0f };
        return track;
    }

    // A shot that looks to +x from the origin.
    auto MoverShot() -> Shot
    {
        return Shot{ .Id = 1, .Kind = ShotKind::Fixed, .Name = "Main", .End = ShotEnd{ .Kind = ShotEndKind::Seconds, .Value = 100.0f } };
    }

    auto RailShot(ShotRail rail) -> Shot
    {
        Shot shot{ MoverShot() };
        rail.Subject.Name = "Chika";
        shot.Rail = std::move(rail);
        return shot;
    }

    auto PlaceAlong(float x, float z) -> BoneMatrix
    {
        BoneMatrix place{ .Scale = 1.0f };
        place.Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
        place.Translation = { x, 0.0f, z };
        return place;
    }

    // A scene with an actor of two nodes whose hips go 1 to the front and back in a clip of 2 seconds, with a cone in its hand and a grenade it throws.
    struct Stage
    {
        std::shared_ptr<const Rig> Body{};
        Scene Set{};
        ActorModel Model{};
        bool IsDrawn{ true };

        Stage()
        {
            const SkeletonReading reading{ ParseSkeleton(R"({"nodes": [{"name": "pelvis", "parent": -1, "role": "deform"}, {"name": "hand", "parent": 0, "role": "deform"}], "humanoid": {"hips": "pelvis"}})") };
            Problem = reading.Problem;
            const std::vector<std::string> names{ "pelvis", "hand" };
            const std::vector<std::int16_t> parents{ -1, 0 };
            const std::vector<BoneMatrix> rest{ PlaceAlong(0.0f, 1.0f), PlaceAlong(0.5f, 1.0f) };
            Body = std::make_shared<const Rig>(BindSkeleton(reading.Definition.value_or(SkeletonDefinition{}), names, parents, rest));

            AnimationClip clip{ .Name = "step", .Skeleton = "two", .IsLooping = true, .Duration = 2.0, .Fps = 1.0 };
            clip.Hips.Curve = TrackCurve::Linear;
            clip.Hips.Times = { 0.0, 1.0, 2.0 };
            clip.Hips.Values = { { 0.0, 0.0, 0.0 }, { 1.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 } };
            this->Play(std::move(clip));

            Set.Actors.push_back(Actor{ .Id = 1, .Name = "Chika", .Position = Vec3{ 10.0f, 0.0f, 0.0f }, .Motion = ActorMotion::Clip, .Clip = "step" });
            Prop cone{ .Id = 5, .Name = "Cone", .Actor = 1 };
            cone.Stretches.push_back(PropStretch{ .Start = 0.0f, .Kind = StretchKind::Attached, .Node = "hand" });
            Set.Props.push_back(cone);

            Prop grenade{ .Id = 6, .Name = "Grenade", .Actor = 1 };
            grenade.Stretches.push_back(PropStretch{ .Start = 0.0f, .Kind = StretchKind::Attached, .Node = "hand" });
            grenade.Stretches.push_back(PropStretch{ .Start = 1.0f, .Kind = StretchKind::Flight, .Position = Vec3{ 13.0f, 0.0f, 0.0f }, .Seconds = 0.5f, .Arc = 0.0f, .IsGone = true });
            Set.Props.push_back(grenade);
        }

        std::string Problem{};

        // Gives the actor another clip.
        auto Play(AnimationClip clip) -> void
        {
            ClipRig rig{ .Body = Body };
            Model = ActorModel{ .Actor = 1, .Body = Body, .Clip = BindOnce(rig, std::make_shared<const AnimationClip>(std::move(clip))), .Root = PlaceAlong(10.0f, 0.0f) };
        }

        auto Bake(MoverKind kind, std::string name, std::string node = {}) const -> MoverFile
        {
            const MoverStage stage{ .Scene = Set, .ModelOf = [this](std::uint32_t actor)
            {
                return IsDrawn && actor == 1 ? std::make_shared<const ActorModel>(Model) : nullptr;
            } };
            return BakeMover(ShotSubject{ .Kind = kind, .Name = std::move(name), .Node = std::move(node) }, Vec3{}, stage);
        }
    };

    struct MoverRig
    {
        CollectingSink Sink{};
        Log Logger{ Sink };
        DirectorStore Store{};
        TrackStore Tracks{};
        PathStore Paths{};
        ClockStore Clocks{};
        DevTools::Viewer::Animator::State::ActorModelStore Models{};
        DirectorService Service{ Store, Tracks, Paths, Clocks, Models, Logger };
        // The second the actor 5 is at, nothing while it is not in the scene.
        std::optional<double> Clock{};

        // The reader of the test answers every question, unless it is off.
        bool IsReaderOn{ true };

        auto Give(Shot shot) -> void
        {
            DirectorFile file{};
            file.Shots.push_back(std::move(shot));
            Store.SetFile(std::move(file));
        }

        auto Publish(const std::string& key, std::optional<MoverTrack> track, std::string problem = {}) -> void
        {
            MoverLibrary library{};
            library.Files.emplace(key, MoverFile{ .Track = track ? std::make_shared<const MoverTrack>(std::move(*track)) : nullptr, .Problem = std::move(problem) });
            Paths.PublishMovers(std::move(library));
        }

        auto Frame(double seconds) -> DirectorFrame
        {
            const auto now{ steady_clock::time_point{ std::chrono::seconds{ 1000 } } + std::chrono::duration_cast<steady_clock::duration>(std::chrono::duration<double>(seconds)) };
            if (IsReaderOn) Paths.Answer(Paths.GetAsked() + 1);
            std::vector<StageActor> actors{};
            if (Clock)
            {
                Clocks.SetClock(5, ActorClock{ .Seconds = *Clock, .Length = 20.0, .Elapsed = *Clock });
                actors.push_back(StageActor{ .Name = "Chika", .Id = 5, .Clip = "step" });
            }
            return Service.Update(DirectorInput{ .Now = now, .Actors = actors });
        }
    };
}

// --- The way at a second ---

TEST(DirectorMoverTests, ASmoothedWayIsNotLateAndGoesAroundALoop)
{
    const MoverTrack line{ LineWay(2.0f, 10.0) };
    for (const double seconds : { 3.0, 4.013, 5.5, 6.987 })
    {
        EXPECT_NEAR(MoverAt(line, seconds, 0.6).X, 2.0 * seconds, 2e-3) << seconds;
        EXPECT_NEAR(MoverAt(line, seconds, 0.0).X, 2.0 * seconds, 2e-3) << seconds;
    }
    EXPECT_NEAR(MoverAt(line, -5.0, 0.6).X, 0.0f, 1e-5f);
    EXPECT_NEAR(MoverAt(line, 50.0, 0.6).X, 20.0f, 1e-4f);

    MoverTrack circle{ .Step = 1.0 / 30.0, .IsLoop = true };
    for (int index{ 0 }; index <= 60; ++index)
    {
        const float turn{ static_cast<float>(index % 60) / 60.0f * 2.0f * k_HalfTurn };
        circle.Points.push_back(Vec3{ std::cos(turn), std::sin(turn), 0.0f });
    }
    const Vec3 before{ MoverAt(circle, 1.9999, 0.6) };
    const Vec3 after{ MoverAt(circle, 0.0, 0.6) };
    EXPECT_NEAR(before.X, after.X, 1e-3f);
    EXPECT_NEAR(before.Y, after.Y, 1e-3f);
    EXPECT_NEAR(MoverAt(circle, 0.4, 0.6).X, MoverAt(circle, 2.4, 0.6).X, 1e-5f);
    EXPECT_NEAR(MoverAt(circle, 0.4, 0.6).X, MoverAt(circle, -1.6, 0.6).X, 1e-5f);

    // A bounce of a dance is not copied.
    MoverTrack bounce{ .Step = 1.0 / 30.0 };
    for (int index{ 0 }; index <= 300; ++index) bounce.Points.push_back(Vec3{ 0.0f, 0.0f, std::sin(static_cast<float>(index) / 30.0f * 2.0f * k_HalfTurn * 4.0f) });
    float most{ 0.0f };
    for (int index{ 100 }; index < 900; ++index) most = (std::max)(most, std::abs(MoverAt(bounce, index / 120.0, 0.6).Z));
    EXPECT_LT(most, 0.05f);
}

// --- The rail ---

TEST(DirectorMoverTests, ARailIsThePoseAtTheReferenceAndBrakesIntoItsLimits)
{
    const MoverTrack way{ LineWay(1.0f, 20.0) };
    const Shot shot{ RailShot(ShotRail{ .Reference = Vec3{ 10.0f, 0.0f, 1.0f }, .Back = 0.5f, .Ahead = 0.8f }) };

    const CameraPose there{ RailPose(shot, way, 10.0) };
    EXPECT_NEAR(there.Eye.X, 0.0f, 1e-3f);
    EXPECT_NEAR(there.Eye.Y, 0.0f, 1e-5f);
    EXPECT_NEAR(there.Eye.Z, 0.0f, 1e-5f);

    // Near the reference it goes with the subject, and far it stops at the limit.
    EXPECT_NEAR(RailPose(shot, way, 10.1).Eye.X, 0.1f, 2e-3f);
    EXPECT_NEAR(RailPose(shot, way, 19.0).Eye.X, 0.8f, 1e-3f);
    EXPECT_NEAR(RailPose(shot, way, 1.0).Eye.X, -0.5f, 1e-3f);

    float before{ -1.0f };
    for (int index{ 0 }; index <= 2000; ++index)
    {
        const CameraPose pose{ RailPose(shot, way, index / 100.0) };
        EXPECT_GE(pose.Eye.X, before - 1e-5f);
        EXPECT_GE(pose.Eye.X, -0.5001f);
        EXPECT_LE(pose.Eye.X, 0.8001f);
        EXPECT_EQ(pose.Yaw, shot.Yaw);
        EXPECT_EQ(pose.Pitch, shot.Pitch);
        before = pose.Eye.X;
    }
}

TEST(DirectorMoverTests, ARailTakesOnlyAShareToTheSidesAndUpInTheAxesOfThePose)
{
    MoverTrack way{ .Points = { Vec3{ 1.0f, 2.0f, 5.0f } }, .Step = 1.0 / 30.0 };
    Shot shot{ RailShot(ShotRail{ .Reference = Vec3{ 0.0f, 0.0f, 0.0f }, .Back = 10.0f, .Ahead = 10.0f, .SideShare = 0.1f, .UpShare = 0.05f, .MaxSide = 100.0f, .MaxUp = 100.0f }) };

    // It looks to +y: the 2 of y are ahead and the 1 of x is to its right. The limits are far, so nothing brakes.
    shot.Yaw = k_HalfTurn / 2.0f;
    shot.Pitch = -0.7f;
    const CameraPose pose{ RailPose(shot, way, 0.0) };
    EXPECT_NEAR(pose.Eye.Y, 10.0f * std::tanh(0.2f), 1e-4f);
    EXPECT_NEAR(pose.Eye.X, 0.1f, 1e-3f);
    EXPECT_NEAR(pose.Eye.Z, 0.25f, 1e-3f);

    // Without a reference it is the middle of the way.
    shot.Rail->Reference.reset();
    way.Middle = way.Points.front();
    EXPECT_NEAR(RailPose(shot, way, 0.0).Eye.Y, 0.0f, 1e-6f);
}

// --- The chase ---

TEST(DirectorMoverTests, AChaseGoesWhereTheSubjectWasAndLooksAtWhereItIs)
{
    const MoverTrack way{ LineWay(2.0f, 10.0) };
    Shot shot{ MoverShot() };
    shot.Chase = ShotChase{ .Subject = ShotSubject{ .Kind = MoverKind::Object, .Name = "Grenade" }, .Distance = 1.5f, .Lag = 0.25f };

    const CameraPose behind{ ChasePose(shot, way, 5.0) };
    EXPECT_NEAR(behind.Eye.X, 10.0f - 0.5f - 1.5f, 2e-3f);
    EXPECT_NEAR(behind.Eye.Z, 1.0f, 1e-4f);
    EXPECT_NEAR(behind.Yaw, 0.0f, 1e-3f);

    // From the side it turns to where it is.
    shot.Yaw = k_HalfTurn / 2.0f;
    const CameraPose side{ ChasePose(shot, way, 5.0) };
    EXPECT_NEAR(side.Eye.Y, -1.5f, 1e-3f);
    EXPECT_NEAR(side.Yaw, std::atan2(1.5f, 0.5f), 2e-3f);

    // After the end of the way it stays, and looks at the last place.
    const CameraPose end{ ChasePose(shot, way, 60.0) };
    EXPECT_NEAR(end.Eye.X, 20.0f, 1e-4f);
    EXPECT_NEAR(end.Yaw, k_HalfTurn / 2.0f, 1e-4f);
}

TEST(DirectorMoverTests, AChaseIsNeverPassedByASubjectThatComesFast)
{
    // It comes at 12 a second: in the 0.25 s the camera is late it goes 3, and the camera wants to be at 1.
    MoverTrack way{ .Step = 1.0 / 30.0 };
    for (int index{ 0 }; index <= 90; ++index) way.Points.push_back(Vec3{ 40.0f - 12.0f * std::clamp(static_cast<float>(index) / 30.0f - 1.0f, 0.0f, 1.0f), 0.3f, 1.0f });
    Shot shot{ MoverShot() };
    shot.Chase = ShotChase{ .Subject = ShotSubject{ .Kind = MoverKind::Object, .Name = "Grenade" }, .Distance = 1.0f, .Lag = 0.25f };

    float before{ ChasePose(shot, way, 0.0).Eye.X };
    float nearest{ 1.0f };
    for (int index{ 1 }; index <= 360; ++index)
    {
        const double seconds{ index / 120.0 };
        const CameraPose pose{ ChasePose(shot, way, seconds) };
        const float ahead{ MoverAt(way, seconds, 0.2).X - pose.Eye.X };
        ASSERT_GE(ahead, 0.4f - 1e-4f) << seconds;
        ASSERT_LE(std::abs(pose.Yaw), 0.01f) << seconds;

        // It goes back at the speed of the subject at most, with no jump.
        ASSERT_LE(std::abs(pose.Eye.X - before), 12.0f / 120.0f * 1.1f) << seconds;
        nearest = (std::min)(nearest, ahead);
        before = pose.Eye.X;
    }

    // On the level both limits act, the one along the view and the one of the level, so the nearest is 0.62 of the distance.
    EXPECT_NEAR(nearest, 0.62f, 0.02f);
    EXPECT_NEAR(ChasePose(shot, way, 3.0).Eye.X, 27.0f, 1e-3f);

    // Straight down it has no side to turn to, so it keeps the one of the shot.
    shot.Yaw = 1.0f;
    shot.Pitch = -k_HalfTurn / 2.0f;
    EXPECT_NEAR(ChasePose(shot, way, 0.0).Yaw, 1.0f, 1e-5f);
    EXPECT_NEAR(ChasePose(shot, way, 0.0).Pitch, -k_HalfTurn / 2.0f, 1e-3f);
}

TEST(DirectorMoverTests, AChaseNeverTurnsAroundHoweverItLooksAndWhereverItsSubjectGoes)
{
    // A subject that goes around in a circle of 2, so it comes, goes and crosses, at a speed of a run and at the one of a throw.
    for (const float speed : { 3.0f, 12.0f })
    {
        const double turn{ 2.0 * std::numbers::pi * 2.0 / static_cast<double>(speed) };
        MoverTrack circle{ .Step = turn / 240.0, .IsLoop = true };
        for (int index{ 0 }; index <= 240; ++index)
        {
            const float angle{ static_cast<float>(index % 240) / 240.0f * 2.0f * k_HalfTurn };
            circle.Points.push_back(Vec3{ 2.0f * std::cos(angle), 2.0f * std::sin(angle), 1.0f });
        }

        for (const float degrees : { 60.0f, 0.0f, -15.0f, -30.0f, -45.0f, -60.0f, -75.0f, -85.0f, -90.0f })
        {
            Shot shot{ MoverShot() };
            shot.Yaw = 0.5f;
            shot.Pitch = degrees / 180.0f * k_HalfTurn;
            shot.Chase = ShotChase{ .Subject = ShotSubject{ .Kind = MoverKind::Object, .Name = "Grenade" }, .Distance = 1.0f, .Lag = 0.15f };

            CameraPose before{ ChasePose(shot, circle, 0.0) };
            for (int index{ 1 }; index <= static_cast<int>(turn * 120.0); ++index)
            {
                const double seconds{ index / 120.0 };
                const CameraPose pose{ ChasePose(shot, circle, seconds) };
                ASSERT_LT(std::abs(pose.Yaw - shot.Yaw), 1.45f) << degrees << " " << seconds;
                if (speed < 5.0f) ASSERT_LT(std::abs(pose.Yaw - before.Yaw), 0.1f) << degrees << " " << seconds;

                // It always looks just at its subject.
                const Vec3 subject{ MoverAt(circle, seconds, 0.2) };
                const Vec3 look{ subject.X - pose.Eye.X, subject.Y - pose.Eye.Y, subject.Z - pose.Eye.Z };
                const float length{ std::sqrt(look.X * look.X + look.Y * look.Y + look.Z * look.Z) };
                const float seen{ look.X * std::cos(pose.Yaw) * std::cos(pose.Pitch) + look.Y * std::sin(pose.Yaw) * std::cos(pose.Pitch) + look.Z * std::sin(pose.Pitch) };
                ASSERT_NEAR(seen / length, 1.0f, 1e-4f) << degrees << " " << seconds;
                before = pose;
            }
        }
    }
}

TEST(DirectorMoverTests, AThrowAlongTheViewKeepsTheSideTheChaseLooksTo)
{
    for (const float degrees : { -45.0f, -20.0f, 0.0f, 30.0f })
    {
        // 6 to the camera in 0.6 s, along the line it looks by.
        Shot shot{ MoverShot() };
        shot.Pitch = degrees / 180.0f * k_HalfTurn;
        shot.Chase = ShotChase{ .Subject = ShotSubject{ .Kind = MoverKind::Object, .Name = "Grenade" }, .Distance = 1.0f, .Lag = 0.15f };
        MoverTrack way{ .Step = 1.0 / 30.0 };
        for (int index{ 0 }; index <= 60; ++index)
        {
            const float left{ 6.0f * (1.0f - std::clamp(static_cast<float>(index - 15) / 18.0f, 0.0f, 1.0f)) };
            way.Points.push_back(Vec3{ left * std::cos(shot.Pitch), 0.0f, left * std::sin(shot.Pitch) });
        }

        for (int index{ 0 }; index <= 240; ++index)
        {
            const CameraPose pose{ ChasePose(shot, way, index / 120.0) };
            ASSERT_NEAR(pose.Yaw, 0.0f, 1e-3f) << degrees << " " << index;
            ASSERT_LE(std::abs(pose.Pitch - shot.Pitch), 0.2f) << degrees << " " << index;
            if (degrees != 0.0f) ASSERT_GT(pose.Pitch * shot.Pitch, 0.0f) << degrees << " " << index;
        }

        // Before and after the throw it is just the side of the shot.
        EXPECT_NEAR(ChasePose(shot, way, 0.0).Pitch, shot.Pitch, 1e-4f);
        EXPECT_NEAR(ChasePose(shot, way, 2.0).Pitch, shot.Pitch, 1e-4f);
    }
}

// --- Working out the ways ---

TEST(DirectorMoverTests, TheWayOfAnActorIsTheOneOfItsNodeInTheWorld)
{
    const Stage stage{};
    ASSERT_TRUE(stage.Body->IsValid) << stage.Problem << stage.Body->Reason;

    const MoverFile hips{ stage.Bake(MoverKind::Actor, "Chika") };
    ASSERT_TRUE(hips.Track) << hips.Problem;
    EXPECT_TRUE(hips.Problem.empty());
    EXPECT_TRUE(hips.Track->IsLoop);
    EXPECT_EQ(hips.Track->Clock, 1u);
    ASSERT_EQ(hips.Track->Points.size(), 61u);
    EXPECT_NEAR(hips.Track->Points[0].X, 10.0f, 1e-4f);
    EXPECT_NEAR(hips.Track->Points[0].Z, 1.0f, 1e-4f);
    EXPECT_NEAR(hips.Track->Points[30].X, 11.0f, 1e-4f);
    EXPECT_NEAR(hips.Track->Points[60].X, 10.0f, 1e-4f);

    const MoverFile hand{ stage.Bake(MoverKind::Actor, "Chika", "hand") };
    ASSERT_TRUE(hand.Track) << hand.Problem;
    EXPECT_NEAR(hand.Track->Points[30].X, 11.5f, 1e-4f);
}

TEST(DirectorMoverTests, TheWayOfAnObjectThatIsThrownEndsSoftlyWhenItIsGone)
{
    const Stage stage{};
    const MoverFile file{ stage.Bake(MoverKind::Object, "Grenade") };
    ASSERT_TRUE(file.Track) << file.Problem;

    const std::vector<Vec3>& points{ file.Track->Points };
    EXPECT_FALSE(file.Track->IsLoop);
    EXPECT_NEAR(points[0].X, 10.5f, 1e-4f);
    EXPECT_NEAR(points[30].X, 11.5f, 1e-4f);
    EXPECT_NEAR(points[37].X, 11.5f + 1.5f * 7.0f / 15.0f, 1e-3f);

    // It is gone at 1.5 s. It goes on ahead, slower and slower, and never jumps.
    float before{ points[44].X - points[43].X };
    EXPECT_GT(before, 0.05f);
    for (std::size_t index{ 45 }; index < points.size(); ++index)
    {
        const float now{ points[index].X - points[index - 1].X };
        EXPECT_GE(now, -1e-5f) << index;
        EXPECT_LE(now, before + 1e-4f) << index;
        before = now;
    }
}

TEST(DirectorMoverTests, TheWayHasTheCorrectionsOfTheClip)
{
    Stage stage{};
    const CorrectionList list{ .Clip = "step", .Skeleton = "two",
        .Items = { ClipCorrection{ .Span = CorrectionSpan{ .At = 1.0, .Enter = 0.2, .Hold = 0.2, .Exit = 0.2 }, .Keys = { CorrectionKey{ .Hips = Vec3{ 0.0f, 0.0f, 0.3f } } } } } };
    stage.Model.Clip.Corrections = std::make_shared<const BoundCorrections>(BindCorrections(list, *stage.Body));

    const MoverFile hips{ stage.Bake(MoverKind::Actor, "Chika") };
    ASSERT_TRUE(hips.Track) << hips.Problem;
    EXPECT_NEAR(hips.Track->Points[0].Z, 1.0f, 1e-4f);
    EXPECT_NEAR(hips.Track->Points[33].Z, 1.3f, 1e-4f);

    // What it has in its hand goes with the hand that is corrected.
    const MoverFile cone{ stage.Bake(MoverKind::Object, "Cone") };
    ASSERT_TRUE(cone.Track) << cone.Problem;
    EXPECT_NEAR(cone.Track->Points[33].Z, 1.3f, 1e-4f);
}

TEST(DirectorMoverTests, WhatIsThrownNearTheEndOfAClipThatIsNotALoopGetsWhereItGoes)
{
    Stage stage{};
    AnimationClip clip{ *stage.Model.Clip.Clip };
    clip.IsLooping = false;
    stage.Play(std::move(clip));
    stage.Set.Props[1].Stretches[1] = PropStretch{ .Start = 1.8f, .Kind = StretchKind::Flight, .Position = Vec3{ 20.0f, 0.0f, 0.0f }, .Seconds = 1.2f, .Arc = 0.0f };

    const MoverFile grenade{ stage.Bake(MoverKind::Object, "Grenade") };
    ASSERT_TRUE(grenade.Track) << grenade.Problem;
    EXPECT_FALSE(grenade.Track->IsLoop);
    ASSERT_EQ(grenade.Track->Points.size(), 91u);
    EXPECT_NEAR(grenade.Track->Points[90].X, 20.0f, 1e-3f);

    // The actor stays at the end of its clip.
    const MoverFile hips{ stage.Bake(MoverKind::Actor, "Chika") };
    ASSERT_TRUE(hips.Track) << hips.Problem;
    ASSERT_EQ(hips.Track->Points.size(), 61u);
    EXPECT_NEAR(MoverAt(*hips.Track, 3.0, 0.2).X, 10.0f, 1e-4f);
}

TEST(DirectorMoverTests, AWayThatCannotBeWorkedOutSaysWhy)
{
    Stage stage{};
    EXPECT_FALSE(stage.Bake(MoverKind::Actor, "Nobody").Track);
    EXPECT_TRUE(stage.Bake(MoverKind::Actor, "Nobody").Problem.contains("Nobody"));
    EXPECT_FALSE(stage.Bake(MoverKind::Actor, "Chika", "tail").Track);
    EXPECT_FALSE(stage.Bake(MoverKind::Object, "Chika").Track);

    // Two of a name: the first one, and it is said.
    stage.Set.Actors.push_back(Actor{ .Id = 2, .Name = "Chika", .Position = Vec3{ 50.0f, 0.0f, 0.0f } });
    const MoverFile two{ stage.Bake(MoverKind::Actor, "Chika") };
    ASSERT_TRUE(two.Track);
    EXPECT_NEAR(two.Track->Points[0].X, 10.0f, 1e-4f);
    EXPECT_FALSE(two.Problem.empty());

    // One that is stopped gives no part of a way.
    std::stop_source stop{};
    stop.request_stop();
    EXPECT_FALSE(BakeMover(ShotSubject{ .Name = "Chika" }, Vec3{}, MoverStage{ .Scene = stage.Set,
        .ModelOf = [&stage](std::uint32_t) { return std::make_shared<const ActorModel>(stage.Model); }, .Stop = stop.get_token() }).Track);

    // One that goes with a gesture has another clock.
    stage.Set.Props[1].Gesture = "throw";
    EXPECT_FALSE(stage.Bake(MoverKind::Object, "Grenade").Track);

    stage.IsDrawn = false;
    const MoverFile hidden{ stage.Bake(MoverKind::Actor, "Chika") };
    EXPECT_FALSE(hidden.Track);
    EXPECT_FALSE(hidden.Problem.empty());

    // A clip that is too long is said too.
    Stage endless{};
    AnimationClip clip{ *endless.Model.Clip.Clip };
    clip.Duration = 901.0;
    endless.Play(std::move(clip));
    EXPECT_FALSE(endless.Bake(MoverKind::Actor, "Chika").Track);
    EXPECT_TRUE(endless.Bake(MoverKind::Actor, "Chika").Problem.contains("15 minutes"));

    // An object that goes with nobody never moves and needs no clock.
    Prop box{ .Id = 9, .Name = "Box", .Position = Vec3{ 1.0f, 2.0f, 3.0f } };
    stage.Set.Props.push_back(box);
    const MoverFile still{ stage.Bake(MoverKind::Object, "Box") };
    ASSERT_TRUE(still.Track) << still.Problem;
    EXPECT_EQ(still.Track->Clock, 0u);
    EXPECT_EQ(MoverAt(*still.Track, 7.0, 0.5).Y, 2.0f);
}

// --- The lines ---

TEST(DirectorMoverTests, TheLinesOfARailAndAChaseGoAroundAndBadOnesAreLeftOut)
{
    const std::string base{ "version 2\nshot|1|fixed|A|on|s 3|1 2 3|0 0\nshot|2|fixed|B|on|s 3|1 2 3|0 0\nshot|3|orbit|C|on|s 3|1 2 3|1 1 0 6\n" };
    const ParsedDirector parsed{ ParseDirectorFile(base + "rail|1|actor|Chika|b_pelvis|70.5 204 60|0.8 0.7|0.1 0.05|0.15 0.06|0.6\nchase|2|object|Frag 1|-|1.2|0.15\n") };
    EXPECT_EQ(parsed.Skipped, 0u);
    ASSERT_TRUE(parsed.File.Shots[0].Rail.has_value());
    EXPECT_EQ(parsed.File.Shots[0].Rail->Subject.Node, "b_pelvis");
    EXPECT_EQ(parsed.File.Shots[0].Rail->Reference->Y, 204.0f);
    EXPECT_EQ(parsed.File.Shots[0].Rail->MaxUp, 0.06f);
    ASSERT_TRUE(parsed.File.Shots[1].Chase.has_value());
    EXPECT_EQ(parsed.File.Shots[1].Chase->Subject.Kind, MoverKind::Object);
    EXPECT_EQ(parsed.File.Shots[1].Chase->Subject.Name, "Frag 1");
    EXPECT_TRUE(parsed.File.Shots[1].Chase->Subject.Node.empty());

    const std::string text{ FormatDirectorFile(parsed.File) };
    EXPECT_TRUE(text.contains("rail|1|actor|Chika|b_pelvis|70.5 204 60|0.8 0.7|0.1 0.05|0.15 0.06|0.6\n"));
    EXPECT_TRUE(text.contains("chase|2|object|Frag 1|-|1.2|0.15\n"));
    EXPECT_EQ(FormatDirectorFile(ParseDirectorFile(text).File), text);

    const ParsedDirector middle{ ParseDirectorFile(base + "rail|1|actor|Chika|-|-|0.8 0.7|0.1 0.05|0.15 0.06|0.6\n") };
    ASSERT_TRUE(middle.File.Shots[0].Rail.has_value());
    EXPECT_FALSE(middle.File.Shots[0].Rail->Reference.has_value());

    for (const std::string_view bad : { "rail|1|actor||-|-|0.8 0.7|0.1 0.05|0.15 0.06|0.6", "rail|1|robot|A|-|-|0.8 0.7|0.1 0.05|0.15 0.06|0.6", "rail|1|actor|A|-|1 2|0.8 0.7|0.1 0.05|0.15 0.06|0.6",
             "rail|1|actor|A|-|-|-1 0.7|0.1 0.05|0.15 0.06|0.6", "rail|1|actor|A|-|-|0.8 0.7|2 0.05|0.15 0.06|0.6", "rail|1|actor|A|-|-|0.8 0.7|0.1 0.05|0.15 0.06|0", "rail|3|actor|A|-|-|0.8 0.7|0.1 0.05|0.15 0.06|0.6",
             "chase|2|object|A|-|0|0.1", "chase|2|object|A|-|1|-1", "chase|2|object|A|-|1", "chase|9|object|A|-|1|0.1" })
    {
        const ParsedDirector broken{ ParseDirectorFile(base + std::string{ bad } + "\n") };
        EXPECT_EQ(broken.Skipped, 1u) << bad;
        ASSERT_EQ(broken.File.Shots.size(), 3u) << bad;
        for (const Shot& shot : broken.File.Shots) EXPECT_TRUE(!shot.Rail && !shot.Chase) << bad;
    }

    // An import from another map takes them.
    DirectorFile other{};
    ImportShots(other, parsed.File, std::vector<std::uint32_t>{ 1, 2 }, std::vector<std::uint32_t>{ 50, 51 });
    ASSERT_EQ(other.Shots.size(), 2u);
    EXPECT_TRUE(other.Shots[0].Rail && other.Shots[1].Chase);

    // A shot moves in one way only: the second one is left out.
    const ParsedDirector both{ ParseDirectorFile(base + "chase|1|object|A|-|1|0.1\nrail|1|actor|A|-|-|0.8 0.7|0.1 0.05|0.15 0.06|0.6\n") };
    EXPECT_EQ(both.Skipped, 1u);
    EXPECT_TRUE(both.File.Shots[0].Chase && !both.File.Shots[0].Rail);
}

// --- The playback ---

TEST(DirectorMoverTests, ARailGoesByTheClockOfTheActorAndNotByTheOneOfTheShot)
{
    MoverRig rig{};
    const Shot shot{ RailShot(ShotRail{ .Reference = Vec3{ 10.0f, 0.0f, 1.0f } }) };
    rig.Give(shot);
    rig.Store.RequestTogglePlay();

    // It waits for the way, then for the clock.
    EXPECT_FALSE(rig.Frame(0.0).HasShot);
    MoverTrack way{ LineWay(1.0f, 20.0) };
    way.Clock = 5;
    rig.Publish("actor|Chika|", way);
    EXPECT_FALSE(rig.Frame(1.0).HasShot);
    EXPECT_TRUE(rig.Store.GetStatus().MoveProblem.contains("not drawn"));

    rig.Clock = 10.0;
    const DirectorFrame first{ rig.Frame(1.1) };
    ASSERT_TRUE(first.HasShot);
    EXPECT_NEAR(first.Eye.X, 0.0f, 1e-3f);
    EXPECT_NEAR(rig.Frame(3.0).Eye.X, 0.0f, 1e-3f);
    rig.Clock = 10.2;
    EXPECT_NEAR(rig.Frame(3.1).Eye.X, RailPose(shot, way, 10.2).Eye.X, 1e-6f);
    EXPECT_TRUE(rig.Store.GetStatus().MoveProblem.empty());

    // When the actor is gone the camera stays where it was.
    rig.Clock.reset();
    const DirectorFrame kept{ rig.Frame(3.2) };
    EXPECT_TRUE(kept.IsKept);
    EXPECT_NEAR(kept.Eye.X, RailPose(shot, way, 10.2).Eye.X, 1e-6f);
}

TEST(DirectorMoverTests, TheReferenceIsTakenFromWhereTheSubjectIsNow)
{
    MoverRig rig{};
    rig.Give(RailShot(ShotRail{}));
    MoverTrack way{ LineWay(1.0f, 20.0) };
    way.Clock = 5;
    rig.Publish("actor|Chika|", way);
    rig.Clock = 7.0;
    rig.Store.RequestReference(1);
    rig.Frame(0.0);
    ASSERT_TRUE(rig.Store.CopyFile().Shots[0].Rail->Reference.has_value());
    EXPECT_NEAR(rig.Store.CopyFile().Shots[0].Rail->Reference->X, 7.0f, 2e-3f);

    // Without a clock nothing changes.
    rig.Clock.reset();
    rig.Store.RequestReference(1);
    rig.Frame(0.1);
    EXPECT_NEAR(rig.Store.CopyFile().Shots[0].Rail->Reference->X, 7.0f, 2e-3f);
}

TEST(DirectorMoverTests, ARetakeOfARailThatEndedStaysWhereItWas)
{
    MoverRig rig{};
    Shot shot{ RailShot(ShotRail{ .Reference = Vec3{ 10.0f, 0.0f, 1.0f } }) };
    shot.End.Value = 2.0f;
    rig.Give(shot);
    MoverTrack way{ LineWay(1.0f, 20.0) };
    way.Clock = 5;
    rig.Publish("actor|Chika|", way);
    rig.Clock = 10.0;
    rig.Store.RequestRetake(1);
    for (int index{ 0 }; index <= 28; ++index)
    {
        rig.Frame(index / 10.0);
        rig.Clock = *rig.Clock + 0.02;
    }
    const float last{ rig.Frame(2.9).Eye.X };
    EXPECT_GT(last, 0.1f);

    // The actor goes on with its clip, the way changes and then the actor is gone.
    rig.Clock = 15.0;
    DirectorFrame done{ rig.Frame(3.5) };
    ASSERT_EQ(rig.Store.GetStatus().Cue, DevTools::Viewer::Director::Type::CuePhase::Done);
    const float still{ done.Eye.X };
    EXPECT_NEAR(still, last, 0.03f);
    rig.Publish("actor|Chika|", LineWay(-3.0f, 20.0));
    rig.Clock = 18.0;
    EXPECT_EQ(rig.Frame(4.0).Eye.X, still);
    rig.Clock.reset();
    done = rig.Frame(5.0);
    EXPECT_TRUE(done.HasShot);
    EXPECT_EQ(done.Eye.X, still);
}

TEST(DirectorMoverTests, TheReferenceAndAnEditOfARetakeThatEndedAreAtTheSecondItStaysWith)
{
    MoverRig rig{};
    Shot shot{ RailShot(ShotRail{ .Reference = Vec3{ 5.0f, 0.0f, 1.0f } }) };
    shot.Rail->Subject = ShotSubject{ .Kind = MoverKind::Object, .Name = "Cone" };
    shot.End.Value = 1.0f;
    rig.Give(shot);
    MoverTrack way{ LineWay(1.0f, 20.0) };
    way.Clock = 5;
    rig.Publish(MoverKeyOf(shot.Rail->Subject, shot.Eye), way);
    rig.Clock = 10.0;
    rig.Store.RequestRetake(1);
    for (int index{ 0 }; index <= 30; ++index) rig.Frame(index / 10.0);
    ASSERT_EQ(rig.Store.GetStatus().Cue, DevTools::Viewer::Director::Type::CuePhase::Done);
    EXPECT_GT(rig.Frame(3.1).Eye.X, 0.5f);

    // The actor goes on, but what is seen is the second 10, so the picture is the pose of the shot.
    rig.Clock = 15.0;
    rig.Store.RequestReference(1);
    EXPECT_NEAR(rig.Frame(3.2).Eye.X, 0.0f, 1e-4f);
    EXPECT_NEAR(rig.Store.CopyFile().Shots[0].Rail->Reference->X, 10.0f, 2e-3f);

    // Another place of the camera is another way of the object, at the same second.
    const Vec3 eye{ 0.0f, 1.0f, 0.0f };
    rig.Store.Edit([&eye](DirectorFile& file) {
        file.Shots[0].Eye = eye;
        return true;
    });
    rig.Publish(MoverKeyOf(shot.Rail->Subject, eye), way);
    const DirectorFrame edited{ rig.Frame(3.3) };
    ASSERT_TRUE(edited.HasShot);
    EXPECT_NEAR(edited.Eye.X, 0.0f, 1e-4f);
    EXPECT_NEAR(edited.Eye.Y, 1.0f, 1e-4f);

    // Another subject has a second of its own.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].Rail->Subject.Name = "Grenade";
        return true;
    });
    rig.Publish(MoverKeyOf(ShotSubject{ .Kind = MoverKind::Object, .Name = "Grenade" }, eye), way);
    EXPECT_GT(rig.Frame(3.4).Eye.X, 0.5f);
}

TEST(DirectorMoverTests, AShotThatPlaysTakesTheNewWayOfItsSubject)
{
    MoverRig rig{};
    const Shot shot{ RailShot(ShotRail{ .Reference = Vec3{ 10.0f, 0.0f, 1.0f } }) };
    rig.Give(shot);
    rig.Publish("actor|Chika|", LineWay(1.0f, 20.0));
    rig.Clock = 10.2;
    rig.Store.RequestTogglePlay();
    EXPECT_NEAR(rig.Frame(0.0).Eye.X, RailPose(shot, LineWay(1.0f, 20.0), 0.0).Eye.X, 1e-6f);

    MoverTrack moved{ LineWay(1.05f, 20.0) };
    moved.Clock = 5;
    rig.Publish("actor|Chika|", moved);
    EXPECT_NEAR(rig.Frame(1.0).Eye.X, RailPose(shot, moved, 10.2).Eye.X, 1e-6f);

    // Without a way in the new scene it goes on with the one it had, and says why.
    rig.Publish("actor|Chika|", std::nullopt, "the actor Chika is not in the scene of the Animator");
    EXPECT_TRUE(rig.Frame(2.0).HasShot);
    EXPECT_TRUE(rig.Store.GetStatus().MoveProblem.contains("not in the scene"));
}

TEST(DirectorMoverTests, ARailWaitsAtItsStartForTheAnswerAndAShotChangedMeanwhileGoesOn)
{
    MoverRig rig{};
    rig.IsReaderOn = false;
    rig.Give(RailShot(ShotRail{}));
    rig.Publish("actor|Chika|", LineWay(1.0f, 20.0));
    rig.Store.RequestTogglePlay();
    EXPECT_FALSE(rig.Frame(0.0).HasShot);
    EXPECT_FALSE(rig.Frame(1.0).HasShot);

    // It stops being a rail before the answer comes: its time goes on.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].Rail.reset();
        return true;
    });
    EXPECT_TRUE(rig.Frame(2.0).HasShot);
    rig.Frame(3.0);
    rig.Frame(4.0);
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 2.0f, 1e-3f);

    // With the answer it starts then.
    rig.Give(RailShot(ShotRail{}));
    rig.Store.RequestRetake(1);
    EXPECT_FALSE(rig.Frame(5.0).HasShot);
    rig.IsReaderOn = true;
    EXPECT_TRUE(rig.Frame(6.0).HasShot);
    EXPECT_EQ(rig.Store.GetStatus().ElapsedSeconds, 0.0f);
}

TEST(DirectorMoverTests, WhatIsAskedForAShotIsDroppedWithTheRequestsAndWithItsFile)
{
    DirectorStore store{};
    const auto ask{ [&store]()
    {
        store.RequestKey({ .ShotId = 1 });
        store.RequestReference(1);
    } };
    ask();
    store.ClearRequests();
    EXPECT_FALSE(store.ConsumeKey().has_value());
    EXPECT_FALSE(store.ConsumeReference().has_value());
    ask();
    store.SetFile(DirectorFile{});
    EXPECT_FALSE(store.ConsumeKey().has_value());
    EXPECT_FALSE(store.ConsumeReference().has_value());
}

// --- The thread that works them out ---

TEST(DirectorMoverTests, TheReaderWorksOutTheWaysOfTheShotsAndAgainWhenTheSceneChanges)
{
    const Stage stage{};
    CollectingSink sink{};
    Log log{ sink };
    const SettingsStore settings{};
    CameraStore camera{};
    DirectorStore director{};
    PathStore paths{};
    AnimatorStore animator{};
    ActorModelStore models{};

    DirectorFile file{};
    file.Shots.push_back(RailShot(ShotRail{}));
    director.SetFile(std::move(file));
    animator.SetOnStage(true);

    // The store gives its own ids to the scene, and the actor is drawn with its own.
    const auto put{ [&animator, &models, &stage](const Scene& scene)
    {
        animator.SetScene(scene);
        ActorModel model{ stage.Model };
        model.Actor = animator.CopyScene().Actors[0].Id;
        model.Root = PlaceAlong(scene.Actors[0].Position.X, 0.0f);
        models.Publish(std::move(model));
    } };
    put(stage.Set);
    camera.SetActive(true);

    PathService service{ log, settings, camera, director, paths, animator, models };
    service.OnFrame();

    // An answer has everything the stores had when it was asked for.
    const auto ask{ [&paths]()
    {
        const std::uint64_t question{ paths.Ask() };
        const auto start{ steady_clock::now() };
        while (paths.GetAnswered() < question && steady_clock::now() - start < std::chrono::seconds{ 20 }) std::this_thread::yield();
        EXPECT_GE(paths.GetAnswered(), question);
        return paths.ShareMovers();
    } };
    const auto first{ ask() };
    ASSERT_TRUE(first->Files.contains("actor|Chika|"));
    ASSERT_TRUE(first->Files.at("actor|Chika|").Track) << first->Files.at("actor|Chika|").Problem;
    EXPECT_NEAR(first->Files.at("actor|Chika|").Track->Points[0].X, 10.0f, 1e-4f);
    ASSERT_TRUE(first->Nodes.contains("Chika"));
    EXPECT_EQ(first->Nodes.at("Chika").size(), 2u);

    // Nothing changed: it is not worked out again.
    EXPECT_EQ(ask()->Files.at("actor|Chika|").Track, first->Files.at("actor|Chika|").Track);

    Scene moved{ stage.Set };
    moved.Actors[0].Position.X = 30.0f;
    put(moved);
    const auto second{ ask() };
    ASSERT_TRUE(second->Files.at("actor|Chika|").Track);
    EXPECT_NEAR(second->Files.at("actor|Chika|").Track->Points[0].X, 30.0f, 1e-4f);

    // Off the stage nobody is in the scene, and without shots that need them there are no ways.
    animator.SetOnStage(false);
    EXPECT_FALSE(ask()->Files.at("actor|Chika|").Track);
    director.SetFile(DirectorFile{});
    EXPECT_TRUE(ask()->Files.empty());
}