#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import Engine.Render.DrawCapture.Type;
import Perception.Details.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import std;

// The theater of the Viewer (P6, Diseno/27): what a request filters, the clock kept inside the runs, the ghosts and the counts of a frame, the .gpose files of a
// folder, the reasons a load gives nothing and the store of the panel, built from their own sources.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::FlagState;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::System::ChooseGhostTeam;
    using DevTools::Viewer::Theater::System::ChooseMapVariant;
    using DevTools::Viewer::Theater::System::ChooseNearestFlag;
    using DevTools::Viewer::Theater::System::ChooseRunsMapVariant;
    using DevTools::Viewer::Theater::System::BoundGhostObject;
    using DevTools::Viewer::Theater::System::CleanPath;
    using DevTools::Viewer::Theater::System::CopiesForGhosts;
    using DevTools::Viewer::Theater::System::CopyOffsets;
    using DevTools::Viewer::Theater::System::CountPlayback;
    using DevTools::Viewer::Theater::System::FillGhostFrame;
    using DevTools::Viewer::Theater::System::IsGameTicking;
    using DevTools::Viewer::Theater::System::ListPoseFiles;
    using DevTools::Viewer::Theater::System::LoadLibrary;
    using DevTools::Viewer::Theater::System::MeasurementAt;
    using DevTools::Viewer::Theater::System::ParseGhostCounts;
    using DevTools::Viewer::Theater::System::PlaybackLength;
    using DevTools::Viewer::Theater::System::ReadRunsMapVariant;
    using DevTools::Viewer::Theater::System::RepeatGhosts;
    using DevTools::Viewer::Theater::System::RunSecondsAt;
    using DevTools::Viewer::Theater::System::ShouldDropGameVariant;
    using DevTools::Viewer::Theater::System::StartRuns;
    using DevTools::Viewer::Theater::System::ToGhostFrame;
    using DevTools::Viewer::Theater::System::ToRunFilter;
    using DevTools::Viewer::Theater::System::WrapClock;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::MeasurementPoint;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::TheaterSummary;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_TickGapSeconds;

    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::k_GhostBoundPad;
    using Engine::Render::DrawCapture::Type::k_GhostSmallBoundNodes;
    using Engine::Render::DrawCapture::Type::k_GhostSmallBoundPad;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using Perception::Details::Type::ObjectiveDetail;
    using Perception::Details::Type::ObjectiveDetails;
    using Perception::Details::Type::StandDetail;

    // return: A block of a match that says this map variant name.
    auto Block(std::uint32_t matchId, std::string_view name) -> PoseBlockInfo
    {
        PoseBlockInfo block{ .MatchId = matchId };
        std::ranges::copy(name.substr(0, block.MapVariantName.size()), block.MapVariantName.begin());
        return block;
    }

    auto Pose(RunPhase phase, std::vector<std::uint32_t> tags) -> RunPose
    {
        RunPose pose{ .Phase = phase };
        for (const std::uint32_t tag : tags) pose.Objects.push_back(PoseObject{ .DefinitionIndex = tag, .Nodes = std::vector<BoneMatrix>(2) });
        return pose;
    }

    // Expects the two frames to hold the same ghosts, every field and every byte of every node.
    auto ExpectSameGhosts(const GhostFrame& made, const GhostFrame& expected) -> void
    {
        ASSERT_EQ(made.Ghosts.size(), expected.Ghosts.size());
        for (std::size_t ghost{ 0 }; ghost < made.Ghosts.size(); ++ghost)
        {
            const GhostPose& left{ made.Ghosts[ghost] };
            const GhostPose& right{ expected.Ghosts[ghost] };
            EXPECT_EQ(left.Team, right.Team);
            ASSERT_EQ(left.Objects.size(), right.Objects.size());
            for (std::size_t object{ 0 }; object < left.Objects.size(); ++object)
            {
                const GhostObject& a{ left.Objects[object] };
                const GhostObject& b{ right.Objects[object] };
                EXPECT_EQ(a.DefinitionTag, b.DefinitionTag);
                EXPECT_EQ(a.Team, b.Team);
                EXPECT_EQ(a.IsBiped, b.IsBiped);
                EXPECT_EQ(a.Part, b.Part);
                EXPECT_FLOAT_EQ(a.Center.X, b.Center.X);
                EXPECT_FLOAT_EQ(a.Center.Y, b.Center.Y);
                EXPECT_FLOAT_EQ(a.Center.Z, b.Center.Z);
                EXPECT_FLOAT_EQ(a.Radius, b.Radius);
                ASSERT_EQ(a.Nodes.size(), b.Nodes.size());
                EXPECT_EQ(std::memcmp(a.Nodes.data(), b.Nodes.data(), a.Nodes.size() * sizeof(BoneMatrix)), 0);
            }
        }
    }

    // A folder of its own under the temporary folder, removed at the end of the test.
    struct TemporaryFolder
    {
        std::filesystem::path Path{};

        explicit TemporaryFolder(std::string_view name)
            : Path{ std::filesystem::temp_directory_path() / std::format("ArtemisTheater_{}_{}", name, std::chrono::steady_clock::now().time_since_epoch().count()) }
        {
            std::filesystem::create_directories(this->Path);
        }

        ~TemporaryFolder()
        {
            std::error_code error{};
            std::filesystem::remove_all(this->Path, error);
        }

        auto Touch(std::string_view name, std::string_view text = {}) const -> std::filesystem::path
        {
            const std::filesystem::path file{ this->Path / name };
            std::ofstream{ file, std::ios::binary } << text;
            return file;
        }
    };
}

TEST(TheaterLibraryTests, TheRequestBecomesTheFilterOfTheRuns)
{
    const RunFilter all{ ToRunFilter(TheaterLoadRequest{}) };
    EXPECT_EQ(all.Outcome, RunOutcome::Any);
    EXPECT_EQ(all.Best, 8u);
    EXPECT_FALSE(all.FirstUpdate.has_value());
    EXPECT_FALSE(all.LastUpdate.has_value());
    EXPECT_TRUE(all.MapVariantName.empty());
    EXPECT_FALSE(all.IsUnknownKept);
    EXPECT_TRUE(ToRunFilter(TheaterLoadRequest{ .IsMapVariantFromGame = true }).IsUnknownKept);

    const RunFilter some{ ToRunFilter(TheaterLoadRequest{ .Outcome = RunOutcome::Captured, .Best = 3, .FirstUpdate = 10, .LastUpdate = 0, .MapVariantName = "Bloodline CTF" }) };
    EXPECT_EQ(some.Outcome, RunOutcome::Captured);
    EXPECT_EQ(some.Best, 3u);
    EXPECT_EQ(some.FirstUpdate, std::optional<std::uint64_t>{ 10 });
    EXPECT_FALSE(some.LastUpdate.has_value());
    EXPECT_EQ(some.MapVariantName, "Bloodline CTF");
}

TEST(TheaterLibraryTests, TheClockStaysInsideTheRuns)
{
    EXPECT_DOUBLE_EQ(WrapClock(TheaterClock{ .Seconds = 12.0 }, 10.0, true).Seconds, 0.0);
    EXPECT_DOUBLE_EQ(WrapClock(TheaterClock{ .Seconds = 12.0 }, 10.0, false).Seconds, 10.0);
    EXPECT_DOUBLE_EQ(WrapClock(TheaterClock{ .Seconds = -1.0 }, 10.0, true).Seconds, 10.0);
    EXPECT_DOUBLE_EQ(WrapClock(TheaterClock{ .Seconds = -1.0 }, 10.0, false).Seconds, 0.0);
    EXPECT_DOUBLE_EQ(WrapClock(TheaterClock{ .Seconds = 4.0 }, 10.0, false).Seconds, 4.0);
    EXPECT_DOUBLE_EQ(WrapClock(TheaterClock{ .Seconds = 4.0 }, 0.0, true).Seconds, 0.0);

    // The speed and the pause go through.
    const TheaterClock wrapped{ WrapClock(TheaterClock{ .Seconds = 11.0, .Speed = 2.0, .IsPaused = true }, 10.0, true) };
    EXPECT_DOUBLE_EQ(wrapped.Speed, 2.0);
    EXPECT_TRUE(wrapped.IsPaused);
}

TEST(TheaterLibraryTests, OnlyTheRunsThatPlayBecomeGhosts)
{
    const std::vector<RunPose> poses{ Pose(RunPhase::Playing, { 0xE1000010, 0xE1000020 }), Pose(RunPhase::Missing, {}), Pose(RunPhase::Playing, {}),
        Pose(RunPhase::Ended, {}), Pose(RunPhase::Playing, { 0xE1000010 }) };

    const GhostFrame frame{ ToGhostFrame(poses) };
    ASSERT_EQ(frame.Ghosts.size(), 2u);
    ASSERT_EQ(frame.Ghosts[0].Objects.size(), 2u);
    EXPECT_EQ(frame.Ghosts[0].Objects[1].DefinitionTag, 0xE1000020u);
    EXPECT_EQ(frame.Ghosts[0].Objects[1].Nodes.size(), 2u);
    EXPECT_EQ(frame.Ghosts[1].Objects[0].DefinitionTag, 0xE1000010u);

    const auto playback{ CountPlayback(poses) };
    EXPECT_EQ(playback.Playing, 3u);
    EXPECT_EQ(playback.Missing, 1u);
    EXPECT_EQ(playback.Ended, 1u);
    EXPECT_EQ(playback.Objects, 3u);
}

TEST(TheaterLibraryTests, AGhostTakesTheTeamOfItsBiped)
{
    // The weapon comes first in the run, but the team is the one of the biped.
    const std::vector<PoseObject> objects{ PoseObject{ .Role = PoseRole::Child, .Team = 3 }, PoseObject{ .Role = PoseRole::Biped, .Team = 1 } };
    EXPECT_EQ(ChooseGhostTeam(objects), 1u);

    // Without a biped the first object says it, and without objects the team is not known.
    const std::vector<PoseObject> flag{ PoseObject{ .Role = PoseRole::World, .Team = 0 } };
    EXPECT_EQ(ChooseGhostTeam(flag), 0u);
    EXPECT_EQ(ChooseGhostTeam(std::span<const PoseObject>{}), k_NoTeam);

    RunPose blue{ Pose(RunPhase::Playing, { 0xE1000010 }) };
    blue.Objects[0].Role = PoseRole::Biped;
    blue.Objects[0].Team = 1;
    const GhostFrame frame{ ToGhostFrame(std::vector<RunPose>{ blue }) };
    ASSERT_EQ(frame.Ghosts.size(), 1u);
    EXPECT_EQ(frame.Ghosts[0].Team, 1u);
}

TEST(TheaterLibraryTests, EachGhostObjectKeepsItsOwnTeam)
{
    // A red biped that carries a blue flag: the ghost is red, its flag stays blue.
    RunPose carrier{ Pose(RunPhase::Playing, { 0xE1000010, 0xE1000030 }) };
    carrier.Objects[0].Role = PoseRole::Biped;
    carrier.Objects[0].Team = 0;
    carrier.Objects[1].Role = PoseRole::World;
    carrier.Objects[1].Team = 1;
    const GhostFrame frame{ ToGhostFrame(std::vector<RunPose>{ carrier }) };
    ASSERT_EQ(frame.Ghosts.size(), 1u);
    ASSERT_EQ(frame.Ghosts[0].Objects.size(), 2u);
    EXPECT_EQ(frame.Ghosts[0].Team, 0u);
    EXPECT_EQ(frame.Ghosts[0].Objects[0].Team, 0u);
    EXPECT_EQ(frame.Ghosts[0].Objects[1].Team, 1u);

    // Only the biped is marked as one: the bot of a launch waits for its template (D436).
    EXPECT_TRUE(frame.Ghosts[0].Objects[0].IsBiped);
    EXPECT_FALSE(frame.Ghosts[0].Objects[1].IsBiped);
}

TEST(TheaterLibraryTests, AGhostObjectCarriesThePartItIsDroppedBy)
{
    RunPose run{ Pose(RunPhase::Playing, { 0xE1000010, 0xE1000011, 0xE1000012, 0xE1000013, 0xE1000014, 0xE1000015, 0xE1000016 }) };
    const std::array<PoseRole, 7> roles{ PoseRole::Biped, PoseRole::Parent, PoseRole::World, PoseRole::Child, PoseRole::Child, PoseRole::Child,
        PoseRole::Child };
    const std::array<PosePart, 7> parts{ PosePart::Unknown, PosePart::Unknown, PosePart::Unknown, PosePart::ArmorAbility, PosePart::UnequippedWeapon,
        PosePart::OtherChild, PosePart::Unknown };
    for (std::size_t index{ 0 }; index < roles.size(); ++index)
    {
        run.Objects[index].Role = roles[index];
        run.Objects[index].Part = parts[index];
    }
    // A biped, a ride or a flag has no part even when the file says one.
    run.Objects[0].Part = PosePart::EquippedWeapon;
    run.Objects[2].Part = PosePart::OtherChild;

    const GhostFrame frame{ ToGhostFrame(std::vector<RunPose>{ run }) };
    ASSERT_EQ(frame.Ghosts.size(), 1u);
    const auto& objects{ frame.Ghosts[0].Objects };
    ASSERT_EQ(objects.size(), 7u);
    EXPECT_EQ(objects[0].Part, PosePart::Unknown);
    EXPECT_EQ(objects[1].Part, PosePart::Unknown);
    EXPECT_EQ(objects[2].Part, PosePart::Unknown);
    EXPECT_EQ(objects[3].Part, PosePart::ArmorAbility);
    EXPECT_EQ(objects[4].Part, PosePart::UnequippedWeapon);
    EXPECT_EQ(objects[5].Part, PosePart::OtherChild);
    // A child of a file before version 3 has no part: it is treated as the weapon in hand, the one that goes last.
    EXPECT_EQ(objects[6].Part, PosePart::EquippedWeapon);
}

TEST(TheaterLibraryTests, TheFlagToCaptureIsTheOneOnItsStandNearestTheCamera)
{
    ObjectiveDetails objectives{};
    objectives.Stands[0x200] = StandDetail{ .Handle = 0x200, .WorldOrigin = Vec3{ 0.0f, 0.0f, 0.0f } };
    objectives.Stands[0x201] = StandDetail{ .Handle = 0x201, .WorldOrigin = Vec3{ 100.0f, 0.0f, 0.0f } };
    objectives.Flags[0x100] = ObjectiveDetail{ .Handle = 0x100, .State = FlagState::Home, .HomeStand = 0x200 };
    objectives.Flags[0x101] = ObjectiveDetail{ .Handle = 0x101, .State = FlagState::Home, .HomeStand = 0x201 };

    EXPECT_EQ(ChooseNearestFlag(objectives, Vec3{ 90.0f, 0.0f, 0.0f }), 0x101u);
    EXPECT_EQ(ChooseNearestFlag(objectives, Vec3{ 10.0f, 0.0f, 0.0f }), 0x100u);

    // Without a camera both are as far, and the lowest handle wins so the choice does not change between frames.
    EXPECT_EQ(ChooseNearestFlag(objectives, std::nullopt), 0x100u);

    // A carried flag is left out, and a dropped one serves only when none is home.
    objectives.Flags[0x101].State = FlagState::Carried;
    objectives.Flags[0x101].CarrierBiped = 0x300;
    EXPECT_EQ(ChooseNearestFlag(objectives, Vec3{ 90.0f, 0.0f, 0.0f }), 0x100u);
    objectives.Flags[0x100].State = FlagState::Dropped;
    EXPECT_EQ(ChooseNearestFlag(objectives, Vec3{ 90.0f, 0.0f, 0.0f }), 0x100u);
    objectives.Flags[0x100].State = FlagState::Carried;
    EXPECT_EQ(ChooseNearestFlag(objectives, std::nullopt), k_NoHandle);
    EXPECT_EQ(ChooseNearestFlag(ObjectiveDetails{}, std::nullopt), k_NoHandle);
}

TEST(TheaterLibraryTests, APastedPathLosesItsQuotesAndSpaces)
{
    EXPECT_EQ(CleanPath("\"C:\\runs\\grab2_b6\\grab2_b6.gidx\""), "C:\\runs\\grab2_b6\\grab2_b6.gidx");
    EXPECT_EQ(CleanPath("  C:\\Poses  "), "C:\\Poses");
    EXPECT_EQ(CleanPath(" \"C:\\Poses\" "), "C:\\Poses");
    EXPECT_EQ(CleanPath("\""), "\"");
    EXPECT_EQ(CleanPath("\"\""), "");
    EXPECT_EQ(CleanPath(""), "");
}

TEST(TheaterLibraryTests, TheFolderGivesItsPoseFilesByName)
{
    const TemporaryFolder folder{ "List" };
    folder.Touch("b.gpose");
    folder.Touch("a.gpose");
    folder.Touch("notes.txt");
    std::filesystem::create_directories(folder.Path / "old.gpose");

    const std::vector<std::filesystem::path> files{ ListPoseFiles(folder.Path) };
    ASSERT_EQ(files.size(), 2u);
    EXPECT_EQ(files[0].filename(), "a.gpose");
    EXPECT_EQ(files[1].filename(), "b.gpose");

    EXPECT_TRUE(ListPoseFiles(folder.Path / "missing").empty());
}

TEST(TheaterLibraryTests, ALoadSaysWhyItGaveNothing)
{
    const TemporaryFolder folder{ "Load" };
    folder.Touch("run.gpose");

    // A path pasted with its quotes is read without them, and the files of the folder are counted even when the index fails.
    const std::string missing{ (folder.Path / "none.gidx").string() };
    const TheaterLibrary noIndex{ LoadLibrary(TheaterLoadRequest{ .IndexPath = std::format("\"{}\"", missing) }, folder.Path) };
    EXPECT_FALSE(noIndex.Reason.empty());
    EXPECT_TRUE(noIndex.Recordings.empty());
    EXPECT_EQ(noIndex.Summary.IndexPath, missing);
    EXPECT_EQ(noIndex.Summary.PosesFolder, folder.Path.string());
    EXPECT_EQ(noIndex.Summary.PoseFiles, 1u);

    const std::filesystem::path index{ folder.Touch("broken.gidx", "this is not an index\n") };
    const TheaterLibrary broken{ LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .PosesFolder = (folder.Path / "poses").string() }, folder.Path) };
    EXPECT_FALSE(broken.Reason.empty());
    EXPECT_TRUE(broken.Recordings.empty());
    EXPECT_EQ(broken.Summary.PosesFolder, (folder.Path / "poses").string());
}

TEST(TheaterLibraryTests, TheStoreHandsEachRequestOnce)
{
    TheaterStore store{};
    EXPECT_FALSE(store.TakeLoadRequest().has_value());

    store.RequestLoad(TheaterLoadRequest{ .IndexPath = "run.gidx", .Best = 4 });
    const std::optional<TheaterLoadRequest> request{ store.TakeLoadRequest() };
    ASSERT_TRUE(request.has_value());
    EXPECT_EQ(request->IndexPath, "run.gidx");
    EXPECT_EQ(request->Best, 4u);
    EXPECT_FALSE(store.TakeLoadRequest().has_value());

    store.RequestSeek(3.5);
    EXPECT_EQ(store.TakeSeekRequest(), std::optional<double>{ 3.5 });
    EXPECT_FALSE(store.TakeSeekRequest().has_value());

    store.RequestUnload();
    EXPECT_TRUE(store.TakeUnloadRequest());
    EXPECT_FALSE(store.TakeUnloadRequest());

    store.SetControls(TheaterControls{ .IsPaused = true, .Speed = 2.0f });
    EXPECT_TRUE(store.GetControls().IsPaused);
    EXPECT_FLOAT_EQ(store.GetControls().Speed, 2.0f);

    store.RequestMeasurement(TheaterMeasurement{ .Ghosts = { 512 }, .Label = "far" });
    const std::optional<TheaterMeasurement> measurement{ store.TakeMeasurementRequest() };
    ASSERT_TRUE(measurement.has_value());
    EXPECT_EQ(measurement->Label, "far");
    EXPECT_FALSE(store.TakeMeasurementRequest().has_value());

    store.RequestMeasurementStop();
    EXPECT_TRUE(store.TakeMeasurementStopRequest());
    EXPECT_FALSE(store.TakeMeasurementStopRequest());

}

TEST(TheaterLibraryTests, EachRunStartsWhenItStartedInTheTraining)
{
    // Process 7 played match 1 (ticks 600 to 1800, 20 s) and then match 2 (ticks 120 to 720, 10 s). Process 9 played at the same time, from 0.
    const auto entry = [](std::uint32_t pid, std::uint32_t match, std::uint32_t start, std::uint32_t end) -> IndexEntry
    {
        return IndexEntry{ .Pid = pid, .MatchId = match, .TickStart = start, .TickEnd = end };
    };
    const std::vector<IndexEntry> index{ entry(7, 1, 600, 1200), entry(7, 1, 900, 1800), entry(7, 2, 120, 720), entry(9, 1, 300, 900), entry(7, 3, 500, 100) };

    const std::vector<IndexEntry> runs{ entry(7, 1, 900, 1800), entry(7, 2, 120, 720), entry(7, 2, 420, 720), entry(9, 1, 300, 900), entry(8, 1, 0, 60) };
    const std::vector<double> starts{ StartRuns(index, runs) };
    ASSERT_EQ(starts.size(), 5u);
    EXPECT_DOUBLE_EQ(starts[0], 5.0);
    EXPECT_DOUBLE_EQ(starts[1], 20.0);
    EXPECT_DOUBLE_EQ(starts[2], 25.0);
    EXPECT_DOUBLE_EQ(starts[3], 0.0);

    // A run whose match is not in the index starts at 0, and a line whose ticks go back is not a match.
    EXPECT_DOUBLE_EQ(starts[4], 0.0);
    EXPECT_DOUBLE_EQ(StartRuns(index, std::vector<IndexEntry>{ entry(7, 3, 500, 100) })[0], 0.0);
}

TEST(TheaterLibraryTests, ARunWaitsForItsStartInRealTime)
{
    EXPECT_FALSE(RunSecondsAt(4.0, 5.0, true).has_value());
    EXPECT_DOUBLE_EQ(*RunSecondsAt(7.5, 5.0, true), 2.5);
    EXPECT_DOUBLE_EQ(*RunSecondsAt(4.0, 5.0, false), 4.0);

    const TheaterSummary summary{ .Seconds = 12.0, .RealSeconds = 40.0 };
    EXPECT_DOUBLE_EQ(PlaybackLength(summary, true), 40.0);
    EXPECT_DOUBLE_EQ(PlaybackLength(summary, false), 12.0);
}

TEST(TheaterLibraryTests, TheClockWaitsUntilTheGameTicks)
{
    // No tick seen yet: the loading screen of a match that just started.
    EXPECT_FALSE(IsGameTicking(std::nullopt));

    EXPECT_TRUE(IsGameTicking(0.0));
    EXPECT_TRUE(IsGameTicking(k_TickGapSeconds));

    // The ticks stopped: the next loading screen, the menus of MCC or a pause.
    EXPECT_FALSE(IsGameTicking(k_TickGapSeconds + 0.01));
}

TEST(TheaterLibraryTests, TheMapVariantComesFromTheGameWhenAskedFor)
{
    EXPECT_EQ(ChooseMapVariant(true, "B6", "Other"), "B6");
    EXPECT_EQ(ChooseMapVariant(false, "B6", "Other"), "Other");
    EXPECT_EQ(ChooseMapVariant(true, "", "Other"), "");
}

TEST(TheaterLibraryTests, TheGameVariantIsDroppedOnlyWhenItLeavesOutEveryRun)
{
    TheaterLoadRequest request{ .MapVariantName = "B6", .IsMapVariantFromGame = true };
    EXPECT_TRUE(ShouldDropGameVariant(request, 0, 3));
    EXPECT_FALSE(ShouldDropGameVariant(request, 2, 3));
    EXPECT_FALSE(ShouldDropGameVariant(request, 0, 0));

    request.IsMapVariantFromGame = false;
    EXPECT_FALSE(ShouldDropGameVariant(request, 0, 3));
}

TEST(TheaterLibraryTests, TheRunsSayTheMapVariantMostOfTheirBlocksWereRecordedOn)
{
    const std::vector<IndexEntry> index{ IndexEntry{ .Pid = 10, .MatchId = 1 }, IndexEntry{ .Pid = 10, .MatchId = 2 }, IndexEntry{ .Pid = 20, .MatchId = 1 } };

    PoseReaderState first{ .IsOpen = true };
    first.Info.Pid = 10;
    first.Blocks = { Block(1, "Map B6"), Block(2, "Map B6"), Block(3, "Map C") };

    // Blocks of another process or another match are not runs of the index, and an unnamed block counts for nothing.
    PoseReaderState second{ .IsOpen = true };
    second.Info.Pid = 20;
    second.Blocks = { Block(1, ""), Block(1, "Map M.1"), Block(5, "Map M.1"), Block(6, "Map M.1") };

    PoseReaderState other{ .IsOpen = true };
    other.Info.Pid = 30;
    other.Blocks = { Block(1, "Map M.1"), Block(1, "Map M.1") };

    PoseReaderState closed{};
    closed.Info.Pid = 10;
    closed.Blocks = { Block(1, "Map M.1"), Block(1, "Map M.1") };

    const std::vector<PoseReaderState> files{ first, second, other, closed };
    EXPECT_EQ(ChooseRunsMapVariant(index, files), "Map B6");

    // A tie goes to the first name.
    const std::vector<PoseReaderState> tie{ second, PoseReaderState{ .Info = first.Info, .Blocks = { Block(1, "Map B6") }, .IsOpen = true } };
    EXPECT_EQ(ChooseRunsMapVariant(index, tie), "Map B6");

    // Runs recorded before the recorder saved the name have none.
    const std::vector<PoseReaderState> unnamed{ PoseReaderState{ .Info = first.Info, .Blocks = { Block(1, "") }, .IsOpen = true } };
    EXPECT_EQ(ChooseRunsMapVariant(index, unnamed), "");
    EXPECT_EQ(ChooseRunsMapVariant({}, files), "");
}

TEST(TheaterLibraryTests, NoMapVariantIsReadFromAMissingIndex)
{
    const TemporaryFolder folder{ "RunsMap" };
    folder.Touch("run.gpose", "not a pose file");

    EXPECT_EQ(ReadRunsMapVariant(folder.Path / "none.gidx", folder.Path), "");
    EXPECT_EQ(ReadRunsMapVariant(folder.Touch("broken.gidx", "this is not an index\n"), folder.Path), "");
}

TEST(TheaterLibraryTests, TheCopiesSpreadOnAGridAroundTheRuns)
{
    const std::vector<Vec3> offsets{ CopyOffsets(10, 2.0f) };
    ASSERT_EQ(offsets.size(), 10u);
    EXPECT_EQ(offsets[0].X, 0.0f);
    EXPECT_EQ(offsets[0].Y, 0.0f);

    // The first ring of 8 cells comes before the second one, and no two copies share a cell.
    for (std::size_t copy{ 1 }; copy < 9; ++copy) EXPECT_LE((std::max)(std::abs(offsets[copy].X), std::abs(offsets[copy].Y)), 2.0f);
    EXPECT_EQ((std::max)(std::abs(offsets[9].X), std::abs(offsets[9].Y)), 4.0f);
    for (std::size_t first{ 0 }; first < offsets.size(); ++first)
    {
        for (std::size_t second{ first + 1 }; second < offsets.size(); ++second)
        {
            EXPECT_FALSE(offsets[first].X == offsets[second].X && offsets[first].Y == offsets[second].Y);
        }
    }

    EXPECT_EQ(CopyOffsets(128, 1.0f).size(), 128u);
    EXPECT_TRUE(CopyOffsets(0, 1.0f).empty());
}

TEST(TheaterLibraryTests, RepeatedGhostsAreMovedCopiesOfTheRuns)
{
    GhostFrame frame{};
    for (std::uint8_t run{ 0 }; run < 2; ++run)
    {
        GhostObject object{ .DefinitionTag = 0xE1000010u + run, .Nodes = std::vector<BoneMatrix>(2), .Team = run };
        object.Nodes[1].Translation = { 1.0f, 2.0f, 3.0f };
        BoundGhostObject(object);
        frame.Ghosts.push_back(GhostPose{ .Objects = { object }, .Team = run });
    }

    const GhostFrame same{ RepeatGhosts(frame, 1, 3.0f) };
    EXPECT_EQ(same.Ghosts.size(), 2u);

    const GhostFrame repeated{ RepeatGhosts(frame, 4, 3.0f) };
    ASSERT_EQ(repeated.Ghosts.size(), 8u);
    const std::vector<Vec3> offsets{ CopyOffsets(4, 3.0f) };
    for (std::size_t copy{ 0 }; copy < 4; ++copy)
    {
        for (std::size_t run{ 0 }; run < 2; ++run)
        {
            const GhostPose& ghost{ repeated.Ghosts[copy * 2 + run] };
            EXPECT_EQ(ghost.Team, static_cast<std::uint8_t>(run));
            EXPECT_EQ(ghost.Objects[0].DefinitionTag, 0xE1000010u + static_cast<std::uint32_t>(run));
            EXPECT_EQ(ghost.Objects[0].Nodes[1].Translation[0], 1.0f + offsets[copy].X);
            EXPECT_EQ(ghost.Objects[0].Nodes[1].Translation[1], 2.0f + offsets[copy].Y);
            EXPECT_EQ(ghost.Objects[0].Nodes[1].Translation[2], 3.0f);
            EXPECT_FLOAT_EQ(ghost.Objects[0].Center.X, 0.5f + offsets[copy].X);
            EXPECT_FLOAT_EQ(ghost.Objects[0].Center.Y, 1.0f + offsets[copy].Y);
            EXPECT_FLOAT_EQ(ghost.Objects[0].Center.Z, 1.5f);
            EXPECT_FLOAT_EQ(ghost.Objects[0].Radius, frame.Ghosts[run].Objects[0].Radius);
        }
    }

    // The copies stop at the most ghosts a frame holds.
    EXPECT_EQ(RepeatGhosts(frame, 128, 1.0f).Ghosts.size(), 256u);
    GhostFrame many{};
    many.Ghosts.assign(64, frame.Ghosts[0]);
    EXPECT_EQ(RepeatGhosts(many, 128, 1.0f).Ghosts.size(), k_MaxGhosts);
}

TEST(TheaterLibraryTests, AGhostObjectIsBoundByASphereAroundItsNodes)
{
    // A biped: the middle of the box of its nodes, and the farthest node from it plus the mesh around the nodes.
    GhostObject biped{ .Nodes = std::vector<BoneMatrix>(k_GhostSmallBoundNodes) };
    biped.Nodes[1].Translation = { 2.0f, 0.0f, 0.0f };
    biped.Nodes[2].Translation = { 0.0f, 4.0f, 0.0f };
    biped.Nodes[3].Translation = { 1.0f, 1.0f, -2.0f };
    BoundGhostObject(biped);
    EXPECT_FLOAT_EQ(biped.Center.X, 1.0f);
    EXPECT_FLOAT_EQ(biped.Center.Y, 2.0f);
    EXPECT_FLOAT_EQ(biped.Center.Z, -1.0f);
    EXPECT_FLOAT_EQ(biped.Radius, std::sqrt(6.0f) + k_GhostBoundPad);

    // A weapon of two nodes gets the wider pad, since its mesh reaches past them.
    GhostObject weapon{ .Nodes = std::vector<BoneMatrix>(2) };
    weapon.Nodes[1].Translation = { 0.0f, 0.0f, 1.0f };
    BoundGhostObject(weapon);
    EXPECT_FLOAT_EQ(weapon.Center.Z, 0.5f);
    EXPECT_FLOAT_EQ(weapon.Radius, 0.5f + k_GhostSmallBoundPad);

    // With no nodes there is no sphere, and the object is never taken for hidden.
    GhostObject empty{ .Center = Vec3{ .X = 5.0f }, .Radius = 3.0f };
    BoundGhostObject(empty);
    EXPECT_EQ(empty.Center.X, 0.0f);
    EXPECT_EQ(empty.Radius, 0.0f);
}

TEST(TheaterLibraryTests, AFilledFrameHoldsTheRepeatedGhostsAndKeepsItsMemory)
{
    // Runs that play, with a biped, a weapon of a team of its own and nodes that differ, among runs that do not play.
    std::vector<RunPose> poses{};
    for (std::uint32_t run{ 0 }; run < 3; ++run)
    {
        RunPose pose{ Pose(RunPhase::Playing, { 0xE1000010 + run, 0xE1000020 + run }) };
        pose.Objects[0].Role = PoseRole::Biped;
        pose.Objects[0].Team = static_cast<std::uint8_t>(run);
        pose.Objects[1].Role = PoseRole::Child;
        pose.Objects[1].Team = 5;
        pose.Objects[0].Nodes[1].Translation = { 1.0f + static_cast<float>(run), -2.0f, 0.5f };
        pose.Objects[1].Nodes.resize(3);
        poses.push_back(std::move(pose));
        poses.push_back(Pose(RunPhase::Ended, {}));
    }

    for (const std::uint32_t copies : { 1u, 4u, 9u })
    {
        // A frame that held more ghosts, objects and nodes before: everything of it is written again.
        GhostFrame frame{ RepeatGhosts(ToGhostFrame(poses), 16, 7.0f) };
        for (GhostPose& ghost : frame.Ghosts)
        {
            ghost.Objects.push_back(GhostObject{ .DefinitionTag = 0xDEAD, .Nodes = std::vector<BoneMatrix>(9), .IsBiped = true });
            ghost.Team = 9;
        }

        FillGhostFrame(poses, copies, 3.0f, frame);
        ExpectSameGhosts(frame, RepeatGhosts(ToGhostFrame(poses), copies, 3.0f));
    }

    // Filled again with the same runs, the frame keeps the memory of its ghosts, objects and nodes.
    GhostFrame frame{};
    FillGhostFrame(poses, 4, 3.0f, frame);
    const GhostPose* ghosts{ frame.Ghosts.data() };
    const GhostObject* objects{ frame.Ghosts[5].Objects.data() };
    const BoneMatrix* nodes{ frame.Ghosts[5].Objects[1].Nodes.data() };
    FillGhostFrame(poses, 4, 3.0f, frame);
    EXPECT_EQ(frame.Ghosts.data(), ghosts);
    EXPECT_EQ(frame.Ghosts[5].Objects.data(), objects);
    EXPECT_EQ(frame.Ghosts[5].Objects[1].Nodes.data(), nodes);

    // The copies stop at the most ghosts a frame holds, and no run that plays gives no ghost.
    std::vector<RunPose> many(64, poses[0]);
    FillGhostFrame(many, 128, 1.0f, frame);
    EXPECT_EQ(frame.Ghosts.size(), k_MaxGhosts);
    FillGhostFrame(std::vector<RunPose>{ Pose(RunPhase::Missing, {}) }, 4, 1.0f, frame);
    EXPECT_TRUE(frame.Ghosts.empty());
}

TEST(TheaterLibraryTests, AMeasurementAsksTheCopiesThatReachItsGhosts)
{
    EXPECT_EQ(CopiesForGhosts(512, 32), 16u);
    EXPECT_EQ(CopiesForGhosts(500, 32), 16u);
    EXPECT_EQ(CopiesForGhosts(1, 32), 1u);
    EXPECT_EQ(CopiesForGhosts(4096, 0), 1u);
    EXPECT_EQ(CopiesForGhosts(1000000, 1), k_MaxCopies);
}

TEST(TheaterLibraryTests, TheGhostCountsAreReadFromWhatThePanelSays)
{
    EXPECT_EQ(ParseGhostCounts("512 1024, 2048  4096"), (std::vector<std::uint32_t>{ 512, 1024, 2048, 4096 }));
    EXPECT_EQ(ParseGhostCounts("0 abc 64"), (std::vector<std::uint32_t>{ 64 }));
    EXPECT_TRUE(ParseGhostCounts("").empty());
}

TEST(TheaterLibraryTests, AMeasurementSettlesThenMeasuresEachStep)
{
    const TheaterMeasurement measurement{ .Ghosts = { 512, 1024 }, .SettleSeconds = 2.0, .HoldSeconds = 3.0 };

    const MeasurementPoint start{ MeasurementAt(measurement, 0.0) };
    EXPECT_EQ(start.Step, 0u);
    EXPECT_EQ(start.Phase, MeasurementPhase::Settling);

    const MeasurementPoint measuring{ MeasurementAt(measurement, 2.5) };
    EXPECT_EQ(measuring.Step, 0u);
    EXPECT_EQ(measuring.Phase, MeasurementPhase::Measuring);

    const MeasurementPoint second{ MeasurementAt(measurement, 5.5) };
    EXPECT_EQ(second.Step, 1u);
    EXPECT_EQ(second.Phase, MeasurementPhase::Settling);

    EXPECT_EQ(MeasurementAt(measurement, 10.5).Phase, MeasurementPhase::Finished);
    EXPECT_EQ(MeasurementAt(TheaterMeasurement{}, 0.0).Phase, MeasurementPhase::Finished);
}