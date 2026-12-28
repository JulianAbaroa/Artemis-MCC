#include <gtest/gtest.h>

import Common.Engine.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import Tests.Support.Bench;
import Tests.Support.Pose;
import std;

// The player of the theater (P5 of Diseno/27, DA0430): the .gidx read, the runs chosen and found in .gpose files written in memory, their poses read
// (versions 1 and 2), the clock and the poses between two samples.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;
    namespace Theater = Blam::Runtime::Theater::System;

    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseAppearance;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Blam::Layout::Pose::Type::PoseFileInfo;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseWriterState;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Index::IndexFile;
    using Blam::Runtime::Theater::Type::Run::PlayOptions;
    using Blam::Runtime::Theater::Type::Run::PlayDirection;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunBlocksNeeded;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunSelection;
    using Blam::Runtime::Theater::Type::Run::RunScope;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using Tests::Support::Bench::Micros;
    using Tests::Support::Pose::AngleBetween;
    using Tests::Support::Pose::NodeOf;
    using Tests::Support::Pose::RotationOf;
    using Tests::Support::Pose::ToVersion1;

    using Common::Engine::Type::k_NoHandle;

    constexpr std::uint32_t k_Pid{ 4242 };
    constexpr std::uint32_t k_Match{ 7 };
    constexpr std::uint32_t k_Map{ 0x10 };
    constexpr std::uint32_t k_Period{ 2 };

    // The agent of the runs, another player, and their objects.
    constexpr std::uint32_t k_Agent{ 0x00010001 };
    constexpr std::uint32_t k_Other{ 0x00020002 };
    constexpr std::uint32_t k_Biped{ 0xE0010001 };
    constexpr std::uint32_t k_Rifle{ 0xE0020002 };
    constexpr std::uint32_t k_Hog{ 0xE0030003 };
    constexpr std::uint32_t k_Flag{ 0xE0040004 };
    constexpr std::uint32_t k_OtherBiped{ 0xE0050005 };
    constexpr std::uint32_t k_LooseFlag{ 0xE0060006 };

    constexpr std::string_view k_Header{ "#gidx\t1\tctf_run\nepisode\tupdate\tpid\tmatch_id\ttick_start\ttick_end\tplayer\treturn\ttook\tcaptured\tterminated\n" };

    auto Identity() -> std::array<float, 9>
    {
        return { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    }

    // return: An object of two nodes, its root at (x, y, z) and the second node one unit above, turned by angle radians about z.
    auto Body(std::uint32_t handle, std::uint32_t owner, std::uint32_t parent, PoseRole role, float x, float y, float z, double angle = 0.0) -> PoseObject
    {
        const std::array<float, 9> rotation{ RotationOf(0.0, 0.0, std::sin(angle / 2.0), std::cos(angle / 2.0)) };
        return PoseObject{ .Handle = handle, .OwnerPlayer = owner, .ParentHandle = parent, .Role = role, .Team = 1, .DefinitionIndex = handle & 0xFFFF,
            .Nodes = { NodeOf(rotation, x, y, z), NodeOf(rotation, x, y, z + 1.0f) },
            .Appearance = PoseAppearance{ .Colors = { static_cast<std::uint8_t>(handle) }, .Regions = { 1 } } };
    }

    // return: A frame of the match where the agent walks along x at 0.1 wu per tick (turning 0.01 rad per tick) with a rifle and the flag, and
    // the other player stands still with a flag on the ground.
    auto WalkFrame(std::uint32_t tick, std::uint32_t matchId = k_Match) -> QuantizedPoseFrame
    {
        const float x{ 0.1f * static_cast<float>(tick) };
        const double angle{ 0.01 * static_cast<double>(tick) };
        PoseFrame frame{ .MatchId = matchId, .GameTick = tick, .MapId = k_Map };
        frame.Objects.push_back(Body(k_Biped, k_Agent, k_NoHandle, PoseRole::Biped, x, 0.0f, 0.0f, angle));
        PoseObject rifle{ Body(k_Rifle, k_Agent, k_Biped, PoseRole::Child, x + 0.3f, 0.0f, 0.5f, angle) };
        rifle.Part = PosePart::UnequippedWeapon;
        frame.Objects.push_back(std::move(rifle));
        frame.Objects.push_back(Body(k_OtherBiped, k_Other, k_NoHandle, PoseRole::Biped, 50.0f, 50.0f, 0.0f));
        frame.Objects.push_back(Body(k_Flag, k_NoHandle, k_Biped, PoseRole::World, x, 0.0f, 1.5f));
        frame.Objects.push_back(Body(k_LooseFlag, k_NoHandle, k_NoHandle, PoseRole::World, 10.0f, 10.0f, 0.0f));
        return Codec::Quantize(frame);
    }

    // return: The frames every k_Period ticks from first to last, both included.
    auto WalkFrames(std::uint32_t first, std::uint32_t last, std::string_view variant = "Arena", std::uint64_t hash = 0xA1) -> std::vector<QuantizedPoseFrame>
    {
        std::vector<QuantizedPoseFrame> frames{};
        for (std::uint32_t tick{ first }; tick <= last; tick += k_Period)
        {
            QuantizedPoseFrame frame{ WalkFrame(tick) };
            frame.MapVariantName = variant;
            frame.MapVariantHash = hash;
            frames.push_back(std::move(frame));
        }
        return frames;
    }

    // A .gpose written in memory, one block per group of frames, and what OpenReader gives for it.
    struct File
    {
        std::string Bytes{};
        PoseWriterState Written{};
        PoseReaderState State{};
    };

    auto Open(File& file) -> void
    {
        std::istringstream stream{ file.Bytes };
        file.State = {};
        EXPECT_EQ(Codec::OpenReader(stream, file.State), "");
    }

    auto WriteFile(std::uint32_t pid, const std::vector<std::vector<QuantizedPoseFrame>>& blocks) -> File
    {
        File file{};
        std::ostringstream stream{};
        Codec::WriteFileHeader(stream, file.Written, PoseFileInfo{ .Pid = pid, .StartUnixSeconds = 1'700'000'000, .SampleEveryTicks = k_Period });
        for (const auto& block : blocks)
        {
            for (const QuantizedPoseFrame& frame : block) Codec::WriteFrame(stream, file.Written, frame);
            Codec::Flush(stream, file.Written);
        }
        Codec::WriteFooter(stream, file.Written);

        file.Bytes = stream.str();
        Open(file);
        return file;
    }

    auto Entry(std::uint64_t episode, std::uint32_t tickStart, std::uint32_t tickEnd, float value = 1.0f) -> IndexEntry
    {
        return IndexEntry{ .Episode = episode, .Update = episode, .Pid = k_Pid, .MatchId = k_Match, .TickStart = tickStart, .TickEnd = tickEnd,
            .Player = k_Agent, .Return = value };
    }

    // return: The window of a run made of the shares of some of its blocks, in any order.
    auto MakeWindow(const RunLocation& run, std::span<const PoseReaderState> files, std::vector<RunShare> shares) -> RunRecording
    {
        RunRecording window{ .Location = run, .IsWindow = true };
        for (RunShare& share : shares) Theater::ExtendWindow(window, files, std::move(share));
        return window;
    }

    // return: The recordings of the runs read from the files, each with all its blocks and as a whole run (not a window).
    auto Read(const std::vector<RunLocation>& runs, std::vector<File>& files) -> std::vector<RunRecording>
    {
        std::vector<PoseReaderState> states{};
        for (const File& file : files) states.push_back(file.State);

        std::vector<RunRecording> recordings{};
        for (const RunLocation& run : runs)
        {
            std::vector<RunShare> shares{};
            const std::array<const RunLocation*, 1> alone{ &run };
            for (const RunBlock& block : run.Blocks)
            {
                std::istringstream stream{ files[block.File].Bytes };
                std::vector<RunShare> given{ Theater::DistributeBlock(std::make_shared<const PoseBlock>(Codec::ReadPoses(stream, states[block.File], block.Block)), block, alone) };
                shares.push_back(std::move(given.front()));
            }

            RunRecording recording{ MakeWindow(run, states, std::move(shares)) };
            recording.IsWindow = false;
            recording.Covered.clear();
            recordings.push_back(std::move(recording));
        }
        return recordings;
    }

    // Expects the objects of the two samples to have the same values.
    auto ExpectSameObjects(const RunSample& made, const RunSample& expected) -> void
    {
        ASSERT_EQ(made.Objects.size(), expected.Objects.size());
        for (std::size_t index{ 0 }; index < made.Objects.size(); ++index)
        {
            const PoseBlockObject& a{ *made.Objects[index] };
            const PoseBlockObject& b{ *expected.Objects[index] };
            EXPECT_EQ(a.Handle, b.Handle);
            EXPECT_EQ(a.OwnerPlayer, b.OwnerPlayer);
            EXPECT_EQ(a.ParentHandle, b.ParentHandle);
            EXPECT_EQ(a.Role, b.Role);
            EXPECT_EQ(a.Part, b.Part);
            EXPECT_EQ(a.Team, b.Team);
            EXPECT_EQ(a.DefinitionIndex, b.DefinitionIndex);
            EXPECT_TRUE(std::ranges::equal(a.Positions, b.Positions));
            EXPECT_TRUE(std::ranges::equal(a.Rotations, b.Rotations));
            EXPECT_TRUE(std::ranges::equal(a.Scales, b.Scales));
        }
    }

    auto Find(const RunPose& pose, std::uint32_t handle) -> const PoseObject*
    {
        const auto found{ std::ranges::find(pose.Objects, handle, &PoseObject::Handle) };
        return found == pose.Objects.end() ? nullptr : &*found;
    }

    // return: The angle about z of the rotation of a node (the image of x).
    auto Heading(const BoneMatrix& node) -> double
    {
        return std::atan2(node.Rotation[1], node.Rotation[0]);
    }

    // return: The single run of the entry in the file, read.
    auto RecordingOf(const IndexEntry& entry, std::vector<File>& files) -> RunRecording
    {
        std::vector<PoseReaderState> states{};
        for (const File& file : files) states.push_back(file.State);
        const std::vector<RunRecording> recordings{ Read({ Theater::LocateRun(states, entry) }, files) };
        return recordings.front();
    }

    constexpr double k_Seconds{ 1.0 / 60.0 };

    // return: What the runs take from one block of the file, as DistributeBlock shares it out.
    auto ShareOf(File& file, const RunBlock& where, std::span<const RunLocation* const> runs) -> std::vector<RunShare>
    {
        std::istringstream stream{ file.Bytes };
        return Theater::DistributeBlock(std::make_shared<const PoseBlock>(Codec::ReadPoses(stream, file.State, where.Block)), where, runs);
    }

    // return: The entry of the other player (k_Other), whose only object is its biped.
    auto OtherEntry(std::uint64_t episode, std::uint32_t tickStart, std::uint32_t tickEnd) -> IndexEntry
    {
        IndexEntry entry{ Entry(episode, tickStart, tickEnd) };
        entry.Player = k_Other;
        return entry;
    }

    // return: The window of the run with the blocks at these positions of the run.
    auto WindowOf(File& file, const RunLocation& run, std::initializer_list<std::size_t> positions) -> RunRecording
    {
        std::vector<RunShare> shares{};
        const std::array<const RunLocation*, 1> alone{ &run };
        for (const std::size_t position : positions)
        {
            std::vector<RunShare> given{ ShareOf(file, run.Blocks[position], alone) };
            shares.push_back(std::move(given.front()));
        }
        return MakeWindow(run, std::vector<PoseReaderState>{ file.State }, std::move(shares));
    }
}

TEST(TheaterIndexTests, AnIndexAsThePythonWritesItIsRead)
{
    const std::string text{ std::string{ k_Header } + "12\t3\t4242\t7\t100\t460\t0x0001000A\t-1.2500\t1\t0\t1\n" +
        "13\t3\t4242\t8\t500\t900\t0xFFFFFFFF\t0.0000\t0\t1\t0\textra\n" };
    const IndexFile file{ Theater::ParseIndex(text) };

    ASSERT_EQ(file.Reason, "");
    EXPECT_EQ(file.TrainingName, "ctf_run");
    ASSERT_EQ(file.Entries.size(), 2u);
    const IndexEntry& first{ file.Entries[0] };
    EXPECT_EQ(first.Episode, 12u);
    EXPECT_EQ(first.Update, 3u);
    EXPECT_EQ(first.Pid, 4242u);
    EXPECT_EQ(first.MatchId, 7u);
    EXPECT_EQ(first.TickStart, 100u);
    EXPECT_EQ(first.TickEnd, 460u);
    EXPECT_EQ(first.Player, 0x0001000Au);
    EXPECT_FLOAT_EQ(first.Return, -1.25f);
    EXPECT_TRUE(first.Took);
    EXPECT_FALSE(first.Captured);
    EXPECT_TRUE(first.Terminated);
    EXPECT_EQ(file.Entries[1].Player, 0xFFFFFFFFu);
    EXPECT_TRUE(file.Entries[1].Captured);
}

TEST(TheaterIndexTests, LinesEndedByCrLfAndAnIndexWithoutEntriesAreRead)
{
    std::string text{ k_Header };
    std::string crlf{};
    for (const char character : std::string{ k_Header } + "1\t1\t1\t1\t1\t2\tABC\t0.5\t0\t0\t0\n")
    {
        if (character == '\n') crlf += '\r';
        crlf += character;
    }

    EXPECT_EQ(Theater::ParseIndex(text).Reason, "");
    EXPECT_TRUE(Theater::ParseIndex(text).Entries.empty());
    const IndexFile file{ Theater::ParseIndex(crlf) };
    ASSERT_EQ(file.Reason, "");
    ASSERT_EQ(file.Entries.size(), 1u);
    EXPECT_EQ(file.Entries[0].Player, 0xABCu);
}

TEST(TheaterIndexTests, TheMapOfTheEpisodeIsAnOptionalLastColumn)
{
    const std::string columns{ "episode\tupdate\tpid\tmatch_id\ttick_start\ttick_end\tplayer\treturn\ttook\tcaptured\tterminated" };
    const std::string line{ "1\t1\t1\t1\t1\t2\t0x1\t0.5\t0\t0\t0" };

    const IndexFile named{ Theater::ParseIndex("#gidx\t1\trun\n" + columns + "\tmap\n" + line + "\tMap C1\n" + line + "\t\n" + line + "\n") };
    EXPECT_EQ(named.Reason, "");
    ASSERT_EQ(named.Entries.size(), 3u);
    EXPECT_EQ(named.Entries[0].MapVariantName, "Map C1");
    EXPECT_EQ(named.Entries[1].MapVariantName, "");
    EXPECT_EQ(named.Entries[2].MapVariantName, "");

    // Without the column an extra field says nothing, and no other column may follow.
    const IndexFile unnamed{ Theater::ParseIndex("#gidx\t1\trun\n" + columns + "\n" + line + "\tMap C1\n") };
    ASSERT_EQ(unnamed.Entries.size(), 1u);
    EXPECT_EQ(unnamed.Entries[0].MapVariantName, "");
    EXPECT_TRUE(Theater::ParseIndex("#gidx\t1\trun\n" + columns + "\tother\n").Reason.starts_with("line 2"));
}

TEST(TheaterIndexTests, WhatIsNotTheFormatIsRefusedWithItsLine)
{
    const std::string columns{ "episode\tupdate\tpid\tmatch_id\ttick_start\ttick_end\tplayer\treturn\ttook\tcaptured\tterminated\n" };
    const std::vector<std::pair<std::string, std::string>> cases{
        { "", "line 1" },
        { "#gidx\t2\trun\n" + columns, "line 1" },
        { "#gpose\t1\trun\n" + columns, "line 1" },
        { "#gidx\t1\n" + columns, "line 1" },
        { "#gidx\t1\trun\n", "line 2" },
        { "#gidx\t1\trun\nepisode\tupdate\n", "line 2" },
        { std::string{ k_Header } + "1\t1\t1\t1\t1\t2\t0x1\t0.5\t0\t0\n", "line 3: 10 fields" },
        { std::string{ k_Header } + "1\t1\t1\t1\t1\t2\t0x1\t0.5\t0\t0\t0\n\n", "line 4" },
        { std::string{ k_Header } + "1\t1\t-1\t1\t1\t2\t0x1\t0.5\t0\t0\t0\n", "line 3: pid" },
        { std::string{ k_Header } + "1\t1\t1\t1\t1\t2\t0xG1\t0.5\t0\t0\t0\n", "line 3: player" },
        { std::string{ k_Header } + "1\t1\t1\t1\t1\t2\t0x1\tnan\t0\t0\t0\n", "line 3: return" },
        { std::string{ k_Header } + "1\t1\t1\t1\t1\t2\t0x1\t0.5\t2\t0\t0\n", "line 3: took" },
        { std::string{ k_Header } + "1\t1\t1\t1\t4294967296\t2\t0x1\t0.5\t0\t0\t0\n", "line 3: tick_start" } };

    for (const auto& [text, reason] : cases)
    {
        const IndexFile file{ Theater::ParseIndex(text) };
        EXPECT_TRUE(file.Reason.starts_with(reason)) << text << " gave '" << file.Reason << "'";
        EXPECT_TRUE(file.Entries.empty()) << text;
    }
}

TEST(TheaterRunTests, ARunIsFoundInTheBlocksOfItsProcessAndMatch)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198), WalkFrames(200, 298) }));
    files.push_back(WriteFile(k_Pid + 1, { WalkFrames(0, 298) }));
    const std::vector<PoseReaderState> states{ files[0].State, files[1].State };

    const RunLocation run{ Theater::LocateRun(states, Entry(1, 120, 210)) };
    EXPECT_EQ(run.Blocks, (std::vector<RunBlock>{ { 0, 1 }, { 0, 2 } }));
    EXPECT_TRUE(run.IsComplete);
    EXPECT_FALSE(run.IsAmbiguous);
    EXPECT_EQ(run.MapId, k_Map);
    EXPECT_EQ(run.MapVariantName, "Arena");
    EXPECT_EQ(run.MapVariantHash, 0xA1u);
    EXPECT_EQ(run.SampleEveryTicks, k_Period);

    // A run that starts one sample after a block ends still takes that block for the sample before its first tick.
    EXPECT_EQ(Theater::LocateRun(states, Entry(2, 100, 150)).Blocks, (std::vector<RunBlock>{ { 0, 0 }, { 0, 1 } }));

    // The map of the index goes before the one of the blocks.
    IndexEntry named{ Entry(5, 120, 210) };
    named.MapVariantName = "Map C1";
    EXPECT_EQ(Theater::LocateRun(states, named).MapVariantName, "Map C1");

    // Past the poses: the blocks it has are taken but the run is not complete.
    const RunLocation late{ Theater::LocateRun(states, Entry(3, 250, 400)) };
    EXPECT_EQ(late.Blocks, (std::vector<RunBlock>{ { 0, 2 } }));
    EXPECT_FALSE(late.IsComplete);

    IndexEntry otherMatch{ Entry(4, 120, 210) };
    otherMatch.MatchId = k_Match + 1;
    EXPECT_TRUE(Theater::LocateRun(states, otherMatch).Blocks.empty());
}

TEST(TheaterRunTests, TheSameTicksInAnotherFileOfTheSamePidAreAmbiguous)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98) }));
    files.push_back(WriteFile(k_Pid, { WalkFrames(50, 150) }));
    const std::vector<PoseReaderState> states{ files[0].State, files[1].State };

    const RunLocation run{ Theater::LocateRun(states, Entry(1, 10, 140)) };
    EXPECT_TRUE(run.IsAmbiguous);
    EXPECT_EQ(run.Blocks, (std::vector<RunBlock>{ { 0, 0 } }));
    EXPECT_FALSE(run.IsComplete);
}

TEST(TheaterRunTests, RunsAreChosenByUpdateOutcomePlayerAndMapVariantAndTheBestComeFirst)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98, "Arena", 0xA1), WalkFrames(100, 198, "Other", 0xB2), WalkFrames(200, 298, "", 0) }));
    const std::vector<PoseReaderState> states{ files[0].State };

    std::vector<IndexEntry> entries{ Entry(1, 10, 90, 1.0f), Entry(2, 110, 190, 5.0f), Entry(3, 210, 290, 3.0f), Entry(4, 10, 90, 5.0f),
        Entry(5, 400, 500, 9.0f), Entry(6, 90, 10, 9.0f) };
    entries[0].Took = true;
    entries[1].Took = true;
    entries[1].Captured = true;
    entries[3].Player = k_Other;

    const auto episodes{ [](const RunSelection& selection)
        {
            std::vector<std::uint64_t> list{};
            for (const RunLocation& run : selection.Runs) list.push_back(run.Entry.Episode);
            return list;
        } };

    const RunSelection all{ Theater::SelectRuns(entries, states, {}) };
    EXPECT_EQ(episodes(all), (std::vector<std::uint64_t>{ 1, 2, 3, 4 }));
    EXPECT_EQ(all.WithoutPoses, 1u);
    EXPECT_EQ(all.Invalid, 1u);
    EXPECT_EQ(all.Filtered, 0u);

    const RunSelection best{ Theater::SelectRuns(entries, states, RunFilter{ .Best = 3 }) };
    EXPECT_EQ(episodes(best), (std::vector<std::uint64_t>{ 2, 4, 3 }));

    const RunSelection range{ Theater::SelectRuns(entries, states, RunFilter{ .FirstUpdate = 2, .LastUpdate = 3 }) };
    EXPECT_EQ(episodes(range), (std::vector<std::uint64_t>{ 2, 3 }));
    EXPECT_EQ(range.Filtered, 3u);

    EXPECT_EQ(episodes(Theater::SelectRuns(entries, states, RunFilter{ .Outcome = RunOutcome::Took })), (std::vector<std::uint64_t>{ 1, 2 }));
    EXPECT_EQ(episodes(Theater::SelectRuns(entries, states, RunFilter{ .Outcome = RunOutcome::Captured })), (std::vector<std::uint64_t>{ 2 }));
    EXPECT_EQ(episodes(Theater::SelectRuns(entries, states, RunFilter{ .Player = k_Other })), (std::vector<std::uint64_t>{ 4 }));

    const RunSelection byHash{ Theater::SelectRuns(entries, states, RunFilter{ .MapVariantHash = 0xA1, .MapVariantName = "Other" }) };
    EXPECT_EQ(episodes(byHash), (std::vector<std::uint64_t>{ 1, 4 }));
    EXPECT_EQ(byHash.OtherMapVariant, 2u);

    // Episode 3 was played where the poses do not say the map variant: no filter keeps it.
    const RunSelection byName{ Theater::SelectRuns(entries, states, RunFilter{ .MapVariantName = "Other" }) };
    EXPECT_EQ(episodes(byName), (std::vector<std::uint64_t>{ 2 }));
    EXPECT_EQ(byName.OtherMapVariant, 3u);

    // Asked to keep them, the runs that do not say the map variant stay.
    const RunSelection unknownKept{ Theater::SelectRuns(entries, states, RunFilter{ .MapVariantName = "Other", .IsUnknownKept = true }) };
    EXPECT_EQ(episodes(unknownKept), (std::vector<std::uint64_t>{ 2, 3 }));
    EXPECT_EQ(unknownKept.OtherMapVariant, 2u);

    // A run with a hash but no name is unknown to a filter by name.
    std::vector<File> hashOnly{};
    hashOnly.push_back(WriteFile(k_Pid, { WalkFrames(0, 98, "", 0xC3) }));
    const std::vector<PoseReaderState> hashOnlyStates{ hashOnly[0].State };
    const std::vector<IndexEntry> first{ Entry(1, 10, 90, 1.0f) };
    EXPECT_EQ(episodes(Theater::SelectRuns(first, hashOnlyStates, RunFilter{ .MapVariantName = "Other", .IsUnknownKept = true })),
        (std::vector<std::uint64_t>{ 1 }));
    EXPECT_TRUE(Theater::SelectRuns(first, hashOnlyStates, RunFilter{ .MapVariantName = "Other" }).Runs.empty());
}

TEST(TheaterRunTests, TheObjectsOfTheAgentAreReadWithTheFlagItCarriesAndItsVehicle)
{
    PoseFrame riding{ .MatchId = k_Match, .GameTick = 20, .MapId = k_Map };
    riding.Objects.push_back(Body(k_Biped, k_Agent, k_Hog, PoseRole::Biped, 1.0f, 0.0f, 0.0f));
    riding.Objects.push_back(Body(k_OtherBiped, k_Other, k_Hog, PoseRole::Biped, 1.0f, 1.0f, 0.0f));
    riding.Objects.push_back(Body(k_Hog, k_Other, k_NoHandle, PoseRole::Parent, 1.0f, 0.5f, 0.0f));
    riding.Objects.push_back(Body(k_LooseFlag, k_NoHandle, k_OtherBiped, PoseRole::World, 1.0f, 1.0f, 1.0f));

    std::vector<QuantizedPoseFrame> frames{ WalkFrames(0, 18) };
    frames.push_back(Codec::Quantize(riding));
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { frames }));

    const RunRecording recording{ RecordingOf(Entry(1, 4, 20), files) };
    EXPECT_TRUE(recording.Errors.empty());
    ASSERT_EQ(recording.Samples.size(), 10u);
    EXPECT_EQ(recording.Samples.front().GameTick, 2u);
    EXPECT_EQ(recording.Samples.back().GameTick, 20u);

    std::vector<std::uint32_t> walking{};
    for (const auto& object : recording.Samples.front().Objects)
    {
        walking.push_back(object->Handle);
    }
    EXPECT_EQ(walking, (std::vector<std::uint32_t>{ k_Biped, k_Rifle, k_Flag }));

    std::vector<std::uint32_t> inVehicle{};
    for (const auto& object : recording.Samples.back().Objects) inVehicle.push_back(object->Handle);
    EXPECT_EQ(inVehicle, (std::vector<std::uint32_t>{ k_Biped, k_Hog }));
}

TEST(TheaterRunTests, WhatTheGameDidNotDrawIsInNoRunOnlyWhileItWasHidden)
{
    // The agent drives from tick 4 to 8 with its rifle put away, and something hangs from the rifle.
    constexpr std::uint32_t k_Scope{ 0xE0070007 };
    std::vector<QuantizedPoseFrame> frames{};
    for (std::uint32_t tick{ 0 }; tick <= 12; tick += k_Period)
    {
        const bool isDriving{ tick >= 4 && tick <= 8 };
        PoseFrame frame{ .MatchId = k_Match, .GameTick = tick, .MapId = k_Map };
        frame.Objects.push_back(Body(k_Biped, k_Agent, isDriving ? k_Hog : k_NoHandle, PoseRole::Biped, 1.0f, 0.0f, 0.0f));
        PoseObject rifle{ Body(k_Rifle, k_Agent, k_Biped, PoseRole::Child, 1.0f, 0.0f, 0.5f) };
        rifle.IsHidden = isDriving;
        frame.Objects.push_back(std::move(rifle));
        frame.Objects.push_back(Body(k_Scope, k_Agent, k_Rifle, PoseRole::Child, 1.0f, 0.0f, 0.6f));
        frame.Objects.push_back(Body(k_Hog, k_Agent, k_NoHandle, PoseRole::Parent, 1.0f, 0.5f, 0.0f));
        PoseObject loose{ Body(k_LooseFlag, k_NoHandle, k_NoHandle, PoseRole::World, 9.0f, 9.0f, 0.0f) };
        loose.IsHidden = isDriving;
        frame.Objects.push_back(std::move(loose));
        frames.push_back(Codec::Quantize(frame));
    }
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { frames }));

    const std::vector<PoseReaderState> states{ files[0].State };
    RunLocation agent{ Theater::LocateRun(states, Entry(1, 2, 10)) };
    RunLocation player{ agent };
    player.Scope = RunScope::FilmPlayer;
    RunLocation world{ agent };
    world.Scope = RunScope::FilmWorld;

    const std::array<const RunLocation*, 3> runs{ &agent, &player, &world };
    const std::vector<RunShare> shares{ ShareOf(files[0], { 0, 0 }, runs) };
    const auto handlesAt{ [&shares](std::size_t run, std::size_t sample) {
        std::vector<std::uint32_t> handles{};
        for (const PoseBlockObject* object : shares[run].Samples[sample].Objects) handles.push_back(object->Handle);
        return handles; } };
    for (std::size_t run{ 0 }; run < runs.size(); ++run) ASSERT_EQ(shares[run].Samples.size(), frames.size());
    for (std::size_t sample{ 0 }; sample < frames.size(); ++sample)
    {
        const bool isDriving{ sample >= 2 && sample <= 4 };
        const std::vector<std::uint32_t> armed{ k_Biped, k_Rifle, k_Scope };
        EXPECT_EQ(handlesAt(1, sample), isDriving ? std::vector<std::uint32_t>{ k_Biped } : armed) << sample;
        EXPECT_EQ(handlesAt(2, sample), isDriving ? std::vector<std::uint32_t>{ k_Hog } : (std::vector<std::uint32_t>{ k_Hog, k_LooseFlag })) << sample;
    }
    EXPECT_EQ(handlesAt(0, 3), (std::vector<std::uint32_t>{ k_Biped, k_Hog }));
}

TEST(TheaterRunTests, AnObjectOfAMomentGoesAfterTheOnesThatStay)
{
    std::vector<QuantizedPoseFrame> frames{};
    for (std::uint32_t tick{ 0 }; tick <= 12; tick += k_Period)
    {
        PoseFrame frame{ .MatchId = k_Match, .GameTick = tick, .MapId = k_Map };
        // A grenade in the place of the table that comes before the others.
        if (tick == 6) frame.Objects.push_back(Body(k_Rifle, k_NoHandle, k_NoHandle, PoseRole::World, 3.0f, 3.0f, 0.0f));
        frame.Objects.push_back(Body(k_LooseFlag, k_NoHandle, k_NoHandle, PoseRole::World, 9.0f, 9.0f, 0.0f));
        frame.Objects.push_back(Body(k_Hog, k_NoHandle, k_NoHandle, PoseRole::World, 1.0f, 0.5f, 0.0f));
        frames.push_back(Codec::Quantize(frame));
    }
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { frames }));

    const std::vector<PoseReaderState> states{ files[0].State };
    RunLocation world{ Theater::LocateRun(states, Entry(1, 2, 10)) };
    world.Scope = RunScope::FilmWorld;
    const std::array<const RunLocation*, 1> runs{ &world };
    const std::vector<RunShare> shares{ ShareOf(files[0], { 0, 0 }, runs) };
    ASSERT_EQ(shares[0].Samples.size(), frames.size());
    for (const RunSample& sample : shares[0].Samples)
    {
        std::vector<std::uint32_t> handles{};
        for (const PoseBlockObject* object : sample.Objects) handles.push_back(object->Handle);
        std::vector<std::uint32_t> expected{ k_LooseFlag, k_Hog };
        if (sample.GameTick == 6) expected.push_back(k_Rifle);
        EXPECT_EQ(handles, expected) << sample.GameTick;
    }
}

TEST(TheaterRunTests, AVersion1FileIsReadAsTheSameRunWithoutItsMapVariant)
{
    // A version 1 file has no part: the role byte of a child is the bare role, so the frames turned into one carry none (GL1).
    const auto withoutParts{ [](std::vector<QuantizedPoseFrame> frames) {
        for (QuantizedPoseFrame& frame : frames)
        {
            for (auto& object : frame.Objects) object.Part = PosePart::Unknown;
        }
        return frames;
    } };
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { withoutParts(WalkFrames(0, 98)), withoutParts(WalkFrames(100, 198)) }));
    const RunRecording modern{ RecordingOf(Entry(1, 50, 150), files) };

    File old{ .Bytes = ToVersion1(files[0].Bytes, files[0].Written, true) };
    Open(old);
    EXPECT_EQ(old.State.Info.Version, 1u);
    std::vector<File> oldFiles{ old };
    const RunRecording legacy{ RecordingOf(Entry(1, 50, 150), oldFiles) };

    EXPECT_EQ(legacy.Location.Blocks, modern.Location.Blocks);
    EXPECT_EQ(legacy.Location.MapVariantHash, 0u);
    EXPECT_EQ(legacy.Location.MapVariantName, "");
    ASSERT_EQ(legacy.Samples.size(), modern.Samples.size());
    for (std::size_t index{ 0 }; index < legacy.Samples.size(); ++index)
    {
        EXPECT_EQ(legacy.Samples[index].GameTick, modern.Samples[index].GameTick);
        ExpectSameObjects(legacy.Samples[index], modern.Samples[index]);
    }
}

TEST(TheaterRunTests, ABlockThatCannotBeReadIsAnErrorAndTheOthersAreKept)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198) }));
    const RunLocation run{ Theater::LocateRun(std::vector<PoseReaderState>{ files[0].State }, Entry(1, 50, 150)) };

    // The first block is broken in the middle of its zstd frame.
    const auto& first{ files[0].State.Blocks[0] };
    files[0].Bytes[first.Offset + 140] ^= 0x5A;
    files[0].Bytes[first.Offset + 141] ^= 0x5A;
    const std::vector<RunRecording> recordings{ Read({ run }, files) };

    ASSERT_EQ(recordings.size(), 1u);
    EXPECT_EQ(recordings[0].Errors.size(), 1u);
    ASSERT_FALSE(recordings[0].Samples.empty());
    EXPECT_EQ(recordings[0].Samples.front().GameTick, 100u);

    // Neither block could be read at all (no stream): both are errors, and the window says nothing is waited for.
    std::vector<RunShare> failed{};
    const std::array<const RunLocation*, 1> alone{ &run };
    for (const RunBlock& block : run.Blocks)
    {
        PoseBlock unread{};
        unread.Reason = "no stream";
        failed.push_back(std::move(Theater::DistributeBlock(std::make_shared<const PoseBlock>(std::move(unread)), block, alone).front()));
    }
    const RunRecording withoutStream{ MakeWindow(run, std::vector<PoseReaderState>{ files[0].State }, std::move(failed)) };
    EXPECT_EQ(withoutStream.Errors.size(), 2u);
    EXPECT_TRUE(withoutStream.Samples.empty());
    EXPECT_EQ(withoutStream.Blocks.size(), 2u);
    EXPECT_NE(Theater::PoseAt(withoutStream, 0.5).Phase, RunPhase::Pending);
}

TEST(TheaterPlayTests, BetweenTwoSamplesTheObjectsAreBlended)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98) }));
    const RunRecording recording{ RecordingOf(Entry(1, 10, 90), files) };

    // Tick 10.5: half way between the samples of ticks 10 and 12 is 11, so a quarter of the way is 10.5.
    const RunPose pose{ Theater::PoseAt(recording, 0.5 * k_Seconds) };
    EXPECT_EQ(pose.Phase, RunPhase::Playing);
    EXPECT_DOUBLE_EQ(pose.GameTick, 10.5);
    EXPECT_EQ(pose.Blended, 3u);
    EXPECT_EQ(pose.Held, 0u);

    const PoseObject* biped{ Find(pose, k_Biped) };
    ASSERT_NE(biped, nullptr);
    ASSERT_EQ(biped->Nodes.size(), 2u);
    EXPECT_NEAR(biped->Nodes[0].Translation[0], 1.05, 1e-3);
    EXPECT_NEAR(biped->Nodes[1].Translation[2], 1.0, 1e-3);
    EXPECT_NEAR(Heading(biped->Nodes[0]), 0.105, 1e-3);
    EXPECT_EQ(biped->Role, PoseRole::Biped);
    EXPECT_EQ(biped->OwnerPlayer, k_Agent);
    EXPECT_FALSE(biped->Appearance.has_value());
    // The part of a child (GL1) survives the blend: the theater drops far parts by it.
    EXPECT_EQ(Find(pose, k_Rifle)->Part, PosePart::UnequippedWeapon);
    EXPECT_EQ(biped->Part, PosePart::Unknown);

    // On a sample, its poses as recorded.
    const RunPose exact{ Theater::PoseAt(recording, 10.0 * k_Seconds) };
    EXPECT_EQ(Find(exact, k_Rifle)->Part, PosePart::UnequippedWeapon);
    EXPECT_NEAR(Find(exact, k_Biped)->Nodes[0].Translation[0], 2.0, 1e-3);
    EXPECT_NEAR(Find(exact, k_Flag)->Nodes[0].Translation[2], 1.5, 1e-3);
}

TEST(TheaterPlayTests, AJumpIsNotBlendedAndTheNewPlaceShowsFromTheNextSample)
{
    std::vector<QuantizedPoseFrame> frames{ WalkFrames(0, 20) };
    PoseFrame respawn{ .MatchId = k_Match, .GameTick = 22, .MapId = k_Map };
    respawn.Objects.push_back(Body(k_Biped, k_Agent, k_NoHandle, PoseRole::Biped, 60.0f, 0.0f, 0.0f));
    respawn.Objects.push_back(Body(k_Rifle, k_Agent, k_Biped, PoseRole::Child, 2.4f, 0.0f, 0.5f, 0.21));
    frames.push_back(Codec::Quantize(respawn));
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { frames }));
    const RunRecording recording{ RecordingOf(Entry(1, 10, 22), files) };

    // Tick 21: the biped jumped 58 wu in 2 ticks (held at tick 20), the rifle moved 0.1 (blended half way), the flag is gone at 22 (held).
    const RunPose pose{ Theater::PoseAt(recording, 11.0 * k_Seconds) };
    EXPECT_EQ(pose.Blended, 1u);
    EXPECT_EQ(pose.Held, 2u);
    EXPECT_NEAR(Find(pose, k_Biped)->Nodes[0].Translation[0], 2.0, 1e-3);
    EXPECT_NEAR(Find(pose, k_Rifle)->Nodes[0].Translation[0], 2.35, 1e-3);
    EXPECT_NE(Find(pose, k_Flag), nullptr);

    const RunPose after{ Theater::PoseAt(recording, 12.0 * k_Seconds) };
    EXPECT_NEAR(Find(after, k_Biped)->Nodes[0].Translation[0], 60.0, 1e-3);
    EXPECT_EQ(Find(after, k_Flag), nullptr);

    // With a larger step allowed the same jump is blended.
    const RunPose loose{ Theater::PoseAt(recording, 11.0 * k_Seconds, PlayOptions{ .TeleportStepPerTick = 100.0f }) };
    EXPECT_NEAR(Find(loose, k_Biped)->Nodes[0].Translation[0], 31.0, 1e-3);
}

TEST(TheaterPlayTests, AHoleIsHeldForAWhileThenMissingAndAfterTheLastTickTheRunEnds)
{
    std::vector<QuantizedPoseFrame> frames{ WalkFrames(0, 20) };
    for (QuantizedPoseFrame& frame : WalkFrames(40, 60)) frames.push_back(std::move(frame));
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { frames }));
    const RunRecording recording{ RecordingOf(Entry(1, 10, 55), files) };

    const auto phaseAt{ [&](double tick) { return Theater::PoseAt(recording, (tick - 10.0) * k_Seconds).Phase; } };
    const RunPose held{ Theater::PoseAt(recording, 17.0 * k_Seconds) };
    EXPECT_EQ(held.Phase, RunPhase::Playing);
    EXPECT_EQ(held.Held, 3u);
    EXPECT_NEAR(Find(held, k_Biped)->Nodes[0].Translation[0], 2.0, 1e-3);

    EXPECT_EQ(phaseAt(28.0), RunPhase::Playing);
    EXPECT_EQ(phaseAt(28.5), RunPhase::Missing);
    EXPECT_EQ(phaseAt(39.0), RunPhase::Missing);
    EXPECT_EQ(phaseAt(41.0), RunPhase::Playing);
    EXPECT_EQ(phaseAt(55.0), RunPhase::Playing);
    EXPECT_EQ(phaseAt(55.5), RunPhase::Ended);
    EXPECT_TRUE(Theater::PoseAt(recording, 100.0).Objects.empty());

    // A larger gap allowed blends across the hole.
    EXPECT_EQ(Theater::PoseAt(recording, 20.0 * k_Seconds, PlayOptions{ .MaxGapTicks = 20 }).Blended, 3u);
}

TEST(TheaterPlayTests, BeforeTheFirstSampleItIsHeldWhenNearAndARunWithoutSamplesIsMissing)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(16, 40) }));
    const RunRecording recording{ RecordingOf(Entry(1, 4, 40), files) };

    // Tick 4 is 12 ticks before the first sample, tick 10 is 6.
    EXPECT_EQ(Theater::PoseAt(recording, 0.0).Phase, RunPhase::Missing);
    const RunPose near{ Theater::PoseAt(recording, 6.0 * k_Seconds) };
    EXPECT_EQ(near.Phase, RunPhase::Playing);
    EXPECT_NEAR(Find(near, k_Biped)->Nodes[0].Translation[0], 1.6, 1e-3);

    const RunRecording empty{ .Location = { .Entry = Entry(1, 10, 40) } };
    EXPECT_EQ(Theater::PoseAt(empty, 0.1).Phase, RunPhase::Missing);
    EXPECT_EQ(Theater::PoseAt(empty, 1.0).Phase, RunPhase::Ended);
}

TEST(TheaterWindowTests, ABlockIsSharedOutToEachRunWithOnlyItsObjectsAndItsTicks)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation agent{ Theater::LocateRun(states, Entry(1, 10, 60)) };
    const RunLocation other{ Theater::LocateRun(states, OtherEntry(2, 30, 80)) };
    IndexEntry foreign{ Entry(3, 10, 60) };
    foreign.MatchId = k_Match + 1;
    const RunLocation elsewhere{ Theater::LocateRun(states, foreign) };

    const std::array<const RunLocation*, 3> runs{ &agent, &other, &elsewhere };
    const std::vector<RunShare> shares{ ShareOf(files[0], { 0, 0 }, runs) };
    ASSERT_EQ(shares.size(), 3u);
    for (const RunShare& share : shares) EXPECT_EQ(share.Block, (RunBlock{ 0, 0 }));

    ASSERT_FALSE(shares[0].Samples.empty());
    EXPECT_EQ(shares[0].Samples.front().GameTick, 8u);
    EXPECT_EQ(shares[0].Samples.back().GameTick, 62u);
    std::vector<std::uint32_t> handles{};
    for (const auto& object : shares[0].Samples.front().Objects) handles.push_back(object->Handle);
    EXPECT_EQ(handles, (std::vector<std::uint32_t>{ k_Biped, k_Rifle, k_Flag }));
    // Every share of the block keeps the same one, nothing of it copied.
    EXPECT_EQ(shares[0].Part->Poses.get(), shares[1].Part->Poses.get());

    ASSERT_FALSE(shares[1].Samples.empty());
    EXPECT_EQ(shares[1].Samples.front().GameTick, 28u);
    EXPECT_EQ(shares[1].Samples.back().GameTick, 82u);
    ASSERT_EQ(shares[1].Samples.front().Objects.size(), 1u);
    EXPECT_EQ(shares[1].Samples.front().Objects.front()->Handle, k_OtherBiped);

    EXPECT_TRUE(shares[2].Samples.empty());
    EXPECT_TRUE(shares[2].Error.empty());
}

TEST(TheaterWindowTests, ABlockThatCannotBeReadIsAnErrorInEveryShare)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98) }));
    const RunLocation run{ Theater::LocateRun(std::vector<PoseReaderState>{ files[0].State }, Entry(1, 10, 60)) };
    const auto& block{ files[0].State.Blocks[0] };
    files[0].Bytes[block.Offset + 140] ^= 0x5A;
    files[0].Bytes[block.Offset + 141] ^= 0x5A;

    const std::array<const RunLocation*, 2> runs{ &run, &run };
    const std::vector<RunShare> shares{ ShareOf(files[0], { 0, 0 }, runs) };
    ASSERT_EQ(shares.size(), 2u);
    for (const RunShare& share : shares)
    {
        EXPECT_FALSE(share.Error.empty());
        EXPECT_TRUE(share.Samples.empty());
    }

    const RunRecording window{ MakeWindow(run, std::vector<PoseReaderState>{ files[0].State }, shares) };
    EXPECT_EQ(window.Errors.size(), 1u);
    EXPECT_NE(Theater::PoseAt(window, 0.5).Phase, RunPhase::Pending);
}

TEST(TheaterWindowTests, TheBlocksNeededAreTheOneWithTheTickAndTheNextOnlyPastItsMiddleOrInTheGap)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198), WalkFrames(300, 398) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation run{ Theater::LocateRun(states, Entry(1, 10, 390)) };
    ASSERT_EQ(run.Blocks.size(), 3u);

    const auto needed{ [&](double tick, PlayDirection direction)
        {
            return Theater::NeededBlocks(run, states, (tick - 10.0) * k_Seconds, direction);
        } };
    const std::vector<RunBlock> none{};

    // Inside the first block: forward reads ahead past the middle (tick 49), backward only reads the previous one before the middle.
    EXPECT_EQ(needed(20.0, PlayDirection::Forward).Required, (std::vector<RunBlock>{ { 0, 0 } }));
    EXPECT_EQ(needed(20.0, PlayDirection::Forward).Prefetch, none);
    EXPECT_EQ(needed(60.0, PlayDirection::Forward).Prefetch, (std::vector<RunBlock>{ { 0, 1 } }));
    EXPECT_EQ(needed(60.0, PlayDirection::Backward).Prefetch, none);
    EXPECT_EQ(needed(120.0, PlayDirection::Backward).Required, (std::vector<RunBlock>{ { 0, 1 } }));
    EXPECT_EQ(needed(120.0, PlayDirection::Backward).Prefetch, (std::vector<RunBlock>{ { 0, 0 } }));
    EXPECT_EQ(needed(120.0, PlayDirection::Forward).Prefetch, none);

    // At the edge of a block and in the gap between two: both are needed to blend.
    EXPECT_EQ(needed(98.0, PlayDirection::Forward).Required, (std::vector<RunBlock>{ { 0, 0 }, { 0, 1 } }));
    EXPECT_EQ(needed(99.0, PlayDirection::Forward).Required, (std::vector<RunBlock>{ { 0, 0 }, { 0, 1 } }));
    EXPECT_EQ(needed(100.0, PlayDirection::Forward).Required, (std::vector<RunBlock>{ { 0, 1 } }));

    // A hole of the recording between the second and the third block is a gap too.
    EXPECT_EQ(needed(250.0, PlayDirection::Forward).Required, (std::vector<RunBlock>{ { 0, 1 }, { 0, 2 } }));

    // At the end there is no next block, and past the end still the last.
    EXPECT_EQ(needed(380.0, PlayDirection::Forward).Required, (std::vector<RunBlock>{ { 0, 2 } }));
    EXPECT_EQ(needed(380.0, PlayDirection::Forward).Prefetch, none);
    EXPECT_EQ(needed(500.0, PlayDirection::Forward).Required, (std::vector<RunBlock>{ { 0, 2 } }));
    EXPECT_EQ(needed(-5.0, PlayDirection::Backward).Required, (std::vector<RunBlock>{ { 0, 0 } }));

    EXPECT_TRUE(Theater::NeededBlocks(RunLocation{}, states, 1.0, PlayDirection::Forward).Required.empty());

    // A fast clock reads several ahead, in order: the ones that begin within the lead, and as many as it may.
    const auto ahead = [&](double tick, double leadTicks, std::size_t most) -> std::vector<RunBlock>
    {
        return Theater::NeededBlocks(run, states, (tick - 10.0) * k_Seconds, PlayDirection::Forward, leadTicks * k_Seconds, most).Prefetch;
    };
    const std::vector<RunBlock> both{ { 0, 1 }, { 0, 2 } };
    const std::vector<RunBlock> next{ { 0, 1 } };
    EXPECT_EQ(ahead(20.0, 1000.0, 1), next);
    EXPECT_EQ(ahead(20.0, 1000.0, 8), both);
    EXPECT_EQ(ahead(20.0, 100.0, 8), next);
    // Between two blocks both are required, and what follows is read ahead only by a clock that may read several.
    EXPECT_EQ(ahead(98.0, 1000.0, 1), none);
    EXPECT_EQ(ahead(98.0, 1000.0, 8), (std::vector<RunBlock>{ { 0, 2 } }));
    EXPECT_EQ(ahead(380.0, 1000.0, 8), none);
}

TEST(TheaterWindowTests, AWindowPlaysAsTheWholeRunWhereItHoldsTheBlocksAndIsPendingWhereItDoesNot)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198), WalkFrames(200, 298) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation run{ Theater::LocateRun(states, Entry(1, 10, 290)) };
    ASSERT_EQ(run.Blocks.size(), 3u);
    const RunRecording whole{ RecordingOf(Entry(1, 10, 290), files) };

    const RunRecording first{ WindowOf(files[0], run, { 0 }) };
    EXPECT_TRUE(first.IsWindow);
    ASSERT_EQ(first.Covered.size(), 1u);
    EXPECT_EQ(first.Covered[0].First, 0u);
    EXPECT_EQ(first.Covered[0].Last, 98u);
    const auto at{ [](const RunRecording& recording, double tick) { return Theater::PoseAt(recording, (tick - 10.0) * k_Seconds); } };

    for (const double tick : { 10.0, 21.0, 50.0, 97.0 })
    {
        const RunPose window{ at(first, tick) };
        const RunPose reference{ at(whole, tick) };
        ASSERT_EQ(window.Phase, RunPhase::Playing) << tick;
        ASSERT_EQ(window.Objects.size(), reference.Objects.size()) << tick;
        EXPECT_NEAR(Find(window, k_Biped)->Nodes[0].Translation[0], Find(reference, k_Biped)->Nodes[0].Translation[0], 1e-6) << tick;
    }

    // The last frame of the block and the gap before the next one need the next block, and so does everything after.
    for (const double tick : { 98.0, 99.0, 100.0, 150.0, 289.0 }) EXPECT_EQ(at(first, tick).Phase, RunPhase::Pending) << tick;
    EXPECT_EQ(at(first, 291.0).Phase, RunPhase::Ended);

    // With the second block the gap blends the two, and the third is still pending.
    const RunRecording both{ WindowOf(files[0], run, { 1, 0 }) };
    ASSERT_EQ(both.Covered.size(), 1u);
    EXPECT_EQ(both.Covered[0].Last, 198u);
    for (const double tick : { 98.0, 99.0, 100.0, 150.0, 197.0 })
    {
        const RunPose window{ at(both, tick) };
        const RunPose reference{ at(whole, tick) };
        ASSERT_EQ(window.Phase, RunPhase::Playing) << tick;
        EXPECT_EQ(window.Blended, reference.Blended) << tick;
        EXPECT_NEAR(Find(window, k_Biped)->Nodes[0].Translation[0], Find(reference, k_Biped)->Nodes[0].Translation[0], 1e-6) << tick;
    }
    EXPECT_EQ(at(both, 199.0).Phase, RunPhase::Pending);

    // Blocks that do not follow each other make two spans, and the last block of the run reaches the end without limit.
    const RunRecording apart{ WindowOf(files[0], run, { 0, 2 }) };
    ASSERT_EQ(apart.Covered.size(), 2u);
    EXPECT_EQ(apart.Covered[1].First, 200u);
    EXPECT_EQ(at(apart, 150.0).Phase, RunPhase::Pending);
    EXPECT_EQ(at(apart, 250.0).Phase, RunPhase::Playing);
    EXPECT_EQ(at(apart, 290.0).Phase, RunPhase::Playing);

    // Nothing loaded: everything inside the run is pending, a run read whole never is.
    const RunRecording empty{ MakeWindow(run, states, {}) };
    EXPECT_EQ(at(empty, 20.0).Phase, RunPhase::Pending);
    EXPECT_FALSE(whole.IsWindow);
    EXPECT_NE(at(whole, 150.0).Phase, RunPhase::Pending);
}

TEST(TheaterWindowTests, ABlockIsAddedToAWindowAndDroppedFromItWithItsSamples)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198), WalkFrames(200, 298) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation run{ Theater::LocateRun(states, Entry(1, 10, 290)) };
    const std::array<const RunLocation*, 1> alone{ &run };

    RunRecording window{ .Location = run, .IsWindow = true };
    const auto add{ [&](std::size_t position)
        {
            std::vector<RunShare> given{ ShareOf(files[0], run.Blocks[position], alone) };
            Theater::ExtendWindow(window, states, std::move(given.front()));
        } };
    const auto at{ [&](double tick) { return Theater::PoseAt(window, (tick - 10.0) * k_Seconds).Phase; } };

    // Blocks come in any order, and the window keeps them in the order of the run with their ticks joined.
    add(1);
    add(0);
    add(1);
    EXPECT_EQ(window.Blocks, (std::vector<RunBlock>{ { 0, 0 }, { 0, 1 } }));
    ASSERT_EQ(window.Covered.size(), 1u);
    EXPECT_EQ(window.Covered[0].Last, 198u);
    EXPECT_TRUE(std::ranges::is_sorted(window.Samples, {}, &RunSample::GameTick));
    EXPECT_EQ(window.Samples.front().GameTick, 8u);
    EXPECT_EQ(window.Samples.back().GameTick, 198u);
    EXPECT_EQ(at(150.0), RunPhase::Playing);
    EXPECT_EQ(at(250.0), RunPhase::Pending);

    // The same window as the one made at once.
    std::vector<RunShare> both{};
    both.push_back(std::move(ShareOf(files[0], run.Blocks[0], alone).front()));
    both.push_back(std::move(ShareOf(files[0], run.Blocks[1], alone).front()));
    const RunRecording made{ MakeWindow(run, states, std::move(both)) };
    EXPECT_EQ(made.Samples.size(), window.Samples.size());
    EXPECT_EQ(made.Blocks, window.Blocks);

    // The first block goes: its ticks are pending, and the memory of its samples is given back.
    const std::uint64_t before{ Theater::WindowBytes(window) };
    Theater::TrimWindow(window, states, std::vector<RunBlock>{ { 0, 1 }, { 0, 2 } });
    EXPECT_EQ(window.Blocks, (std::vector<RunBlock>{ { 0, 1 } }));
    EXPECT_EQ(window.Samples.front().GameTick, 100u);
    EXPECT_LT(Theater::WindowBytes(window), before);
    EXPECT_EQ(at(50.0), RunPhase::Pending);
    EXPECT_EQ(at(150.0), RunPhase::Playing);
    EXPECT_EQ(window.Covered[0].First, 100u);

    // Nothing to drop: nothing changes. Everything dropped: everything pending.
    Theater::TrimWindow(window, states, std::vector<RunBlock>{ { 0, 1 } });
    EXPECT_EQ(window.Blocks.size(), 1u);
    Theater::TrimWindow(window, states, {});
    EXPECT_TRUE(window.Samples.empty());
    EXPECT_TRUE(window.Covered.empty());
    EXPECT_EQ(at(150.0), RunPhase::Pending);
}

TEST(TheaterWindowTests, TheMemoryOfAWindowIsEstimatedFromTheRawBytesOfItsBlocks)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198), WalkFrames(200, 298) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation run{ Theater::LocateRun(states, Entry(1, 0, 298)) };
    ASSERT_EQ(run.Blocks.size(), 3u);

    const auto& blocks{ files[0].State.Blocks };
    const double pair{ static_cast<double>((std::max)(blocks[0].RawBytes + blocks[1].RawBytes, blocks[1].RawBytes + blocks[2].RawBytes)) };
    const std::uint64_t estimate{ Theater::EstimateWindowBytes(run, states) };
    EXPECT_NEAR(static_cast<double>(estimate), pair * Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte, 2.0);

    // A run that covers a fifth of a block still holds it whole.
    const RunLocation short_{ Theater::LocateRun(states, Entry(2, 0, 18)) };
    EXPECT_NEAR(static_cast<double>(Theater::EstimateWindowBytes(short_, states)),
        static_cast<double>(blocks[0].RawBytes) * Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte, 2.0);

    // Runs of nothing the files hold cost nothing, and what a window really holds is counted from its samples.
    EXPECT_EQ(Theater::EstimateWindowBytes(RunLocation{}, states), 0u);
    const RunRecording window{ WindowOf(files[0], run, { 0, 1 }) };
    const std::uint64_t held{ Theater::WindowBytes(window) };
    EXPECT_GT(held, window.Samples.size() * (sizeof(RunSample) + (3 * sizeof(const PoseBlockObject*))));
    EXPECT_EQ(Theater::WindowBytes(RunRecording{}), 0u);
}

TEST(TheaterClockTests, TheClockMovesAtItsSpeedStopsWhenPausedAndNeverGoesBeforeTheStart)
{
    const TheaterClock clock{ .Seconds = 2.0, .Speed = 0.5 };
    EXPECT_DOUBLE_EQ(Theater::Advance(clock, 1.0).Seconds, 2.5);
    EXPECT_DOUBLE_EQ(Theater::Advance(TheaterClock{ .Seconds = 2.0, .Speed = 1.0, .IsPaused = true }, 1.0).Seconds, 2.0);
    EXPECT_DOUBLE_EQ(Theater::Advance(TheaterClock{ .Seconds = 1.0, .Speed = -2.0 }, 1.0).Seconds, 0.0);
    EXPECT_DOUBLE_EQ(Theater::Advance(clock, std::numeric_limits<double>::infinity()).Seconds, 2.0);

    const TheaterClock moved{ Theater::Seek(clock, 7.5) };
    EXPECT_DOUBLE_EQ(moved.Seconds, 7.5);
    EXPECT_DOUBLE_EQ(moved.Speed, 0.5);
    EXPECT_DOUBLE_EQ(Theater::Seek(clock, -3.0).Seconds, 0.0);
    EXPECT_DOUBLE_EQ(Theater::Seek(clock, std::numeric_limits<double>::quiet_NaN()).Seconds, 0.0);

    EXPECT_DOUBLE_EQ(Theater::RunSeconds(RunLocation{ .Entry = Entry(1, 100, 460) }), 6.0);
    EXPECT_DOUBLE_EQ(Theater::RunSeconds(RunLocation{ .Entry = Entry(1, 460, 100) }), 0.0);
}

// What the player costs on the real recordings of a night of training (TL1): by hand, with Tools/test.py --disabled
// --filter "DISABLED_TheaterMeasure.*". It needs the .gpose of the night in %LOCALAPPDATA%\\Artemis\\Poses and Agent/runs/e0c_noches/e0c_noches.gidx
// (it skips when they are not there) and writes build/bench/theater_measure.txt.
namespace
{
    // return: The folder of the .gpose files of the recorder, empty when LOCALAPPDATA is not set.
    auto PoseFolder() -> std::filesystem::path
    {
        char* value{ nullptr };
        std::size_t size{ 0 };
        if (_dupenv_s(&value, &size, "LOCALAPPDATA") != 0 || value == nullptr) return {};

        const std::filesystem::path folder{ std::filesystem::path{ value } / "Artemis" / "Poses" };
        std::free(value);
        return folder;
    }

    // return: The repository, from this file (Artemis/7_Tests/Tests/Blam/TheaterTests.cpp).
    auto RepoFolder() -> std::filesystem::path
    {
        const std::filesystem::path source{ std::source_location::current().file_name() };
        return source.parent_path().parent_path().parent_path().parent_path().parent_path();
    }

    struct Ratios
    {
        std::vector<double> Values{};

        auto Add(double value) -> void { Values.push_back(value); }

        auto Line(std::string_view name) const -> std::string
        {
            if (Values.empty()) return std::format("{}: no data.", name);

            std::vector<double> sorted{ Values };
            std::ranges::sort(sorted);
            const double mean{ std::accumulate(sorted.begin(), sorted.end(), 0.0) / static_cast<double>(sorted.size()) };
            return std::format("{}: n {}, min {:.3f}, p50 {:.3f}, mean {:.3f}, max {:.3f}.", name, sorted.size(), sorted.front(),
                sorted[sorted.size() / 2], mean, sorted.back());
        }
    };
}

TEST(DISABLED_TheaterMeasure, TheNightOfTraining)
{
    namespace Pose = Blam::Layout::Pose::System;

    const std::filesystem::path folder{ PoseFolder() };
    const std::filesystem::path gidx{ RepoFolder() / "Agent" / "runs" / "e0c_noches" / "e0c_noches.gidx" };
    if (folder.empty() || !std::filesystem::exists(folder) || !std::filesystem::exists(gidx)) GTEST_SKIP() << "No poses or no e0c_noches.gidx.";

    // Every .gpose of the process of the night, opened (footer only, or the scan of the blocks of a cut file).
    std::ifstream indexStream{ gidx, std::ios::binary };
    const std::string text{ std::istreambuf_iterator<char>{ indexStream }, std::istreambuf_iterator<char>{} };
    const auto index{ Theater::ParseIndex(text) };
    ASSERT_EQ(index.Reason, "");
    ASSERT_FALSE(index.Entries.empty());
    const std::uint32_t pid{ index.Entries.front().Pid };

    std::vector<std::filesystem::path> paths{};
    for (const auto& item : std::filesystem::directory_iterator{ folder })
    {
        if (item.path().extension() == ".gpose" && item.path().stem().string().ends_with(std::format("_{}", pid))) paths.push_back(item.path());
    }
    std::ranges::sort(paths);
    ASSERT_FALSE(paths.empty());

    std::vector<std::string> report{};
    std::vector<PoseReaderState> states{};
    std::vector<std::unique_ptr<std::ifstream>> streams{};
    const auto openStart{ std::chrono::steady_clock::now() };
    for (const auto& path : paths)
    {
        streams.push_back(std::make_unique<std::ifstream>(path, std::ios::binary));
        PoseReaderState state{};
        const std::string reason{ Pose::OpenReader(*streams.back(), state) };
        report.push_back(std::format("File {}: {} blocks{}{}.", path.filename().string(), state.Blocks.size(), state.IsCut ? ", cut: " : "",
            state.CutReason));
        if (!reason.empty()) report.push_back(std::format("  not opened: {}", reason));
        states.push_back(std::move(state));
    }
    report.push_back(std::format("Opened {} files in {:.0f} ms.", paths.size(), Micros(openStart, std::chrono::steady_clock::now()) / 1000.0));

    const auto selectStart{ std::chrono::steady_clock::now() };
    const RunSelection selection{ Theater::SelectRuns(index.Entries, states, {}) };
    report.push_back(std::format("SelectRuns: {} runs of {} entries ({} without poses) in {:.0f} ms.", selection.Runs.size(), index.Entries.size(),
        selection.WithoutPoses, Micros(selectStart, std::chrono::steady_clock::now()) / 1000.0));
    ASSERT_FALSE(selection.Runs.empty());

    // Blocks per run, and the estimate of the windows of the whole night with the constant in the code and with a factor of 1.
    Ratios blocksPerRun{};
    std::uint64_t estimated{ 0 };
    for (const RunLocation& run : selection.Runs)
    {
        blocksPerRun.Add(static_cast<double>(run.Blocks.size()));
        estimated += Theater::EstimateWindowBytes(run, states);
    }
    const double perRun{ static_cast<double>(estimated) / static_cast<double>(selection.Runs.size()) };
    report.push_back(blocksPerRun.Line("Blocks per run"));
    report.push_back(std::format("Estimate with k_DecodedBytesPerRawByte {}: windows of {} runs {:.1f} MB, {:.1f} KB per run, 4096 runs {:.1f} MB.",
        Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte, selection.Runs.size(), static_cast<double>(estimated) / 1048576.0, perRun / 1024.0,
        perRun * 4096.0 / 1048576.0));

    // Real blocks: spread over the files that are open and used by runs. Time of reading and decoding, bytes decoded and the appearances.
    Ratios decodeMs{};
    Ratios wholeFactor{};
    Ratios shareMs{};
    Ratios runFactor{};
    Ratios framesPerBlock{};
    Ratios runsPerBlock{};
    Ratios appearanceCoverage{};
    Ratios rawKb{};
    std::map<std::pair<std::size_t, std::size_t>, std::vector<const RunLocation*>> users{};
    for (const RunLocation& run : selection.Runs)
    {
        for (const RunBlock& block : run.Blocks) users[{ block.File, block.Block }].push_back(&run);
    }

    const std::size_t step{ (std::max)(users.size() / 24, std::size_t{ 1 }) };
    std::size_t counter{ 0 };
    for (const auto& [key, runs] : users)
    {
        if ((counter++ % step) != 0) continue;

        const RunBlock where{ .File = key.first, .Block = key.second };
        const PoseBlockInfo& info{ states[where.File].Blocks[where.Block] };
        const auto readStart{ std::chrono::steady_clock::now() };
        const auto block{ Pose::ReadBlock(*streams[where.File], states[where.File], where.Block) };
        decodeMs.Add(Micros(readStart, std::chrono::steady_clock::now()) / 1000.0);
        ASSERT_EQ(block.Reason, "");

        // The whole block as decoded.
        const auto poses{ std::make_shared<const PoseBlock>(Pose::ReadPoses(*streams[where.File], states[where.File], where.Block)) };
        std::set<std::uint32_t> handles{};
        std::set<std::uint32_t> withAppearance{};
        for (const auto& frame : block.Frames)
        {
            for (const auto& object : frame.Objects)
            {
                handles.insert(object.Handle);
                if (object.Appearance) withAppearance.insert(object.Handle);
            }
        }
        wholeFactor.Add(static_cast<double>(Theater::BlockBytes(*poses)) / static_cast<double>(info.RawBytes));
        framesPerBlock.Add(static_cast<double>(block.Frames.size()));
        rawKb.Add(static_cast<double>(info.RawBytes) / 1024.0);
        appearanceCoverage.Add(static_cast<double>(withAppearance.size()) / static_cast<double>((std::max)(handles.size(), std::size_t{ 1 })));

        // Shared out to the runs that use it (at most 8 of them, as the two agents of an episode and their neighbours do).
        std::vector<const RunLocation*> sharing{ runs.begin(), runs.begin() + (std::min)(runs.size(), std::size_t{ 8 }) };
        runsPerBlock.Add(static_cast<double>(runs.size()));
        const auto shareStart{ std::chrono::steady_clock::now() };
        std::vector<RunShare> shares{ Theater::DistributeBlock(poses, where, sharing) };
        shareMs.Add(Micros(shareStart, std::chrono::steady_clock::now()) / 1000.0);

        // What each run keeps against what the estimate says for that run and that block alone (factor 1).
        for (std::size_t index{ 0 }; index < sharing.size(); ++index)
        {
            RunLocation single{ *sharing[index] };
            single.Blocks = { where };
            const double estimate{ static_cast<double>(Theater::EstimateWindowBytes(single, states)) /
                Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte };
            if (estimate < 1024.0) continue;

            std::vector<RunShare> mine{};
            mine.push_back(std::move(shares[index]));
            const RunRecording window{ MakeWindow(single, states, std::move(mine)) };
            runFactor.Add(static_cast<double>(Theater::WindowBytes(window)) / estimate);
        }
    }

    report.push_back(std::format("Blocks measured: {} of {} used.", decodeMs.Values.size(), users.size()));
    report.push_back(decodeMs.Line("ReadBlock (read + zstd + decode), ms"));
    report.push_back(shareMs.Line("DistributeBlock for up to 8 runs, ms"));
    report.push_back(runsPerBlock.Line("Runs that use a block"));
    report.push_back(rawKb.Line("Raw bytes of a block, KB"));
    report.push_back(framesPerBlock.Line("Frames per block"));
    report.push_back(wholeFactor.Line("Decoded bytes of the whole block / raw bytes"));
    report.push_back(runFactor.Line("Decoded bytes of what a run keeps / (raw bytes of the block by the part of it the run covers)"));
    report.push_back(appearanceCoverage.Line("Objects of a block that carry their appearance in it / objects of the block"));

    const std::filesystem::path file{ Tests::Support::Bench::WriteReport("theater_measure.txt", report) };
    ASSERT_FALSE(file.empty());
    for (const std::string& line : report) ::testing::Test::RecordProperty(std::format("L{:03}", &line - report.data()), line);
}

TEST(TheaterWindowTests, ABlockLivesUntilTheLastRunLeavesIt)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation agent{ Theater::LocateRun(states, Entry(1, 10, 60)) };
    const RunLocation other{ Theater::LocateRun(states, OtherEntry(2, 10, 60)) };
    const std::array<const RunLocation*, 2> runs{ &agent, &other };

    RunRecording first{ .Location = agent, .IsWindow = true };
    RunRecording second{ .Location = other, .IsWindow = true };
    std::weak_ptr<const PoseBlock> block{};
    {
        std::vector<RunShare> shares{ ShareOf(files[0], { 0, 0 }, runs) };
        block = shares[0].Part->Poses;
        Theater::ExtendWindow(first, states, std::move(shares[0]));
        Theater::ExtendWindow(second, states, std::move(shares[1]));
    }

    const RunPose before{ Theater::PoseAt(second, 0.3) };
    Theater::TrimWindow(first, states, {});
    ASSERT_FALSE(block.expired());
    const RunPose after{ Theater::PoseAt(second, 0.3) };
    ASSERT_EQ(after.Objects.size(), before.Objects.size());
    EXPECT_EQ(after.Objects.front().Nodes.front().Translation[0], before.Objects.front().Nodes.front().Translation[0]);
    Theater::TrimWindow(second, states, {});
    EXPECT_TRUE(block.expired());
}

TEST(TheaterWindowTests, TrimLeavesNoSampleOfTheDroppedBlock)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation run{ Theater::LocateRun(states, Entry(1, 10, 190)) };
    RunRecording window{ WindowOf(files[0], run, { 0, 1 }) };

    // The index says fewer ticks of the first block than it holds: its samples out of them go too.
    std::vector<PoseReaderState> shorter{ states };
    shorter[0].Blocks[0].LastTick = 50;
    Theater::TrimWindow(window, shorter, std::vector<RunBlock>{ { 0, 1 } });
    ASSERT_EQ(window.Parts.size(), 1u);
    ASSERT_FALSE(window.Samples.empty());
    EXPECT_EQ(window.Samples.front().GameTick, 100u);
}

TEST(TheaterWindowTests, TheNextBlockIsReadAheadByTheLead)
{
    std::vector<File> files{};
    files.push_back(WriteFile(k_Pid, { WalkFrames(0, 98), WalkFrames(100, 198) }));
    const std::vector<PoseReaderState> states{ files[0].State };
    const RunLocation run{ Theater::LocateRun(states, Entry(1, 10, 190)) };

    // Tick 40 is before the middle of the first block and 58 ticks from its end.
    const double early{ 30.0 * k_Seconds };
    EXPECT_TRUE(Theater::NeededBlocks(run, states, early, PlayDirection::Forward).Prefetch.empty());
    EXPECT_TRUE(Theater::NeededBlocks(run, states, early, PlayDirection::Forward, 0.5).Prefetch.empty());
    EXPECT_EQ(Theater::NeededBlocks(run, states, early, PlayDirection::Forward, 1.0).Prefetch, (std::vector<RunBlock>{ { 0, 1 } }));

    // Going back, tick 180 of the second block is past its middle and 80 ticks from its start.
    const double late{ 170.0 * k_Seconds };
    EXPECT_TRUE(Theater::NeededBlocks(run, states, late, PlayDirection::Backward).Prefetch.empty());
    EXPECT_EQ(Theater::NeededBlocks(run, states, late, PlayDirection::Backward, 2.0).Prefetch, (std::vector<RunBlock>{ { 0, 0 } }));
}