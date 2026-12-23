#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Log.System;
import Common.Math.Type;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import Tests.Support.Log;
import std;

// Who a Follow shot follows with runs loaded (TV4 D2): the pure choice, its place in the shot file, and the director that asks for the track of the ghost and never
// goes to a bot of the match, nor to a flag the recording does not say the owner of.

namespace
{
    using std::chrono::steady_clock;

    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using DevTools::Viewer::Roster::Type::RosterEntry;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::System::DescribeGhost;
    using DevTools::Viewer::Director::System::DirectorService;
    using DevTools::Viewer::Director::System::DoesShotNeedFlags;
    using DevTools::Viewer::Director::System::FindGhost;
    using DevTools::Viewer::Director::System::FitGhostChoice;
    using DevTools::Viewer::Director::System::FormatDirectorFile;
    using DevTools::Viewer::Director::System::GhostScopeOf;
    using DevTools::Viewer::Director::System::GhostSubject;
    using DevTools::Viewer::Director::System::ImportShots;
    using DevTools::Viewer::Director::System::IsShotValid;
    using DevTools::Viewer::Director::System::LiveSubject;
    using DevTools::Viewer::Director::System::ParseDirectorFile;
    using DevTools::Viewer::Director::System::PickGhost;
    using DevTools::Viewer::Director::Type::CuePhase;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFrame;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::FollowFrame;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::FollowSubject;
    using DevTools::Viewer::Director::Type::FollowSubjectList;
    using DevTools::Viewer::Director::Type::GhostChoice;
    using DevTools::Viewer::Director::Type::GhostPhase;
    using DevTools::Viewer::Director::Type::GhostPick;
    using DevTools::Viewer::Director::Type::GhostScope;
    using DevTools::Viewer::Director::Type::GhostStatus;
    using DevTools::Viewer::Director::Type::MapHeads;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotMark;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackJob;
    using DevTools::Viewer::Director::Type::TrackPhase;
    using DevTools::Viewer::Director::Type::TrackResult;
    using DevTools::Viewer::Director::Type::TrackSample;
    using DevTools::Viewer::Director::Type::TrackUser;
    using DevTools::Viewer::Director::Type::WallResult;
    using Tests::Support::Log::CollectingSink;

    using Common::Engine::Type::k_NoHandle;

    // The handle every ghost of the tests had when it was recorded, which a bot of the match has too.
    constexpr std::uint32_t k_Player{ 10 };
    constexpr std::uint32_t k_FirstTick{ 100 };

    struct RunSpec
    {
        std::uint64_t Episode{ 0 };
        std::uint64_t Update{ 0 };
        float Return{ 0.0f };
        bool Captured{ false };
        double StartSeconds{ 0.0 };
        double Seconds{ 10.0 };
    };

    // return: A load of the runs. The match of each one is its episode, so a run is the same in any load.
    auto LibraryOf(const std::vector<RunSpec>& specs) -> std::shared_ptr<const TheaterLibrary>
    {
        auto library{ std::make_shared<TheaterLibrary>() };
        for (const RunSpec& spec : specs)
        {
            const auto match{ static_cast<std::uint32_t>(spec.Episode) };
            library->Runs.push_back(RunLocation{ .Entry = { .Episode = spec.Episode, .Update = spec.Update, .Pid = 1, .MatchId = match, .TickStart = k_FirstTick,
                .TickEnd = k_FirstTick + static_cast<std::uint32_t>(spec.Seconds * 60.0), .Player = k_Player, .Return = spec.Return, .Captured = spec.Captured },
                .Blocks = { { 0, match } } });
            library->Summary.Runs.push_back(TheaterRunInfo{ .Episode = spec.Episode, .Update = spec.Update, .Seconds = spec.Seconds, .StartSeconds = spec.StartSeconds });
        }
        return library;
    }

    // return: The episode of the run the choice takes, 0 for none.
    auto Picked(const TheaterLibrary& runs, const GhostChoice& choice, const GhostScope& scope = { .IsRealTime = false }, std::uint64_t lastEpisode = 0) -> std::uint64_t
    {
        SubjectKey last{};
        for (const RunLocation& run : runs.Runs)
        {
            if (run.Entry.Episode == lastEpisode) last = GhostSubject(run.Entry);
        }

        const std::optional<std::size_t> run{ PickGhost(runs, choice, scope, last) };
        return run ? runs.Runs.at(*run).Entry.Episode : 0;
    }

    // return: A Follow shot with no smoothing, three units behind its subject and one over it.
    auto FollowShot(std::uint32_t id, const GhostChoice& ghost = {}, float seconds = 5.0f) -> Shot
    {
        Shot shot{ .Id = id, .Kind = ShotKind::Follow, .Name = std::format("follow {}", id), .End = { .Kind = ShotEndKind::Seconds, .Value = seconds } };
        shot.FollowFrameKind = FollowFrame::World;
        shot.FollowElevation = std::atan2(1.0f, 3.0f) * 180.0f / std::numbers::pi_v<float>;
        shot.FollowDistance = std::hypot(3.0f, 1.0f);
        shot.FollowLookAhead = 0.0f;
        shot.FollowLagSeconds = 0.0f;
        shot.FollowFrameLagSeconds = 0.0f;
        shot.Ghost = ghost;
        return shot;
    }

    auto FixedShot(std::uint32_t id, float seconds = 5.0f) -> Shot
    {
        return Shot{ .Id = id, .Kind = ShotKind::Fixed, .Name = std::format("fixed {}", id), .End = { .Kind = ShotEndKind::Seconds, .Value = seconds } };
    }

    auto FileOf(const std::vector<Shot>& shots) -> DirectorFile
    {
        DirectorFile file{};
        for (const Shot& shot : shots) file.Shots.push_back(shot);
        return file;
    }

    // Where the ghost of an episode is at a second of its run: each one on a line of its own, a unit a second.
    auto EyeOf(std::uint64_t episode, double seconds) -> Vec3
    {
        return Vec3{ static_cast<float>(seconds), 100.0f * static_cast<float>(episode), 5.0f };
    }

    // The flags of the ghosts of the tests: they are at their stands.
    auto FlagOf(std::uint64_t episode, std::size_t team) -> Vec3
    {
        return Vec3{ team == 0 ? -20.0f : 40.0f, 100.0f * static_cast<float>(episode), 4.0f };
    }

    auto TrackOf(const RunLocation& run, std::optional<std::size_t> ownFlag) -> SubjectTrack
    {
        SubjectTrack track{ .Key = GhostSubject(run.Entry), .TickEnd = run.Entry.TickEnd, .OwnFlag = ownFlag };
        for (std::uint32_t tick{ run.Entry.TickStart }; tick <= run.Entry.TickEnd; tick += 2)
        {
            const Vec3 eye{ EyeOf(run.Entry.Episode, static_cast<double>(tick - run.Entry.TickStart) / 60.0) };
            TrackSample sample{ .GameTick = tick, .Biped = 1, .Root = eye, .Eye = eye, .Look = Vec3{ 1.0f, 0.0f, 0.0f }, .Velocity = Vec3{ 1.0f, 0.0f, 0.0f } };
            for (std::size_t team{ 0 }; team < 2; ++team) sample.Flags[team] = { .Position = FlagOf(run.Entry.Episode, team), .Handle = 50, .IsThere = true };
            track.Samples.push_back(sample);
        }
        for (std::size_t team{ 0 }; team < 2; ++team) track.Stands[team] = FlagOf(run.Entry.Episode, team);
        return track;
    }

    // A director with the theater of the tests: the frames go by hand, every wall ray finds nothing, and the tracks are read when the test says it.
    struct Rig
    {
        CollectingSink Sink{};
        Log Logger{ Sink };
        DirectorStore Store{};
        TrackStore Tracks{};
        DirectorService Service{ Store, Tracks, Logger };
        std::shared_ptr<const TheaterLibrary> Runs{};
        std::uint64_t Load{ 0 };
        TheaterControls Panel{ .IsRealTime = false };
        std::vector<RosterEntry> Roster{ RosterEntry{ .Handle = k_Player, .Name = "bot", .BotNumber = 0, .IsAlive = true } };
        FollowSubjectList Subjects{};
        std::optional<std::size_t> OwnFlag{ 0 };
        double Now{ 0.0 };
        std::uint64_t Serial{ 0 };
        std::optional<WallResult> Wall{};

        explicit Rig(const std::vector<Shot>& shots)
        {
            Subjects.push_back(FollowSubject{ .Key = LiveSubject(k_Player), .Eye = Vec3{ -500.0f, 0.0f, 0.0f } });
            Tracks.SetHeads(std::make_shared<const MapHeads>());
            Store.SetFile(FileOf(shots));
        }

        auto Put(const std::vector<RunSpec>& specs) -> void
        {
            Runs = LibraryOf(specs);
            ++Load;
            Tracks.SetRuns(Runs);
        }

        auto Unload() -> void
        {
            Runs = nullptr;
            Tracks.SetRuns(nullptr);
        }

        auto Frame(double clock) -> DirectorFrame
        {
            Now += 1.0 / 60.0;
            const steady_clock::time_point now{ steady_clock::time_point{ std::chrono::seconds{ 1000 } } +
                std::chrono::duration_cast<steady_clock::duration>(std::chrono::duration<double>(Now)) };
            DirectorInput input{ .Now = now, .Runs = Runs, .Panel = Panel, .HasRoster = true, .Roster = Roster, .Subjects = Subjects, .Wall = Wall };
            if (Runs) input.Theater = TheaterShownClock{ .Load = Load, .Seconds = clock, .Length = 1000.0, .IsRealTime = Panel.IsRealTime, .HoldSerial = Serial };

            const DirectorFrame frame{ Service.Update(input) };
            if (frame.Hold) Serial = frame.Hold->Serial;
            if (frame.Wall) Wall = WallResult{ .Subject = frame.Wall->Subject, .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Stamp = now };
            return frame;
        }

        // Reads the tracks that are wanted.
        auto Read() -> void
        {
            const auto isQueued{ [this](const RunLocation& run) { return Tracks.GetPhase(GhostSubject(run.Entry)) == TrackPhase::Queued; } };
            while (Runs && std::ranges::any_of(Runs->Runs, isQueued))
            {
                const std::optional<TrackJob> job{ Tracks.Take(std::stop_token{}) };
                std::vector<TrackResult> results{};
                for (const std::size_t run : job->Indices) results.push_back(TrackResult{ .Track = std::make_shared<const SubjectTrack>(TrackOf(Runs->Runs[run], OwnFlag)) });
                Tracks.Complete(*job, std::move(results), 1.0f);
            }
        }

        // The frames a ghost takes to be seen: it is chosen, its track is read, and the wall ray is answered.
        auto Settle(double clock) -> DirectorFrame
        {
            this->Frame(clock);
            this->Read();
            this->Frame(clock);
            return this->Frame(clock);
        }

        auto Ghost() const -> std::optional<GhostStatus> { return Store.GetStatus().Ghost; }
        auto Episode() const -> std::uint64_t { return this->Ghost() ? this->Ghost()->Episode : 0; }
    };

    auto ExpectBehind(const DirectorFrame& frame, const Vec3& subject) -> void
    {
        ASSERT_TRUE(frame.HasShot);
        EXPECT_NEAR(frame.Eye.X, subject.X - 3.0f, 1e-2f);
        EXPECT_NEAR(frame.Eye.Y, subject.Y, 1e-2f);
        EXPECT_NEAR(frame.Eye.Z, subject.Z + 1.0f, 1e-2f);
    }

    // return: The lines of the file that are not comments.
    auto LinesOf(const DirectorFile& file) -> std::string
    {
        std::string lines{};
        for (const auto line : std::views::split(FormatDirectorFile(file), '\n'))
        {
            const std::string_view view{ line.begin(), line.end() };
            if (!view.empty() && !view.starts_with('#')) lines += std::format("{}\n", view);
        }
        return lines;
    }
}

TEST(GhostPickTests, TheBestIsTheHighestReturnAndATieIsTheFirstOfTheTraining)
{
    const auto runs{ LibraryOf({ { 9, 30, 4.0f }, { 5, 20, 7.0f }, { 4, 20, 7.0f }, { 8, 10, std::numeric_limits<float>::quiet_NaN() }, { 7, 25, 7.0f } }) };
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best }), 4u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best, .Updates = { .First = 21 } }), 7u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best, .Updates = { .First = 26, .Last = 30 } }), 9u);

    // A range with no run, with only one that has no return, and no runs at all.
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best, .Updates = { .First = 31 } }), 0u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best, .Updates = { .Last = 10 } }), 0u);
    EXPECT_EQ(Picked(TheaterLibrary{}, { .Pick = GhostPick::Best }), 0u);
    EXPECT_EQ(Picked(TheaterLibrary{}, {}), 0u);
}

TEST(GhostPickTests, TheFirstIsTheFirstOfTheTrainingThatCaptured)
{
    const auto runs{ LibraryOf({ { 9, 30, 1.0f, true }, { 2, 5 }, { 7, 20, 1.0f, true }, { 6, 20, 0.0f, true } }) };
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::First }), 6u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::First, .Updates = { .First = 21 } }), 9u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::First, .Updates = { .Last = 10 } }), 0u);
}

TEST(GhostPickTests, ASeedIsTheSameRunInAnyLoadThatHasItAndTheSeedsGoAround)
{
    std::vector<RunSpec> specs{};
    for (std::uint64_t episode{ 1 }; episode <= 200; ++episode) specs.push_back({ episode, episode });
    const auto runs{ LibraryOf(specs) };

    std::map<std::uint64_t, int> drawn{};
    for (std::uint32_t seed{ 0 }; seed < 400; ++seed)
    {
        const GhostChoice choice{ .Pick = GhostPick::Random, .Seed = seed };
        const std::uint64_t episode{ Picked(*runs, choice) };
        ++drawn[episode];

        // The other way round, and with half of the others gone.
        std::vector<RunSpec> other{};
        for (const RunSpec& spec : specs | std::views::reverse)
        {
            if (spec.Episode == episode || spec.Episode % 2 == 0) other.push_back(spec);
        }
        EXPECT_EQ(Picked(*LibraryOf(other), choice), episode) << seed;
    }

    // 400 draws of 200 runs: 173 different ones are expected, and none much more often than the others.
    EXPECT_GT(drawn.size(), 150u);
    EXPECT_LT(std::ranges::max(drawn | std::views::values), 12);
}

TEST(GhostPickTests, TheTurnGoesOverTheRunsThatPlayAndWraps)
{
    const auto runs{ LibraryOf({ { 1, 1, 0.0f, false, 0.0, 10.0 }, { 2, 2, 0.0f, false, 5.0, 10.0 }, { 3, 3, 0.0f, false, 20.0, 10.0 }, { 4, 4, 0.0f, false, 0.0, 30.0 } }) };
    const GhostScope real{ .Seconds = 6.0 };
    EXPECT_EQ(Picked(*runs, {}, real), 1u);
    EXPECT_EQ(Picked(*runs, {}, real, 1), 2u);
    EXPECT_EQ(Picked(*runs, {}, real, 2), 4u) << "the third has not started";
    EXPECT_EQ(Picked(*runs, {}, real, 4), 1u);
    EXPECT_EQ(Picked(*runs, {}, { .Seconds = 12.0 }, 4), 2u) << "the first is over";
    EXPECT_EQ(Picked(*runs, {}, { .Seconds = 12.0, .IsRealTime = false }, 1), 4u) << "all together from 0";
    EXPECT_EQ(Picked(*runs, {}, { .Seconds = 40.0 }), 0u);

    // Only what is shown and what the choice asks for. The other picks do not look at the clock.
    EXPECT_EQ(Picked(*runs, {}, { .Seconds = 6.0, .Updates = { .First = 2, .Last = 3 } }, 2), 2u);
    EXPECT_EQ(Picked(*runs, { .Updates = { .First = 4 } }, real), 4u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best, .Updates = { .First = 3, .Last = 3 } }, real), 3u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best, .Updates = { .First = 3, .Last = 3 } }, { .Updates = { .Last = 2 } }), 0u);
}

TEST(GhostPickTests, WhatAShotMayTakeIsWhatItsMarkShows)
{
    const TheaterControls panel{ .IsRealTime = true, .Updates = { .First = 7 } };
    Shot shot{ FollowShot(1) };
    GhostScope scope{ GhostScopeOf(shot, panel, 3.0) };
    EXPECT_TRUE(scope.Seconds == 3.0 && scope.IsRealTime && scope.Updates == panel.Updates);

    shot.Mark = ShotMark{ .StartSeconds = 40.0, .IsRealTime = false };
    scope = GhostScopeOf(shot, panel, 3.0);
    EXPECT_TRUE(scope.Seconds == 40.0 && !scope.IsRealTime && scope.Updates == panel.Updates);

    shot.Mark.Updates = UpdateRange{ .Last = 5 };
    EXPECT_TRUE(GhostScopeOf(shot, panel, 3.0).Updates == (UpdateRange{ .Last = 5 }));
}

TEST(GhostChoiceFileTests, WhoAShotFollowsGoesAroundTheFileAndTheDefaultWritesNothing)
{
    const std::vector<GhostChoice> choices{ {}, { .Pick = GhostPick::Best }, { .Pick = GhostPick::Best, .Updates = { .First = 300, .Last = 900 } },
        { .Pick = GhostPick::First, .Updates = { .First = 5 } }, { .Pick = GhostPick::Random, .Seed = 7 }, { .Pick = GhostPick::Random, .Seed = 0, .Updates = { .Last = 300 } },
        { .Updates = { .First = 2, .Last = 2 } } };
    std::vector<Shot> shots{};
    for (const GhostChoice& choice : choices) shots.push_back(FollowShot(static_cast<std::uint32_t>(shots.size() + 1), choice));
    shots[1].Mark = ShotMark{ .StartSeconds = 2.5, .Speed = 0.5f, .IsRealTime = false, .Updates = UpdateRange{ .First = 1, .Last = 9 } };

    const std::string text{ LinesOf(FileOf(shots)) };
    EXPECT_FALSE(text.contains("ghost|1|"));
    EXPECT_TRUE(text.contains("\nghost|2|best|2.5|0.5|together|theater|1-9\n"));
    EXPECT_TRUE(text.contains("\nghost|3|best 300-900|-|1|realtime|theater\n"));
    EXPECT_TRUE(text.contains("\nghost|4|first 5-0|-|1|realtime|theater\n"));
    EXPECT_TRUE(text.contains("\nghost|5|random 7|-|1|realtime|theater\n"));
    EXPECT_TRUE(text.contains("\nghost|6|random 0 0-300|-|1|realtime|theater\n"));
    EXPECT_TRUE(text.contains("\nghost|7|turn 2-2|-|1|realtime|theater\n"));

    const auto back{ ParseDirectorFile(FormatDirectorFile(FileOf(shots))) };
    EXPECT_EQ(back.Skipped, 0u);
    ASSERT_EQ(back.File.Shots.size(), choices.size());
    for (std::size_t i{ 0 }; i < choices.size(); ++i) EXPECT_TRUE(back.File.Shots[i].Ghost == choices[i]) << i;
    EXPECT_TRUE(back.File.Shots[1].Mark == shots[1].Mark);
}

TEST(GhostChoiceFileTests, ABadChoiceLeavesItsShotAsItWasAndIsCounted)
{
    constexpr std::array k_Bad{ "", "worst", "best 9-8", "best 300", "best a-b", "best 1-2 3", "best 1-2 3-4", "random", "random x", "random 1-2", "random -1", "first first", "turn 3", "cast Bob" };
    for (const std::string_view bad : k_Bad)
    {
        const auto parsed{ ParseDirectorFile(std::format("version 2\nshot|1|follow|a|on|s 5|aim 180 13 3.6 0 2 0 0.3 0.3|agent|none\nghost|1|{}|2|1|together|theater", bad)) };
        EXPECT_EQ(parsed.Skipped, 1u) << bad;
        ASSERT_EQ(parsed.File.Shots.size(), 1u) << bad;
        EXPECT_TRUE(parsed.File.Shots[0].Ghost == GhostChoice{} && parsed.File.Shots[0].Mark == ShotMark{}) << bad;
    }

    // Only a Follow shot follows anybody.
    const auto fixed{ ParseDirectorFile("version 2\nshot|1|fixed|a|on|s 5|1 2 3|0 0\nghost|1|best|2|1|together|theater") };
    EXPECT_EQ(fixed.Skipped, 1u);
    EXPECT_TRUE(fixed.File.Shots.at(0).Ghost == GhostChoice{});
    Shot shot{ FixedShot(1) };
    shot.Ghost.Pick = GhostPick::Best;
    EXPECT_FALSE(IsShotValid(shot));
    EXPECT_TRUE(IsShotValid(FollowShot(1, shot.Ghost)));
    EXPECT_FALSE(IsShotValid(FollowShot(1, { .Updates = { .First = 9, .Last = 8 } })));
    EXPECT_TRUE(FitGhostChoice({ .Seed = 4, .Updates = { .First = 9, .Last = 8 } }) == (GhostChoice{ .Updates = { .First = 9, .Last = 9 } }));
}

TEST(GhostChoiceFileTests, AnImportBringsWhoIsFollowedAndKeepsTheOneHereWhenItSaysNothing)
{
    DirectorFile here{ FileOf({ FollowShot(1, { .Pick = GhostPick::First }), FollowShot(2, { .Pick = GhostPick::First }) }) };
    DirectorFile source{ FileOf({ FollowShot(1), FollowShot(2, { .Pick = GhostPick::Best }) }) };
    const std::array<std::uint32_t, 2> ids{ 1, 2 };
    const std::array<std::uint32_t, 2> newIds{ 8, 9 };
    EXPECT_EQ(ImportShots(here, source, ids, newIds).Updated, 2u);
    ASSERT_EQ(here.Shots.size(), 2u);
    EXPECT_EQ(here.Shots[0].Ghost.Pick, GhostPick::First);
    EXPECT_EQ(here.Shots[1].Ghost.Pick, GhostPick::Best);
}

TEST(GhostFollowTests, WithRunsLoadedTheCameraIsBehindAGhostAndNeverBehindTheBotWithItsHandle)
{
    Rig rig{ { FollowShot(1, { .Pick = GhostPick::Best }, 100.0f) } };
    rig.Put({ { 1, 1, 1.0f }, { 2, 2, 9.0f }, { 3, 3, 5.0f } });
    rig.Store.RequestTogglePlay();

    // Until its track is read there is no picture, and the panel says why.
    EXPECT_FALSE(rig.Frame(1.0).HasShot);
    ASSERT_TRUE(rig.Ghost().has_value());
    EXPECT_EQ(rig.Ghost()->Phase, GhostPhase::Reading);
    EXPECT_EQ(rig.Ghost()->Episode, 2u);

    ExpectBehind(rig.Settle(1.0), EyeOf(2, 1.0));
    EXPECT_EQ(rig.Ghost()->Phase, GhostPhase::Playing);

    // The same one for the whole shot, at the second of the clock, also when it goes back.
    for (const double clock : { 1.5, 4.0, 2.0 }) ExpectBehind(rig.Frame(clock), EyeOf(2, clock));
    const DirectorFrame frame{ rig.Frame(2.0) };
    EXPECT_EQ(frame.Followed, GhostSubject(rig.Runs->Runs[1].Entry));
    EXPECT_EQ(frame.PovPlayer, k_NoHandle);
}

TEST(GhostFollowTests, TheTurnGoesOnWithEachShotAndARetakeRepeatsItsGhost)
{
    Rig rig{ { FollowShot(1, {}, 1.0f), FollowShot(2, {}, 1.0f) } };
    rig.Put({ { 1, 1 }, { 2, 2 }, { 3, 3 } });
    rig.Store.RequestTogglePlay();
    rig.Settle(0.0);
    EXPECT_EQ(rig.Episode(), 1u);
    rig.Settle(1.0);
    EXPECT_EQ(rig.Episode(), 2u);
    rig.Settle(2.0);
    EXPECT_EQ(rig.Episode(), 3u);
    EXPECT_EQ(rig.Store.GetStatus().ShotId, 1u);

    // The shot that plays and another one, each with the ghost it had.
    rig.Store.RequestRetake(0);
    rig.Settle(2.0);
    EXPECT_EQ(rig.Episode(), 3u);
    rig.Store.RequestRetake(2);
    rig.Settle(2.0);
    EXPECT_EQ(rig.Episode(), 2u);
    rig.Store.RequestRetake(2);
    rig.Settle(2.0);
    EXPECT_EQ(rig.Episode(), 2u);

    // Its ghost is not loaded any more: another one.
    rig.Put({ { 1, 1 }, { 3, 3 } });
    rig.Store.RequestRetake(2);
    rig.Settle(2.0);
    EXPECT_NE(rig.Episode(), 0u);
    EXPECT_NE(rig.Episode(), 2u);
}

TEST(GhostFollowTests, WithoutKnowingWhichFlagIsItsOwnTheCameraGoesToNone)
{
    Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }, 100.0f) };
    shot.FollowSubjectRole = FollowRole::EnemyFlag;
    EXPECT_TRUE(DoesShotNeedFlags(shot));

    // Known: the flag of the others.
    Rig known{ { shot } };
    known.OwnFlag = 0;
    known.Put({ { 1, 1 } });
    known.Store.RequestTogglePlay();
    const DirectorFrame seen{ known.Settle(1.0) };
    ASSERT_TRUE(seen.HasShot);
    EXPECT_NEAR(seen.Eye.X, FlagOf(1, 1).X - 3.0f, 1e-2f);
    EXPECT_FALSE(known.Ghost()->IsFlagUnknown);

    // Not known: no picture at all, and the panel says it.
    Rig unknown{ { shot } };
    unknown.OwnFlag.reset();
    unknown.Put({ { 1, 1 } });
    unknown.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 5; ++frame) EXPECT_FALSE(unknown.Settle(1.0).HasShot);
    ASSERT_TRUE(unknown.Ghost().has_value());
    EXPECT_TRUE(unknown.Ghost()->IsFlagUnknown);
    EXPECT_TRUE(DescribeGhost(*unknown.Ghost()).contains("does not say which flag"));

    // With the flag as the second thing to frame the ghost is seen alone, and it is said too. A shot of the ghost alone has nothing to say.
    shot.FollowSubjectRole = FollowRole::Agent;
    EXPECT_FALSE(DoesShotNeedFlags(shot));
    Rig alone{ { shot } };
    alone.OwnFlag.reset();
    alone.Put({ { 1, 1 } });
    alone.Store.RequestTogglePlay();
    ExpectBehind(alone.Settle(1.0), EyeOf(1, 1.0));
    EXPECT_FALSE(alone.Ghost()->IsFlagUnknown);

    shot.FollowSecond = FollowRole::OwnStand;
    Rig second{ { shot } };
    second.OwnFlag.reset();
    second.Put({ { 1, 1 } });
    second.Store.RequestTogglePlay();
    ExpectBehind(second.Settle(1.0), EyeOf(1, 1.0));
    EXPECT_TRUE(second.Ghost()->IsFlagUnknown);
}

TEST(GhostFollowTests, LoadingRunsUnderAShotGivesItAGhostAndUnloadingThemABot)
{
    Rig rig{ { FollowShot(1, {}, 100.0f), FixedShot(2) } };
    rig.Store.RequestTogglePlay();
    rig.Frame(0.0);
    ExpectBehind(rig.Frame(0.0), rig.Subjects.front().Eye);
    EXPECT_FALSE(rig.Ghost().has_value());

    rig.Put({ { 1, 1 }, { 2, 2 } });
    EXPECT_FALSE(rig.Frame(3.0).HasShot) << "the camera of the bot is over";
    ExpectBehind(rig.Settle(3.0), EyeOf(1, 3.0));

    // Another load that still has the ghost goes on with it, wherever it is now.
    rig.Put({ { 4, 4 }, { 2, 2 }, { 1, 1 } });
    ExpectBehind(rig.Settle(3.0), EyeOf(1, 3.0));
    EXPECT_EQ(rig.Store.GetStatus().ShotId, 1u);

    // One that does not, takes another.
    rig.Put({ { 4, 4 } });
    ExpectBehind(rig.Settle(3.0), EyeOf(4, 3.0));

    rig.Unload();
    rig.Frame(0.0);
    ExpectBehind(rig.Frame(0.0), rig.Subjects.front().Eye);
    EXPECT_FALSE(rig.Ghost().has_value());

    // With runs that do not fit it has nobody, although there is a bot: the next shot.
    rig.Panel.Updates = { .First = 50 };
    rig.Put({ { 1, 1 } });
    EXPECT_EQ(rig.Frame(3.0).Kind, ShotKind::Fixed);
    EXPECT_EQ(rig.Store.GetStatus().ShotId, 2u);
}

TEST(GhostFollowTests, AShotNoRunFitsIsSkippedAndSoIsAPovShotWithRunsLoaded)
{
    Rig rig{ { FollowShot(1, { .Pick = GhostPick::First }), Shot{ .Id = 2, .Kind = ShotKind::Pov, .Name = "pov" }, FollowShot(3, { .Pick = GhostPick::Best, .Updates = { .First = 2 } }) } };
    rig.Put({ { 1, 1, 9.0f }, { 2, 2, 1.0f } });
    rig.Store.RequestTogglePlay();
    rig.Settle(1.0);
    EXPECT_EQ(rig.Store.GetStatus().ShotId, 3u);
    EXPECT_EQ(rig.Episode(), 2u);

    // Without the runs the bot is back for the three of them.
    Rig live{ { Shot{ .Id = 2, .Kind = ShotKind::Pov, .Name = "pov", .End = { .Kind = ShotEndKind::Hold } }, FixedShot(3) } };
    live.Store.RequestTogglePlay();
    EXPECT_EQ(live.Frame(0.0).PovPlayer, k_Player);

    // Runs that are loaded while it plays end it.
    live.Put({ { 1, 1 } });
    EXPECT_EQ(live.Frame(0.0).Kind, ShotKind::Fixed);

    // Alone it waits, with no picture and with nobody.
    Rig alone{ { FollowShot(1, { .Pick = GhostPick::First }) } };
    alone.Put({ { 1, 1 } });
    alone.Store.RequestTogglePlay();
    EXPECT_FALSE(alone.Settle(1.0).HasShot);
    EXPECT_TRUE(alone.Store.GetStatus().IsHolding);
    EXPECT_FALSE(alone.Ghost().has_value());
}

TEST(GhostFollowTests, TheCueWaitsForTheTrackAndAnUnreadableOneDoesNotStopIt)
{
    Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }) };
    shot.Mark = ShotMark{ .StartSeconds = 2.0, .IsRealTime = false };
    Rig rig{ { shot } };
    rig.Put({ { 1, 1 } });
    rig.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 120; ++frame) rig.Frame(2.0);
    EXPECT_EQ(rig.Store.GetStatus().Cue, CuePhase::Jumping);

    rig.Read();
    rig.Frame(2.0);
    rig.Frame(2.0);
    EXPECT_EQ(rig.Store.GetStatus().Cue, CuePhase::Still);
    ExpectBehind(rig.Frame(2.0), EyeOf(1, 2.0));

    Rig broken{ { shot } };
    broken.Put({ { 1, 1 } });
    broken.Store.RequestTogglePlay();
    broken.Frame(2.0);
    const std::optional<TrackJob> job{ broken.Tracks.Take(std::stop_token{}) };
    ASSERT_TRUE(job.has_value());
    broken.Tracks.Complete(*job, { TrackResult{ .Reason = "no poses" } }, 1.0f);
    broken.Frame(2.0);
    broken.Frame(2.0);
    EXPECT_EQ(broken.Store.GetStatus().Cue, CuePhase::Still);
    EXPECT_EQ(broken.Ghost()->Phase, GhostPhase::Unreadable);
}

TEST(GhostFollowTests, OutOfItsRunTheCameraStaysAndThePanelSaysWhy)
{
    Rig rig{ { FollowShot(1, { .Pick = GhostPick::Best }, 500.0f) } };
    rig.Panel.IsRealTime = true;
    rig.Put({ { 1, 1, 0.0f, false, 20.0, 10.0 } });
    rig.Store.RequestTogglePlay();
    EXPECT_FALSE(rig.Settle(5.0).HasShot);
    EXPECT_EQ(rig.Ghost()->Phase, GhostPhase::NotStarted);

    rig.Frame(24.0);
    ExpectBehind(rig.Frame(24.0), EyeOf(1, 4.0));
    EXPECT_EQ(rig.Ghost()->Phase, GhostPhase::Playing);

    // It is over: the last picture stays.
    ExpectBehind(rig.Frame(40.0), EyeOf(1, 4.0));
    EXPECT_EQ(rig.Ghost()->Phase, GhostPhase::Ended);
}

TEST(GhostFollowTests, TheTracksOfTheNextShotsAreAskedForBeforeTheirCutAndDroppedAtTheStop)
{
    Rig rig{ { FollowShot(1, {}, 1.0f), FixedShot(2, 1.0f), FollowShot(3, { .Pick = GhostPick::Best }, 1.0f), FollowShot(4, {}, 1.0f) } };
    rig.Put({ { 1, 1 }, { 2, 2 }, { 3, 3, 9.0f } });
    const auto phase{ [&rig](std::size_t run) { return rig.Tracks.GetPhase(GhostSubject(rig.Runs->Runs[run].Entry)); } };
    rig.Frame(0.0);
    EXPECT_EQ(rig.Tracks.GetStatus(TrackUser::Director).Wanted, 0u) << "nothing plays";

    rig.Store.RequestTogglePlay();
    rig.Settle(0.0);
    EXPECT_EQ(rig.Tracks.GetStatus(TrackUser::Director).Ready, 3u);

    // The cut from the fixed shot to the best one: its track is there, only the ray of the wall is new.
    rig.Frame(1.0);
    rig.Frame(2.0);
    ExpectBehind(rig.Frame(2.0), EyeOf(3, 2.0));

    // Somebody else has one of them too: it stays when the director stops.
    const std::array keys{ GhostSubject(rig.Runs->Runs[1].Entry) };
    rig.Tracks.Want(TrackUser::Paths, keys);
    rig.Store.RequestTogglePlay();
    rig.Frame(2.0);
    EXPECT_EQ(rig.Tracks.GetStatus(TrackUser::Director).Wanted, 0u);
    EXPECT_FALSE(phase(0).has_value());
    EXPECT_EQ(phase(1), TrackPhase::Ready);
    EXPECT_FALSE(phase(2).has_value());
    EXPECT_NE(rig.Tracks.Find(keys.front()), nullptr);
}

TEST(GhostFollowTests, TwoUsersOfTheTracksDoNotTakeThemFromEachOther)
{
    const auto runs{ LibraryOf({ { 1, 1 }, { 2, 2 }, { 3, 3 } }) };
    const auto key{ [&runs](std::size_t run) { return GhostSubject(runs->Runs.at(run).Entry); } };
    TrackStore store{};
    store.SetHeads(std::make_shared<const MapHeads>());
    store.SetRuns(runs);

    // The director is served first, whoever asked before.
    store.Want(TrackUser::Paths, std::array{ key(0), key(1) });
    store.Want(TrackUser::Director, std::array{ key(2), key(1) });
    std::vector<std::size_t> order{};
    while (order.size() < 3)
    {
        const std::optional<TrackJob> job{ store.Take(std::stop_token{}) };
        order.push_back(job->Indices.at(0));
        store.Complete(*job, { TrackResult{ .Track = std::make_shared<const SubjectTrack>() } }, 1.0f);
    }
    EXPECT_EQ(order, (std::vector<std::size_t>{ 2, 1, 0 }));
    EXPECT_EQ(store.GetStatus(TrackUser::Director).Ready, 2u);
    EXPECT_EQ(store.GetStatus(TrackUser::Paths).Ready, 2u);

    // The one both have goes when the last lets go.
    const auto shared{ store.Find(key(1)) };
    store.Want(TrackUser::Director, {});
    EXPECT_EQ(store.Find(key(2)), nullptr);
    EXPECT_EQ(store.Find(key(1)), shared);
    EXPECT_EQ(store.GetStatus(TrackUser::Paths).Ready, 2u);
    store.Want(TrackUser::Paths, std::array{ key(0) });
    EXPECT_EQ(store.Find(key(1)), nullptr);

    // Another load is the end of all of them.
    store.SetRuns(LibraryOf({ { 1, 1 } }));
    EXPECT_EQ(store.GetStatus(TrackUser::Paths).Wanted, 0u);
    EXPECT_FALSE(store.GetPhase(key(0)).has_value());
}