#include <gtest/gtest.h>

import Common.Log.System;
import Common.Math.Type;
import Animation.Clip.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.Type;
import Tests.Support.Log;
import std;

// The shots that go by the clip of an actor of the scene of the Animator (CAM.5): their line, the cue, the sequences, the loop, and what they do without the actor.

namespace
{
    using std::chrono::steady_clock;

    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Animation::Clip::Type::AnimationClip;
    using DevTools::Viewer::Animator::State::ActorModelStore;
    using DevTools::Viewer::Animator::State::ClockStore;
    using DevTools::Viewer::Animator::Type::ActorClock;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ActorModel;
    using DevTools::Viewer::Animator::Type::BoundClip;
    using DevTools::Viewer::Animator::Type::ClipSection;
    using DevTools::Viewer::Animator::Type::TimeRequest;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::PathStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::Type::CuePhase;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFrame;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::DirectorStatus;
    using DevTools::Viewer::Director::Type::MoverFile;
    using DevTools::Viewer::Director::Type::MoverLibrary;
    using DevTools::Viewer::Director::Type::MoverTrack;
    using DevTools::Viewer::Director::Type::ParsedDirector;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotRail;
    using DevTools::Viewer::Director::Type::ShotScene;
    using DevTools::Viewer::Director::Type::StageActor;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using Tests::Support::Log::CollectingSink;
    using namespace DevTools::Viewer::Director::System;

    constexpr std::uint32_t k_Chika{ 5 };

    // An orbit that turns a degree each second, so where it is says its second.
    auto OrbitShot(std::uint32_t id, float seconds, std::optional<double> start) -> Shot
    {
        return Shot{ .Id = id, .Kind = ShotKind::Orbit, .Name = std::format("Orbit {}", id), .End = ShotEnd{ .Kind = ShotEndKind::Seconds, .Value = seconds },
            .Radius = 1.0f, .DegreesPerSecond = 1.0f, .Scene = ShotScene{ .Actor = "Chika", .StartSeconds = start } };
    }

    // The director with an actor that plays a clip, moved each frame after it as the player of the clips does.
    struct SceneRig
    {
        CollectingSink Sink{};
        Log Logger{ Sink };
        DirectorStore Store{};
        TrackStore Tracks{};
        PathStore Paths{};
        ClockStore Clocks{};
        ActorModelStore Models{};
        DirectorService Service{ Store, Tracks, Paths, Clocks, Models, Logger };

        double Length{ 20.0 };
        bool IsLoop{ false };
        double Speed{ 1.0 };
        double Now{ 0.0 };
        double Clip{ 0.0 };
        bool HasRoster{ true };
        bool IsDrawn{ true };
        bool IsReaderOn{ true };
        TheaterShownClock Theater{};
        std::vector<StageActor> Actors{ StageActor{ .Name = "Chika", .Id = k_Chika, .Clip = "dance" } };

        auto Give(const std::vector<Shot>& shots) -> void
        {
            DirectorFile file{};
            file.Shots.assign(shots.begin(), shots.end());
            Store.SetFile(std::move(file));
        }

        auto Draw() -> void
        {
            AnimationClip clip{ .Name = "dance", .IsLooping = IsLoop, .Duration = Length };
            Models.Publish(ActorModel{ .Actor = k_Chika, .Clip = BoundClip{ .Clip = std::make_shared<const AnimationClip>(std::move(clip)) } });
            this->Tell();
        }

        auto Tell() -> void
        {
            if (IsLoop) Clip = std::fmod(Clip, Length);
            Clocks.SetClock(k_Chika, ActorClock{ .Seconds = (std::min)(Clip, Length), .Length = Length, .Elapsed = Clip });
        }

        auto Frame(double dt) -> DirectorFrame
        {
            Now += dt;
            if (IsReaderOn) Paths.Answer(Paths.GetAsked());
            const auto now{ steady_clock::time_point{ std::chrono::seconds{ 1000 } } + std::chrono::duration_cast<steady_clock::duration>(std::chrono::duration<double>(Now)) };
            const DirectorFrame frame{ Service.Update(DirectorInput{ .Now = now, .Theater = Theater, .HasRoster = HasRoster, .Actors = Actors }) };

            const TimeRequest request{ Clocks.TakeRequest(k_Chika, Actors.empty() ? std::string{} : Actors[0].Clip) };
            if (request.Start) Clip = *request.Start;
            else if (request.Hold) Clip = request.Hold->Seconds;
            else if (IsDrawn) Clip += dt * Speed;
            if (request.Section && Clip >= request.Section->Last) Clip -= request.Section->Last - request.Section->First;
            if (IsDrawn && Models.Find(k_Chika)) this->Tell();
            return frame;
        }

        // Frames of a length until a second of the clock of the test.
        auto RunTo(double until, double dt) -> DirectorFrame
        {
            DirectorFrame frame{};
            while (Now < until - 1e-9) frame = this->Frame((std::min)(dt, until - Now));
            return frame;
        }

        auto Status() -> DirectorStatus
        {
            return Store.GetStatus();
        }
    };
}

TEST(DirectorSceneTests, TheLineOfTheTimeOfAShotGoesAroundAndABadOneIsLeftOut)
{
    const std::string base{ "version 2\nshot|1|fixed|A|on|s 3|1 2 3|0 0\nshot|2|orbit|B|on|s 3|1 2 3|1 1 0 6\nshot|3|pov|C|on|s 3\n" };
    const ParsedDirector parsed{ ParseDirectorFile(base + "scene|1|Chika|12.5\nscene|2|Chika 2|-\nrail|1|actor|Chika|-|-|0.8 0.7|0.1 0.05|0.15 0.06|0.6\n") };
    EXPECT_EQ(parsed.Skipped, 0u);
    ASSERT_TRUE(parsed.File.Shots[0].Scene && parsed.File.Shots[1].Scene);
    EXPECT_EQ(parsed.File.Shots[0].Scene->Actor, "Chika");
    EXPECT_EQ(parsed.File.Shots[0].Scene->StartSeconds, 12.5);
    EXPECT_EQ(parsed.File.Shots[1].Scene->Actor, "Chika 2");
    EXPECT_FALSE(parsed.File.Shots[1].Scene->StartSeconds.has_value());
    EXPECT_TRUE(parsed.File.Shots[0].Rail.has_value());

    const std::string text{ FormatDirectorFile(parsed.File) };
    EXPECT_TRUE(text.contains("\nscene|1|Chika|12.500\n"));
    EXPECT_TRUE(text.contains("\nscene|2|Chika 2|-\n"));
    EXPECT_EQ(FormatDirectorFile(ParseDirectorFile(text).File), text);

    // A file without it has none, and none is written.
    const ParsedDirector old{ ParseDirectorFile(base) };
    EXPECT_FALSE(old.File.Shots[0].Scene.has_value());
    EXPECT_FALSE(FormatDirectorFile(old.File).contains("\nscene|"));

    for (const std::string_view bad : { "scene|1||3", "scene|1|Chika", "scene|1|Chika|x", "scene|1|Chika|-1", "scene|1|Chika|3601", "scene|1|Chika|nan", "scene|1|Chika|1|2", "scene|3|Chika|1", "scene|9|Chika|1" })
    {
        const ParsedDirector broken{ ParseDirectorFile(base + std::string{ bad } + "\n") };
        EXPECT_EQ(broken.Skipped, 1u) << bad;
        ASSERT_EQ(broken.File.Shots.size(), 3u) << bad;
        for (const Shot& shot : broken.File.Shots) EXPECT_FALSE(shot.Scene.has_value()) << bad;
    }
    EXPECT_EQ(ParseDirectorFile(base + "scene|1|A|1\nscene|1|B|2\n").File.Shots[0].Scene->Actor, "A");

    DirectorFile other{};
    ImportShots(other, parsed.File, std::vector<std::uint32_t>{ 1 }, std::vector<std::uint32_t>{ 50 });
    ASSERT_EQ(other.Shots.size(), 1u);
    EXPECT_TRUE(other.Shots[0].Scene.has_value());
}

TEST(DirectorSceneTests, ATakeStartsAtItsSecondAndIsTheSameAtAnyFrameRate)
{
    std::vector<float> lasts{};
    for (const double dt : { 1.0 / 60.0, 1.0 / 37.0, 0.09 })
    {
        SceneRig rig{};
        rig.Draw();
        rig.Clip = 3.3;
        rig.Tell();
        rig.Give({ OrbitShot(1, 4.0f, 7.0) });
        rig.Store.RequestRetake(1);

        // The still second: the actor at the start and the camera in its place.
        rig.RunTo(0.9, dt);
        EXPECT_EQ(rig.Status().Cue, CuePhase::Still);
        EXPECT_EQ(rig.Clip, 7.0);
        EXPECT_EQ(rig.Status().ElapsedSeconds, 0.0f);
        EXPECT_EQ(rig.Status().SceneActor, "Chika");

        // The seconds of the camera are the ones of the clip.
        while (rig.Status().Cue != CuePhase::Done && rig.Now < 20.0)
        {
            const double before{ rig.Clip };
            const DirectorFrame frame{ rig.Frame(dt) };
            const double seconds{ (std::min)(before - 7.0, 4.0) };
            ASSERT_NEAR(rig.Status().ElapsedSeconds, seconds, 1e-5) << rig.Now;
            ASSERT_NEAR(frame.Eye.Y, std::sin(seconds * std::numbers::pi / 180.0), 1e-5) << rig.Now;
        }
        ASSERT_EQ(rig.Status().Cue, CuePhase::Done);
        lasts.push_back(rig.RunTo(rig.Now + 1.0, dt).Eye.Y);

        // It ended, and the actor is still at the second of the end.
        EXPECT_NEAR(rig.Clip, 11.0, 1e-9);
        ASSERT_TRUE(rig.Clocks.GetHold(k_Chika).has_value());

        // F8 again: the same take.
        rig.Store.RequestRetake(0);
        rig.Frame(dt);
        EXPECT_EQ(rig.Clip, 7.0);
        rig.RunTo(rig.Now + 7.0, dt);
        ASSERT_EQ(rig.Status().Cue, CuePhase::Done);
        EXPECT_EQ(rig.Frame(dt).Eye.Y, lasts.back());

        // F7: the actor goes on.
        rig.Store.RequestTogglePlay();
        rig.Frame(dt);
        EXPECT_FALSE(rig.Clocks.GetHold(k_Chika).has_value());
        rig.Frame(dt);
        EXPECT_GT(rig.Clip, 11.0);
    }
    EXPECT_EQ(lasts[0], lasts[1]);
    EXPECT_EQ(lasts[0], lasts[2]);
}

TEST(DirectorSceneTests, AHoldOfSomebodyElseIsNotLetGo)
{
    SceneRig rig{};
    rig.Draw();
    rig.Give({ OrbitShot(1, 1.0f, 2.0) });
    rig.Store.RequestRetake(1);
    rig.RunTo(4.0, 0.05);
    ASSERT_EQ(rig.Status().Cue, CuePhase::Done);

    rig.Clocks.Stop(ActorHold{ .Actor = k_Chika, .Seconds = 9.0 });
    rig.Store.RequestTogglePlay();
    rig.Frame(0.05);
    ASSERT_TRUE(rig.Clocks.GetHold(k_Chika).has_value());
    EXPECT_EQ(rig.Clocks.GetHold(k_Chika)->Seconds, 9.0);
}

TEST(DirectorSceneTests, TheNextShotOfASequenceStartsWhereTheOneBeforeEndedAndItsRetakeGoesBackThere)
{
    const std::vector<Shot> shots{ OrbitShot(1, 3.0f, 10.0), OrbitShot(2, 2.0f, std::nullopt), OrbitShot(3, 100.0f, std::nullopt) };
    SceneRig rig{};
    rig.Length = 91.8;
    rig.Draw();
    rig.Give(shots);
    rig.Store.RequestTogglePlay();

    // Every camera is a function of the clip: the first from 10, the second from 13 and the third from 15, whatever the frames are.
    while (rig.Clip < 18.0 && rig.Now < 30.0)
    {
        const double clip{ rig.Clip };
        rig.Frame(0.037);
        if (rig.Status().Cue != CuePhase::None && rig.Status().Cue != CuePhase::Running) continue;
        const double start{ clip < 13.0 ? 10.0 : clip < 15.0 ? 13.0 : 15.0 };
        ASSERT_EQ(rig.Status().ShotId, clip < 13.0 ? 1u : clip < 15.0 ? 2u : 3u) << clip;
        ASSERT_NEAR(rig.Status().ElapsedSeconds, clip - start, 1e-5) << clip;
    }

    rig.Store.RequestRetake(2);
    rig.Frame(0.037);
    EXPECT_NEAR(rig.Clip, 13.0, 1e-9);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Still);
    rig.RunTo(rig.Now + 4.0, 0.037);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Done);
    EXPECT_NEAR(rig.Clip, 15.0, 1e-9);

    // The numbers of another file are other shots.
    rig.Store.RequestTogglePlay();
    rig.Frame(0.037);
    rig.Give({ OrbitShot(2, 2.0f, std::nullopt) });
    rig.RunTo(rig.Now + 1.0, 0.037);
    const double now{ rig.Clip };
    rig.Store.RequestRetake(2);
    rig.Frame(0.037);
    EXPECT_NEAR(rig.Clip, now, 1e-9);
}

TEST(DirectorSceneTests, TheLoopOfTheClipGoesOnCountingAndAScrubBackStartsThere)
{
    SceneRig rig{};
    rig.IsLoop = true;
    rig.Length = 4.0;
    rig.Clip = 3.0;
    rig.Draw();
    rig.Give({ OrbitShot(1, 9.0f, std::nullopt) });
    rig.Store.RequestRetake(1);
    rig.RunTo(1.0, 0.05);
    double before{ -1.0 };
    while (rig.Status().Cue != CuePhase::Done && rig.Now < 30.0)
    {
        rig.Frame(0.05);
        ASSERT_GE(rig.Status().ElapsedSeconds, before);
        before = rig.Status().ElapsedSeconds;
    }
    EXPECT_NEAR(rig.Now, 10.1, 0.11);

    // From 3, nine seconds after: 12 is the end of the third time.
    // It stays at the last moment of the clip and not at its first second, where the loop is again.
    ASSERT_TRUE(rig.Clocks.GetHold(k_Chika).has_value());
    EXPECT_NEAR(rig.Clocks.GetHold(k_Chika)->Seconds, 4.0, 1e-5);
    EXPECT_LT(rig.Clocks.GetHold(k_Chika)->Seconds, 4.0);

    // One that goes on and is put before its start starts there.
    SceneRig back{};
    back.Clip = 8.0;
    back.Draw();
    back.Give({ OrbitShot(1, 9.0f, std::nullopt) });
    back.Store.RequestTogglePlay();
    back.RunTo(2.0, 0.05);
    EXPECT_NEAR(back.Status().ElapsedSeconds, 1.95f, 1e-3f);
    back.Clocks.PlayFrom(k_Chika, 5.0);
    back.Frame(0.05);
    EXPECT_EQ(back.Status().ElapsedSeconds, 0.0f);
    back.RunTo(3.1, 0.05);
    EXPECT_NEAR(back.Status().ElapsedSeconds, 1.0f, 1e-3f);
}

TEST(DirectorSceneTests, TheSpeedAndThePauseOfTheActorAreTheOnesOfTheShot)
{
    SceneRig rig{};
    rig.Speed = 0.5;
    rig.Draw();
    rig.Give({ OrbitShot(1, 2.0f, 1.0) });
    rig.Store.RequestRetake(1);
    rig.RunTo(4.0, 0.05);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Running);
    const float seconds{ rig.Status().ElapsedSeconds };
    EXPECT_NEAR(seconds, 1.45f, 0.06f);

    rig.Clocks.Stop(ActorHold{ .Actor = k_Chika, .Seconds = rig.Clip });
    rig.Frame(0.05);
    const float still{ rig.Status().ElapsedSeconds };
    rig.RunTo(9.0, 0.05);
    EXPECT_EQ(rig.Status().ElapsedSeconds, still);
    rig.Clocks.GoOn(k_Chika);
    rig.RunTo(12.0, 0.05);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Done);
}

TEST(DirectorSceneTests, WithoutItsActorAShotGoesByItsUsualTimeAndSaysSo)
{
    SceneRig rig{};
    rig.Draw();
    const std::vector<StageActor> actors{ std::exchange(rig.Actors, {}) };
    rig.Give({ OrbitShot(1, 50.0f, 7.0) });
    rig.Store.RequestTogglePlay();
    rig.RunTo(3.0, 0.05);
    EXPECT_NEAR(rig.Status().ElapsedSeconds, 2.95f, 1e-3f);
    EXPECT_TRUE(rig.Status().MoveProblem.contains("not in the scene"));
    EXPECT_TRUE(rig.Status().SceneActor.empty());

    // It comes: the shot starts again with it.
    rig.Actors = actors;
    EXPECT_TRUE(rig.Frame(0.05).HasShot);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Still);
    EXPECT_EQ(rig.Clip, 7.0);
    EXPECT_TRUE(rig.Status().MoveProblem.empty());
    rig.RunTo(6.0, 0.05);
    EXPECT_NEAR(rig.Status().ElapsedSeconds, 1.9f, 0.06f);

    // It has no clip, or it goes: the usual time from 0.
    rig.Actors[0].Clip.clear();
    rig.Frame(0.05);
    EXPECT_EQ(rig.Status().ElapsedSeconds, 0.0f);
    EXPECT_TRUE(rig.Status().MoveProblem.contains("plays no clip"));
    rig.RunTo(7.0, 0.05);
    EXPECT_NEAR(rig.Status().ElapsedSeconds, 0.95f, 0.02f);
}

TEST(DirectorSceneTests, AnActorThatWasNotDrawnYetIsWaitedForButNotForEver)
{
    SceneRig rig{};
    rig.HasRoster = false;
    rig.Give({ OrbitShot(1, 50.0f, 7.0) });
    rig.Store.RequestTogglePlay();

    // A match that loads is not counted.
    rig.RunTo(12.0, 0.05);
    EXPECT_EQ(rig.Status().ElapsedSeconds, 0.0f);
    EXPECT_TRUE(rig.Status().MoveProblem.contains("waits for the actor"));
    rig.HasRoster = true;
    rig.RunTo(16.0, 0.05);
    EXPECT_EQ(rig.Status().ElapsedSeconds, 0.0f);
    rig.Draw();
    rig.Frame(0.05);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Still);
    EXPECT_EQ(rig.Clip, 7.0);

    SceneRig never{};
    never.Give({ OrbitShot(1, 50.0f, 7.0) });
    never.Store.RequestTogglePlay();
    never.RunTo(8.0, 0.05);
    EXPECT_NEAR(never.Status().ElapsedSeconds, 2.95f, 0.06f);
    EXPECT_TRUE(never.Status().MoveProblem.contains("was not drawn"));

    // It is drawn late: the shot starts again with it. Its model goes, and it waits again.
    never.Draw();
    never.Frame(0.05);
    EXPECT_EQ(never.Status().Cue, CuePhase::Still);
    EXPECT_EQ(never.Clip, 7.0);
    never.RunTo(11.0, 0.05);
    EXPECT_GT(never.Status().ElapsedSeconds, 1.0f);
    never.Models.Clear();
    never.Frame(0.05);
    EXPECT_EQ(never.Status().ElapsedSeconds, 0.0f);
    EXPECT_TRUE(never.Status().MoveProblem.contains("waits for the actor"));
    never.RunTo(18.0, 0.05);
    EXPECT_NEAR(never.Status().ElapsedSeconds, 1.95f, 0.06f);
}

TEST(DirectorSceneTests, AnActorThatStopsBeingDrawnIsSaid)
{
    SceneRig rig{};
    rig.Draw();
    rig.Give({ OrbitShot(1, 50.0f, 7.0) });
    rig.Store.RequestTogglePlay();
    rig.RunTo(3.0, 0.05);
    EXPECT_TRUE(rig.Status().MoveProblem.empty());
    rig.IsDrawn = false;
    rig.RunTo(5.0, 0.05);
    EXPECT_TRUE(rig.Status().MoveProblem.contains("stands still"));
    rig.IsDrawn = true;
    rig.RunTo(5.2, 0.05);
    EXPECT_TRUE(rig.Status().MoveProblem.empty());

    // A start the clip does not get to is said too.
    SceneRig late{};
    late.Draw();
    late.Give({ OrbitShot(1, 2.0f, 30.0) });
    late.Store.RequestRetake(1);
    late.Frame(0.05);
    EXPECT_TRUE(late.Status().MoveProblem.contains("after the end"));
}

TEST(DirectorSceneTests, AShotOverAPartThatIsRepeatedStillEnds)
{
    SceneRig rig{};
    rig.Clip = 3.0;
    rig.Draw();
    rig.Clocks.SetSection(k_Chika, ClipSection{ .First = 2.0, .Last = 5.0 });
    rig.Give({ OrbitShot(1, 10.0f, std::nullopt), OrbitShot(2, 50.0f, std::nullopt) });
    rig.Store.RequestTogglePlay();
    double before{ 0.0 };
    while (rig.Now < 9.9)
    {
        rig.Frame(0.05);
        ASSERT_EQ(rig.Status().ShotId, 1u);
        ASSERT_GE(rig.Status().ElapsedSeconds, before);
        before = rig.Status().ElapsedSeconds;
    }
    rig.RunTo(10.3, 0.05);
    EXPECT_EQ(rig.Status().ShotId, 2u);
}

TEST(DirectorSceneTests, AShortPartThatIsRepeatedStillEndsAtAFastSpeed)
{
    SceneRig rig{};
    rig.Speed = 2.0;
    rig.Clip = 3.0;
    rig.Draw();
    rig.Clocks.SetSection(k_Chika, ClipSection{ .First = 3.0, .Last = 3.1 });
    rig.Give({ OrbitShot(1, 4.0f, std::nullopt), OrbitShot(2, 50.0f, std::nullopt) });
    rig.Store.RequestTogglePlay();
    rig.RunTo(1.8, 1.0 / 30.0);
    EXPECT_EQ(rig.Status().ShotId, 1u);
    rig.RunTo(2.2, 1.0 / 30.0);
    EXPECT_EQ(rig.Status().ShotId, 2u);
}

TEST(DirectorSceneTests, AnotherClipInTheMiddleOfAShotIsWaitedForAndHasItsOwnSeconds)
{
    SceneRig rig{};
    rig.IsLoop = true;
    rig.Length = 4.0;
    rig.Draw();
    rig.Give({ OrbitShot(1, 5.0f, 12.5) });
    rig.Store.RequestTogglePlay();

    // In a loop the second is the one inside the clip.
    rig.Frame(0.05);
    EXPECT_NEAR(rig.Clip, 0.5, 1e-9);
    rig.RunTo(2.0, 0.05);
    EXPECT_GT(rig.Status().ElapsedSeconds, 0.5f);

    // The model still has the old clip in the frame the actor is given another one.
    rig.Actors[0].Clip = "waltz";
    rig.Frame(0.05);
    EXPECT_EQ(rig.Status().ElapsedSeconds, 0.0f);
    EXPECT_TRUE(rig.Status().MoveProblem.contains("waits for the actor"));
    rig.IsLoop = false;
    rig.Length = 90.0;
    rig.Draw();
    rig.Frame(0.05);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Still);
    ASSERT_TRUE(rig.Clocks.GetClock(k_Chika).has_value());
    EXPECT_EQ(rig.Clocks.GetClock(k_Chika)->Elapsed, 12.5);

    // One that was hidden meanwhile comes back with the old model for a frame.
    rig.IsLoop = true;
    rig.Length = 4.0;
    rig.Draw();
    rig.Actors[0].Clip.clear();
    rig.Frame(0.05);
    rig.Actors[0].Clip = "polka";
    rig.Frame(0.05);
    EXPECT_NEAR(rig.Clocks.GetClock(k_Chika)->Elapsed, 0.5, 1e-9);
    rig.IsLoop = false;
    rig.Length = 90.0;
    rig.Draw();
    rig.RunTo(rig.Now + 0.5, 0.05);
    EXPECT_EQ(rig.Status().Cue, CuePhase::Still);
    EXPECT_EQ(rig.Clocks.GetClock(k_Chika)->Elapsed, 12.5);
}

TEST(DirectorSceneTests, ARailWaitsForItsWayAgainWhenItsActorComes)
{
    SceneRig rig{};
    Shot shot{ OrbitShot(1, 30.0f, std::nullopt) };
    shot.Kind = ShotKind::Fixed;
    shot.Rail = ShotRail{ .Reference = Vec3{ 0.0f, 0.0f, 0.0f } };
    shot.Rail->Subject.Name = "Chika";
    rig.Give({ shot });
    const std::string key{ MoverKeyOf(shot.Rail->Subject, shot.Eye) };
    MoverLibrary none{};
    none.Files.emplace(key, MoverFile{ .Problem = "not drawn" });
    rig.Paths.PublishMovers(std::move(none));
    rig.Store.RequestTogglePlay();
    rig.RunTo(3.0, 0.05);

    // The actor comes and the reader has not looked again yet: the shot is at its start until it has.
    rig.Draw();
    rig.IsReaderOn = false;
    rig.RunTo(4.0, 0.05);
    EXPECT_FALSE(rig.Frame(0.05).HasShot);
    MoverTrack way{ .Step = 10.0, .Clock = k_Chika };
    way.Points = { Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 10.0f, 0.0f, 0.0f }, Vec3{ 20.0f, 0.0f, 0.0f } };
    MoverLibrary library{};
    library.Files.emplace(key, MoverFile{ .Track = std::make_shared<const MoverTrack>(way) });
    rig.Paths.PublishMovers(std::move(library));
    rig.IsReaderOn = true;
    EXPECT_TRUE(rig.Frame(0.05).HasShot);
    EXPECT_EQ(rig.Status().ElapsedSeconds, 0.0f);
}

TEST(DirectorSceneTests, TheTheaterIsLeftAlone)
{
    SceneRig rig{};
    rig.Draw();
    Shot shot{ OrbitShot(1, 3.0f, 7.0) };
    shot.Mark.StartSeconds = 40.0;
    rig.Give({ shot });
    rig.Theater = TheaterShownClock{ .Load = 1, .Seconds = 5.0, .Length = 100.0 };
    rig.Store.RequestRetake(1);
    while (rig.Status().Cue != CuePhase::Done && rig.Now < 10.0)
    {
        ASSERT_FALSE(rig.Frame(0.05).Hold.has_value());
        ASSERT_FALSE(rig.Status().IsTheaterClock);

        // Other runs in the middle of it change nothing.
        if (rig.Now > 2.0) rig.Theater.Load = 2;
    }
    EXPECT_NEAR(rig.Now, 4.1, 0.11);
    EXPECT_NEAR(rig.Clip, 10.0, 1e-9);
}

TEST(DirectorSceneTests, ARailWithTheSameActorEndsAtTheSecondOfTheActor)
{
    SceneRig rig{};
    rig.Draw();
    Shot shot{ OrbitShot(1, 3.0f, 7.0) };
    shot.Kind = ShotKind::Fixed;
    shot.Rail = ShotRail{ .Reference = Vec3{ 7.0f, 0.0f, 0.0f } };
    shot.Rail->Subject.Name = "Chika";
    rig.Give({ shot });

    MoverTrack way{ .Step = 1.0 / 30.0, .Clock = k_Chika };
    for (int index{ 0 }; index <= 600; ++index) way.Points.push_back(Vec3{ static_cast<float>(index) / 30.0f, 0.0f, 0.0f });
    MoverLibrary library{};
    library.Files.emplace(MoverKeyOf(shot.Rail->Subject, shot.Eye), MoverFile{ .Track = std::make_shared<const MoverTrack>(way) });
    rig.Paths.PublishMovers(std::move(library));

    rig.Store.RequestRetake(1);
    rig.RunTo(0.5, 0.05);
    EXPECT_NEAR(rig.Frame(0.05).Eye.X, RailPose(shot, way, 7.0).Eye.X, 1e-6f);
    const DirectorFrame done{ rig.RunTo(6.0, 0.037) };
    ASSERT_EQ(rig.Status().Cue, CuePhase::Done);
    EXPECT_EQ(done.Eye.X, RailPose(shot, way, 10.0).Eye.X);

    // Its time taken away while it is over changes nothing.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].Scene.reset();
        return true;
    });
    EXPECT_EQ(rig.Frame(0.05).Eye.X, done.Eye.X);
}