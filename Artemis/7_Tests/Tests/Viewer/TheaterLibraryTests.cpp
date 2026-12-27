#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import Engine.Render.DrawCapture.Type;
import Perception.Details.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import Tests.Support.Pose;
import Tests.Support.Theater;
import std;

// The theater of the Viewer (P6, Diseno/27): what a request filters, the clock kept inside the runs, the ghosts and the counts of a frame, the .gpose files of a
// folder, the reasons a load gives nothing and the store of the panel, built from their own sources.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::FlagState;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockAppearance;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Layout::Pose::Type::QuantizedPoseObject;
    using Blam::Layout::Pose::Type::QuantizedRotation;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Run::PlayDirection;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunInstant;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunScope;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::State::TheaterWindowStore;
    using DevTools::Viewer::Theater::System::ChooseGhostTeam;
    using DevTools::Viewer::Theater::System::ChooseMapVariant;
    using DevTools::Viewer::Theater::System::ChooseNearestFlag;
    using DevTools::Viewer::Theater::System::ChooseRunsMap;
    using DevTools::Viewer::Theater::System::ListRunsMaps;
    using DevTools::Viewer::Theater::System::CleanPath;
    using DevTools::Viewer::Theater::System::CopiesForGhosts;
    using DevTools::Viewer::Theater::System::CopyOffsets;
    using DevTools::Viewer::Theater::System::CountPlayback;
    using DevTools::Viewer::Theater::System::FillGhosts;
    using DevTools::Viewer::Theater::System::FitRuns;
    using DevTools::Viewer::Theater::System::IsGameTicking;
    using DevTools::Viewer::Theater::System::ListPoseFiles;
    using DevTools::Viewer::Theater::System::LoadLibrary;
    using DevTools::Viewer::Theater::System::MeasurementAt;
    using DevTools::Viewer::Theater::System::ParseGhostCounts;
    using DevTools::Viewer::Theater::System::PlaybackLength;
    using DevTools::Viewer::Theater::System::ReadRunsMaps;
    using DevTools::Viewer::Theater::System::RunSecondsAt;
    using DevTools::Viewer::Theater::System::ShouldDropGameVariant;
    using DevTools::Viewer::Theater::System::StartRuns;
    using DevTools::Viewer::Theater::System::TheaterWindows;
    using DevTools::Viewer::Theater::System::TheaterPool;
    using DevTools::Viewer::Theater::System::ToRunFilter;
    using DevTools::Viewer::Theater::System::WrapClock;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::MeasurementPoint;
    using DevTools::Viewer::Theater::Type::RunsMap;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::TheaterSummary;
    using DevTools::Viewer::Theater::Type::WindowArrival;
    using DevTools::Viewer::Theater::Type::WindowJob;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_TickGapSeconds;

    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using Perception::Details::Type::ObjectiveDetail;
    using Perception::Details::Type::ObjectiveDetails;
    using Perception::Details::Type::StandDetail;
    using Tests::Support::Theater::MakePoseBlock;
    using Tests::Support::Theater::TemporaryFolder;

    // return: A block of a match that says this map variant name.
    auto Block(std::uint32_t matchId, std::string_view name) -> PoseBlockInfo
    {
        PoseBlockInfo block{ .MatchId = matchId };
        std::ranges::copy(name.substr(0, block.MapVariantName.size()), block.MapVariantName.begin());
        return block;
    }

    // A sample built by hand: the objects a test changes, and the block and the sample made of them (Scene::Build).
    struct SceneSample
    {
        std::vector<QuantizedPoseObject> Objects{};
        std::shared_ptr<const PoseBlock> Poses{};
        std::vector<const PoseBlockObject*> Pointers{};
        RunSample Sample{};
    };

    // Instants of runs built by hand, with the samples they point to.
    struct Scene
    {
        std::deque<SceneSample> Samples{};
        std::vector<RunInstant> Instants{};

        // Adds a run in the phase with an object of two nodes for each tag. A run that plays points at its sample.
        // return: Its sample, to change its objects.
        auto Add(RunPhase phase, std::vector<std::uint32_t> tags) -> SceneSample&
        {
            SceneSample& sample{ this->Samples.emplace_back() };
            for (const std::uint32_t tag : tags)
            {
                QuantizedPoseObject object{ .DefinitionIndex = tag };
                object.Positions.resize(2);
                object.Rotations.resize(2);
                sample.Objects.push_back(std::move(object));
            }

            this->Instants.push_back(RunInstant{ .Phase = phase, .Sample = phase == RunPhase::Playing ? &sample.Sample : nullptr });
            return sample;
        }

        // return: The instants, with their samples made of the objects as they are now.
        auto Build() -> std::span<const RunInstant>
        {
            for (SceneSample& sample : this->Samples)
            {
                const std::array<QuantizedPoseFrame, 1> frames{ QuantizedPoseFrame{ .Objects = sample.Objects } };
                sample.Poses = MakePoseBlock(frames);
                sample.Pointers.clear();
                for (const PoseBlockObject& object : sample.Poses->Objects) sample.Pointers.push_back(&object);
                sample.Sample.Objects = sample.Pointers;
            }
            return this->Instants;
        }
    };

    // The ghosts of the instants, made by two threads.
    auto GhostsOf(std::span<const RunInstant> instants, std::uint32_t copies = 1, float spacing = 1.0f) -> GhostFrame
    {
        TheaterPool pool{ 2 };
        GhostFrame frame{};
        FillGhosts(instants, copies, spacing, pool, frame);
        return frame;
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
                ASSERT_EQ(a.Nodes.size(), b.Nodes.size());
                EXPECT_EQ(std::memcmp(a.Nodes.data(), b.Nodes.data(), a.Nodes.size() * sizeof(BoneMatrix)), 0);
            }
        }
    }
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
    Scene scene{};
    scene.Add(RunPhase::Playing, { 0xE1000010, 0xE1000020 });
    scene.Add(RunPhase::Missing, {});
    scene.Add(RunPhase::Playing, {});
    scene.Add(RunPhase::Ended, {});
    scene.Add(RunPhase::Playing, { 0xE1000010 });

    const GhostFrame frame{ GhostsOf(scene.Build()) };
    ASSERT_EQ(frame.Ghosts.size(), 2u);
    ASSERT_EQ(frame.Ghosts[0].Objects.size(), 2u);
    EXPECT_EQ(frame.Ghosts[0].Objects[1].DefinitionTag, 0xE1000020u);
    EXPECT_EQ(frame.Ghosts[0].Objects[1].Nodes.size(), 2u);
    EXPECT_EQ(frame.Ghosts[1].Objects[0].DefinitionTag, 0xE1000010u);

    const auto playback{ CountPlayback(scene.Instants) };
    EXPECT_EQ(playback.Playing, 3u);
    EXPECT_EQ(playback.Missing, 1u);
    EXPECT_EQ(playback.Ended, 1u);
    EXPECT_EQ(playback.Objects, 3u);
}

TEST(TheaterLibraryTests, AGhostTakesTheTeamOfItsBiped)
{
    // The weapon comes first in the run, but the team is the one of the biped.
    const std::array<PoseBlockObject, 2> objects{ PoseBlockObject{ .Role = PoseRole::Child, .Team = 3 },
        PoseBlockObject{ .Role = PoseRole::Biped, .Team = 1 } };
    const std::array<const PoseBlockObject*, 2> both{ &objects[0], &objects[1] };
    EXPECT_EQ(ChooseGhostTeam(both), 1u);

    // Without a biped the first object says it, and without objects the team is not known.
    const PoseBlockObject loose{ .Role = PoseRole::World, .Team = 0 };
    const std::array<const PoseBlockObject*, 1> flag{ &loose };
    EXPECT_EQ(ChooseGhostTeam(flag), 0u);
    EXPECT_EQ(ChooseGhostTeam(std::span<const PoseBlockObject* const>{}), k_NoTeam);

    Scene scene{};
    SceneSample& blue{ scene.Add(RunPhase::Playing, { 0xE1000010 }) };
    blue.Objects[0].Role = PoseRole::Biped;
    blue.Objects[0].Team = 1;
    const GhostFrame frame{ GhostsOf(scene.Build()) };
    ASSERT_EQ(frame.Ghosts.size(), 1u);
    EXPECT_EQ(frame.Ghosts[0].Team, 1u);
}

TEST(TheaterLibraryTests, EachGhostObjectKeepsItsOwnTeam)
{
    // A red biped that carries a blue flag: the ghost is red, its flag stays blue.
    Scene scene{};
    SceneSample& carrier{ scene.Add(RunPhase::Playing, { 0xE1000010, 0xE1000030 }) };
    carrier.Objects[0].Role = PoseRole::Biped;
    carrier.Objects[0].Team = 0;
    carrier.Objects[1].Role = PoseRole::World;
    carrier.Objects[1].Team = 1;
    const GhostFrame frame{ GhostsOf(scene.Build()) };
    ASSERT_EQ(frame.Ghosts.size(), 1u);
    ASSERT_EQ(frame.Ghosts[0].Objects.size(), 2u);
    EXPECT_EQ(frame.Ghosts[0].Team, 0u);
    EXPECT_EQ(frame.Ghosts[0].Objects[0].Team, 0u);
    EXPECT_EQ(frame.Ghosts[0].Objects[1].Team, 1u);

    // Only the biped is marked as one: the bot of a launch waits for its template (DA0436).
    EXPECT_TRUE(frame.Ghosts[0].Objects[0].IsBiped);
    EXPECT_FALSE(frame.Ghosts[0].Objects[1].IsBiped);
}

TEST(TheaterLibraryTests, AGhostObjectCarriesThePartItIsDroppedBy)
{
    Scene scene{};
    SceneSample& run{ scene.Add(RunPhase::Playing, { 0xE1000010, 0xE1000011, 0xE1000012, 0xE1000013, 0xE1000014, 0xE1000015, 0xE1000016 }) };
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

    const GhostFrame frame{ GhostsOf(scene.Build()) };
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
    EXPECT_TRUE(noIndex.Runs.empty());
    EXPECT_EQ(noIndex.Summary.IndexPath, missing);
    EXPECT_EQ(noIndex.Summary.PosesFolder, folder.Path.string());
    EXPECT_EQ(noIndex.Summary.PoseFiles, 1u);

    const std::filesystem::path index{ folder.Touch("broken.gidx", "this is not an index\n") };
    const TheaterLibrary broken{ LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .PosesFolder = (folder.Path / "poses").string() }, folder.Path) };
    EXPECT_FALSE(broken.Reason.empty());
    EXPECT_TRUE(broken.Runs.empty());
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

    store.ChangeControls([](TheaterControls& controls) {
        controls.IsPaused = true;
        controls.Speed = 2.0f;
    });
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

TEST(TheaterLibraryTests, TwoThreadsNeverUndoEachOthersSwitches)
{
    TheaterStore store{};
    store.ChangeControls([](TheaterControls& controls) {
        controls.Copies = 0;
        controls.Speed = 0.0f;
    });
    {
        const std::jthread copies{ [&]() {
            for (int change{ 0 }; change < 10'000; ++change) store.ChangeControls([](TheaterControls& controls) { ++controls.Copies; });
        } };
        const std::jthread speed{ [&]() {
            for (int change{ 0 }; change < 10'000; ++change) store.ChangeControls([](TheaterControls& controls) { controls.Speed += 1.0f; });
        } };
    }

    EXPECT_EQ(store.GetControls().Copies, 10'000u);
    EXPECT_EQ(store.GetControls().Speed, 10'000.0f);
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

TEST(TheaterLibraryTests, TheMapsOfTheRunsAreListedWithTheMostPlayedFirst)
{
    // The index says the map of the first four, the blocks the one of the fifth, and nothing the one of the last.
    const std::vector<IndexEntry> index{ IndexEntry{ .Pid = 10, .MatchId = 1, .TickEnd = 9, .MapVariantName = "Map C1" },
        IndexEntry{ .Pid = 10, .MatchId = 1, .TickEnd = 9, .MapVariantName = "Map M.1" }, IndexEntry{ .Pid = 10, .MatchId = 1, .TickEnd = 9, .MapVariantName = "Map M.1" },
        IndexEntry{ .Pid = 10, .MatchId = 1, .TickEnd = 9, .MapVariantName = "Map B6" }, IndexEntry{ .Pid = 10, .MatchId = 2, .TickEnd = 9 },
        IndexEntry{ .Pid = 10, .MatchId = 3, .TickEnd = 9 } };

    PoseReaderState file{ .IsOpen = true };
    file.Info.Pid = 10;
    file.Blocks = { Block(1, "Map A"), Block(2, "Map C1"), Block(3, "") };
    for (PoseBlockInfo& block : file.Blocks) block.FrameCount = 1;

    const std::vector<PoseReaderState> files{ file };
    const std::vector<RunsMap> expected{ { "Map C1", 2 }, { "Map M.1", 2 }, { "Map B6", 1 } };
    EXPECT_EQ(ListRunsMaps(index, files), expected);
    EXPECT_TRUE(ListRunsMaps({}, files).empty());

    EXPECT_EQ(ChooseRunsMap(expected, "Map B6"), "Map B6");
    EXPECT_EQ(ChooseRunsMap(expected, "Map C7"), "Map C1");
    EXPECT_EQ(ChooseRunsMap(expected, ""), "Map C1");
    EXPECT_EQ(ChooseRunsMap({}, "Map C7"), "");
}

TEST(TheaterLibraryTests, TheMapsAreReadFromAnIndexThatSaysThemWithoutPoseFiles)
{
    const TemporaryFolder folder{ "RunsMaps" };
    const auto index{ folder.Touch("run.gidx", "#gidx\t1\trun\nepisode\tupdate\tpid\tmatch_id\ttick_start\ttick_end\tplayer\treturn\ttook\tcaptured\tterminated\tmap\n"
        "1\t1\t1\t1\t1\t2\t0x1\t0.5\t0\t0\t0\tMap C1\n") };

    EXPECT_EQ(ReadRunsMaps(index, folder.Path), (std::vector<RunsMap>{ { "Map C1", 1 } }));
}

TEST(TheaterLibraryTests, NoMapVariantIsReadFromAMissingIndex)
{
    const TemporaryFolder folder{ "RunsMap" };
    folder.Touch("run.gpose", "not a pose file");

    EXPECT_TRUE(ReadRunsMaps(folder.Path / "none.gidx", folder.Path).empty());
    EXPECT_TRUE(ReadRunsMaps(folder.Touch("broken.gidx", "this is not an index\n"), folder.Path).empty());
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
    Scene scene{};
    for (std::uint8_t run{ 0 }; run < 2; ++run)
    {
        SceneSample& sample{ scene.Add(RunPhase::Playing, { 0xE1000010u + run }) };
        sample.Objects[0].Team = run;
        sample.Objects[0].Positions[1] = { 1000, 2000, 3000 };
    }

    const GhostFrame same{ GhostsOf(scene.Build(), 1, 3.0f) };
    ASSERT_EQ(same.Ghosts.size(), 2u);

    const GhostFrame repeated{ GhostsOf(scene.Build(), 4, 3.0f) };
    ASSERT_EQ(repeated.Ghosts.size(), 8u);
    const std::vector<Vec3> offsets{ CopyOffsets(4, 3.0f) };
    for (std::size_t copy{ 0 }; copy < 4; ++copy)
    {
        for (std::size_t run{ 0 }; run < 2; ++run)
        {
            const GhostPose& ghost{ repeated.Ghosts[copy * 2 + run] };
            const auto& translation{ same.Ghosts[run].Objects[0].Nodes[1].Translation };
            EXPECT_EQ(ghost.Team, static_cast<std::uint8_t>(run));
            EXPECT_EQ(ghost.Objects[0].DefinitionTag, 0xE1000010u + static_cast<std::uint32_t>(run));
            EXPECT_EQ(ghost.Objects[0].Nodes[1].Translation[0], translation[0] + offsets[copy].X);
            EXPECT_EQ(ghost.Objects[0].Nodes[1].Translation[1], translation[1] + offsets[copy].Y);
            EXPECT_EQ(ghost.Objects[0].Nodes[1].Translation[2], translation[2]);
        }
    }

    // The copies stop at the most ghosts a frame holds.
    EXPECT_EQ(GhostsOf(scene.Build(), 128).Ghosts.size(), 256u);
    const std::vector<RunInstant> many(64, scene.Build()[0]);
    EXPECT_EQ(GhostsOf(many, 128).Ghosts.size(), k_MaxGhosts);
}

TEST(TheaterLibraryTests, AFilledFrameHoldsTheRepeatedGhostsAndKeepsItsMemory)
{
    // Runs that play, with a biped, a weapon of a team of its own and nodes that differ, among runs that do not play.
    Scene scene{};
    for (std::uint32_t run{ 0 }; run < 3; ++run)
    {
        SceneSample& sample{ scene.Add(RunPhase::Playing, { 0xE1000010 + run, 0xE1000020 + run }) };
        sample.Objects[0].Role = PoseRole::Biped;
        sample.Objects[0].Team = static_cast<std::uint8_t>(run);
        sample.Objects[1].Role = PoseRole::Child;
        sample.Objects[1].Team = 5;
        sample.Objects[0].Positions[1] = { 1000 + static_cast<std::int32_t>(run), -2000, 500 };
        sample.Objects[1].Positions.resize(3);
        sample.Objects[1].Rotations.resize(3);
        scene.Add(RunPhase::Ended, {});
    }

    TheaterPool pool{ 4 };
    for (const std::uint32_t copies : { 1u, 4u, 9u })
    {
        // A frame that held more ghosts, objects and nodes before: everything of it is written again.
        GhostFrame frame{ GhostsOf(scene.Build(), 16, 7.0f) };
        for (GhostPose& ghost : frame.Ghosts)
        {
            ghost.Objects.push_back(GhostObject{ .DefinitionTag = 0xDEAD, .Nodes = std::vector<BoneMatrix>(9), .IsBiped = true });
            ghost.Team = 9;
        }

        FillGhosts(scene.Build(), copies, 3.0f, pool, frame);
        ExpectSameGhosts(frame, GhostsOf(scene.Build(), copies, 3.0f));
    }

    // Filled again with the same runs, the frame keeps the memory of its ghosts, objects and nodes.
    GhostFrame frame{};
    FillGhosts(scene.Build(), 4, 3.0f, pool, frame);
    const GhostPose* ghosts{ frame.Ghosts.data() };
    const GhostObject* objects{ frame.Ghosts[5].Objects.data() };
    const BoneMatrix* nodes{ frame.Ghosts[5].Objects[1].Nodes.data() };
    FillGhosts(scene.Build(), 4, 3.0f, pool, frame);
    EXPECT_EQ(frame.Ghosts.data(), ghosts);
    EXPECT_EQ(frame.Ghosts[5].Objects.data(), objects);
    EXPECT_EQ(frame.Ghosts[5].Objects[1].Nodes.data(), nodes);

    // The copies stop at the most ghosts a frame holds, and no run that plays gives no ghost.
    const std::vector<RunInstant> many(64, scene.Build()[0]);
    FillGhosts(many, 128, 1.0f, pool, frame);
    EXPECT_EQ(frame.Ghosts.size(), k_MaxGhosts);
    Scene none{};
    none.Add(RunPhase::Missing, {});
    FillGhosts(none.Instants, 4, 1.0f, pool, frame);
    EXPECT_TRUE(frame.Ghosts.empty());
}

TEST(TheaterLibraryTests, TheObjectsOfAFilmKeepTheirAppearanceAndTheOnesOfATrainingHaveNone)
{
    const auto appearance{ std::make_shared<const PoseBlockAppearance>(PoseBlockAppearance{ .Key = 7 }) };
    const std::array<std::array<std::int32_t, 3>, 2> positions{};
    const std::array<QuantizedRotation, 2> rotations{};
    const PoseBlockObject dressed{ .DefinitionIndex = 1, .Positions = positions, .Rotations = rotations, .Appearance = &appearance };
    const PoseBlockObject plain{ .DefinitionIndex = 2, .Positions = positions, .Rotations = rotations };
    const std::array<const PoseBlockObject*, 2> objects{ &dressed, &plain };
    const RunSample sample{ .Objects = objects };

    // The same frame is filled each time, so what an object had before is written again.
    TheaterPool pool{ 2 };
    GhostFrame frame{};
    for (const RunScope scope : { RunScope::FilmPlayer, RunScope::Agent, RunScope::FilmWorld })
    {
        const std::array<RunInstant, 1> instants{ RunInstant{ .Phase = RunPhase::Playing, .Sample = &sample, .Scope = scope } };
        FillGhosts(instants, 2, 1.0f, pool, frame);
        ASSERT_EQ(frame.Ghosts.size(), 2u);
        EXPECT_EQ(frame.IsFilm, scope != RunScope::Agent);
        for (const GhostPose& ghost : frame.Ghosts)
        {
            ASSERT_EQ(ghost.Objects.size(), 2u);
            EXPECT_EQ(ghost.Objects[0].Appearance, scope == RunScope::Agent ? nullptr : appearance);
            EXPECT_EQ(ghost.Objects[1].Appearance, nullptr);
        }
    }
}

TEST(TheaterLibraryTests, WhatIsStuckToAPlayerOfAFilmIsLooseAndItsWeaponsAreNot)
{
    const std::array<std::array<std::int32_t, 3>, 1> positions{};
    const std::array<QuantizedRotation, 1> rotations{};
    const PoseBlockObject biped{ .Role = PoseRole::Biped, .DefinitionIndex = 1, .Positions = positions, .Rotations = rotations };
    const PoseBlockObject rifle{ .Role = PoseRole::Child, .Part = PosePart::EquippedWeapon, .DefinitionIndex = 2, .Positions = positions, .Rotations = rotations };
    const PoseBlockObject grenade{ .Role = PoseRole::Child, .Part = PosePart::OtherChild, .DefinitionIndex = 3, .Positions = positions, .Rotations = rotations };
    const std::array<const PoseBlockObject*, 3> objects{ &biped, &rifle, &grenade };
    const RunSample sample{ .Objects = objects };

    TheaterPool pool{ 2 };
    GhostFrame frame{};
    for (const RunScope scope : { RunScope::FilmPlayer, RunScope::Agent })
    {
        const std::array<RunInstant, 1> instants{ RunInstant{ .Phase = RunPhase::Playing, .Sample = &sample, .Scope = scope } };
        FillGhosts(instants, 1, 1.0f, pool, frame);
        ASSERT_EQ(frame.Ghosts.size(), 1u);
        ASSERT_EQ(frame.Ghosts[0].Objects.size(), 3u);
        EXPECT_FALSE(frame.Ghosts[0].Objects[0].IsLoose);
        EXPECT_FALSE(frame.Ghosts[0].Objects[1].IsLoose);
        EXPECT_EQ(frame.Ghosts[0].Objects[2].IsLoose, scope == RunScope::FilmPlayer);
    }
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

    // With speeds the steps are theirs.
    const TheaterMeasurement speeds{ .Ghosts = { 512 }, .Speeds = { {}, {}, {} }, .SettleSeconds = 2.0, .HoldSeconds = 3.0 };
    EXPECT_EQ(MeasurementAt(speeds, 12.5).Step, 2u);
    EXPECT_EQ(MeasurementAt(speeds, 15.0).Phase, MeasurementPhase::Finished);
}

// TL1: the poses are not read at load but in windows of blocks while the runs play. Real .gpose files are written to a temporary folder.
namespace
{
    namespace Codec = Blam::Layout::Pose::System;

    constexpr std::uint32_t k_Pid{ 4242 };
    constexpr std::uint32_t k_Match{ 7 };
    constexpr std::uint32_t k_Agent{ 0x00010001 };
    constexpr std::uint32_t k_Biped{ 0xE0010001 };
    constexpr std::uint32_t k_BlockTicks{ 100 };

    // Writes a .gpose of the process with this many blocks of 50 frames (a frame every 2 ticks, from tick 0) of a match with one biped of the agent.
    auto WritePoseFile(const std::filesystem::path& path, std::uint32_t blocks) -> void
    {
        std::ofstream stream{ path, std::ios::binary };
        Blam::Layout::Pose::Type::PoseWriterState state{};
        Codec::WriteFileHeader(stream, state, Blam::Layout::Pose::Type::PoseFileInfo{ .Pid = k_Pid, .StartUnixSeconds = 1, .SampleEveryTicks = 2 });
        for (std::uint32_t block{ 0 }; block < blocks; ++block)
        {
            for (std::uint32_t tick{ block * k_BlockTicks }; tick < (block + 1) * k_BlockTicks; tick += 2)
            {
                Blam::Layout::Pose::Type::PoseFrame frame{ .MatchId = k_Match, .GameTick = tick, .MapId = 0x10 };
                const std::array<float, 9> rotation{ Tests::Support::Pose::RotationOf(0.0, 0.0, 0.0, 1.0) };
                const float x{ 0.1f * static_cast<float>(tick) };
                frame.Objects.push_back(PoseObject{ .Handle = k_Biped, .OwnerPlayer = k_Agent, .ParentHandle = k_NoHandle, .Role = PoseRole::Biped,
                    .Nodes = { Tests::Support::Pose::NodeOf(rotation, x, 0.0f, 0.0f), Tests::Support::Pose::NodeOf(rotation, x, 0.0f, 1.0f) } });
                Codec::WriteFrame(stream, state, Codec::Quantize(frame));
            }
            Codec::Flush(stream, state);
        }
        Codec::WriteFooter(stream, state);
    }

    // A folder with a .gpose of three blocks (ticks 0 to 298) and an index of one run (ticks 10 to 290) and another (ticks 20 to 100) of the same agent.
    auto WriteTraining(const TemporaryFolder& folder) -> std::filesystem::path
    {
        WritePoseFile(folder.Path / "a.gpose", 3);
        return folder.Touch("t.gidx", std::format("#gidx\t1\tt\nepisode\tupdate\tpid\tmatch_id\ttick_start\ttick_end\tplayer\treturn\ttook\tcaptured\tterminated\n"
            "1\t1\t{0}\t{1}\t10\t290\t0x{2:08X}\t2.0\t0\t0\t0\n2\t2\t{0}\t{1}\t20\t100\t0x{2:08X}\t1.0\t0\t0\t0\n", k_Pid, k_Match, k_Agent));
    }

    auto Wanted(std::uint32_t block) -> RunBlock
    {
        return RunBlock{ .File = 0, .Block = block };
    }

    // Takes jobs from the store until it has none, giving each back with a share for every run (as a worker would, without reading).
    auto Finish(TheaterWindowStore& store, std::stop_token stop) -> std::vector<WindowJob>
    {
        std::vector<WindowJob> jobs{};
        while (store.GetStats().QueuedRequired + store.GetStats().QueuedPrefetch != 0)
        {
            std::optional<WindowJob> job{ store.Take(stop) };
            if (!job) break;

            std::vector<RunShare> shares(job->Runs.size());
            for (RunShare& share : shares) share.Block = job->Block;
            store.Complete(*job, std::move(shares));
            jobs.push_back(std::move(*job));
        }
        return jobs;
    }

    // Plans and adopts until the window of the run holds the blocks asked, or five seconds pass.
    auto WaitForBlocks(TheaterWindows& windows, std::span<const std::optional<double>> seconds, std::size_t run, std::size_t blocks) -> bool
    {
        const auto start{ std::chrono::steady_clock::now() };
        windows.Plan(seconds, PlayDirection::Forward);
        while (windows.Window(run).Blocks.size() < blocks)
        {
            if (std::chrono::steady_clock::now() - start > std::chrono::seconds{ 5 }) return false;

            windows.Adopt(std::chrono::milliseconds{ 5 });
            std::this_thread::sleep_for(std::chrono::milliseconds{ 2 });
        }
        return true;
    }
}

TEST(TheaterWindowStoreTests, TheBlocksARunCannotPlayWithoutComeFirstAndEachBlockIsTakenOnceForAllItsRuns)
{
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    store.Want(generation, 0, {}, std::vector<RunBlock>{ Wanted(1) });
    store.Want(generation, 1, std::vector<RunBlock>{ Wanted(2) }, std::vector<RunBlock>{ Wanted(1) });
    store.Want(generation, 2, {}, std::vector<RunBlock>{ Wanted(1) });
    EXPECT_EQ(store.GetStats().QueuedRequired, 1u);
    EXPECT_EQ(store.GetStats().QueuedPrefetch, 1u);

    std::stop_source stop{};
    const std::optional<WindowJob> first{ store.Take(stop.get_token()) };
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->Block, Wanted(2));
    EXPECT_EQ(first->Runs, (std::vector<std::size_t>{ 1 }));

    const std::optional<WindowJob> second{ store.Take(stop.get_token()) };
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->Block, Wanted(1));
    EXPECT_EQ(second->Runs, (std::vector<std::size_t>{ 0, 1, 2 }));
    EXPECT_EQ(store.GetStats().InFlight, 2u);

    std::vector<RunShare> shares(3);
    store.Complete(*second, std::move(shares));
    store.Complete(*first, std::vector<RunShare>(1));
    EXPECT_EQ(store.GetStats().InFlight, 0u);
    EXPECT_EQ(store.GetStats().Decoded, 2u);

    std::vector<WindowArrival> arrivals{};
    store.Drain(generation, arrivals, 2);
    ASSERT_EQ(arrivals.size(), 2u);
    EXPECT_EQ(arrivals[0].Run, 0u);
    store.Drain(generation, arrivals, 100);
    EXPECT_EQ(arrivals.size(), 4u);
    store.Drain(generation, arrivals, 100);
    EXPECT_EQ(arrivals.size(), 4u);
}

TEST(TheaterWindowStoreTests, TheBlocksReadAheadGoByWhenTheyAreNeeded)
{
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    const std::vector<RunBlock> two{ Wanted(1), Wanted(2) };
    store.Want(generation, 0, {}, two, std::vector<double>{ 5.0, 3.0 });
    store.Want(generation, 1, {}, std::vector<RunBlock>{ Wanted(3) }, std::vector<double>{ 4.0 });
    // The soonest of its runs counts, and only while that run waits for it.
    store.Want(generation, 2, {}, std::vector<RunBlock>{ Wanted(1) }, std::vector<double>{ 0.5 });
    store.Want(generation, 3, {}, std::vector<RunBlock>{ Wanted(4) }, std::vector<double>{ 6.0 });
    store.Want(generation, 4, {}, std::vector<RunBlock>{ Wanted(4) }, std::vector<double>{ 0.1 });
    store.Want(generation, 4, {}, {});
    store.Want(generation, 5, std::vector<RunBlock>{ Wanted(9) }, {});

    std::stop_source stop{};
    std::vector<RunBlock> order{};
    for (const WindowJob& job : Finish(store, stop.get_token())) order.push_back(job.Block);
    EXPECT_EQ(order, (std::vector<RunBlock>{ Wanted(9), Wanted(1), Wanted(2), Wanted(3), Wanted(4) }));
}

TEST(TheaterWindowStoreTests, ABlockIsRequiredOnlyWhileARunCannotPlayWithoutIt)
{
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    store.Want(generation, 0, std::vector<RunBlock>{ Wanted(1) }, {});
    store.Want(generation, 1, {}, std::vector<RunBlock>{ Wanted(1), Wanted(2) }, std::vector<double>{ 9.0, 1.0 });
    EXPECT_EQ(store.GetStats().QueuedRequired, 1u);

    // The run that needed it goes elsewhere: the other one only reads it ahead, after a sooner one.
    store.Want(generation, 0, {}, {});
    EXPECT_EQ(store.GetStats().QueuedRequired, 0u);
    std::stop_source stop{};
    const std::vector<WindowJob> jobs{ Finish(store, stop.get_token()) };
    ASSERT_EQ(jobs.size(), 2u);
    EXPECT_EQ(jobs[0].Block, Wanted(2));
}

TEST(TheaterWindowStoreTests, AHelperTakesWorkOnlyInARush)
{
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    store.Want(generation, 0, std::vector<RunBlock>{ Wanted(1), Wanted(2) }, {});
    std::atomic<int> taken{ 0 };
    {
        const std::jthread helper{ [&](std::stop_token stop) {
            while (store.Take(stop, true)) ++taken;
        } };
        std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
        EXPECT_EQ(taken.load(), 0);

        store.SetRush(true);
        const auto start{ std::chrono::steady_clock::now() };
        while (taken.load() != 2 && std::chrono::steady_clock::now() - start < std::chrono::seconds{ 5 }) std::this_thread::yield();
        EXPECT_EQ(taken.load(), 2);

        store.SetRush(false);
        store.Want(generation, 1, std::vector<RunBlock>{ Wanted(3) }, {});
        std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
        EXPECT_EQ(taken.load(), 2);
    }
    // The stop lets it go, and the work it left is for a worker.
    std::stop_source stop{};
    EXPECT_TRUE(store.Take(stop.get_token()).has_value());
}

TEST(TheaterWindowStoreTests, WhatARunWaitsForIsReplacedAndABlockAskedWhileDecodedIsTakenAgain)
{
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    store.Want(generation, 0, {}, std::vector<RunBlock>{ Wanted(1) });
    store.Want(generation, 0, {}, std::vector<RunBlock>{ Wanted(2) });
    EXPECT_EQ(store.GetStats().QueuedPrefetch, 1u);

    std::stop_source stop{};
    std::optional<WindowJob> job{ store.Take(stop.get_token()) };
    ASSERT_TRUE(job.has_value());
    EXPECT_EQ(job->Block, Wanted(2));

    // Another run asks for the block while a worker has it, and the run that has it keeps it as it is.
    store.Want(generation, 1, std::vector<RunBlock>{ Wanted(2) }, {});
    store.Want(generation, 0, {}, std::vector<RunBlock>{ Wanted(2) });
    store.Complete(*job, std::vector<RunShare>(1));
    EXPECT_EQ(store.GetStats().QueuedRequired, 1u);

    std::optional<WindowJob> again{ store.Take(stop.get_token()) };
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(again->Block, Wanted(2));
    EXPECT_EQ(again->Runs, (std::vector<std::size_t>{ 1 }));

    // A run that waits for nothing now leaves the queue.
    store.Complete(*again, std::vector<RunShare>(1));
    store.Want(generation, 3, {}, std::vector<RunBlock>{ Wanted(5) });
    store.Want(generation, 3, {}, {});
    EXPECT_EQ(store.GetStats().QueuedPrefetch, 0u);
}

TEST(TheaterWindowStoreTests, ANewLoadForgetsTheWorkAndWhatAWorkerGivesBackForTheOldOneIsDropped)
{
    TheaterWindowStore store{};
    const std::uint64_t old{ store.Reset() };
    store.Want(old, 0, std::vector<RunBlock>{ Wanted(1) }, {});
    store.Want(old, 1, {}, std::vector<RunBlock>{ Wanted(2) });
    std::stop_source stop{};
    const std::optional<WindowJob> job{ store.Take(stop.get_token()) };
    ASSERT_TRUE(job.has_value());

    const std::uint64_t current{ store.Reset() };
    EXPECT_NE(current, old);
    EXPECT_EQ(store.GetStats().QueuedRequired + store.GetStats().QueuedPrefetch + store.GetStats().InFlight, 0u);

    store.Complete(*job, std::vector<RunShare>(1));
    store.Want(old, 5, std::vector<RunBlock>{ Wanted(3) }, {});
    std::vector<WindowArrival> arrivals{};
    store.Drain(current, arrivals, 10);
    EXPECT_TRUE(arrivals.empty());
    EXPECT_EQ(store.GetStats().Decoded, 0u);
    EXPECT_EQ(store.GetStats().QueuedRequired, 0u);

    // A worker that is waiting is let go by the stop, and by nothing else.
    stop.request_stop();
    EXPECT_FALSE(store.Take(stop.get_token()).has_value());
}

TEST(TheaterWindowStoreTests, ABlockThatArrivedIsNotAskedAgainUntilItIsDrained)
{
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    std::stop_source stop{};
    store.Want(generation, 0, std::vector<RunBlock>{ Wanted(1) }, std::vector<RunBlock>{ Wanted(2) });
    EXPECT_EQ(Finish(store, stop.get_token()).size(), 2u);

    // The player plans again before it drained them: nothing is decoded twice, whichever list they are in now.
    store.Want(generation, 0, std::vector<RunBlock>{ Wanted(2), Wanted(1) }, {});
    EXPECT_EQ(store.GetStats().QueuedRequired + store.GetStats().QueuedPrefetch, 0u);
    // Another run did not get them, and a block that did not arrive is asked.
    store.Want(generation, 1, std::vector<RunBlock>{ Wanted(1) }, {});
    store.Want(generation, 0, std::vector<RunBlock>{ Wanted(1) }, std::vector<RunBlock>{ Wanted(3) });
    EXPECT_EQ(store.GetStats().QueuedRequired, 1u);
    EXPECT_EQ(store.GetStats().QueuedPrefetch, 1u);
    store.Want(generation, 1, {}, {});
    store.Want(generation, 0, {}, {});

    // Once drained the player has it, and may drop it and ask for it later.
    std::vector<WindowArrival> arrivals{};
    store.Drain(generation, arrivals, 1);
    ASSERT_EQ(arrivals.size(), 1u);
    EXPECT_EQ(arrivals[0].Share.Block, Wanted(1));
    store.Want(generation, 0, std::vector<RunBlock>{ Wanted(1), Wanted(2) }, {});
    EXPECT_EQ(store.GetStats().QueuedRequired, 1u);

    // A new load remembers nothing of it.
    const std::uint64_t next{ store.Reset() };
    store.Want(next, 0, std::vector<RunBlock>{ Wanted(2) }, {});
    EXPECT_EQ(store.GetStats().QueuedRequired, 1u);
}

TEST(TheaterWindowStoreTests, TheJobsAreFinishedByWhoeverTakesThem)
{
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    for (std::size_t run{ 0 }; run < 10; ++run) store.Want(generation, run, std::vector<RunBlock>{ Wanted(static_cast<std::uint32_t>(run % 3)) }, {});

    std::stop_source stop{};
    const std::vector<WindowJob> jobs{ Finish(store, stop.get_token()) };
    EXPECT_EQ(jobs.size(), 3u);
    std::size_t runs{ 0 };
    for (const WindowJob& job : jobs) runs += job.Runs.size();
    EXPECT_EQ(runs, 10u);
}

TEST(TheaterLibraryTests, TheBudgetSaysHowManyRunsFit)
{
    const std::vector<std::uint64_t> bytes{ 4, 4, 4, 4 };
    EXPECT_EQ(FitRuns(bytes, 100), 4u);
    EXPECT_EQ(FitRuns(bytes, 16), 4u);
    EXPECT_EQ(FitRuns(bytes, 15), 3u);
    EXPECT_EQ(FitRuns(bytes, 3), 0u);
    EXPECT_EQ(FitRuns({}, 3), 0u);
}

TEST(TheaterLibraryTests, ALoadReadsNoPosesAndIsRefusedWhenItsEstimateDoesNotFit)
{
    const TemporaryFolder folder{ "Budget" };
    const std::filesystem::path index{ WriteTraining(folder) };
    const TheaterLoadRequest request{ .IndexPath = index.string() };

    const TheaterLibrary library{ LoadLibrary(request, folder.Path) };
    EXPECT_EQ(library.Reason, "");
    ASSERT_EQ(library.Runs.size(), 2u);
    ASSERT_EQ(library.Summary.Runs.size(), 2u);
    ASSERT_EQ(library.Files.size(), 1u);
    EXPECT_TRUE(library.Files[0].IsOpen);
    EXPECT_EQ(library.Paths.size(), 1u);
    EXPECT_GT(library.EstimatedBytes, 0u);
    EXPECT_EQ(library.Summary.Runs[0].Episode, 1u);

    // Both runs begin in the same block, so it is counted once.
    EXPECT_EQ(library.EstimatedBytes, (std::max)(Blam::Runtime::Theater::System::EstimateWindowBytes(library.Runs[0], library.Files),
        Blam::Runtime::Theater::System::EstimateWindowBytes(library.Runs[1], library.Files)));

    // The same load with a budget a byte short.
    const TheaterLibrary refused{ LoadLibrary(request, folder.Path, library.EstimatedBytes - 1) };
    EXPECT_TRUE(refused.Runs.empty());
    EXPECT_NE(refused.Reason.find("the poses of 2 runs need"), std::string::npos) << refused.Reason;
    EXPECT_NE(refused.Reason.find("at most"), std::string::npos) << refused.Reason;
    EXPECT_EQ(refused.EstimatedBytes, library.EstimatedBytes);

    const TheaterLibrary allowed{ LoadLibrary(request, folder.Path, library.EstimatedBytes) };
    EXPECT_EQ(allowed.Runs.size(), 2u);
}

TEST(TheaterWindowsTests, ARunWaitsForItsBlockThenPlaysAndDropsTheBlocksItLeavesBehind)
{
    const TemporaryFolder folder{ "Windows" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 1 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 1u);

    TheaterWindowStore store{};
    TheaterWindows windows{ store, 2 };
    windows.Begin(library);

    // Nothing is in memory yet: the run is inside its time and Pending, which is what makes the clock wait.
    const auto at{ [&](double tick) { return Blam::Runtime::Theater::System::PoseAt(windows.Window(0), (tick - 10.0) / 60.0).Phase; } };
    EXPECT_EQ(at(20.0), RunPhase::Pending);
    EXPECT_EQ(windows.Bytes(), 0u);

    // Its first block comes, and then it plays. At the start there is nothing to read ahead.
    std::vector<std::optional<double>> seconds{ 0.0 };
    ASSERT_TRUE(WaitForBlocks(windows, seconds, 0, 1));
    EXPECT_EQ(windows.Window(0).Blocks, (std::vector<RunBlock>{ Wanted(0) }));
    EXPECT_EQ(at(20.0), RunPhase::Playing);
    EXPECT_EQ(at(150.0), RunPhase::Pending);
    const std::uint64_t first{ windows.Bytes() };
    EXPECT_GT(first, 0u);

    // Past the middle of the block the next one is read ahead (tick 70 is past 49).
    seconds[0] = 60.0 / 60.0;
    ASSERT_TRUE(WaitForBlocks(windows, seconds, 0, 2));
    EXPECT_GT(windows.Bytes(), first);
    EXPECT_EQ(at(150.0), RunPhase::Playing);

    // At tick 150 the first block is not needed any more: it is dropped, and the one after the middle of the second is read ahead.
    seconds[0] = 140.0 / 60.0;
    ASSERT_TRUE(WaitForBlocks(windows, seconds, 0, 2));
    EXPECT_EQ(windows.Window(0).Blocks, (std::vector<RunBlock>{ Wanted(1), Wanted(2) }));
    EXPECT_EQ(at(50.0), RunPhase::Pending);
    EXPECT_EQ(at(250.0), RunPhase::Playing);

    // A run that is over or has not started needs nothing: its blocks go and the memory with them.
    seconds[0].reset();
    windows.Plan(seconds, PlayDirection::Forward);
    EXPECT_TRUE(windows.Window(0).Blocks.empty());
    EXPECT_EQ(windows.Bytes(), 0u);
    EXPECT_TRUE(windows.TakeErrors().empty());

    // Letting the load go stops the workers and forgets the windows.
    windows.End();
    EXPECT_EQ(windows.Bytes(), 0u);
}

TEST(TheaterWindowsTests, ARunAboutToStartDoesNotGoBeforeOnesThatPlayAndIsReadByWhenItStarts)
{
    const TemporaryFolder folder{ "Starting" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 0 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 2u);

    // No workers: the test takes the jobs. The first run is at tick 150 of the block that ends at 198, the second starts in this time with the first block.
    const auto order{ [&](double startsIn) {
        TheaterWindowStore store{};
        TheaterWindows windows{ store, 0 };
        windows.Begin(library);
        const std::vector<std::optional<double>> seconds{ 140.0 / 60.0, -startsIn };
        windows.Plan(seconds, PlayDirection::Forward);

        std::stop_source stop{};
        std::vector<RunBlock> blocks{};
        for (const WindowJob& job : Finish(store, stop.get_token())) blocks.push_back(job.Block);
        return blocks;
    } };
    EXPECT_EQ(order(0.1), (std::vector<RunBlock>{ Wanted(1), Wanted(0), Wanted(2) }));
    EXPECT_EQ(order(2.0), (std::vector<RunBlock>{ Wanted(1), Wanted(2), Wanted(0) }));
}

TEST(TheaterWindowsTests, ABlockHeldByAnotherRunIsNotDecodedAgain)
{
    const TemporaryFolder folder{ "Shared" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 0 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 2u);

    TheaterWindowStore store{};
    TheaterWindows windows{ store, 2 };
    windows.Begin(library);
    std::vector<std::optional<double>> seconds{ 0.0, std::nullopt };
    ASSERT_TRUE(WaitForBlocks(windows, seconds, 0, 1));
    const std::uint64_t decoded{ windows.GetStats().Decoded };
    const std::uint64_t alone{ windows.Bytes() };

    // The second run takes the block at once, in the Plan: nothing is asked and nothing is decoded.
    seconds[1] = 0.0;
    windows.Plan(seconds, PlayDirection::Forward);
    ASSERT_EQ(windows.Window(1).Blocks.size(), 1u);
    EXPECT_EQ(windows.Window(1).Parts[0]->Poses.get(), windows.Window(0).Parts[0]->Poses.get());
    EXPECT_EQ(windows.GetStats().Decoded, decoded);

    // The block is counted once: the second run adds less than the first cost.
    EXPECT_GT(windows.Bytes(), alone);
    EXPECT_LT(windows.Bytes(), 2 * alone);
}

TEST(TheaterWindowsTests, ABlockThatCannotBeReadIsAHoleAndNotAWait)
{
    const TemporaryFolder folder{ "Broken" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 1 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 1u);

    // The file goes away after the load opened it: the worker cannot open it.
    std::filesystem::remove(folder.Path / "a.gpose");
    TheaterWindowStore store{};
    TheaterWindows windows{ store, 2 };
    windows.Begin(library);
    std::vector<std::optional<double>> seconds{ 0.0 };
    ASSERT_TRUE(WaitForBlocks(windows, seconds, 0, 1));
    EXPECT_NE(Blam::Runtime::Theater::System::PoseAt(windows.Window(0), 0.1).Phase, RunPhase::Pending);
    EXPECT_FALSE(windows.TakeErrors().empty());
    EXPECT_TRUE(windows.TakeErrors().empty());
}

TEST(TheaterWindowsTests, WhatIsReadAheadIsThereWhenItArrivesAlsoWhenItCannotBeRead)
{
    const TemporaryFolder folder{ "Ahead" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 1 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 1u);

    // Tick 70 of a block that ends at 98: the next one is needed in 28 ticks.
    const std::vector<std::optional<double>> seconds{ 1.0 };
    for (const bool isRead : { true, false })
    {
        TheaterWindowStore store{};
        TheaterWindows windows{ store, 0 };
        windows.Begin(library);
        EXPECT_TRUE(windows.HasAhead(10.0));
        windows.Plan(seconds, PlayDirection::Forward);
        EXPECT_TRUE(windows.HasAhead(0.4));
        EXPECT_FALSE(windows.HasAhead(0.5));

        std::stop_source stop{};
        for (int block{ 0 }; block < 2; ++block)
        {
            const std::optional<WindowJob> job{ store.Take(stop.get_token()) };
            ASSERT_TRUE(job.has_value());
            store.Complete(*job, std::vector<RunShare>{ RunShare{ .Block = job->Block, .Error = isRead ? "" : "damaged" } });
            windows.Adopt(std::chrono::milliseconds{ 5 });
            EXPECT_EQ(windows.HasAhead(0.5), block == 1);
        }
        EXPECT_EQ(windows.TakeErrors().empty(), isRead);
    }
}

TEST(TheaterWindowsTests, OverTheBudgetNothingIsReadAheadAndAStartDoesNotWaitForIt)
{
    const TemporaryFolder folder{ "Tight" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 0 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 2u);

    // The first run is in the second block and reads the third ahead, the second one is about to start in the first.
    const std::vector<std::optional<double>> seconds{ 140.0 / 60.0, -0.1 };
    const auto taken{ [&](std::uint64_t budget) {
        TheaterWindowStore store{};
        TheaterWindows windows{ store, 0, budget };
        windows.Begin(library);
        windows.Plan(seconds, PlayDirection::Forward);

        // What does not fit is not waited for.
        EXPECT_EQ(windows.HasAhead(10.0), budget == 1);
        std::stop_source stop{};
        std::vector<RunBlock> blocks{};
        for (const WindowJob& job : Finish(store, stop.get_token())) blocks.push_back(job.Block);
        return blocks;
    } };
    EXPECT_EQ(taken(0).size(), 3u);
    EXPECT_EQ(taken(1), (std::vector<RunBlock>{ Wanted(1) }));

    // Room for two: the one needed soonest.
    const auto estimate{ [&](std::size_t block) {
        return static_cast<std::uint64_t>(library->Files[0].Blocks[block].RawBytes * Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte);
    } };
    EXPECT_EQ(taken(estimate(0) + estimate(1)), (std::vector<RunBlock>{ Wanted(1), Wanted(0) }));
}

TEST(TheaterWindowsTests, TheStartIsReadAheadBeforeTheLoopOnlyWhenItFits)
{
    const TemporaryFolder folder{ "Loop" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 0 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 2u);

    // The first run is in the last block and the second is over. In half a second both start again in the first block.
    const std::vector<std::optional<double>> seconds{ 250.0 / 60.0, std::nullopt };
    const std::vector<std::optional<double>> start{ 0.0, 0.0 };
    const auto taken{ [&](std::span<const std::optional<double>> next, std::uint64_t budget) {
        TheaterWindowStore store{};
        TheaterWindows windows{ store, 0, budget };
        windows.Begin(library);
        windows.Plan(seconds, PlayDirection::Forward, 0.0, next, 0.5);
        std::stop_source stop{};
        return Finish(store, stop.get_token());
    } };

    const std::vector<WindowJob> jobs{ taken(start, 0) };
    ASSERT_EQ(jobs.size(), 2u);
    EXPECT_EQ(jobs[0].Block, Wanted(2));
    EXPECT_EQ(jobs[1].Block, Wanted(0));
    EXPECT_EQ(jobs[1].Runs, (std::vector<std::size_t>{ 0, 1 }));
    EXPECT_EQ(taken({}, 0).size(), 1u);
    EXPECT_EQ(taken(start, 1).size(), 1u);
}

TEST(TheaterWindowsTests, TheStartOfTheLoopGoesWhenTheRunsThatPlayNeedTheRoom)
{
    const TemporaryFolder folder{ "LoopRoom" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 1 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 1u);
    const double block{ library->Files[0].Blocks[0].RawBytes * Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte };

    TheaterWindowStore store{};
    TheaterWindows windows{ store, 1, static_cast<std::uint64_t>(2.7 * block) };
    windows.Begin(library);
    const std::vector<std::optional<double>> start{ 0.0 };
    const auto playUntil{ [&](double tick, const std::vector<RunBlock>& blocks) {
        const std::vector<std::optional<double>> seconds{ (tick - 10.0) / 60.0 };
        const auto from{ std::chrono::steady_clock::now() };
        while (std::chrono::steady_clock::now() - from < std::chrono::seconds{ 5 })
        {
            windows.Plan(seconds, PlayDirection::Forward, 0.0, start, 1.0);
            windows.Adopt(std::chrono::milliseconds{ 1 });
            if (windows.Window(0).Blocks == blocks) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
        }
        return false;
    } };
    // In the first half of the second block the first one fits too. Past its end the third is needed, and it does not.
    EXPECT_TRUE(playUntil(110.0, { Wanted(0), Wanted(1) }));
    EXPECT_TRUE(playUntil(199.0, { Wanted(1), Wanted(2) }));
}

TEST(TheaterWindowsTests, ManySeeksDoNotPassTheBudgetAndAlwaysGetTheirBlock)
{
    const TemporaryFolder folder{ "Seeks" };
    const std::filesystem::path index{ WriteTraining(folder) };
    auto library{ std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 1 }, folder.Path)) };
    ASSERT_EQ(library->Runs.size(), 1u);

    std::vector<std::optional<double>> seconds{ 0.0 };
    std::uint64_t block{ 0 };
    {
        TheaterWindowStore store{};
        TheaterWindows windows{ store, 1 };
        windows.Begin(library);
        ASSERT_TRUE(WaitForBlocks(windows, seconds, 0, 1));
        block = windows.HeldBytes();
        EXPECT_GE(block, windows.Bytes());
    }

    constexpr std::size_t workers{ 2 };
    const std::uint64_t budget{ 2 * block };
    TheaterWindowStore store{};
    TheaterWindows windows{ store, workers, budget };
    windows.Begin(library);
    std::uint64_t most{ 0 };
    for (int seek{ 0 }; seek < 400; ++seek)
    {
        // The middle of a block far from the one before: the window lets everything go.
        seconds[0] = (seek % 2 == 0 ? 20.0 : 230.0) / 60.0;
        windows.Plan(seconds, PlayDirection::Forward);
        windows.Adopt(std::chrono::milliseconds{ 1 });
        most = (std::max)(most, windows.HeldBytes());
        // Some wait for their poses, the rest are cut by the next one.
        if (seek % 10 == 0)
        {
            ASSERT_TRUE(WaitForBlocks(windows, seconds, 0, 1)) << seek;
        }
    }
    // Each worker may be one block over: it looks before it reads.
    EXPECT_LE(most, budget + (workers * block * 5 / 4));

    seconds[0].reset();
    windows.Plan(seconds, PlayDirection::Forward);
    const auto start{ std::chrono::steady_clock::now() };
    while (windows.HeldBytes() != 0 && std::chrono::steady_clock::now() - start < std::chrono::seconds{ 5 })
    {
        windows.Adopt(std::chrono::milliseconds{ 1 });
        std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
    }
    EXPECT_EQ(windows.HeldBytes(), 0u);
}

TEST(TheaterBinTests, TheBlocksAreCountedUntilTheyAreFreedAndMayOutliveWhoMadeThem)
{
    using Blam::Layout::Pose::Type::PoseBlock;
    using DevTools::Viewer::Theater::System::TheaterBin;
    const auto make{ [] {
        PoseBlock poses{};
        poses.Objects.resize(100);
        return poses;
    } };

    auto bin{ std::make_unique<TheaterBin>() };
    // Without its thread a block is freed at once.
    bin->Hold(make());
    EXPECT_EQ(bin->Bytes(), 0u);
    bin->Start();
    EXPECT_FALSE(bin->IsBusy());
    {
        const auto expected{ bin->Expect() };
        EXPECT_TRUE(bin->IsBusy());
    }
    EXPECT_FALSE(bin->IsBusy());
    std::shared_ptr<const PoseBlock> last{ bin->Hold(make()) };
    EXPECT_EQ(last->Objects.size(), 100u);
    const std::uint64_t one{ bin->Bytes() };
    EXPECT_GT(one, 0u);

    // Held blocks over the budget are not waited for: nobody is going to free them.
    std::stop_source stop{};
    bin->WaitForRoom(stop.get_token(), one, 1);

    {
        std::vector<std::jthread> threads{};
        for (int thread{ 0 }; thread < 4; ++thread)
        {
            threads.emplace_back([&]() {
                std::vector<std::shared_ptr<const PoseBlock>> held{};
                for (int block{ 0 }; block < 2000; ++block)
                {
                    bin->WaitForRoom(stop.get_token(), one, 20 * one);
                    held.push_back(bin->Hold(make()));
                    if (held.size() < 7) continue;

                    // Half are let go here and half on the thread of the bin.
                    if (block % 2 == 0) held.clear();
                    else bin->Leave({ std::make_move_iterator(held.begin()), std::make_move_iterator(held.end()) });
                    held.clear();
                }
            });
        }
    }
    const auto start{ std::chrono::steady_clock::now() };
    while (bin->Bytes() != one && std::chrono::steady_clock::now() - start < std::chrono::seconds{ 5 }) std::this_thread::yield();
    EXPECT_EQ(bin->Bytes(), one);

    // The bin goes with blocks left in it and one held: that one is freed by whoever lets it go.
    std::vector<std::shared_ptr<const void>> left{};
    for (int block{ 0 }; block < 50; ++block) left.push_back(bin->Hold(make()));
    bin->Leave(std::move(left));
    bin.reset();
    EXPECT_EQ(last->Objects.size(), 100u);
    last.reset();
}

TEST(TheaterWindowsTests, TheCountOfAFrameSaysHowManyRunsWaitForTheirPoses)
{
    Scene scene{};
    scene.Add(RunPhase::Playing, { 1 });
    scene.Add(RunPhase::Pending, {});
    scene.Add(RunPhase::Pending, {});
    scene.Add(RunPhase::Missing, {});
    scene.Add(RunPhase::Ended, {});
    const auto playback{ CountPlayback(scene.Build()) };
    EXPECT_EQ(playback.Playing, 1u);
    EXPECT_EQ(playback.Pending, 2u);
    EXPECT_EQ(playback.Missing, 1u);
    EXPECT_EQ(playback.Ended, 1u);
}

TEST(TheaterPaceTests, AnEvenClockIsAtOneAndAJumpIsCounted)
{
    using DevTools::Viewer::Theater::Type::PaceSample;
    using DevTools::Viewer::Theater::Type::TheaterPace;

    // Sixty frames of 16 ms at x8: every one moves the clock by 8 times its time.
    std::vector<PaceSample> samples{ PaceSample{} };
    for (int frame{ 1 }; frame <= 60; ++frame) samples.push_back({ .Milliseconds = 16.0, .Seconds = 0.128 * frame, .IsNew = true });
    const TheaterPace even{ DevTools::Viewer::Theater::System::MeasurePace(samples, 8.0) };
    EXPECT_EQ(even.Frames, 60u);
    EXPECT_NEAR(even.GhostFramesPerSecond, 62.5, 0.001);
    EXPECT_NEAR(even.Step.Median, 1.0, 1e-9);
    EXPECT_NEAR(even.Step.Worst, 1.0, 1e-9);
    EXPECT_NEAR(even.Interval.Worst, 16.0, 1e-9);
    EXPECT_EQ(even.Still + even.Uneven + even.Pending, 0u);

    // One frame shows nothing new and waited, and the next moves twice.
    samples[30].Seconds = samples[29].Seconds;
    samples[30].IsNew = false;
    samples[30].IsPending = true;
    const TheaterPace jump{ DevTools::Viewer::Theater::System::MeasurePace(samples, 8.0) };
    EXPECT_EQ(jump.Still, 1u);
    EXPECT_EQ(jump.Uneven, 1u);
    EXPECT_EQ(jump.Pending, 1u);
    EXPECT_NEAR(jump.Step.Worst, 2.0, 1e-9);
    EXPECT_NEAR(jump.Interval.Worst, 32.0, 1e-9);

    EXPECT_EQ(DevTools::Viewer::Theater::System::MeasurePace(std::vector<PaceSample>{ PaceSample{} }, 1.0).Frames, 0u);
}

TEST(TheaterPaceTests, TheTimeOfAFrameDoesNotFollowAHitch)
{
    using DevTools::Viewer::Theater::System::SmoothSeconds;

    EXPECT_EQ(SmoothSeconds({}), 0.0);
    EXPECT_NEAR(SmoothSeconds(std::vector<double>{ 0.02 }), 0.02, 1e-12);

    // A second at 60 frames a second whose Present comes a little early and late in turn, with a hitch.
    std::vector<double> times{};
    for (int frame{ 0 }; frame < 32; ++frame) times.push_back((1.0 / 60.0) + (frame % 2 == 0 ? 0.001 : -0.001));
    const double steady{ SmoothSeconds(times) };
    EXPECT_NEAR(steady, 1.0 / 60.0, 1e-9);
    times[10] = 0.25;
    EXPECT_NEAR(SmoothSeconds(times), steady, 0.0002);
}