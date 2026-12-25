#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Log.Type;
import Common.Log.System;
import Common.Math.Type;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.System;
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

    using Common::Log::Type::LogLevel;
    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using DevTools::Viewer::Roster::Type::RosterEntry;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::System::ApplyHold;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::PathStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::System::DescribeGhost;
    using DevTools::Viewer::Director::System::DirectorService;
    using DevTools::Viewer::Director::System::DoesShotNeedFlags;
    using DevTools::Viewer::Director::System::FindGhost;
    using DevTools::Viewer::Director::System::FirstBodySeconds;
    using DevTools::Viewer::Director::System::FitGhostChoice;
    using DevTools::Viewer::Director::System::FormatDirectorFile;
    using DevTools::Viewer::Director::System::GhostScopeOf;
    using DevTools::Viewer::Director::System::GhostSubject;
    using DevTools::Viewer::Director::System::ImportShots;
    using DevTools::Viewer::Director::System::IsShotValid;
    using DevTools::Viewer::Director::System::LiveSubject;
    using DevTools::Viewer::Director::System::ParseDirectorFile;
    using DevTools::Viewer::Director::System::PickGhost;
    using DevTools::Viewer::Director::System::StartOfGhost;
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
    using DevTools::Viewer::Director::Type::GhostStart;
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
        std::uint32_t MapId{ 0 };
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
                .Blocks = { { 0, match } }, .MapId = spec.MapId });
            library->Summary.Runs.push_back(TheaterRunInfo{ .Episode = spec.Episode, .Update = spec.Update, .Seconds = spec.Seconds, .StartSeconds = spec.StartSeconds, .IsComplete = true });
            library->Summary.Seconds = (std::max)(library->Summary.Seconds, spec.Seconds);
            library->Summary.RealSeconds = (std::max)(library->Summary.RealSeconds, spec.StartSeconds + spec.Seconds);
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

    // A ghost that never goes straight, so the springs of the camera always move.
    auto CurveOf(std::uint64_t episode, double seconds) -> Vec3
    {
        return Vec3{ static_cast<float>(4.0 * std::sin(1.7 * seconds)), 100.0f * static_cast<float>(episode) + static_cast<float>(3.0 * std::cos(2.3 * seconds)), 5.0f };
    }

    auto TrackOf(const RunLocation& run, std::optional<std::size_t> ownFlag, bool isCurved = false) -> SubjectTrack
    {
        SubjectTrack track{ .Key = GhostSubject(run.Entry), .TickEnd = run.Entry.TickEnd, .OwnFlag = ownFlag };
        for (std::uint32_t tick{ run.Entry.TickStart }; tick <= run.Entry.TickEnd; tick += 2)
        {
            const double seconds{ static_cast<double>(tick - run.Entry.TickStart) / 60.0 };
            const Vec3 eye{ isCurved ? CurveOf(run.Entry.Episode, seconds) : EyeOf(run.Entry.Episode, seconds) };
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
        PathStore Paths{};
        DevTools::Viewer::Animator::State::ClockStore Clocks{};
        DevTools::Viewer::Animator::State::ActorModelStore Models{};
        DirectorService Service{ Store, Tracks, Paths, Clocks, Models, Logger };
        std::shared_ptr<const TheaterLibrary> Runs{};
        std::uint64_t Load{ 0 };
        // Whether the frame has a tick of the match, which gives the roster.
        bool HasTick{ true };
        TheaterControls Panel{ .IsRealTime = false };
        std::vector<RosterEntry> Roster{ RosterEntry{ .Handle = k_Player, .Name = "bot", .BotNumber = 0, .IsAlive = true } };
        FollowSubjectList Subjects{};
        std::optional<std::size_t> OwnFlag{ 0 };
        bool IsCurved{ false };
        // Between these seconds of every run its ghost is dead.
        double DeadFrom{ 0.0 };
        double DeadSeconds{ 0.0 };
        // How far every wall is, none for an open field.
        std::optional<float> WallHit{};
        // Whether the reader of the tracks works.
        bool IsReading{ true };
        double Now{ 0.0 };
        std::uint64_t Serial{ 0 };
        std::optional<TheaterHold> Hold{};
        std::optional<WallResult> Wall{};
        bool IsLoopShown{ false };
        // The one of the clock when a shot has its own, else the one of the panel.
        std::optional<bool> RealTimeShown{};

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

        auto Frame(double clock, double dt = 1.0 / 60.0) -> DirectorFrame
        {
            Now += dt;
            const steady_clock::time_point now{ steady_clock::time_point{ std::chrono::seconds{ 1000 } } +
                std::chrono::duration_cast<steady_clock::duration>(std::chrono::duration<double>(Now)) };
            DirectorInput input{ .Now = now, .Runs = Runs, .Panel = Panel, .HasRoster = HasTick, .Roster = HasTick ? Roster : std::vector<RosterEntry>{}, .Subjects = Subjects, .Wall = Wall };
            if (Runs) input.Theater = TheaterShownClock{ .Load = Load, .Seconds = clock, .Length = RealTimeShown.value_or(Panel.IsRealTime) ? Runs->Summary.RealSeconds : Runs->Summary.Seconds,
                .IsLoop = IsLoopShown, .IsRealTime = RealTimeShown.value_or(Panel.IsRealTime), .HoldSerial = Serial };

            const DirectorFrame frame{ Service.Update(input) };
            if (frame.Hold) Serial = frame.Hold->Serial;
            Hold = frame.Hold;
            if (frame.Wall) Wall = WallResult{ .Subject = frame.Wall->Subject, .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Hit = WallHit, .Stamp = now };
            return frame;
        }

        auto TrackWithDeath(std::size_t run) const -> SubjectTrack
        {
            SubjectTrack track{ TrackOf(Runs->Runs[run], OwnFlag, IsCurved) };
            for (TrackSample& sample : track.Samples)
            {
                const double seconds{ static_cast<double>(sample.GameTick - k_FirstTick) / 60.0 };
                if (seconds >= DeadFrom && seconds < DeadSeconds) sample.Biped = k_NoHandle;
            }
            return track;
        }

        // Reads the tracks that are wanted.
        auto Read() -> void
        {
            const auto isQueued{ [this](const RunLocation& run) { return Tracks.GetPhase(GhostSubject(run.Entry)) == TrackPhase::Queued; } };
            while (IsReading && Runs && std::ranges::any_of(Runs->Runs, isQueued))
            {
                const std::optional<TrackJob> job{ Tracks.Take(std::stop_token{}) };
                std::vector<TrackResult> results{};
                for (const std::size_t run : job->Indices) results.push_back(TrackResult{ .Track = std::make_shared<const SubjectTrack>(TrackWithDeath(run)) });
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

    // The same with a clock that does what the director asks, as the theater does: it moves for a new serial, waits, loops and stops.
    struct Stage : Rig
    {
        double Clock{ 0.0 };
        std::uint64_t Moved{ 0 };
        double FrameSeconds{ 1.0 / 60.0 };

        using Rig::Rig;

        auto Step() -> DirectorFrame
        {
            TheaterControls controls{ Hold ? ApplyHold(*Hold, Panel) : Panel };
            if (Hold && Hold->Serial != Moved)
            {
                Moved = Hold->Serial;
                Clock = Hold->StartSeconds;
            }
            else if (!controls.IsPaused)
            {
                Clock += FrameSeconds * static_cast<double>(controls.Speed);
            }

            const double length{ controls.IsRealTime ? Runs->Summary.RealSeconds : Runs->Summary.Seconds };
            if (Clock > length) Clock = controls.IsLoop ? std::fmod(Clock, length) : length;
            if (Hold && Hold->StopSeconds) Clock = (std::min)(Clock, *Hold->StopSeconds);
            RealTimeShown = controls.IsRealTime;
            return this->Shown(controls);
        }

        auto Shown(const TheaterControls& controls) -> DirectorFrame
        {
            IsLoopShown = controls.IsLoop;
            Serial = Moved;
            const DirectorFrame frame{ this->Frame(Clock, FrameSeconds) };
            Serial = Moved;
            this->Read();
            return frame;
        }

        // return: The frame that met the condition, after a minute at most.
        template<typename Condition>
        auto Until(const Condition& condition) -> DirectorFrame
        {
            for (int frame{ 0 }; frame < static_cast<int>(60.0 / FrameSeconds); ++frame)
            {
                const DirectorFrame shown{ this->Step() };
                if (condition(shown)) return shown;
            }

            ADD_FAILURE() << "it never came";
            return {};
        }

        auto Shot() const -> std::uint32_t { return Store.GetStatus().ShotId; }
        auto Phase() const -> std::optional<GhostPhase> { return this->Ghost() ? std::optional<GhostPhase>{ this->Ghost()->Phase } : std::nullopt; }
    };

    auto IsShown(const DirectorFrame& frame) -> bool { return frame.HasShot; }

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

TEST(GhostPickTests, TheFastestIsTheCaptureOfTheFewestTicksAndNotTheBest)
{
    const auto runs{ LibraryOf({ { 1, 1, 9.0f, true, 0.0, 30.0 }, { 2, 2, 1.0f, false, 0.0, 5.0 }, { 3, 3, 2.0f, true, 0.0, 12.0 }, { 5, 9, 3.0f, true, 0.0, 12.0 }, { 4, 9, 3.0f, true, 0.0, 20.0 } }) };
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Fastest }), 3u) << "the shortest run did not capture, and a tie is the first of the training";
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Best }), 1u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Fastest, .Updates = { .First = 4 } }), 5u);
    EXPECT_EQ(Picked(*runs, { .Pick = GhostPick::Fastest, .Updates = { .First = 2, .Last = 2 } }), 0u);

    const DirectorFile file{ FileOf({ FollowShot(1, { .Pick = GhostPick::Fastest, .Updates = { .First = 2, .Last = 300 } }) }) };
    EXPECT_NE(FormatDirectorFile(file).find("|fastest 2-300"), std::string::npos);
    EXPECT_TRUE(ParseDirectorFile(FormatDirectorFile(file)).File.Shots.at(0).Ghost == file.Shots.at(0).Ghost);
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

    // The clock waited for the track, so the shot has the still second of a cue.
    for (int frame{ 0 }; frame < 70; ++frame) rig.Frame(1.0);

    // The same one for the whole shot, at the second of the clock, also when it goes back.
    for (const double clock : { 1.5, 4.0, 2.0 })
    {
        rig.Frame(clock);
        ExpectBehind(rig.Frame(clock), EyeOf(2, clock));
    }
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

TEST(GhostPickTests, AChosenGhostStartsWhereItsRunPlaysAndItsMarkCountsFromThere)
{
    const auto runs{ LibraryOf({ { 1, 1, 0.0f, false, 200.0, 30.0 } }) };
    Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }) };
    const auto start{ [&](double clock, bool isRealTime = true) { return StartOfGhost(*runs, 0, shot, { .Seconds = clock, .IsRealTime = isRealTime }); } };
    const auto expect{ [](const GhostStart& got, double seconds, bool isMoved)
    {
        EXPECT_DOUBLE_EQ(got.Seconds, seconds);
        EXPECT_EQ(got.IsMoved, isMoved);
    } };

    // Without a mark: where the clock is, if the run plays there and does not end at once.
    expect(start(210.0), 210.0, false);
    expect(start(200.0), 200.0, false);
    expect(start(5.0), 200.0, true);
    expect(start(229.0), 200.0, true);
    expect(start(500.0), 200.0, true);
    expect(start(5.0, false), 5.0, false);
    expect(start(40.0, false), 0.0, true);

    shot.Mark.StartSeconds = 12.0;
    expect(start(0.0), 212.0, false);
    expect(start(0.0, false), 12.0, false);
    shot.Mark.StartSeconds = 29.0;
    expect(start(0.0), 200.0, true);

    // A run shorter than the still end.
    const auto brief{ LibraryOf({ { 1, 1, 0.0f, false, 200.0, 1.0 } }) };
    shot.Mark.StartSeconds = 0.0;
    EXPECT_FALSE(StartOfGhost(*brief, 0, shot, {}).IsMoved);
}

TEST(GhostFollowTests, AShotOfAChosenGhostAlwaysStartsWithItOnScreen)
{
    const std::vector<RunSpec> specs{ { 1, 1, 1.0f, false, 0.0, 8.0 }, { 2, 2, 9.0f, false, 300.0, 9.0 }, { 3, 3, 2.0f, true, 900.0, 7.0 }, { 4, 4, 3.0f, false, 1500.0, 8.0 } };
    constexpr std::array k_Picks{ GhostPick::Best, GhostPick::First, GhostPick::Random };
    for (const bool isRealTime : { true, false })
    {
        for (const std::optional<double> mark : { std::optional<double>{}, std::optional<double>{ 0.0 }, std::optional<double>{ 3.0 }, std::optional<double>{ 700.0 } })
        {
            for (const auto& [clock, deadFrom, deadUntil] : { std::tuple{ 0.0, 0.0, 0.0 }, { 5.0, 0.0, 0.0 }, { 304.0, 0.0, 0.0 }, { 1507.9, 0.0, 0.0 }, { 0.0, 0.0, 1.0 }, { 5.0, 4.0, 5.5 },
                { 304.0, 3.0, 4.6 } })
            {
                std::vector<Shot> shots{};
                for (const GhostPick pick : k_Picks)
                {
                    Shot shot{ FollowShot(static_cast<std::uint32_t>(shots.size() + 1), { .Pick = pick, .Seed = pick == GhostPick::Random ? 5u : 0u }, 2.0f) };
                    if (mark) shot.Mark = ShotMark{ .StartSeconds = mark, .IsRealTime = isRealTime };
                    shots.push_back(shot);
                }

                Stage stage{ shots };
                stage.Panel.IsRealTime = isRealTime;
                stage.DeadFrom = deadFrom;
                stage.DeadSeconds = deadUntil;
                stage.Put(specs);
                stage.Clock = clock;
                stage.Store.RequestTogglePlay();

                // Twice around the three of them: the first picture of each one has its ghost.
                std::uint32_t last{ 0 };
                int starts{ 0 };
                int blind{ 0 };
                for (int frame{ 0 }; frame < 3000 && starts < 6; ++frame)
                {
                    const DirectorFrame shown{ stage.Step() };
                    if (!shown.HasShot) ++blind;
                    if (!shown.HasShot || stage.Shot() == last) continue;

                    // It comes in a moment, and at the start of the shot.
                    EXPECT_LE(std::exchange(blind, 0), 6) << "shot " << stage.Shot() << " clock " << clock;
                    EXPECT_LT(stage.Store.GetStatus().ElapsedSeconds, 0.06f);

                    last = stage.Shot();
                    ++starts;
                    EXPECT_EQ(stage.Phase(), GhostPhase::Playing) << "shot " << last << " clock " << clock << " real " << isRealTime << " mark " << mark.value_or(-1.0);
                    EXPECT_NEAR(shown.Eye.Y, 100.0f * static_cast<float>(stage.Episode()), 1e-2f);
                }
                EXPECT_EQ(starts, 6) << clock;
            }
        }
    }
}

TEST(GhostFollowTests, TheMarkOfAChosenGhostCountsFromItsRunAndARunThatIsTooShortIsSaid)
{
    Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }, 2.0f) };
    shot.Mark = ShotMark{ .StartSeconds = 4.0 };
    Stage stage{ { shot } };
    stage.Panel.IsRealTime = true;
    stage.Put({ { 1, 1, 1.0f }, { 2, 2, 9.0f, false, 300.0, 9.0 } });
    stage.Store.RequestRetake(1);
    ExpectBehind(stage.Until(IsShown), EyeOf(2, 4.0));
    EXPECT_DOUBLE_EQ(stage.Clock, 304.0);
    EXPECT_FALSE(stage.Ghost()->IsStartMoved);

    // The retake ends at its last second, where the camera is too.
    stage.Until([&](const DirectorFrame&) { return stage.Store.GetStatus().Cue == CuePhase::Done; });
    EXPECT_DOUBLE_EQ(stage.Clock, 306.0);
    ExpectBehind(stage.Step(), EyeOf(2, 6.0));

    // Another load with a best that is shorter than the mark.
    stage.Put({ { 7, 7, 20.0f, false, 50.0, 3.0 } });
    stage.Store.RequestRetake(1);
    stage.Until([&](const DirectorFrame& frame) { return frame.HasShot && stage.Episode() == 7; });
    EXPECT_DOUBLE_EQ(stage.Clock, 50.0);
    EXPECT_TRUE(stage.Ghost()->IsStartMoved);
    EXPECT_TRUE(DescribeGhost(*stage.Ghost()).contains("start of the run"));
}

TEST(GhostFollowTests, WhenItsRunEndsTheCameraStaysAWhileAndTheShotIsOver)
{
    // Another run goes on after it, so the clock does too.
    for (const bool isLast : { false, true })
    {
        Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 60.0f), FixedShot(2, 60.0f) } };
        stage.Put({ { 1, 1, 9.0f, false, 0.0, 6.0 }, { 2, 2, 1.0f, false, 0.0, isLast ? 6.0 : 30.0 } });
        stage.Store.RequestTogglePlay();
        stage.Until([&](const DirectorFrame&) { return stage.Phase() == GhostPhase::Ended || stage.Clock >= 6.0; });
        const double ended{ stage.Now };
        const DirectorFrame still{ stage.Step() };
        ExpectBehind(still, EyeOf(1, 6.0));

        DirectorFrame frame{ stage.Step() };
        while (stage.Shot() == 1 && stage.Now < ended + 5.0)
        {
            EXPECT_NEAR(frame.Eye.X, still.Eye.X, 1e-3f);
            frame = stage.Step();
        }
        EXPECT_EQ(stage.Shot(), 2u);
        EXPECT_NEAR(stage.Now - ended, 1.5, 0.06) << isLast;
        EXPECT_NEAR(stage.Clock, isLast ? 6.0 : 7.5, 0.1) << "at the end of the clock the loop waits for the shot";
    }

    // One that ends by Hold stays with the theater.
    Shot hold{ FollowShot(1, { .Pick = GhostPick::Best }) };
    hold.End.Kind = ShotEndKind::Hold;
    Stage stage{ { hold, FixedShot(2) } };
    stage.Put({ { 1, 1, 9.0f, false, 0.0, 6.0 }, { 2, 2, 1.0f, false, 0.0, 30.0 } });
    stage.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 1200; ++frame) stage.Step();
    EXPECT_EQ(stage.Shot(), 1u);
    EXPECT_EQ(stage.Phase(), GhostPhase::Ended);
}

TEST(GhostFollowTests, ARetakeOfARunThatEndsStopsAtTheSameSecond)
{
    for (const double other : { 30.0, 6.0 })
    {
        Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 60.0f) } };
        stage.Put({ { 1, 1, 9.0f, false, 0.0, 6.0 }, { 2, 2, 1.0f, false, 0.0, other } });
        for (int take{ 0 }; take < 2; ++take)
        {
            stage.Store.RequestRetake(1);
            stage.Step();
            stage.Until([&](const DirectorFrame&) { return stage.Store.GetStatus().Cue == CuePhase::Done; });
            EXPECT_DOUBLE_EQ(stage.Clock, (std::min)(other, 7.5));
            ExpectBehind(stage.Step(), EyeOf(1, 6.0));
        }
    }
}

TEST(GhostFollowTests, AShotInTurnAtTheEndOfTheClockGoesOnAfterTheLoop)
{
    Stage stage{ { FollowShot(1, {}, 60.0f), FollowShot(2, {}, 2.0f) } };
    stage.Put({ { 1, 1, 0.0f, false, 0.0, 6.0 }, { 2, 2, 0.0f, false, 0.0, 6.0 } });
    stage.Store.RequestTogglePlay();
    stage.Until([&](const DirectorFrame&) { return stage.Shot() == 2; });
    const DirectorFrame frame{ stage.Until([&](const DirectorFrame& shown) { return shown.HasShot && stage.Shot() == 2 && stage.Phase() == GhostPhase::Playing; }) };
    EXPECT_LT(stage.Clock, 0.2);
    EXPECT_EQ(stage.Episode(), 2u);
    ExpectBehind(frame, EyeOf(2, stage.Clock));
}

TEST(GhostFollowTests, AStartWhileItsGhostIsDeadGoesToTheFirstSecondWithABody)
{
    Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 2.0f) } };
    stage.DeadSeconds = 3.0;
    stage.Panel.IsRealTime = true;
    stage.Put({ { 1, 1, 0.0f, false, 40.0, 9.0 } });
    const SubjectTrack track{ stage.TrackWithDeath(0) };
    EXPECT_NEAR(FirstBodySeconds(track, 0.0).value_or(-1.0), 3.0, 1e-3);
    EXPECT_EQ(FirstBodySeconds(track, 5.0), 5.0);
    EXPECT_NEAR(FirstBodySeconds(track, 20.0).value_or(-1.0), 3.0, 1e-3);
    EXPECT_FALSE(FirstBodySeconds(SubjectTrack{}, 0.0).has_value());

    stage.Store.RequestTogglePlay();
    const DirectorFrame frame{ stage.Until(IsShown) };
    EXPECT_NEAR(stage.Clock, 43.0, 1e-3);
    EXPECT_EQ(stage.Phase(), GhostPhase::Playing);
    ExpectBehind(frame, EyeOf(1, 3.0));
}

TEST(GhostFollowTests, ATakeIsTheSameAtAnyFrameRate)
{
    // The camera of a take: where it is at each second of the clock.
    const auto take{ [](double frameSeconds, float speed, bool isMarked)
    {
        Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }, 6.0f) };
        shot.FollowFrameKind = FollowFrame::Motion;
        shot.FollowLagSeconds = 0.3f;
        shot.FollowFrameLagSeconds = 0.4f;
        shot.FollowSpin = 20.0f;
        if (isMarked) shot.Mark = ShotMark{ .StartSeconds = 1.0, .Speed = speed, .IsRealTime = false };
        Stage stage{ { shot } };
        stage.IsCurved = true;
        stage.FrameSeconds = frameSeconds;
        stage.Panel.Speed = speed;
        stage.Put({ { 1, 1, 9.0f, false, 0.0, 9.0 } });
        // The clock moves a frame before the retake is seen.
        stage.Clock = isMarked ? 1.0 : 1.0 - frameSeconds;
        stage.Store.RequestRetake(1);

        std::vector<std::pair<double, Vec3>> path{};
        while (stage.Store.GetStatus().Cue != CuePhase::Done && path.size() < 20'000)
        {
            const DirectorFrame frame{ stage.Step() };
            if (frame.HasShot && stage.Store.GetStatus().Cue != CuePhase::Jumping) path.emplace_back(stage.Clock, frame.Eye);
        }
        return path;
    } };

    const auto reference{ take(1.0 / 60.0, 1.0f, true) };
    ASSERT_GT(reference.size(), 350u);
    EXPECT_NEAR(reference.back().first, 7.0, 1e-9);
    for (const auto& [frameSeconds, speed, isMarked] : { std::tuple{ 1.0 / 144.0, 1.0f, true }, { 1.0 / 60.0, 1.0f, false }, { 1.0 / 37.0, 1.0f, true }, { 1.0 / 144.0, 0.25f, true },
        { 1.0 / 60.0, 4.0f, true } })
    {
        const auto path{ take(frameSeconds, speed, isMarked) };
        ASSERT_FALSE(path.empty());
        EXPECT_NEAR(path.back().first, 7.0, 1e-9);
        float worst{ 0.0f };
        for (const auto& [clock, eye] : path)
        {
            const auto after{ std::ranges::lower_bound(reference, clock - 1e-9, {}, [](const auto& point) { return point.first; }) };
            ASSERT_NE(after, reference.end());
            Vec3 expected{ after->second };
            if (after != reference.begin() && after->first - std::prev(after)->first > 1e-9)
            {
                const auto before{ std::prev(after) };
                const float part{ static_cast<float>((clock - before->first) / (after->first - before->first)) };
                expected = Vec3{ std::lerp(before->second.X, expected.X, part), std::lerp(before->second.Y, expected.Y, part), std::lerp(before->second.Z, expected.Z, part) };
            }
            worst = (std::max)(worst, std::hypot(eye.X - expected.X, eye.Y - expected.Y, eye.Z - expected.Z));
        }
        EXPECT_LT(worst, 1e-3f) << frameSeconds << " x" << speed;
    }
}

TEST(GhostFollowTests, AScrubInsideTheShotGoesToTheCameraOfThatSecond)
{
    Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }, 60.0f) };
    shot.FollowLagSeconds = 0.3f;
    Rig rig{ { shot } };
    rig.IsCurved = true;
    rig.Put({ { 1, 1, 0.0f, false, 0.0, 9.0 } });
    rig.Store.RequestTogglePlay();
    rig.Settle(0.0);
    for (int frame{ 0 }; frame < 70; ++frame) rig.Frame(0.0);
    std::map<int, Vec3> seen{};
    for (int step{ 0 }; step <= 480; ++step) seen[step] = rig.Frame(step / 60.0).Eye;

    for (const int step : { 120, 400, 60, 300 })
    {
        rig.Frame(step / 60.0);
        const Vec3 eye{ rig.Frame(step / 60.0).Eye };
        EXPECT_NEAR(eye.X, seen[step].X, 1e-3f) << step;
        EXPECT_NEAR(eye.Y, seen[step].Y, 1e-3f) << step;
    }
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

TEST(GhostFollowTests, AGhostOfAnotherMapIsNeverTakenAndNothingWaitsForIt)
{
    const auto headsOf{ [](std::uint32_t map) { return std::make_shared<const MapHeads>(MapHeads{ .MapId = map }); } };
    Shot marked{ FollowShot(1, { .Pick = GhostPick::Best }, 2.0f) };
    marked.Mark = ShotMark{ .StartSeconds = 1.0 };

    // The best one is of another map.
    Stage stage{ { marked, FixedShot(2, 2.0f) } };
    stage.Tracks.SetHeads(headsOf(5));
    stage.Put({ { 1, 1, 9.0f, false, 0.0, 10.0, 7 }, { 2, 2, 5.0f, false, 0.0, 10.0, 5 } });
    stage.Store.RequestTogglePlay();
    stage.Until(IsShown);
    EXPECT_EQ(stage.Episode(), 2u);

    // All of them are: the shot is skipped.
    stage.Put({ { 1, 1, 9.0f, false, 0.0, 10.0, 7 } });
    stage.Until([&](const DirectorFrame&) { return stage.Shot() == 2; });
    for (int frame{ 0 }; frame < 300; ++frame) EXPECT_EQ(stage.Step().Kind, ShotKind::Fixed);

    // The map changes during the cue of a ghost: it does not wait for ever.
    Stage late{ { marked, FixedShot(2, 2.0f) } };
    late.Tracks.SetHeads(headsOf(7));
    late.IsReading = false;
    late.Put({ { 1, 1, 9.0f, false, 0.0, 10.0, 7 } });
    late.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 30; ++frame) late.Step();
    EXPECT_EQ(late.Store.GetStatus().Cue, CuePhase::Jumping);
    late.Tracks.SetHeads(nullptr);
    for (int frame{ 0 }; frame < 30; ++frame) late.Step();
    EXPECT_EQ(late.Store.GetStatus().Cue, CuePhase::Jumping);
    late.Tracks.SetHeads(headsOf(5));
    late.IsReading = true;
    late.Until([&](const DirectorFrame&) { return late.Shot() == 2; });
}

TEST(GhostFollowTests, AFirstShotOfAGhostWaitsForTheMapOfTheMatch)
{
    // As after a map change: the runs are loaded and the first tick, which says the map, has not come.
    Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 2.0f), FixedShot(2, 2.0f) } };
    stage.Tracks.SetHeads(nullptr);
    stage.IsReading = false;
    stage.Put({ { 1, 1, 9.0f, false, 0.0, 10.0, 7 }, { 2, 2, 5.0f, false, 0.0, 10.0, 5 } });
    stage.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 200; ++frame) EXPECT_FALSE(stage.Step().HasShot);

    stage.Tracks.SetHeads(std::make_shared<const MapHeads>(MapHeads{ .MapId = 5 }));
    stage.IsReading = true;
    stage.Until(IsShown);
    EXPECT_EQ(stage.Shot(), 1u);
    EXPECT_EQ(stage.Episode(), 2u) << "the best one is of another map";
    EXPECT_LT(stage.Store.GetStatus().ElapsedSeconds, 0.06f);
}

TEST(GhostFollowTests, AShotWaitsForATrackThatIsSlowToRead)
{
    Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 5.0f) } };
    stage.Put({ { 1, 1, 9.0f, false, 0.0, 30.0 } });
    stage.Clock = 5.0;
    stage.IsReading = false;
    stage.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 60; ++frame) EXPECT_FALSE(stage.Step().HasShot);

    stage.IsReading = true;
    stage.Until(IsShown);
    EXPECT_LT(stage.Store.GetStatus().ElapsedSeconds, 0.06f) << "the seconds of the shot count from its first picture";
    EXPECT_NEAR(stage.Clock, 5.0, 0.1) << "the clock waited too";
}

TEST(GhostFollowTests, TheTrackOfTheNextTurnIsTheOneOfTheClockOfItsCut)
{
    Stage stage{ { FixedShot(1, 3.0f), FollowShot(2, {}, 2.0f) } };
    stage.Panel.IsRealTime = true;
    stage.Put({ { 1, 1, 0.0f, false, 0.0, 2.0 }, { 2, 2, 0.0f, false, 2.5, 20.0 } });
    stage.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 5; ++frame) stage.Step();
    EXPECT_FALSE(stage.Tracks.GetPhase(GhostSubject(stage.Runs->Runs[0].Entry)).has_value()) << "it is over by then";
    EXPECT_EQ(stage.Tracks.GetPhase(GhostSubject(stage.Runs->Runs[1].Entry)), TrackPhase::Ready);

    stage.Until([&](const DirectorFrame&) { return stage.Shot() == 2; });
    EXPECT_EQ(stage.Episode(), 2u);
}

TEST(GhostFollowTests, TheWallsCutTheCameraOfAGhostFromItsFirstPicture)
{
    Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }, 8.0f) };
    shot.FollowLagSeconds = 0.2f;
    Stage stage{ { shot } };
    stage.Put({ { 1, 1 } });
    stage.WallHit = 1.8f;
    stage.Store.RequestTogglePlay();
    const auto distance{ [&](const DirectorFrame& frame)
    {
        const Vec3 eye{ EyeOf(1, stage.Clock) };
        return std::hypot(frame.Eye.X - eye.X, frame.Eye.Y - eye.Y, frame.Eye.Z - eye.Z);
    } };
    EXPECT_LE(distance(stage.Until(IsShown)), 1.8f);
    for (int frame{ 0 }; frame < 120; ++frame) EXPECT_LE(distance(stage.Step()), 1.8f + 0.05f);

    // The wall is gone: it goes out with the spring, not in a jump.
    stage.WallHit.reset();
    float last{ distance(stage.Step()) };
    for (int frame{ 0 }; frame < 120; ++frame)
    {
        const float now{ distance(stage.Step()) };
        EXPECT_LT(now - last, 0.2f);
        last = now;
    }
    EXPECT_GT(last, 2.8f);
}

TEST(GhostFollowTests, ThePauseOfTheUserAtTheEndOfTheClockKeepsTheShot)
{
    Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 60.0f), FixedShot(2) } };
    stage.Put({ { 1, 1, 9.0f, false, 0.0, 6.0 } });
    stage.Store.RequestTogglePlay();
    stage.Until([&](const DirectorFrame&) { return stage.Clock >= 6.0; });
    stage.Panel.IsPaused = true;
    for (int frame{ 0 }; frame < 300; ++frame) stage.Step();
    EXPECT_EQ(stage.Shot(), 1u);
    stage.Panel.IsPaused = false;
    stage.Until([&](const DirectorFrame&) { return stage.Shot() == 2; });
}

TEST(GhostFollowTests, AScrubBeforeItsRunGoesBackToIt)
{
    Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 60.0f) } };
    stage.Panel.IsRealTime = true;
    stage.Put({ { 1, 1, 9.0f, false, 100.0, 50.0 }, { 2, 2, 1.0f, false, 0.0, 10.0 } });
    stage.Tracks.Want(TrackUser::Paths, std::array{ GhostSubject(stage.Runs->Runs[0].Entry) });
    stage.Read();
    stage.Clock = 110.0;
    stage.Store.RequestTogglePlay();
    stage.Until(IsShown);
    EXPECT_EQ(stage.Store.GetStatus().Cue, CuePhase::None) << "it was already on screen";
    stage.Clock = 20.0;
    stage.Step();
    stage.Until([&](const DirectorFrame&) { return stage.Store.GetStatus().Cue == CuePhase::Running; });
    EXPECT_NEAR(stage.Clock, 100.0, 0.1);
    EXPECT_EQ(stage.Phase(), GhostPhase::Playing);
}

TEST(GhostChoiceFileTests, AnImportNeverReadsASecondOfTheClockAsOneOfARun)
{
    const auto shotOf{ [](GhostPick pick, std::optional<double> start)
    {
        Shot shot{ FollowShot(1, { .Pick = pick }) };
        if (start) shot.Mark = ShotMark{ .StartSeconds = start, .Speed = 0.5f };
        return shot;
    } };
    const auto import{ [](const Shot& own, const Shot& source)
    {
        DirectorFile here{ FileOf({ own }) };
        EXPECT_EQ(ImportShots(here, FileOf({ source }), std::array{ 1u }, std::array{ 8u }).Updated, 1u);
        return here.Shots.at(0);
    } };

    Shot got{ import(shotOf(GhostPick::Best, 3.0), shotOf(GhostPick::Turn, 40.0)) };
    EXPECT_TRUE(got.Ghost.Pick == GhostPick::Best && got.Mark.StartSeconds == 0.0);
    got = import(shotOf(GhostPick::Turn, 700.0), shotOf(GhostPick::Best, std::nullopt));
    EXPECT_TRUE(got.Ghost.Pick == GhostPick::Best && got.Mark.StartSeconds == 0.0 && got.Mark.Speed == 0.5f);

    // The same kind on both sides keeps the second.
    got = import(shotOf(GhostPick::Best, 3.0), shotOf(GhostPick::First, std::nullopt));
    EXPECT_TRUE(got.Ghost.Pick == GhostPick::First && got.Mark.StartSeconds == 3.0);
    got = import(shotOf(GhostPick::Turn, 3.0), shotOf(GhostPick::Turn, 40.0));
    EXPECT_TRUE(got.Mark.StartSeconds == 40.0);
}

// What the longest scrub back costs, which is on the render thread: a minute of the camera worked out again. By hand, as the benches of the tracks.
TEST(DISABLED_GhostFollowBench, Scrub)
{
    Shot shot{ FollowShot(1, { .Pick = GhostPick::Best }, 100.0f) };
    shot.FollowFrameKind = FollowFrame::Motion;
    shot.FollowLagSeconds = 0.3f;
    Rig rig{ { shot } };
    rig.IsCurved = true;
    rig.Put({ { 1, 1, 0.0f, false, 0.0, 70.0 } });
    rig.Store.RequestTogglePlay();
    rig.Settle(0.0);
    for (int frame{ 0 }; frame < 70; ++frame) rig.Frame(0.0);
    rig.Frame(59.9);

    std::vector<double> millis{};
    for (int pass{ 0 }; pass < 200; ++pass)
    {
        const auto start{ steady_clock::now() };
        rig.Frame(pass % 2 == 0 ? 58.0 : 59.0);
        if (pass % 2 == 0) millis.push_back(std::chrono::duration<double, std::milli>(steady_clock::now() - start).count());
    }
    std::ranges::sort(millis);
    std::cout << std::format("scrub back to 58 s: median {:.3f} ms, max {:.3f} ms\n", millis[millis.size() / 2], millis.back());
    EXPECT_LT(millis[millis.size() / 2], 20.0);
}

namespace
{
    // Plays and checks that from the first picture on there is always a pose for the camera, the last one while a shot has none.
    // return: The frames that had no pose of their own.
    template<typename Step>
    auto CountKept(int frames, const Step& step, std::set<std::uint32_t>& shots, const DirectorStore& store) -> int
    {
        std::optional<DirectorFrame> last{};
        int kept{ 0 };
        for (int frame{ 0 }; frame < frames; ++frame)
        {
            const DirectorFrame shown{ step() };
            EXPECT_TRUE(!last || shown.HasShot != shown.IsKept) << frame;
            if (shown.HasShot) shots.insert(store.GetStatus().ShotId);
            if (!shown.HasShot && last)
            {
                ++kept;
                EXPECT_TRUE(shown.Eye.X == last->Eye.X && shown.Eye.Y == last->Eye.Y && shown.Eye.Z == last->Eye.Z && shown.Yaw == last->Yaw && shown.Pitch == last->Pitch) << frame;
            }
            if (!shown.HasShot && !last)
            {
                EXPECT_FALSE(shown.IsKept) << "the first shot moves nothing before its picture";
            }
            if (shown.HasShot) last = shown;
        }
        return kept;
    }
}

TEST(DirectorCutTests, TheCameraStaysBetweenTheShotsOfAGhost)
{
    // The reader is slow, so every cut waits.
    Stage stage{ { FollowShot(1, {}, 1.0f), FollowShot(2, {}, 1.0f), FixedShot(3, 1.0f), FollowShot(4, { .Pick = GhostPick::Best }, 1.0f), FollowShot(5, { .Pick = GhostPick::Fastest }, 1.0f) } };
    stage.Put({ { 1, 1, 9.0f, false, 0.0, 30.0 }, { 2, 2, 1.0f, true, 0.0, 30.0 }, { 3, 3, 1.0f, false, 0.0, 30.0 }, { 4, 4, 1.0f, false, 0.0, 30.0 } });
    stage.Store.RequestTogglePlay();
    int frames{ 0 };
    std::set<std::uint32_t> shots{};
    const int kept{ CountKept(1500, [&]() { stage.IsReading = ++frames % 20 == 0; return stage.Step(); }, shots, stage.Store) };
    EXPECT_EQ(shots.size(), 5u);
    EXPECT_GT(kept, 10);

    // Stopped, it gives the camera back, and the first shot of the next time keeps nothing.
    stage.Store.RequestTogglePlay();
    DirectorFrame shown{ stage.Step() };
    EXPECT_FALSE(shown.IsPlaying || shown.IsKept);
    stage.Tracks.Want(TrackUser::Director, {});
    stage.IsReading = false;
    stage.Store.RequestTogglePlay();
    shown = stage.Step();
    EXPECT_TRUE(shown.IsPlaying && !shown.HasShot && !shown.IsKept);
}

TEST(DirectorCutTests, TheCameraStaysBetweenTheShotsOfALiveBot)
{
    Rig rig{ { FollowShot(1, {}, 1.0f), FollowShot(2, {}, 1.0f), FixedShot(3, 1.0f), FollowShot(4, {}, 1.0f) } };
    rig.Store.RequestTogglePlay();
    int frames{ 0 };
    std::set<std::uint32_t> shots{};
    // The rays are answered once in ten frames, as with a slow tick.
    const int kept{ CountKept(900, [&]()
    {
        if (++frames % 10 != 0) rig.Wall.reset();
        return rig.Frame(0.0);
    }, shots, rig.Store) };
    EXPECT_EQ(shots.size(), 4u);
    EXPECT_GT(kept, 10);
}

TEST(DirectorCutTests, AfterAPovShotTheGameGoesOnShowingItsBotUntilTheNextPicture)
{
    Shot pov{ FixedShot(1, 1.0f) };
    pov.Kind = ShotKind::Pov;
    Rig rig{ { pov, FollowShot(2, {}, 1.0f) } };
    rig.Store.RequestTogglePlay();
    int waits{ 0 };
    std::set<std::uint32_t> shots{};
    for (int frame{ 0 }; frame < 400; ++frame)
    {
        if (frame % 10 != 0) rig.Wall.reset();
        const DirectorFrame shown{ rig.Frame(0.0) };
        if (shown.HasShot) shots.insert(rig.Store.GetStatus().ShotId);
        if (shown.HasShot && shown.Kind == ShotKind::Follow)
        {
            EXPECT_EQ(rig.Store.GetPovPlayer(), k_NoHandle);
        }
        if (shown.HasShot || shown.IsKept) continue;

        ++waits;
        EXPECT_EQ(shown.PovPlayer, k_Player) << frame;
        EXPECT_EQ(rig.Store.GetPovPlayer(), k_Player) << frame;
    }
    EXPECT_EQ(shots.size(), 2u);
    EXPECT_GT(waits, 2);
}

namespace
{
    // A POV shot of a second and a Follow one whose rays are not answered, so it has no picture, in this order or the other.
    struct PovCut : Rig
    {
        explicit PovCut(bool isFollowFirst = false) : Rig{ Shots(isFollowFirst) }
        {
            Store.RequestTogglePlay();
        }

        static auto Shots(bool isFollowFirst) -> std::vector<Shot>
        {
            Shot pov{ FixedShot(1, 1.0f) };
            pov.Kind = ShotKind::Pov;
            const Shot follow{ FollowShot(2, {}, 1.0f) };
            return isFollowFirst ? std::vector<Shot>{ follow, pov } : std::vector<Shot>{ pov, follow };
        }

        // return: The last of these frames.
        auto Play(int frames) -> DirectorFrame
        {
            DirectorFrame shown{};
            for (int frame{ 0 }; frame < frames; ++frame)
            {
                Wall.reset();
                shown = this->Frame(0.0);
            }
            return shown;
        }

        // Whether nothing has a picture and the game is asked to show this player.
        auto IsWaitingOn(const DirectorFrame& shown, std::uint32_t player) const -> bool
        {
            return shown.IsPlaying && !shown.HasShot && !shown.IsKept && shown.PovPlayer == player && Store.GetPovPlayer() == player;
        }
    };
}

TEST(DirectorCutTests, ABotThatDiesInItsPovShotStaysUntilThereIsSomebodyToFollow)
{
    PovCut cut{ true };
    EXPECT_EQ(cut.Play(90).PovPlayer, k_Player);
    cut.Roster.front().IsAlive = false;

    // The shot ends with nobody alive, so the director waits, and the bot comes back: the view never goes to another place.
    int waits{ 0 };
    int follows{ 0 };
    for (int frame{ 0 }; frame < 240; ++frame)
    {
        if (frame == 150) cut.Roster.front().IsAlive = true;
        const DirectorFrame shown{ cut.Play(1) };
        if (shown.HasShot && shown.Kind == ShotKind::Pov) continue;

        ++waits;
        if (shown.Wall) ++follows;
        EXPECT_TRUE(cut.IsWaitingOn(shown, k_Player)) << frame;
    }
    EXPECT_GT(waits, 150);
    EXPECT_GT(follows, 10) << "the Follow shot that waits for its picture once the bot is back";
}

TEST(DirectorCutTests, TheBotOfAPovShotIsKeptWithoutATickAndNotOnceItLeft)
{
    PovCut cut{};
    EXPECT_TRUE(cut.IsWaitingOn(cut.Play(70), k_Player));

    cut.HasTick = false;
    EXPECT_TRUE(cut.IsWaitingOn(cut.Play(1), k_Player));

    cut.HasTick = true;
    cut.Roster.front().Handle = k_Player + 1;
    cut.Roster.front().IsAlive = false;
    EXPECT_TRUE(cut.IsWaitingOn(cut.Play(1), k_NoHandle));
}

TEST(DirectorCutTests, AnotherMatchKeepsNothingOfTheOneBefore)
{
    PovCut cut{};
    EXPECT_TRUE(cut.IsWaitingOn(cut.Play(70), k_Player));

    cut.Store.SetMatchId(2);
    EXPECT_TRUE(cut.IsWaitingOn(cut.Play(1), k_NoHandle));
}

TEST(DirectorCutTests, RunsLoadedInAPovShotTakeItsBotAway)
{
    PovCut cut{};
    EXPECT_EQ(cut.Play(30).PovPlayer, k_Player);

    // The track of the ghost is not read, so the Follow shot waits, and the bot is hidden behind the ghosts.
    cut.IsReading = false;
    cut.Put({ { 1, 1, 1.0f, false, 0.0, 30.0 } });
    EXPECT_TRUE(cut.IsWaitingOn(cut.Play(2), k_NoHandle));
    EXPECT_EQ(cut.Store.GetStatus().IsHolding, true);
}

TEST(DirectorCutTests, AStartThatWaitsLongSaysOnceWhatItWaitsFor)
{
    Stage stage{ { FollowShot(1, { .Pick = GhostPick::Best }, 1.0f) } };
    stage.Put({ { 1, 1, 1.0f, false, 0.0, 30.0 } });
    stage.IsReading = false;
    stage.Store.RequestTogglePlay();
    for (int frame{ 0 }; frame < 170; ++frame) stage.Step();
    EXPECT_EQ(stage.Sink.CountOf(LogLevel::Warning), 0u);

    for (int frame{ 0 }; frame < 600; ++frame) stage.Step();
    ASSERT_EQ(stage.Sink.CountOf(LogLevel::Warning), 1u);
    const auto warning{ std::ranges::find(stage.Sink.m_Messages, LogLevel::Warning, &Common::Log::Type::LogMessage::Level) };
    EXPECT_NE(warning->Message.find("the run of its ghost"), std::string::npos) << warning->Message;
}