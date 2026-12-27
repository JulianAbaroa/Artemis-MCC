#include <gtest/gtest.h>

import Common.Log.Type;
import Common.Log.System;
import Services.Settings.State;
import Services.Telemetry.State;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import Tests.Support.Theater;
import Tests.Support.TheaterOracle;
import std;

// The player of the theater from the outside (TL2): the frames of Present on one side, the requests of the panel, and the ghosts it publishes against
// Tests.Support.TheaterOracle at the seconds they say. Nothing here depends on which thread makes them.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;
    namespace Oracle = Tests::Support::TheaterOracle;
    namespace Player = DevTools::Viewer::Theater::System;

    using Common::Log::System::Log;
    using Common::Log::Type::LogMessage;
    using Common::Log::Type::LogSink;
    using Services::Settings::State::SettingsStore;
    using Services::Telemetry::State::TelemetryStore;
    using Engine::Render::DrawCapture::State::GhostFrameStore;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Tests::Support::TheaterOracle::RunRecording;
    using Tests::Support::TheaterOracle::RunShare;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::System::DirectorService;
    using DevTools::Viewer::Director::System::OrbitPose;
    using DevTools::Viewer::Director::Type::CuePhase;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFrame;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::State::TheaterWindowStore;
    using DevTools::Viewer::Theater::System::TheaterService;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::TheaterSpeedStep;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using Tests::Support::Theater::SceneBlocks;
    using Tests::Support::Theater::SceneIndex;
    using Tests::Support::Theater::SceneMotion;
    using Tests::Support::Theater::SceneRun;
    using Tests::Support::Theater::TemporaryFolder;
    using Tests::Support::Theater::WalkScene;
    using Tests::Support::Theater::WriteScene;

    constexpr std::size_t k_Runs{ 40 };
    constexpr std::uint32_t k_LastTick{ 594 };

    // Keeps the messages of any thread.
    class SharedSink : public LogSink
    {
    public:
        SharedSink() = default;
        ~SharedSink() override = default;

        auto Write(const LogMessage& message) -> void override
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            m_Texts.push_back(std::format("{} {}", message.Tag, message.Message));
        }

        auto CountOf(std::string_view text) -> std::size_t
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            return static_cast<std::size_t>(std::ranges::count_if(m_Texts, [text](const std::string& each) { return each.contains(text); }));
        }

    private:
        std::mutex m_Mutex{};
        std::vector<std::string> m_Texts{};
    };

    // A training of ten seconds and k_Runs runs in five blocks, shared by the tests.
    struct Training
    {
        TemporaryFolder Folder{ "Service" };
        std::string Index{};

        Training()
        {
            std::mt19937 random{ 7 };
            constexpr std::array<std::size_t, 4> nodes{ 20, 3, 5, 1 };
            std::vector<SceneRun> runs{};
            std::vector<std::array<std::uint32_t, 2>> ticks{};
            for (std::uint32_t run{ 0 }; run < k_Runs; ++run)
            {
                runs.emplace_back(run, nodes, random);
                ticks.push_back({ run % 7, k_LastTick - (run * 5) });
            }

            std::filesystem::create_directories(Folder.Path / "Poses");
            Folder.Touch("Poses/a.gpose", WriteScene(WalkScene(runs, 5, 60, SceneMotion{})).Bytes);
            Index = Folder.Touch("t.gidx", SceneIndex(ticks)).string();
        }
    };

    auto SharedTraining() -> const Training&
    {
        static const Training s_Training{};
        return s_Training;
    }

    // The whole runs of the training, in the order of the player, posed by the oracle.
    class Expected
    {
    public:
        Expected() : m_Library(Player::LoadLibrary(TheaterLoadRequest{ .IndexPath = SharedTraining().Index, .Best = 0 }, SharedTraining().Folder.Path / "Poses"))
        {
            std::vector<const RunLocation*> runs{};
            for (const RunLocation& run : m_Library.Runs)
            {
                runs.push_back(&run);
                m_Windows.push_back(RunRecording{ .Location = run, .IsWindow = true });
            }

            std::ifstream stream{ m_Library.Paths.at(0), std::ios::binary };
            for (std::size_t block{ 0 }; block < m_Library.Files.at(0).Blocks.size(); ++block)
            {
                std::vector<RunShare> shares{ Oracle::DistributeBlock(Codec::ReadBlock(stream, m_Library.Files[0], block), { .File = 0, .Block = block }, runs) };
                for (std::size_t run{ 0 }; run < runs.size(); ++run) Oracle::ExtendWindow(m_Windows[run], m_Library.Files, std::move(shares[run]));
            }
        }

        // return: Whether the frame is the one of its seconds, every byte of its nodes.
        auto IsSame(const GhostFrame& frame, const TheaterControls& controls) const -> bool
        {
            std::vector<RunPose> poses{};
            for (std::size_t run{ 0 }; run < m_Windows.size(); ++run)
            {
                const std::uint64_t update{ m_Library.Summary.Runs[run].Update };
                if (update < controls.Updates.First || (controls.Updates.Last != 0 && update > controls.Updates.Last)) continue;

                const std::optional<double> seconds{ Player::RunSecondsAt(frame.Seconds, m_Library.Summary.Runs[run].StartSeconds, controls.IsRealTime) };
                if (seconds) poses.push_back(Oracle::PoseAt(m_Windows[run], *seconds));
            }

            GhostFrame expected{};
            Oracle::FillGhostFrame(poses, controls.Copies, controls.CopySpacing, expected);
            return Tests::Support::Theater::Difference(frame, expected).empty();
        }

        TheaterLibrary m_Library{};

    private:
        std::vector<RunRecording> m_Windows{};
    };

    // The theater with its stores and a game that ticks.
    class Stage
    {
    public:
        // param workers: How many the service has. None: a HandWorker does their work.
        explicit Stage(std::size_t workers = Player::WorkerCount()) :
            m_Service(m_Log, m_Settings, m_Telemetry, m_Store, m_WindowStore, m_Ghosts, workers)
        {
            m_Settings.SetAppDataDirectory(SharedTraining().Folder.Path.string());
        }

        SharedSink m_Sink{};
        Log m_Log{ m_Sink };
        SettingsStore m_Settings{};
        TelemetryStore m_Telemetry{};
        TheaterStore m_Store{};
        TheaterWindowStore m_WindowStore{};
        GhostFrameStore m_Ghosts{};
        TheaterService m_Service;
        bool m_IsTicking{ true };

        // Puts every switch as given.
        auto Set(const TheaterControls& controls) -> void
        {
            m_Store.ChangeControls([&controls](TheaterControls& each) { each = controls; });
        }

        auto Load() -> void
        {
            m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = SharedTraining().Index, .Best = 0 });
        }

        auto Frame() -> void
        {
            if (m_IsTicking) m_Telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
            m_Service.OnFrame();
            std::this_thread::sleep_for(std::chrono::milliseconds{ 2 });
        }

        // Gives frames until the condition holds.
        // return: Whether it held within ten seconds.
        auto Until(const std::function<bool()>& condition) -> bool
        {
            const auto start{ std::chrono::steady_clock::now() };
            while (!condition())
            {
                if (std::chrono::steady_clock::now() - start > std::chrono::seconds{ 10 }) return false;
                this->Frame();
            }
            return true;
        }

        auto CountGhosts() const -> std::size_t
        {
            const auto frame{ m_Ghosts.ShareIfNewer(0) };
            return frame ? frame->Ghosts.size() : 0;
        }

        // Compares the frames published from now on.
        // return: How many frames were compared, or none when one was not the one of its seconds.
        auto CompareFrames(const Expected& expected, std::size_t frames) -> std::size_t
        {
            const TheaterControls controls{ m_Store.GetControls() };
            std::uint64_t seen{ 0 };
            std::size_t compared{ 0 };
            const bool isDone{ this->Until([&]()
                {
                    const auto frame{ m_Ghosts.ShareIfNewer(seen) };
                    if (!frame) return false;

                    seen = frame->Version;
                    if (frame->Ghosts.empty()) return false;
                    if (!expected.IsSame(*frame, controls))
                    {
                        ADD_FAILURE() << "the ghosts at " << frame->Seconds << " are not the ones of their seconds";
                        return true;
                    }
                    return ++compared == frames;
                }) };
            return isDone ? compared : 0;
        }
    };
}

namespace
{
    // The work of the workers of a stage without them, with one block that does not come: held back, or given as one that cannot be read.
    class HandWorker
    {
    public:
        HandWorker(TheaterWindowStore& store, const TheaterLibrary& library, std::size_t heldBlock) : m_Store(store), m_Library(library), m_Held(heldBlock),
            m_Thread([this](std::stop_token stop) { this->Work(stop); })
        {
        }

        std::atomic<bool> m_IsHolding{ true };
        std::atomic<bool> m_IsBroken{ false };
        std::atomic<std::size_t> m_HeldJobs{ 0 };

    private:
        TheaterWindowStore& m_Store;
        const TheaterLibrary& m_Library;
        std::size_t m_Held{ 0 };
        std::jthread m_Thread{};

        auto Give(const DevTools::Viewer::Theater::Type::WindowJob& job, bool isBroken) -> void
        {
            std::vector<const RunLocation*> runs{};
            for (const std::size_t run : job.Runs) runs.push_back(&m_Library.Runs[run]);
            Blam::Layout::Pose::Type::PoseBlock poses{};
            poses.Reason = "broken by the test";
            if (!isBroken)
            {
                std::ifstream stream{ m_Library.Paths.at(0), std::ios::binary };
                poses = Codec::ReadPoses(stream, m_Library.Files.at(0), job.Block.Block);
            }
            m_Store.Complete(job, Blam::Runtime::Theater::System::DistributeBlock(std::make_shared<const Blam::Layout::Pose::Type::PoseBlock>(std::move(poses)), job.Block, runs));
        }

        auto Work(std::stop_token stop) -> void
        {
            while (const auto job{ m_Store.Take(stop) })
            {
                if (job->Block.Block != m_Held)
                {
                    this->Give(*job, false);
                    continue;
                }

                // The block of the test is the last one asked in each place, so nothing else waits behind it.
                ++m_HeldJobs;
                while (m_IsHolding.load() && !stop.stop_requested()) std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
                this->Give(*job, m_IsBroken.load());
            }
        }
    };

    // The clock of the last ghosts shown, or -1.
    auto ShownSeconds(const Stage& stage) -> double
    {
        const auto frame{ stage.m_Ghosts.ShareIfNewer(0) };
        return frame ? frame->Seconds : -1.0;
    }
}

TEST(TheaterServiceTests, AClockThatStartsWaitsOnceForTheBlocksRightAfter)
{
    const Expected expected{};
    Stage stage{ 0 };
    HandWorker worker{ stage.m_WindowStore, expected.m_Library, 1 };
    stage.Set(TheaterControls{ .IsRealTime = false });
    stage.Load();
    // 1.6 s is in the first block of every run, less than 0.4 s from the next one at x2.
    stage.Set(TheaterControls{ .Speed = 2.0f, .IsRealTime = false });
    stage.m_Store.RequestSeek(1.6);
    ASSERT_TRUE(stage.Until([&]() { return worker.m_HeldJobs.load() != 0; }));
    for (int frame{ 0 }; frame < 25; ++frame) stage.Frame();
    EXPECT_LT(ShownSeconds(stage), 1.5);

    // It comes: the clock starts and does not stop at the end of the block.
    worker.m_IsHolding = false;
    ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) >= 1.6; }));
    std::size_t stops{ 0 };
    EXPECT_TRUE(stage.Until([&]()
        {
            if (stage.m_Store.GetPlayback().Pending != 0) ++stops;
            return ShownSeconds(stage) > 2.5;
        }));
    EXPECT_EQ(stops, 0u);
    EXPECT_EQ(stage.CompareFrames(expected, 60), 60u);
}

TEST(TheaterServiceTests, AClockThatStartsDoesNotWaitForeverForTheBlocksRightAfter)
{
    const Expected expected{};
    Stage stage{ 0 };
    HandWorker worker{ stage.m_WindowStore, expected.m_Library, 1 };
    stage.Set(TheaterControls{ .Speed = 2.0f, .IsRealTime = false });
    stage.Load();
    stage.m_Store.RequestSeek(1.6);
    ASSERT_TRUE(stage.Until([&]() { return worker.m_HeldJobs.load() != 0; }));

    // It never comes: the ghosts of the place play all the same, up to where the block is needed.
    const auto start{ std::chrono::steady_clock::now() };
    ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) >= 1.6; }));
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds{ 3 });
    EXPECT_LT(ShownSeconds(stage), 2.1);
}

TEST(TheaterServiceTests, ABlockRightAfterThatCannotBeReadDoesNotHoldTheClock)
{
    const Expected expected{};
    Stage stage{ 0 };
    HandWorker worker{ stage.m_WindowStore, expected.m_Library, 1 };
    worker.m_IsHolding = false;
    worker.m_IsBroken = true;
    stage.Set(TheaterControls{ .Speed = 2.0f, .IsRealTime = false });
    stage.Load();
    stage.m_Store.RequestSeek(1.6);
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().Seconds > 4.5 && stage.m_Store.GetPlayback().Playing != 0; }));
    EXPECT_NE(stage.m_Sink.CountOf("broken by the test"), 0u);
}

TEST(TheaterServiceTests, APausedClockShowsThePlaceWithoutTheBlocksRightAfter)
{
    const Expected expected{};
    Stage stage{ 0 };
    HandWorker worker{ stage.m_WindowStore, expected.m_Library, 1 };
    const TheaterControls controls{ .IsPaused = true, .Speed = 2.0f, .IsRealTime = false };
    stage.Set(controls);
    stage.Load();
    stage.m_Store.RequestSeek(1.6);
    ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) == 1.6; }));
    EXPECT_TRUE(expected.IsSame(*stage.m_Ghosts.ShareIfNewer(0), controls));
    EXPECT_NE(worker.m_HeldJobs.load(), 0u);
}

TEST(TheaterServiceTests, TheStartIsReadBeforeTheEndOfTheLoopAndNotWithoutLoop)
{
    const Expected expected{};
    for (const bool isLoop : { false, true })
    {
        // The first block does not come: it is only asked for the start.
        Stage stage{ 0 };
        HandWorker worker{ stage.m_WindowStore, expected.m_Library, 0 };
        stage.Set(TheaterControls{ .IsLoop = isLoop, .IsRealTime = false });
        stage.m_Store.RequestSeek(8.6);
        stage.Load();
        ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) > 9.2; })) << isLoop;
        EXPECT_EQ(worker.m_HeldJobs.load() != 0, isLoop);
        if (!isLoop) continue;

        // Then it comes, and the clock goes through the end: what it shows is what it should all along.
        worker.m_IsHolding = false;
        ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) < 1.0; }));
        EXPECT_EQ(stage.CompareFrames(expected, 60), 60u);
    }
}

TEST(TheaterServiceTests, TheVeryEndWithoutLoopIsNotAWait)
{
    // Starts whose seconds round so that the clock at the end is past the time of the run and not past its last tick.
    constexpr std::uint32_t last{ 590 };
    std::vector<std::uint32_t> starts{};
    for (std::uint32_t tick{ 1 }; tick < 500 && starts.size() < 3; ++tick)
    {
        const double start{ tick / 60.0 };
        const double seconds{ (last - tick) / 60.0 };
        const double played{ (start + seconds) - start };
        if (played > seconds && tick + (played * 60.0) <= last) starts.push_back(tick);
    }
    ASSERT_FALSE(starts.empty());

    for (const std::uint32_t start : starts)
    {
        const TemporaryFolder folder{ "End" };
        Stage stage{};
        stage.Set(TheaterControls{ .IsLoop = false, .IsRealTime = true });
        const std::vector<std::array<std::uint32_t, 2>> ticks{ { 0, 100 }, { start, last } };
        stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = folder.Touch("end.gidx", SceneIndex(ticks)).string(), .Best = 0 });
        ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().Playing != 0; })) << start;

        stage.m_Store.RequestSeek(100.0);
        const double length{ stage.m_Store.GetPlayback().Length };
        ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().Seconds == length; })) << start;
        for (int frame{ 0 }; frame < 30; ++frame) stage.Frame();
        EXPECT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().Pending == 0; })) << start;
    }
}

TEST(TheaterServiceTests, ADamagedFileDoesNotStopTheClock)
{
    // The second block of a copy of the training is overwritten: its header stays, its poses do not.
    const TemporaryFolder folder{ "Damaged" };
    std::filesystem::copy(SharedTraining().Folder.Path / "Poses", folder.Path / "Poses");
    const Expected expected{};
    {
        const auto& block{ expected.m_Library.Files.at(0).Blocks.at(1) };
        std::fstream file{ folder.Path / "Poses" / "a.gpose", std::ios::binary | std::ios::in | std::ios::out };
        file.seekp(static_cast<std::streamoff>(block.Offset + (block.CompressedBytes / 2)));
        const std::string noise(block.CompressedBytes / 2, '\x5A');
        file.write(noise.data(), static_cast<std::streamsize>(noise.size()));
    }

    Stage stage{};
    stage.m_Settings.SetAppDataDirectory(folder.Path.string());
    stage.Set(TheaterControls{ .Speed = 4.0f, .IsRealTime = false });
    stage.Load();
    stage.m_Store.RequestSeek(1.6);
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().Seconds > 4.5 && stage.m_Store.GetPlayback().Playing != 0; }));
    EXPECT_NE(stage.m_Sink.CountOf("could not be read"), 0u);
}

TEST(TheaterServiceTests, TheGhostsArePublishedAsTheirSecondsSay)
{
    const Expected expected{};
    ASSERT_EQ(expected.m_Library.Runs.size(), k_Runs);
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == k_Runs; }));
    EXPECT_EQ(stage.CompareFrames(expected, 60), 60u);

    // Forward, back and near the end, where the runs are over one after the other.
    for (const double seconds : { 7.0, 1.5, 8.4 })
    {
        stage.m_Store.RequestSeek(seconds);
        ASSERT_TRUE(stage.Until([&]()
            {
                const auto frame{ stage.m_Ghosts.ShareIfNewer(0) };
                return frame && std::abs(frame->Seconds - seconds) < 0.5;
            })) << seconds;
        EXPECT_EQ(stage.CompareFrames(expected, 20), 20u) << seconds;
    }

    EXPECT_EQ(stage.m_Sink.CountOf("ERROR"), 0u);
}

TEST(TheaterServiceTests, TheShownClockIsTheOneOfTheGhostsOfTheNextFrame)
{
    Stage stage{};
    EXPECT_EQ(stage.m_Service.GetShownClock().Load, 0u);
    stage.Set(TheaterControls{ .IsRealTime = false });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) > 0.2; }));

    std::size_t compared{ 0 };
    for (int frame{ 0 }; frame < 200; ++frame)
    {
        // note: The player keeps its frames made before the next one of the game, but a busy machine may be late: the clock is then the one of the ghosts shown.
        const double before{ ShownSeconds(stage) };
        const double next{ stage.m_Service.GetShownClock().Seconds };
        stage.Frame();
        const double shown{ ShownSeconds(stage) };
        if (shown < before) continue;

        EXPECT_TRUE(shown == next || next == before) << before << " " << next << " " << shown;
        if (shown == next && shown != before) ++compared;
    }
    EXPECT_GT(compared, 100u);

    // Hidden, the clock of the player goes on.
    stage.Set(TheaterControls{ .IsLoop = false, .IsShowGhosts = false, .IsRealTime = false });
    ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) < 0.0 || stage.CountGhosts() == 0; }));
    const double hidden{ stage.m_Service.GetShownClock().Seconds };
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Service.GetShownClock().Seconds > hidden + 0.05; }));

    // Another load is another clock, and none without runs.
    const std::uint64_t load{ stage.m_Service.GetShownClock().Load };
    EXPECT_GT(stage.m_Service.GetShownClock().Length, 0.0);
    stage.Load();
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Service.GetShownClock().Load == load + 1; }));
    stage.m_Store.RequestUnload();
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Service.GetShownClock().Load == 0; }));
}

TEST(TheaterServiceTests, TheDirectorHoldsTheClockAndTheSwitchesOfThePanelStayAsTheyWere)
{
    const Expected expected{};
    Stage stage{};
    const TheaterControls panel{ .IsPaused = true, .Speed = 3.0f, .IsRealTime = true };
    stage.Set(panel);
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) >= 0.0; }));

    // It goes there with the pause of the panel on, and says so when the poses of the place are there.
    TheaterHold hold{ .Serial = 5, .StartSeconds = 4.0, .Speed = 1.0f, .IsRealTime = false, .IsStill = true };
    stage.m_Store.SetHold(hold);
    ASSERT_TRUE(stage.Until([&]()
        {
            const auto clock{ stage.m_Service.GetShownClock() };
            return clock.HoldSerial == 5 && !clock.IsWaitingForPoses;
        }));
    EXPECT_EQ(stage.m_Service.GetShownClock().Seconds, 4.0);
    for (int frame{ 0 }; frame < 20; ++frame) stage.Frame();
    EXPECT_EQ(ShownSeconds(stage), 4.0);

    // The same serial does not jump again: it runs to the stop and not a frame further.
    hold.IsStill = false;
    hold.StopSeconds = 4.2;
    stage.m_Store.SetHold(hold);
    double last{ 4.0 };
    ASSERT_TRUE(stage.Until([&]()
        {
            EXPECT_GE(ShownSeconds(stage), last);
            last = ShownSeconds(stage);
            return last >= 4.2;
        }));
    for (int frame{ 0 }; frame < 20; ++frame) stage.Frame();
    EXPECT_EQ(ShownSeconds(stage), 4.2);
    const auto frame{ stage.m_Ghosts.ShareIfNewer(0) };
    ASSERT_TRUE(frame);
    EXPECT_TRUE(expected.IsSame(*frame, TheaterControls{ .IsRealTime = false }));

    // Let go, the panel rules again: paused.
    const TheaterControls after{ stage.m_Store.GetControls() };
    EXPECT_TRUE(after.IsPaused && after.IsLoop && after.IsRealTime && after.Speed == 3.0f);
    stage.m_Store.SetHold(std::nullopt);
    for (int each{ 0 }; each < 20; ++each) stage.Frame();
    EXPECT_EQ(stage.m_Service.GetShownClock().Seconds, 4.2);
}

TEST(TheaterServiceTests, TheCameraOfARetakeIsTheOneOfTheGhostsOnScreenInEveryTake)
{
    Stage stage{};
    stage.Set(TheaterControls{ .IsPaused = true, .IsRealTime = false });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return ShownSeconds(stage) >= 0.0; }));

    // A shot with a mark, at half speed: a second of the theater. The scene point goes before Present, and what it sets is seen with the ghosts of that Present.
    Shot shot{};
    shot.Id = 1;
    shot.Kind = ShotKind::Orbit;
    shot.Name = "orbit";
    shot.Radius = 5.0f;
    shot.DegreesPerSecond = 90.0f;
    shot.End = { .Kind = ShotEndKind::Seconds, .Value = 1.0f };
    shot.Mark.StartSeconds = 3.0;
    shot.Mark.Speed = 0.5f;
    shot.Mark.IsRealTime = false;
    DirectorFile file{};
    file.Shots.push_back(shot);
    DirectorStore store{};
    TrackStore tracks{};
    DevTools::Viewer::Director::State::PathStore paths{};
    DevTools::Viewer::Animator::State::ClockStore clocks{};
    DevTools::Viewer::Animator::State::ActorModelStore models{};
    DirectorService director{ store, tracks, paths, clocks, models, stage.m_Log };
    store.SetFile(file);

    for (int take{ 0 }; take < 2; ++take)
    {
        store.RequestRetake(0);

        // How many frames were compared in each fifth of the take. The camera never stops, so one frame of the ghosts of another moment is told by the comparison
        // itself: what is asked here is that no part of the take goes without one, and not how many frames the computer draws in it.
        std::array<std::size_t, 5> compared{};
        const bool isDone{ stage.Until([&]()
            {
                const auto clock{ stage.m_Service.GetShownClock() };
                const DirectorFrame frame{ director.Update(DirectorInput{ .Now = std::chrono::steady_clock::now(), .Theater = clock }) };
                stage.m_Store.SetHold(frame.Hold);
                const CuePhase cue{ store.GetStatus().Cue };
                stage.Frame();
                if (cue != CuePhase::Running && cue != CuePhase::Done) return false;

                // note: A player that was late may finish a frame between the clock and Present. There is no telling which ghosts that Present shows, so it is left out.
                if (cue == CuePhase::Running && ShownSeconds(stage) != clock.Seconds) return false;

                const auto expected{ OrbitPose(shot, ShownSeconds(stage) - 3.0) };
                EXPECT_EQ(frame.Eye.X, expected.Eye.X) << ShownSeconds(stage);
                EXPECT_EQ(frame.Eye.Y, expected.Eye.Y) << ShownSeconds(stage);
                const double share{ std::clamp(ShownSeconds(stage) - 3.0, 0.0, 1.0) };
                ++compared[(std::min)(static_cast<std::size_t>(share * static_cast<double>(compared.size())), compared.size() - 1)];
                return cue == CuePhase::Done;
            }) };
        ASSERT_TRUE(isDone);
        for (std::size_t part{ 0 }; part < compared.size(); ++part) EXPECT_GT(compared[part], 0u) << "part " << part;
        EXPECT_EQ(ShownSeconds(stage), 4.0);
    }
}

TEST(TheaterServiceTests, OnlyTheRunsOfTheUpdatesAskedAreShownWithNoNewLoad)
{
    // Run i of the training is of the update i + 1.
    const Expected expected{};
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false, .Updates = { .First = 5, .Last = 9 } });
    stage.Load();
    EXPECT_EQ(stage.CompareFrames(expected, 30), 30u);
    EXPECT_EQ(stage.CountGhosts(), 5u);
    EXPECT_EQ(stage.m_Store.GetPlayback().Hidden, static_cast<std::uint32_t>(k_Runs - 5));
    const double length{ stage.m_Store.GetPlayback().Length };
    const std::uint64_t load{ stage.m_Service.GetShownClock().Load };

    // Another range with the clock paused: the same second, other ghosts, whole.
    stage.Set(TheaterControls{ .IsPaused = true, .IsRealTime = false, .Updates = { .First = 5, .Last = 9 } });
    for (int frame{ 0 }; frame < 20; ++frame) stage.Frame();
    const double paused{ ShownSeconds(stage) };
    const TheaterControls late{ .IsPaused = true, .IsRealTime = false, .Updates = { .First = 30 } };
    stage.Set(late);
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == k_Runs - 29; }));
    EXPECT_EQ(ShownSeconds(stage), paused);
    EXPECT_TRUE(expected.IsSame(*stage.m_Ghosts.ShareIfNewer(0), late));

    // A shot of the director has its own, and the ones of the panel come back after it.
    stage.m_Store.SetHold(TheaterHold{ .Serial = 1, .StartSeconds = 3.0, .Updates = UpdateRange{ .First = 1, .Last = 2 }, .IsStill = true });
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 2; }));
    EXPECT_EQ(ShownSeconds(stage), 3.0);
    stage.m_Store.SetHold(std::nullopt);
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == k_Runs - 29; }));

    // None of the runs, then all of them again.
    stage.Set(TheaterControls{ .IsRealTime = false, .Updates = { .First = 500 } });
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 0; }));
    EXPECT_EQ(stage.m_Store.GetPlayback().Hidden, static_cast<std::uint32_t>(k_Runs));
    stage.Set(TheaterControls{ .IsRealTime = false });
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == k_Runs; }));
    EXPECT_EQ(stage.CompareFrames(expected, 30), 30u);
    EXPECT_EQ(stage.m_Store.GetPlayback().Length, length);
    EXPECT_EQ(stage.m_Service.GetShownClock().Load, load);
}

TEST(TheaterServiceTests, AHoldGoesOverTheSwitchesItSays)
{
    const TheaterControls panel{ .IsPaused = true, .Speed = 3.0f, .IsRealTime = true };
    const TheaterControls none{ Player::ApplyHold(TheaterHold{}, panel) };
    EXPECT_TRUE(none.IsPaused && !none.IsLoop && none.IsRealTime && none.Speed == 3.0f);

    const TheaterControls running{ Player::ApplyHold(TheaterHold{ .Speed = 0.5f, .IsRealTime = false }, panel) };
    EXPECT_TRUE(!running.IsPaused && !running.IsRealTime && running.Speed == 0.5f);

    EXPECT_TRUE(Player::ApplyHold(TheaterHold{ .Speed = 0.5f, .IsStill = true }, panel).IsPaused);
    EXPECT_TRUE(Player::ApplyHold(TheaterHold{ .Speed = 0.0f }, TheaterControls{}).IsPaused);
    EXPECT_FALSE(Player::ApplyHold(TheaterHold{ .IsUnpaused = true }, panel).IsPaused);
    EXPECT_TRUE(Player::ApplyHold(TheaterHold{ .IsUnpaused = true, .IsStill = true }, panel).IsPaused);
}

TEST(TheaterServiceTests, TheCopiesAreMadeAgainWhileTheClockIsPaused)
{
    const Expected expected{};
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == k_Runs; }));

    stage.Set(TheaterControls{ .IsPaused = true, .IsRealTime = false });
    for (int frame{ 0 }; frame < 30; ++frame) stage.Frame();
    const auto paused{ stage.m_Ghosts.ShareIfNewer(0) };
    for (int frame{ 0 }; frame < 30; ++frame) stage.Frame();
    EXPECT_EQ(stage.m_Ghosts.ShareIfNewer(paused->Version), nullptr);

    const TheaterControls copies{ .IsPaused = true, .IsRealTime = false, .Copies = 3, .CopySpacing = 1.5f };
    stage.Set(copies);
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 3 * k_Runs; }));
    const auto made{ stage.m_Ghosts.ShareIfNewer(0) };
    EXPECT_EQ(made->Seconds, paused->Seconds);
    EXPECT_TRUE(expected.IsSame(*made, copies));
}

TEST(TheaterServiceTests, TheClockWaitsForTheGame)
{
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().Seconds > 0.1; }));

    stage.m_IsTicking = false;
    ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().IsWaitingForGame; }));
    const double seconds{ stage.m_Store.GetPlayback().Seconds };
    for (int frame{ 0 }; frame < 50; ++frame) stage.Frame();
    EXPECT_EQ(stage.m_Store.GetPlayback().Seconds, seconds);

    stage.m_IsTicking = true;
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().Seconds > seconds; }));
}

TEST(TheaterServiceTests, HiddenGhostsStayHiddenAndComeBack)
{
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false });
    stage.Load();
    for (int round{ 0 }; round < 10; ++round)
    {
        stage.Set(TheaterControls{ .IsRealTime = false });
        ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() != 0; })) << round;

        stage.Set(TheaterControls{ .IsShowGhosts = false, .IsRealTime = false });
        ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 0; })) << round;
        for (int frame{ 0 }; frame < 15; ++frame)
        {
            stage.Frame();
            ASSERT_EQ(stage.CountGhosts(), 0u) << round;
        }
    }
}

TEST(TheaterServiceTests, AnUnloadForgetsTheRunsAndANewLoadPlays)
{
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false });
    for (int round{ 0 }; round < 5; ++round)
    {
        stage.Load();
        // An unload in the middle of a load, in the first frames, and one of runs that play.
        for (int frame{ 0 }; frame < round * 3; ++frame) stage.Frame();
        stage.m_Store.RequestUnload();
        ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetStatus().State == TheaterLoadState::Empty && stage.CountGhosts() == 0; })) << round;
        for (int frame{ 0 }; frame < 30; ++frame) stage.Frame();
        ASSERT_EQ(stage.CountGhosts(), 0u) << round;

        stage.Load();
        ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == k_Runs; })) << round;
        stage.m_Store.RequestUnload();
        ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 0; })) << round;
        EXPECT_EQ(stage.m_Store.GetPlayback().Playing, 0u);
    }

    // A load that fails says so and shows nothing.
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = "nothing.gidx" });
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Store.GetStatus().State == TheaterLoadState::Failed; }));
}

TEST(TheaterServiceTests, AMeasurementRunsItsStepsAndPutsTheCopiesBack)
{
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false, .Copies = 2 });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 2 * k_Runs; }));

    stage.m_Store.RequestMeasurement(TheaterMeasurement{ .Ghosts = { k_Runs, 4 * k_Runs }, .SettleSeconds = 0.3, .HoldSeconds = 0.4, .Label = "test" });
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 4 * k_Runs; }));
    ASSERT_TRUE(stage.Until([&]() { return stage.m_Sink.CountOf("Measurement finished") == 1; }));
    EXPECT_EQ(stage.m_Store.GetControls().Copies, 2u);
    EXPECT_EQ(stage.m_Sink.CountOf("Measurement step 1 of 2: the theater made the ghosts"), 1u);
    EXPECT_EQ(stage.m_Sink.CountOf("Measurement step 2 of 2: the theater made the ghosts"), 1u);
    EXPECT_EQ(stage.m_Sink.CountOf("made the ghosts 0 times"), 0u);
}

TEST(TheaterServiceTests, ATrainingNeverGoesFrameByFrameNorAtTheSpeedOfAFilm)
{
    Stage stage{};
    // One image per second of video would move the clock a second with each, eight at the fastest.
    stage.Set(TheaterControls{ .Speed = 50.0f, .VideoRate = 1, .IsLoop = false, .IsRealTime = false });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() > 0 && stage.m_Store.GetPlayback().Seconds > 0.0; }));
    const double first{ stage.m_Store.GetPlayback().Seconds };
    const auto start{ std::chrono::steady_clock::now() };
    for (int frame{ 0 }; frame < 10; ++frame) stage.Frame();
    const double real{ std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() };
    // The frames made ahead and the smoothed time go a little past the real time.
    EXPECT_LT(stage.m_Store.GetPlayback().Seconds - first, 8.0 * (real + 0.2));

    stage.m_Store.RequestMeasurement(TheaterMeasurement{ .Speeds = { TheaterSpeedStep{ .Speed = 20.0f } } });
    EXPECT_TRUE(stage.Until([&]() { return stage.m_Sink.CountOf("The speeds are measured with a film") == 1; }));
}

TEST(TheaterServiceTests, AMeasurementAndThePanelDoNotUndoEachOther)
{
    Stage stage{};
    stage.Set(TheaterControls{ .IsRealTime = false, .Copies = 2 });
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() == 2 * k_Runs; }));

    TheaterMeasurement measurement{ .SettleSeconds = 0.02, .HoldSeconds = 0.03, .Label = "panel" };
    for (std::size_t step{ 0 }; step < 40; ++step) measurement.Ghosts.push_back(static_cast<std::uint32_t>(step % 2 == 0 ? k_Runs : 2 * k_Runs));

    std::atomic<std::size_t> undone{ 0 };
    {
        // The panel edits its switches while the measurement changes the copies.
        const std::jthread panel{ [&](std::stop_token stop) {
            for (std::uint32_t edit{ 0 }; !stop.stop_requested(); ++edit)
            {
                const bool isPaused{ edit % 2 == 0 };
                const float speed{ edit % 4 < 2 ? 0.5f : 2.0f };
                stage.m_Store.ChangeControls([=](TheaterControls& controls) {
                    controls.IsPaused = isPaused;
                    controls.Speed = speed;
                });
                const TheaterControls now{ stage.m_Store.GetControls() };
                if (now.IsPaused != isPaused || now.Speed != speed) ++undone;
                std::this_thread::yield();
            }
        } };
        stage.m_Store.RequestMeasurement(measurement);
        EXPECT_TRUE(stage.Until([&]() { return stage.m_Sink.CountOf("Measurement finished") == 1; }));
    }

    EXPECT_EQ(undone.load(), 0u);
    EXPECT_EQ(stage.m_Store.GetControls().Copies, 2u);
}

TEST(TheaterServiceTests, ItCanGoAwayAtAnyMoment)
{
    for (int round{ 0 }; round < 25; ++round)
    {
        Stage stage{};
        stage.Set(TheaterControls{ .IsRealTime = false });
        if (round % 5 != 0) stage.Load();
        for (int frame{ 0 }; frame < round * 2; ++frame) stage.Frame();
        if (round % 3 == 0) stage.m_Store.RequestSeek(6.0);
        if (round % 4 == 0) stage.m_Store.RequestUnload();
        stage.m_Service.OnFrame();
    }
}

TEST(TheaterServiceTests, EachFrameOfTheGameShowsOneEvenStep)
{
    Stage stage{};
    TheaterControls controls{};
    controls.IsRealTime = false;
    stage.Set(controls);
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() > 0; }));

    // Frames of about 20 ms: the player has time to spare, so every one shows the next ghosts, and the clock moves the same in each however late a frame comes.
    std::vector<double> seconds{};
    std::uint64_t seen{ 0 };
    std::size_t still{ 0 };
    for (int frame{ 0 }; frame < 100; ++frame)
    {
        stage.m_Telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
        stage.m_Service.OnFrame();
        std::this_thread::sleep_for(std::chrono::milliseconds{ frame % 2 == 0 ? 15 : 25 });
        const auto shown{ stage.m_Ghosts.ShareIfNewer(seen) };
        // The first ones are of the time the frames of the load took.
        if (frame < 40) continue;
        if (!shown)
        {
            ++still;
            continue;
        }
        seen = shown->Version;
        seconds.push_back(shown->Seconds);
    }

    EXPECT_LE(still, 2u);
    ASSERT_GT(seconds.size(), 50u);
    std::size_t uneven{ 0 };
    const double even{ (seconds.back() - seconds.front()) / static_cast<double>(seconds.size() - 1) };
    EXPECT_GT(even, 0.015);
    for (std::size_t index{ 1 }; index < seconds.size(); ++index)
    {
        if (std::abs((seconds[index] - seconds[index - 1]) / even - 1.0) > 0.25) ++uneven;
    }
    EXPECT_LE(uneven, 2u);
}

TEST(TheaterServiceTests, APlayerSlowerThanTheGameStillStopsWithIt)
{
    Stage stage{};
    TheaterControls controls{};
    controls.IsRealTime = false;
    // The most copies and no wait between frames: the ghosts made are taken as fast as they come.
    controls.Copies = k_MaxCopies;
    stage.Set(controls);
    stage.Load();
    ASSERT_TRUE(stage.Until([&]() { return stage.CountGhosts() > 0; }));

    const auto play{ [&](std::chrono::milliseconds time, bool isTicking)
        {
            const auto end{ std::chrono::steady_clock::now() + time };
            while (std::chrono::steady_clock::now() < end)
            {
                if (isTicking) stage.m_Telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
                stage.m_Service.OnFrame();
                std::this_thread::yield();
            }
        } };
    play(std::chrono::milliseconds{ 200 }, true);

    // The game stops and its frames go on: past the time the ticks may take to change, the clock stands still.
    play(std::chrono::milliseconds{ 800 }, false);
    const double stopped{ stage.m_Store.GetPlayback().Seconds };
    play(std::chrono::milliseconds{ 200 }, false);
    EXPECT_EQ(stage.m_Store.GetPlayback().Seconds, stopped);
}