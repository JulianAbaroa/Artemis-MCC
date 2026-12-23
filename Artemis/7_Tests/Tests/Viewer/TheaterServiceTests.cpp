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
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::State::TheaterWindowStore;
    using DevTools::Viewer::Theater::System::TheaterService;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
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
        Stage()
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
        TheaterService m_Service{ m_Log, m_Settings, m_Telemetry, m_Store, m_WindowStore, m_Ghosts };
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