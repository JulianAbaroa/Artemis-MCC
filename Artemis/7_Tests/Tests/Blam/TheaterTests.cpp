#include <gtest/gtest.h>

import Common.Engine.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import Tests.Support.Pose;
import std;

// The player of the theater (P5 of Diseno/27, D430): the .gidx read, the runs chosen and found in .gpose files written in memory, their poses read
// (versions 1 and 2), the clock and the poses between two samples.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;
    namespace Theater = Blam::Runtime::Theater::System;

    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseAppearance;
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
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunSelection;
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

    // return: The recordings of the runs read from the files.
    auto Read(const std::vector<RunLocation>& runs, std::vector<File>& files) -> std::vector<RunRecording>
    {
        std::vector<std::istringstream> streams{};
        streams.reserve(files.size());
        std::vector<std::istream*> pointers{};
        std::vector<PoseReaderState> states{};
        for (File& file : files)
        {
            pointers.push_back(&streams.emplace_back(file.Bytes));
            states.push_back(file.State);
        }
        return Theater::ReadRuns(runs, pointers, states);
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
        walking.push_back(object.Handle);
        EXPECT_FALSE(object.Appearance.has_value());
    }
    EXPECT_EQ(walking, (std::vector<std::uint32_t>{ k_Biped, k_Rifle, k_Flag }));

    std::vector<std::uint32_t> inVehicle{};
    for (const auto& object : recording.Samples.back().Objects) inVehicle.push_back(object.Handle);
    EXPECT_EQ(inVehicle, (std::vector<std::uint32_t>{ k_Biped, k_Hog }));

    ASSERT_TRUE(recording.Appearances.contains(k_Hog));
    EXPECT_EQ(recording.Appearances.at(k_Biped).Colors, (std::vector<std::uint8_t>{ static_cast<std::uint8_t>(k_Biped) }));
    EXPECT_FALSE(recording.Appearances.contains(k_OtherBiped));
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
        EXPECT_EQ(legacy.Samples[index].Objects, modern.Samples[index].Objects);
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

    const std::vector<RunRecording> withoutStream{ Theater::ReadRuns(std::vector<RunLocation>{ run }, std::vector<std::istream*>{ nullptr },
        std::vector<PoseReaderState>{ files[0].State }) };
    EXPECT_EQ(withoutStream[0].Errors.size(), 2u);
    EXPECT_TRUE(withoutStream[0].Samples.empty());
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