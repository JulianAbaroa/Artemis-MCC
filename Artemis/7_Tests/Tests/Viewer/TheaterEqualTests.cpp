#include <gtest/gtest.h>

import Common.Engine.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import Tests.Support.Pose;
import Tests.Support.Theater;
import Tests.Support.TheaterOracle;
import std;

// The poses and the ghosts of the theater are bit by bit the ones of commit 57ad8053 (TL2): the product against Tests.Support.TheaterOracle, with .gpose files written
// in memory. There is no tolerance.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;
    namespace Oracle = Tests::Support::TheaterOracle;
    namespace Player = DevTools::Viewer::Theater::System;
    namespace Theater = Blam::Runtime::Theater::System;

    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockResult;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunInstant;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using Blam::Runtime::Theater::Type::Run::RunPart;
    using DevTools::Viewer::Theater::State::TheaterWindowStore;
    using DevTools::Viewer::Theater::Type::WindowArrival;
    using DevTools::Viewer::Theater::Type::WindowJob;
    using Tests::Support::Theater::Difference;
    using Tests::Support::Theater::IsSameNodes;
    using Tests::Support::Theater::PlayerOf;
    using Tests::Support::Theater::SceneBlocks;
    using Tests::Support::Theater::SceneFile;
    using Tests::Support::Theater::SceneFrame;
    using Tests::Support::Theater::SceneMotion;
    using Tests::Support::Theater::SceneRun;
    using Tests::Support::Theater::WalkScene;
    using Tests::Support::Theater::WriteScene;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Tests::Support::Theater::k_SceneMatch;
    using Tests::Support::Theater::k_ScenePeriod;
    using Tests::Support::Theater::k_ScenePid;

    constexpr std::uint32_t k_Seed{ 20261222 };

    auto IsSameBits(double a, double b) -> bool
    {
        return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
    }

    // return: Where the two poses differ, empty when they are the same.
    auto PoseDifference(const RunPose& made, const RunPose& expected) -> std::string
    {
        if (made.Phase != expected.Phase) return std::format("phase {} and {}", static_cast<int>(made.Phase), static_cast<int>(expected.Phase));
        if (!IsSameBits(made.GameTick, expected.GameTick)) return std::format("tick {} and {}", made.GameTick, expected.GameTick);
        if (made.Blended != expected.Blended || made.Held != expected.Held) return "the objects blended and held";
        if (made.Objects.size() != expected.Objects.size()) return std::format("{} objects and {}", made.Objects.size(), expected.Objects.size());

        for (std::size_t index{ 0 }; index < made.Objects.size(); ++index)
        {
            const PoseObject& a{ made.Objects[index] };
            const PoseObject& b{ expected.Objects[index] };
            const bool isSame{ a.Handle == b.Handle && a.OwnerPlayer == b.OwnerPlayer && a.ParentHandle == b.ParentHandle && a.Role == b.Role && a.Part == b.Part &&
                a.Team == b.Team && a.DefinitionIndex == b.DefinitionIndex };
            if (!isSame) return std::format("the fields of object {}", index);
            if (!IsSameNodes(a.Nodes, b.Nodes)) return std::format("the nodes of object {}", index);
        }
        return {};
    }

    // What the poses compared went through, so a test knows its scene has what it is about.
    struct Seen
    {
        std::size_t Playing{ 0 };
        std::size_t Missing{ 0 };
        std::size_t Ended{ 0 };
        std::size_t Pending{ 0 };
        std::size_t Blended{ 0 };
        std::size_t Held{ 0 };
    };

    auto Count(Seen& seen, const RunPose& pose) -> void
    {
        if (pose.Phase == RunPhase::Playing) ++seen.Playing;
        if (pose.Phase == RunPhase::Missing) ++seen.Missing;
        if (pose.Phase == RunPhase::Ended) ++seen.Ended;
        if (pose.Phase == RunPhase::Pending) ++seen.Pending;
        seen.Blended += pose.Blended;
        seen.Held += pose.Held;
    }

    // The ghosts of the product for the runs at these seconds, made by that many threads.
    auto MakeGhosts(std::span<const RunRecording> windows, double seconds, std::uint32_t copies, float spacing, std::size_t threads, GhostFrame& frame) -> void
    {
        std::vector<RunInstant> instants{};
        for (const RunRecording& window : windows) instants.push_back(Theater::InstantAt(window, seconds));
        Player::TheaterPool pool{ threads };
        Player::FillGhosts(instants, copies, spacing, pool, frame);
    }

    // The same runs of a file, put into windows by the product and by the oracle.
    class Pair
    {
    public:
        // param ticks: The first and the last tick of each run.
        Pair(const SceneBlocks& blocks, std::span<const std::array<std::uint32_t, 2>> ticks) : m_File(WriteScene(blocks)), m_Files{ m_File.State }
        {
            for (std::uint32_t run{ 0 }; run < ticks.size(); ++run)
            {
                const RunLocation location{ Theater::LocateRun(m_Files, IndexEntry{ .Episode = run, .Pid = k_ScenePid, .MatchId = k_SceneMatch, .TickStart = ticks[run][0],
                    .TickEnd = ticks[run][1], .Player = PlayerOf(run) }) };
                m_Made.push_back(RunRecording{ .Location = location, .IsWindow = true });
                m_Expected.push_back(Oracle::RunRecording{ .Location = location, .IsWindow = true });
            }
        }

        // Puts a block of the file into the windows of every run that has it.
        auto Load(std::size_t block, std::string_view reason = {}) -> void
        {
            std::istringstream stream{ m_File.Bytes };
            // Each side reads the block its own way: they share nothing.
            const PoseBlockResult result{ reason.empty() ? Codec::ReadBlock(stream, m_File.State, block) : PoseBlockResult{ .Reason = std::string{ reason } } };
            std::istringstream again{ m_File.Bytes };
            PoseBlock poses{};
            if (reason.empty()) poses = Codec::ReadPoses(again, m_File.State, block);
            else poses.Reason = std::string{ reason };
            const RunBlock where{ .File = 0, .Block = block };
            std::vector<const RunLocation*> runs{};
            for (const Oracle::RunRecording& window : m_Expected) runs.push_back(&window.Location);

            std::vector<RunShare> made{ Theater::DistributeBlock(std::make_shared<const PoseBlock>(std::move(poses)), where, runs) };
            std::vector<Oracle::RunShare> expected{ Oracle::DistributeBlock(result, where, runs) };
            for (std::size_t run{ 0 }; run < runs.size(); ++run)
            {
                Theater::ExtendWindow(m_Made[run], m_Files, std::move(made[run]));
                Oracle::ExtendWindow(m_Expected[run], m_Files, std::move(expected[run]));
            }
        }

        auto LoadAll() -> void
        {
            for (std::size_t block{ 0 }; block < m_File.State.Blocks.size(); ++block) this->Load(block);
        }

        // Compares at these seconds with the ghosts made by one thread and by four.
        auto Compare(double seconds) -> void
        {
            for (const std::size_t threads : { 1uz, 4uz }) this->Compare(seconds, threads);
        }

        // Compares the poses of every run and the ghosts of all of them, alone and with copies, at these seconds.
        // param threads: The threads that make the ghosts of the product.
        auto Compare(double seconds, std::size_t threads) -> void
        {
            std::vector<RunPose> poses{};
            for (std::size_t run{ 0 }; run < m_Expected.size(); ++run)
            {
                poses.push_back(Oracle::PoseAt(m_Expected[run], seconds));
                ASSERT_EQ(PoseDifference(Theater::PoseAt(m_Made[run], seconds), poses.back()), "") << "run " << run << " at " << seconds;
                Count(m_Seen, poses.back());
            }

            for (const std::uint32_t copies : { 1u, 3u })
            {
                GhostFrame expected{};
                Oracle::FillGhostFrame(poses, copies, 0.7f, expected);
                // The frame is filled over the ghosts of the last instant, as the spares of the store are.
                MakeGhosts(m_Made, seconds, copies, 0.7f, threads, m_Frame);
                ASSERT_EQ(Difference(m_Frame, expected), "") << copies << " copies at " << seconds;
            }
        }

        // Compares on every tick of the scene, between them and at the doubles next to them.
        // param first: The first tick of the runs.
        auto CompareTicks(std::uint32_t first, std::uint32_t last) -> void
        {
            constexpr double ticksPerSecond{ static_cast<double>(k_TicksPerSecond) };
            for (std::uint32_t tick{ first }; tick <= last; ++tick)
            {
                const double at{ static_cast<double>(tick - first) / ticksPerSecond };
                for (const double seconds : { at, std::nextafter(at, -1.0), std::nextafter(at, 1e9), at + (0.3 / ticksPerSecond), at + (0.77 / ticksPerSecond) })
                {
                    this->Compare(seconds);
                    if (testing::Test::HasFatalFailure()) return;
                }
            }
        }

        Seen m_Seen{};

    private:
        SceneFile m_File{};
        std::vector<PoseReaderState> m_Files{};
        std::vector<RunRecording> m_Made{};
        std::vector<Oracle::RunRecording> m_Expected{};
        GhostFrame m_Frame{};
    };

    constexpr std::array<std::size_t, 4> k_Nodes{ 51, 3, 12, 1 };
}

TEST(TheaterEqualTests, TheComparisonSeesOneBit)
{
    std::mt19937 random{ k_Seed };
    const RunPose pose{ .Phase = RunPhase::Playing, .GameTick = 3.0, .Objects = { Tests::Support::Pose::MakeObject(1, 5, random, 1.0f, 2.0f, 3.0f) } };
    EXPECT_EQ(PoseDifference(pose, pose), "");

    RunPose other{ pose };
    float& value{ other.Objects[0].Nodes[4].Rotation[8] };
    value = std::bit_cast<float>(std::bit_cast<std::uint32_t>(value) ^ 1u);
    EXPECT_NE(PoseDifference(other, pose), "");

    GhostFrame expected{};
    GhostFrame made{};
    Oracle::FillGhostFrame(std::vector<RunPose>{ pose }, 1, 1.0f, expected);
    Oracle::FillGhostFrame(std::vector<RunPose>{ other }, 1, 1.0f, made);
    EXPECT_NE(Difference(made, expected), "");

    other = pose;
    other.GameTick = std::nextafter(pose.GameTick, 4.0);
    EXPECT_NE(PoseDifference(other, pose), "");
}

TEST(TheaterEqualTests, OnTheTicksAndBetweenThem)
{
    std::mt19937 random{ k_Seed };
    std::vector<SceneRun> runs{ { 0, k_Nodes, random }, { 1, k_Nodes, random }, { 2, k_Nodes, random } };
    // The last run starts between two samples and ends before the others.
    Pair pair{ WalkScene(runs, 1, 40, SceneMotion{}), std::array<std::array<std::uint32_t, 2>, 3>{ { { 0, 78 }, { 10, 78 }, { 11, 41 } } } };
    pair.LoadAll();
    pair.CompareTicks(0, 82);
    EXPECT_GT(pair.m_Seen.Blended, 1000u);
    EXPECT_GT(pair.m_Seen.Ended, 0u);
}

TEST(TheaterEqualTests, AcrossTheEdgeOfABlock)
{
    std::mt19937 random{ k_Seed };
    std::vector<SceneRun> runs{ { 0, k_Nodes, random }, { 1, k_Nodes, random } };
    Pair pair{ WalkScene(runs, 3, 12, SceneMotion{}), std::array<std::array<std::uint32_t, 2>, 2>{ { { 0, 70 }, { 4, 60 } } } };

    // Only the first block, then the last one too (a hole in the window), then the one between them.
    pair.CompareTicks(0, 72);
    EXPECT_EQ(pair.m_Seen.Playing, 0u);
    pair.Load(0);
    pair.CompareTicks(0, 72);
    pair.Load(2);
    pair.CompareTicks(0, 72);
    EXPECT_GT(pair.m_Seen.Pending, 0u);
    pair.Load(1);
    pair.m_Seen = {};
    pair.CompareTicks(0, 72);
    EXPECT_EQ(pair.m_Seen.Pending, 0u);
    EXPECT_GT(pair.m_Seen.Blended, 0u);
}

TEST(TheaterEqualTests, HolesJumpsAndTheEnd)
{
    std::mt19937 random{ k_Seed };
    std::vector<SceneRun> runs{ { 0, k_Nodes, random }, { 1, k_Nodes, random } };
    SceneBlocks scene{ WalkScene(runs, 1, 60, SceneMotion{}) };

    // A gap of 8 ticks (blended), one of 20 (a hole), and an object that jumps while the others walk.
    std::erase_if(scene[0], [](const auto& frame) { return (frame.GameTick > 20 && frame.GameTick < 28) || (frame.GameTick > 50 && frame.GameTick < 70); });
    for (auto& frame : scene[0])
    {
        if (frame.GameTick < 90) continue;
        for (auto& position : frame.Objects[1].Positions) position[0] += 5'000'000;
    }

    // The first run starts long before its first sample and goes on after its last one.
    for (auto& frame : scene[0]) frame.GameTick += 30;
    Pair pair{ scene, std::array<std::array<std::uint32_t, 2>, 2>{ { { 10, 190 }, { 40, 140 } } } };
    pair.LoadAll();
    pair.CompareTicks(10, 195);
    EXPECT_GT(pair.m_Seen.Missing, 0u);
    EXPECT_GT(pair.m_Seen.Held, 0u);
    EXPECT_GT(pair.m_Seen.Blended, 0u);
    EXPECT_GT(pair.m_Seen.Ended, 0u);
}

TEST(TheaterEqualTests, ObjectsThatComeGoAndChangePlace)
{
    std::mt19937 random{ k_Seed };
    std::vector<SceneRun> runs{ { 0, k_Nodes, random }, { 1, k_Nodes, random } };
    SceneBlocks scene(1);
    for (std::uint32_t tick{ 0 }; tick < 120; tick += k_ScenePeriod)
    {
        scene[0].push_back(SceneFrame(tick, runs));
        for (SceneRun& run : runs) run.Move(SceneMotion{});

        std::vector<PoseObject>& objects{ runs[0].m_Objects };
        const std::uint32_t step{ tick / k_ScenePeriod };
        if (step % 5 == 1 && !objects.empty()) std::ranges::rotate(objects, objects.begin() + 1);
        if (step % 7 == 2 && !objects.empty()) objects.back().Handle += 0x10;
        if (step % 11 == 3 && !objects.empty() && objects.front().Nodes.size() > 1) objects.front().Nodes.pop_back();
        if (step % 11 == 4 && objects.size() > 2) objects.pop_back();
        // The same handle twice in a frame: the first one is the one that counts.
        if (step == 20) objects.push_back(objects.front());
        if (step == 30) objects.clear();
        if (step == 34) objects = runs[1].m_Objects;
        if (step == 34) for (PoseObject& object : objects) object.OwnerPlayer = PlayerOf(0);
        if (step == 40) objects.front().Nodes.clear();
    }

    Pair pair{ scene, std::array<std::array<std::uint32_t, 2>, 2>{ { { 0, 118 }, { 0, 118 } } } };
    pair.LoadAll();
    pair.CompareTicks(0, 118);
    EXPECT_GT(pair.m_Seen.Held, 0u);
    EXPECT_GT(pair.m_Seen.Blended, 0u);
}

TEST(TheaterEqualTests, EveryNodeCountFrom1To9)
{
    std::mt19937 random{ k_Seed };
    constexpr std::array<std::size_t, 9> nodes{ 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    std::vector<SceneRun> runs{ { 0, nodes, random } };
    Pair pair{ WalkScene(runs, 1, 30, SceneMotion{ .IsScaled = true }), std::array<std::array<std::uint32_t, 2>, 1>{ { { 0, 58 } } } };
    pair.LoadAll();
    pair.CompareTicks(0, 58);
    EXPECT_GT(pair.m_Seen.Blended, 0u);
}

TEST(TheaterEqualTests, TurnsNarrowWideAndOpposite)
{
    // From turns that take the straight line of Slerp to new rotations at every sample, so each component is the largest and both signs of the dot come.
    for (const double turn : { 0.0, 1e-6, 0.01, 0.05, 0.5, 5.0 })
    {
        std::mt19937 random{ k_Seed };
        std::vector<SceneRun> runs{ { 0, k_Nodes, random } };
        Pair pair{ WalkScene(runs, 1, 30, SceneMotion{ .Turn = turn }), std::array<std::array<std::uint32_t, 2>, 1>{ { { 0, 58 } } } };
        pair.LoadAll();
        pair.CompareTicks(0, 58);
        EXPECT_GT(pair.m_Seen.Blended, 0u) << turn;
    }
}

TEST(TheaterEqualTests, PositionsAcrossZeroAndScales)
{
    for (const float step : { 0.0f, 0.002f, 0.4f })
    {
        std::mt19937 random{ k_Seed };
        std::vector<SceneRun> runs{ { 0, k_Nodes, random } };
        for (PoseObject& object : runs[0].m_Objects)
        {
            for (BoneMatrix& node : object.Nodes) node.Translation = { 0.0f, 0.0f, 0.0f };
        }

        Pair pair{ WalkScene(runs, 1, 40, SceneMotion{ .Step = step, .IsScaled = step > 0.1f }), std::array<std::array<std::uint32_t, 2>, 1>{ { { 0, 78 } } } };
        pair.LoadAll();
        pair.CompareTicks(0, 78);
        EXPECT_GT(pair.m_Seen.Blended, 0u) << step;
    }
}

TEST(TheaterEqualTests, TheFlagAndTheVehicleOfTheRun)
{
    std::mt19937 random{ k_Seed };
    constexpr std::array<std::size_t, 3> crew{ 51, 3, 7 };
    std::vector<SceneRun> runs{ { 0, crew, random }, { 1, crew, random }, { 2, crew, random } };

    // The third object of the first run is the flag it carries. The one of the second is the ride of the third run, whose driver is the second.
    PoseObject& flag{ runs[0].m_Objects[2] };
    flag.Role = PoseRole::World;
    flag.OwnerPlayer = k_NoHandle;
    PoseObject& ride{ runs[1].m_Objects[2] };
    ride.Role = PoseRole::Parent;
    ride.ParentHandle = k_NoHandle;
    runs[2].m_Objects[0].ParentHandle = ride.Handle;

    SceneBlocks scene{ WalkScene(runs, 3, 20, SceneMotion{}) };
    // The last tick of the first block comes again, moved, as the first one of the second.
    scene[1].insert(scene[1].begin(), scene[1].front());
    scene[1].front().GameTick = scene[0].back().GameTick;

    Pair pair{ scene, std::array<std::array<std::uint32_t, 2>, 3>{ { { 0, 118 }, { 0, 118 }, { 20, 100 } } } };
    pair.Load(1);
    pair.Load(0);
    pair.CompareTicks(0, 118);
    // The last block cannot be read: a hole, not a wait.
    pair.Load(2, "broken");
    pair.CompareTicks(0, 118);
    EXPECT_GT(pair.m_Seen.Pending, 0u);
    EXPECT_GT(pair.m_Seen.Missing, 0u);
    EXPECT_GT(pair.m_Seen.Blended, 0u);
}

TEST(TheaterEqualTests, AnyNumberOfThreadsGivesTheSame)
{
    std::mt19937 random{ k_Seed };
    constexpr std::array<std::size_t, 3> nodes{ 9, 2, 5 };
    std::vector<SceneRun> runs{};
    std::vector<std::array<std::uint32_t, 2>> ticks{};
    for (std::uint32_t run{ 0 }; run < 300; ++run)
    {
        runs.emplace_back(run, nodes, random);
        // Some runs are over before the others, so the ghosts are not in the places of their runs.
        ticks.push_back({ 0, 20 + (run % 60) });
    }

    Pair pair{ WalkScene(runs, 1, 40, SceneMotion{}), ticks };
    pair.LoadAll();
    for (const std::size_t threads : { 1uz, 2uz, 4uz, 8uz })
    {
        for (const double seconds : { 0.0, 0.21, 0.55, 1.0, 1.3 }) pair.Compare(seconds, threads);
    }
    EXPECT_GT(pair.m_Seen.Blended, 0u);
    EXPECT_GT(pair.m_Seen.Ended, 0u);
}

TEST(TheaterEqualTests, NothingCopiesAShare)
{
    // More arrivals than any growth of a vector would hold without moving what it has.
    constexpr std::size_t count{ 64 };
    TheaterWindowStore store{};
    const std::uint64_t generation{ store.Reset() };
    std::vector<std::size_t> runs(count);
    std::ranges::iota(runs, std::size_t{ 0 });
    for (const std::size_t run : runs) store.Want(generation, run, std::vector<RunBlock>{ RunBlock{} }, {});

    std::stop_source stop{};
    const std::optional<WindowJob> job{ store.Take(stop.get_token()) };
    ASSERT_TRUE(job.has_value());
    ASSERT_EQ(job->Runs.size(), count);

    std::vector<RunShare> shares(count);
    std::vector<const RunSample*> samples{};
    std::vector<const RunPart*> parts{};
    const std::shared_ptr<const PoseBlock> block{ std::make_shared<const PoseBlock>() };
    for (RunShare& share : shares)
    {
        share.Samples.resize(3);
        const std::shared_ptr<RunPart> part{ std::make_shared<RunPart>() };
        part->Poses = block;
        share.Part = part;
        parts.push_back(part.get());
        samples.push_back(share.Samples.data());
    }
    store.Complete(*job, std::move(shares));

    std::vector<WindowArrival> arrivals{};
    store.Drain(generation, arrivals, count);
    ASSERT_EQ(arrivals.size(), count);
    for (std::size_t index{ 0 }; index < count; ++index)
    {
        EXPECT_EQ(arrivals[index].Share.Samples.data(), samples[index]) << "arrival " << index;
        EXPECT_EQ(arrivals[index].Share.Part.get(), parts[index]) << "arrival " << index;
        EXPECT_EQ(arrivals[index].Share.Part->Poses.get(), block.get()) << "arrival " << index;
    }
}