#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Json.System;
import Common.Json.Type;
import Common.Log.System;
import Common.Math.Type;
import Services.Settings.State;
import Services.Telemetry.State;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.MatchFile.System;
import Blam.Layout.MatchFile.Type;
import Blam.Layout.Pose.System;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.System;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import DevTools.Viewer.Theater.Type;
import Tests.Support.Log;
import Tests.Support.Theater;
import std;

// The film of a match in the theater (BOT3 A2): which .gpose and which match of it a .gmatch is, whose each object is, and the tick of what is on screen.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;
    namespace MatchCodec = Blam::Layout::MatchFile::System;
    namespace Player = DevTools::Viewer::Theater::System;

    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Services::Settings::State::SettingsStore;
    using Services::Telemetry::State::TelemetryStore;
    using Engine::Render::DrawCapture::State::GhostFrameStore;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchPlayer;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchRecording;
    using Blam::Layout::MatchFile::Type::MatchSample;
    using Blam::Layout::MatchFile::Type::MatchWriterState;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunScope;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::State::TheaterWindowStore;
    using DevTools::Viewer::Theater::System::FilmTickAt;
    using DevTools::Viewer::Theater::System::FormatTimeline;
    using DevTools::Viewer::Theater::System::IsMatchFile;
    using DevTools::Viewer::Theater::System::ListFilms;
    using DevTools::Viewer::Theater::System::LoadLibrary;
    using DevTools::Viewer::Theater::System::MakeFilmProbes;
    using DevTools::Viewer::Theater::System::PidOfFile;
    using DevTools::Viewer::Theater::System::TheaterService;
    using DevTools::Viewer::Theater::System::TimelineFileOf;
    using DevTools::Viewer::Theater::System::VideoTimelineRecorder;
    using DevTools::Viewer::Theater::Type::RunsMap;
    using DevTools::Viewer::Theater::Type::SpeedPlan;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterFilm;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::TheaterSpeedStep;
    using DevTools::Viewer::Theater::Type::TimelineImage;
    using DevTools::Viewer::Theater::Type::VideoTimeline;
    using Tests::Support::Log::CollectingSink;
    using Tests::Support::Theater::BipedOf;
    using Tests::Support::Theater::PlayerOf;
    using Tests::Support::Theater::SceneBlocks;
    using Tests::Support::Theater::SceneFrame;
    using Tests::Support::Theater::SceneMotion;
    using Tests::Support::Theater::SceneRun;
    using Tests::Support::Theater::TemporaryFolder;
    using Tests::Support::Theater::WriteScene;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::MatchFile::Type::k_MatchSampleEveryTicks;
    using DevTools::Viewer::Theater::Type::k_FrameWait;
    using DevTools::Viewer::Theater::Type::k_VideoClosingSeconds;
    using DevTools::Viewer::Theater::Type::k_MaxFilmSpeed;
    using DevTools::Viewer::Theater::Type::k_VideoRate;
    using Tests::Support::Theater::k_SceneMatch;
    using Tests::Support::Theater::k_ScenePeriod;
    using Tests::Support::Theater::k_ScenePid;

    constexpr std::uint32_t k_FirstTick{ 12 };
    constexpr std::uint32_t k_LastTick{ 594 };
    constexpr std::uint32_t k_Crate{ 0xE7000001 };
    constexpr std::uint32_t k_Vehicle{ 0xE7000002 };
    constexpr std::string_view k_MapName{ "Desert Bus: Test" };

    // A film of two players: a match before it elsewhere, and its own in three blocks, with a crate and a vehicle both ride.
    struct Film
    {
        TemporaryFolder Folder{ "Film" };
        std::filesystem::path Match{};

        // param shift: How far the .gmatch says the players are from where the .gpose has them.
        explicit Film(float shift = 0.0f)
        {
            constexpr std::array<std::size_t, 3> nodes{ 12, 3, 2 };
            std::mt19937 random{ 11 };
            std::vector<SceneRun> runs{};
            for (std::uint32_t run{ 0 }; run < 2; ++run) runs.emplace_back(run, nodes, random);
            for (PoseObject& object : runs[1].m_Objects)
            {
                for (auto& node : object.Nodes) node.Translation[0] += 40.0f;
            }

            const auto loose = [&](std::uint32_t handle, PoseRole role, std::uint32_t owner) -> PoseObject
            {
                PoseObject object{ runs[0].m_Objects[1] };
                object.Handle = handle;
                object.Role = role;
                object.OwnerPlayer = owner;
                object.ParentHandle = k_NoHandle;
                object.DefinitionIndex = handle;
                return object;
            };
            const std::array<PoseObject, 3> world{ loose(k_Vehicle, PoseRole::Parent, PlayerOf(0)), loose(k_Vehicle, PoseRole::Parent, PlayerOf(1)),
                loose(k_Crate, PoseRole::World, k_NoHandle) };

            const auto frameAt = [&](std::uint32_t tick, std::uint32_t match, float away) -> QuantizedPoseFrame
            {
                std::vector<SceneRun> shown{ runs };
                shown[1].m_Objects.insert(shown[1].m_Objects.end(), world.begin(), world.end());
                for (SceneRun& run : shown)
                {
                    for (PoseObject& object : run.m_Objects)
                    {
                        for (auto& node : object.Nodes) node.Translation[1] += away;
                    }
                }
                QuantizedPoseFrame frame{ SceneFrame(tick, shown) };
                frame.MatchId = match;
                return frame;
            };

            std::ofstream file{ Folder.Path / std::format("20260101_101010_{}.gmatch", k_ScenePid), std::ios::binary };
            Match = Folder.Path / std::format("20260101_101010_{}.gmatch", k_ScenePid);
            MatchWriterState state{};
            MatchCodec::WriteFileHeader(file, state);
            MatchCodec::WriteMeta(file, state, MatchMeta{ .MapVariant = std::string{ k_MapName },
                .Players = { MatchPlayer{ .Slot = 0, .Handle = PlayerOf(0) }, MatchPlayer{ .Slot = 1, .Handle = PlayerOf(1) } } });

            SceneBlocks scene(4);
            for (std::uint32_t tick{ 0 }; tick <= k_LastTick; tick += k_ScenePeriod)
            {
                if (tick < 200) scene[0].push_back(frameAt(tick, k_SceneMatch - 1, 100.0f));
                scene[1 + (tick / 200)].push_back(frameAt(tick, k_SceneMatch, 0.0f));
                if (tick >= k_FirstTick && tick % k_MatchSampleEveryTicks == 0)
                {
                    const auto row = [&](std::uint8_t slot) -> MatchPlayerRow
                    {
                        const auto& root{ runs[slot].m_Objects.front().Nodes.front().Translation };
                        return MatchPlayerRow{ .Slot = slot, .Bits = 3, .Position = { root[0], root[1] + shift, root[2] }, .Biped = BipedOf(slot), .Vehicle = k_NoHandle };
                    };
                    MatchCodec::WriteSample(file, state, MatchSample{ .Row = { .Tick = tick }, .Players = { row(0), row(1) } });
                }
                for (SceneRun& run : runs) run.Move(SceneMotion{});
            }
            MatchCodec::WriteEnd(file, state, {});

            std::filesystem::create_directories(Folder.Path / "Poses");
            Folder.Touch(std::format("Poses/20260101_100000_{}.gpose", k_ScenePid), WriteScene(scene).Bytes);
        }

        auto Load() const -> TheaterLibrary
        {
            return LoadLibrary(TheaterLoadRequest{ .IndexPath = Match.string() }, Folder.Path / "Poses");
        }
    };

    auto HandlesOf(const RunShare& share) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> handles{};
        for (const auto* object : share.Samples.front().Objects) handles.push_back(object->Handle);
        return handles;
    }
}

TEST(TheaterFilmTests, TheNameOfAFileSaysItsKindAndItsProcess)
{
    EXPECT_TRUE(IsMatchFile("a/20260101_101010_42.gmatch"));
    EXPECT_TRUE(IsMatchFile("a/B.GMATCH"));
    EXPECT_FALSE(IsMatchFile("a/20260101_101010_42.gmatch.part"));
    EXPECT_FALSE(IsMatchFile("a/run.gidx"));
    EXPECT_FALSE(IsMatchFile(""));

    EXPECT_EQ(PidOfFile("a/20260101_101010_4242.gmatch"), 4242u);
    EXPECT_EQ(PidOfFile("a/20260101_101010_4242.gpose"), 4242u);
    EXPECT_FALSE(PidOfFile("a/20260101_4242x.gpose").has_value());
    EXPECT_FALSE(PidOfFile("a/20260101_101010_.gpose").has_value());
    EXPECT_FALSE(PidOfFile("a/20260101_101010_99999999999.gpose").has_value());
    EXPECT_FALSE(PidOfFile("a/run_4242.gpose").has_value());
    EXPECT_FALSE(PidOfFile("a/run.gpose").has_value());
}

TEST(TheaterFilmTests, OnlyTheMatchesWithPosesAreListedAndTheNewestIsFirst)
{
    const TemporaryFolder folder{ "Films" };
    std::filesystem::create_directories(folder.Path / "Poses");
    folder.Touch("Poses/20260101_100000_1.gpose");
    folder.Touch("Poses/20260101_110000_2.gpose");
    const std::filesystem::path old{ folder.Touch("20260101_100500_1.gmatch") };
    const std::filesystem::path recent{ folder.Touch("20260101_110500_2.gmatch") };
    folder.Touch("20260101_120500_3.gmatch");
    folder.Touch("20260101_110600_2.gmatch.part");

    EXPECT_EQ(ListFilms(folder.Path, folder.Path / "Poses"), (std::vector<std::filesystem::path>{ recent, old }));
    EXPECT_TRUE(ListFilms(folder.Path / "missing", folder.Path / "Poses").empty());
    EXPECT_TRUE(ListFilms(folder.Path, folder.Path / "missing").empty());
}

TEST(TheaterFilmTests, AProbeHasWhoIsOnFootAndTheProbesAreSpreadOverTheMatch)
{
    MatchRecording recording{};
    recording.Meta = MatchMeta{ .Players = { MatchPlayer{ .Slot = 0, .Handle = 7 }, MatchPlayer{ .Slot = 1, .Handle = 8 }, MatchPlayer{ .Slot = 2, .Handle = 9 } } };
    for (std::uint32_t tick{ 0 }; tick < 600; tick += k_MatchSampleEveryTicks)
    {
        recording.Samples.push_back({ .Row = { .Tick = tick, .PlayerCount = 3 }, .FirstPlayer = static_cast<std::uint32_t>(recording.Players.size()) });
        // On foot, dead with a body, and in a vehicle, whose position is not the one of the root of the biped.
        recording.Players.push_back(MatchPlayerRow{ .Slot = 0, .Bits = 3, .Position = { 1.0f, 2.0f, 3.0f }, .Vehicle = k_NoHandle });
        recording.Players.push_back(MatchPlayerRow{ .Slot = 1, .Bits = 1, .Position = { 1.0f, 2.0f, 3.0f }, .Vehicle = k_NoHandle });
        recording.Players.push_back(MatchPlayerRow{ .Slot = 2, .Bits = 3, .Position = { 1.0f, 2.0f, 3.0f }, .Vehicle = 0xE0000001 });
    }

    const auto probes{ MakeFilmProbes(recording, 4) };
    ASSERT_EQ(probes.size(), 4u);
    for (const auto& probe : probes)
    {
        ASSERT_EQ(probe.Bodies.size(), 1u);
        EXPECT_EQ(probe.Bodies.front().first, 7u);
    }
    EXPECT_LT(probes.front().Tick, 150u);
    EXPECT_GE(probes.back().Tick, 450u);

    EXPECT_TRUE(MakeFilmProbes(recording, 0).empty());
    recording.Meta.reset();
    EXPECT_TRUE(MakeFilmProbes(recording, 4).empty());
}

TEST(TheaterFilmTests, AFilmIsTheMatchWhoseBodiesAreWhereItsPlayersAre)
{
    const Film film{};
    const TheaterLibrary library{ film.Load() };
    ASSERT_EQ(library.Reason, "");
    ASSERT_EQ(library.Runs.size(), 3u);

    ASSERT_TRUE(library.Summary.Film.has_value());
    EXPECT_EQ(library.Summary.Film->MatchFile, film.Match);
    EXPECT_EQ(library.Summary.Film->MapVariantName, k_MapName);
    EXPECT_EQ(library.Summary.Film->FirstTick, k_FirstTick);
    EXPECT_EQ(library.Summary.Film->LastTick, k_LastTick);
    EXPECT_EQ(Player::ReadRunsMaps(film.Match, film.Folder.Path / "Poses"), (std::vector<RunsMap>{ RunsMap{ .Name = std::string{ k_MapName }, .Runs = 1 } }));

    for (const RunLocation& run : library.Runs) EXPECT_EQ(run.Entry.MatchId, k_SceneMatch);
    EXPECT_EQ(library.Runs[0].Entry.Player, PlayerOf(0));
    EXPECT_EQ(library.Runs[0].Scope, RunScope::FilmPlayer);
    EXPECT_EQ(library.Runs[1].Entry.Player, PlayerOf(1));
    EXPECT_EQ(library.Runs[1].Scope, RunScope::FilmPlayer);
    EXPECT_EQ(library.Runs[2].Scope, RunScope::FilmWorld);
}

TEST(TheaterFilmTests, APlayerHasWhatItOwnsAndTheRestIsOfTheWorldOnce)
{
    const Film film{};
    const TheaterLibrary library{ film.Load() };
    ASSERT_EQ(library.Runs.size(), 3u);

    const std::array<const RunLocation*, 3> runs{ &library.Runs[0], &library.Runs[1], &library.Runs[2] };
    std::ifstream stream{ library.Paths.at(0), std::ios::binary };
    const auto where{ library.Runs[0].Blocks.front() };
    const std::vector<RunShare> shares{ Blam::Runtime::Theater::System::DistributeBlock(
        std::make_shared<const PoseBlock>(Codec::ReadPoses(stream, library.Files.at(0), where.Block)), where, runs) };
    ASSERT_EQ(shares.size(), 3u);
    for (const RunShare& share : shares) ASSERT_FALSE(share.Samples.empty());

    EXPECT_EQ(HandlesOf(shares[0]), (std::vector<std::uint32_t>{ BipedOf(0), BipedOf(0) + 1, BipedOf(0) + 2 }));
    EXPECT_EQ(HandlesOf(shares[1]), (std::vector<std::uint32_t>{ BipedOf(1), BipedOf(1) + 1, BipedOf(1) + 2 }));
    EXPECT_EQ(HandlesOf(shares[2]), (std::vector<std::uint32_t>{ k_Vehicle, k_Crate }));
}

TEST(TheaterFilmTests, AFilmOfAnotherMapIsNotLoaded)
{
    const Film film{};
    const std::uint32_t mapId{ film.Load().Runs.at(0).MapId };
    ASSERT_NE(mapId, 0u);

    const auto loadOn = [&film](std::uint32_t map) -> TheaterLibrary
    {
        return LoadLibrary(TheaterLoadRequest{ .IndexPath = film.Match.string(), .MapId = map }, film.Folder.Path / "Poses");
    };
    EXPECT_EQ(loadOn(mapId).Runs.size(), 3u);
    EXPECT_TRUE(loadOn(mapId + 1).Runs.empty());
    EXPECT_NE(loadOn(mapId + 1).Reason.find("map"), std::string::npos);
}

TEST(TheaterFilmTests, AFilmWithoutItsPosesSaysWhy)
{
    const Film elsewhere{ 20.0f };
    const TheaterLibrary library{ elsewhere.Load() };
    EXPECT_TRUE(library.Runs.empty());
    EXPECT_FALSE(library.Summary.Film.has_value());
    EXPECT_NE(library.Reason.find("no .gpose"), std::string::npos) << library.Reason;

    std::ofstream{ elsewhere.Match, std::ios::binary | std::ios::trunc } << "not a match";
    EXPECT_NE(elsewhere.Load().Reason.find("not a .gmatch"), std::string::npos) << elsewhere.Load().Reason;
}

TEST(TheaterFilmTests, TheTickOfTheFilmStaysInsideIt)
{
    const TheaterFilm film{ .FirstTick = 100, .LastTick = 700 };
    EXPECT_EQ(FilmTickAt(film, -3.0), 100u);
    EXPECT_EQ(FilmTickAt(film, 0.0), 100u);
    EXPECT_EQ(FilmTickAt(film, 2.0), 100u + (2 * static_cast<std::uint32_t>(k_TicksPerSecond)));
    EXPECT_EQ(FilmTickAt(film, 1000.0), 700u);
    EXPECT_EQ(FilmTickAt(TheaterFilm{ .FirstTick = 100, .LastTick = 50 }, 5.0), 100u);
}

TEST(TheaterFilmTests, TheTickIsTheOneOfTheGhostsOnScreenAndTheWorldIsLoose)
{
    const Film film{};
    CollectingSink sink{};
    Log log{ sink };
    SettingsStore settings{};
    settings.SetAppDataDirectory(film.Folder.Path.string());
    TelemetryStore telemetry{};
    TheaterStore store{};
    TheaterWindowStore windows{};
    GhostFrameStore ghosts{};
    TheaterService service{ log, settings, telemetry, store, windows, ghosts, Player::WorkerCount() };

    const auto frame = [&]() -> void
    {
        telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
        service.OnFrame();
        std::this_thread::sleep_for(std::chrono::milliseconds{ 2 });
    };
    const auto until = [&](const std::function<bool()>& condition) -> bool
    {
        const auto start{ std::chrono::steady_clock::now() };
        while (!condition())
        {
            if (std::chrono::steady_clock::now() - start > std::chrono::seconds{ 10 }) return false;
            frame();
        }
        return true;
    };

    EXPECT_FALSE(service.GetFilmTick().has_value());
    store.RequestLoad(TheaterLoadRequest{ .IndexPath = film.Match.string() });
    ASSERT_TRUE(until([&]() { const auto shown{ ghosts.ShareIfNewer(0) }; return shown && shown->Seconds > 0.2 && !shown->Ghosts.empty(); }));

    const TheaterFilm loaded{ .FirstTick = k_FirstTick, .LastTick = k_LastTick };
    for (int index{ 0 }; index < 50; ++index)
    {
        // note: What OnFrame publishes is seen in the next image: over the one of now the recap has the tick of the ghosts of before.
        const double before{ ghosts.ShareIfNewer(0)->Seconds };
        frame();
        const auto tick{ service.GetFilmTick() };
        ASSERT_TRUE(tick.has_value());
        EXPECT_EQ(tick->MatchFile, film.Match);
        EXPECT_EQ(tick->Tick, FilmTickAt(loaded, before));
    }

    const auto shown{ ghosts.ShareIfNewer(0) };
    ASSERT_EQ(shown->Ghosts.size(), 3u);
    const auto isLoose = [](const GhostPose& ghost) -> bool { return std::ranges::all_of(ghost.Objects, &GhostObject::IsLoose); };
    const auto isOwned = [](const GhostPose& ghost) -> bool { return std::ranges::none_of(ghost.Objects, &GhostObject::IsLoose); };
    EXPECT_TRUE(isOwned(shown->Ghosts[0]));
    EXPECT_TRUE(isOwned(shown->Ghosts[1]));
    EXPECT_TRUE(isLoose(shown->Ghosts[2]));
    EXPECT_EQ(shown->Ghosts[2].Objects.size(), 2u);

    // The recap goes with the speed of the image, and knows when the film stays at its end.
    EXPECT_EQ(service.GetFilmTick()->Speed, 1.0);
    EXPECT_FALSE(service.GetFilmTick()->IsOver);
    store.ChangeControls([](TheaterControls& each) {
        each.Speed = 4.0f;
        each.IsLoop = false;
    });
    ASSERT_TRUE(until([&]() { return service.GetFilmTick()->IsOver; }));
    EXPECT_EQ(service.GetFilmTick()->Speed, 4.0);
    EXPECT_EQ(service.GetFilmTick()->Tick, k_LastTick);

    // With the ghosts hidden it is the one of the player, and none without the film.
    store.ChangeControls([](TheaterControls& each) { each.IsShowGhosts = false; });
    ASSERT_TRUE(until([&]() { const auto now{ ghosts.ShareIfNewer(0) }; return !now || now->Ghosts.empty(); }));
    EXPECT_TRUE(service.GetFilmTick().has_value());
    store.RequestUnload();
    EXPECT_TRUE(until([&]() { return !service.GetFilmTick().has_value(); }));
}

namespace
{
    // The theater with the film of the tests and a game that ticks.
    class FilmStage
    {
    public:
        explicit FilmStage(const std::filesystem::path& artemis)
        {
            m_Settings.SetAppDataDirectory(artemis.string());
        }

        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        SettingsStore m_Settings{};
        TelemetryStore m_Telemetry{};
        TheaterStore m_Store{};
        TheaterWindowStore m_Windows{};
        GhostFrameStore m_Ghosts{};
        TheaterService m_Service{ m_Log, m_Settings, m_Telemetry, m_Store, m_Windows, m_Ghosts, Player::WorkerCount() };

        // param isTicking: Whether the game advances.
        auto Frame(std::chrono::microseconds rest, bool isTicking = true) -> void
        {
            if (isTicking) m_Telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
            m_Service.OnFrame();
            std::this_thread::sleep_for(rest);
        }

        auto Until(const std::function<bool()>& condition, std::chrono::seconds most = std::chrono::seconds{ 10 }) -> bool
        {
            const auto start{ std::chrono::steady_clock::now() };
            while (!condition())
            {
                if (std::chrono::steady_clock::now() - start > most) return false;
                this->Frame(std::chrono::milliseconds{ 2 });
            }
            return true;
        }

        // return: The clock of the ghosts on screen, or -1.
        auto Seconds() const -> double
        {
            const auto shown{ m_Ghosts.ShareIfNewer(0) };
            return shown && !shown->Ghosts.empty() ? shown->Seconds : -1.0;
        }
    };
}

TEST(TheaterFilmTests, FrameByFrameEveryImageIsOneOfTheVideoHoweverLongItTakes)
{
    const Film film{};
    FilmStage stage{ film.Folder.Path };
    constexpr float k_Speed{ 4.0f };
    stage.m_Store.ChangeControls([](TheaterControls& each) {
        each.Speed = k_Speed;
        each.VideoRate = k_VideoRate;
        each.IsLoop = false;
    });
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = film.Match.string() });
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > 0.2; }));

    // Images in time and late ones: the film moves the same in all, and none is left without its players.
    const double step{ k_Speed / static_cast<double>(k_VideoRate) };
    const double length{ stage.m_Store.GetPlayback().Length };
    double last{ stage.Seconds() };
    std::size_t images{ 0 };
    // note: The last image has just come, and the next one is not due before its time.
    std::this_thread::sleep_for(std::chrono::milliseconds{ 17 });
    while (last + step < length)
    {
        stage.Frame(std::chrono::milliseconds{ images % 5 == 0 ? 40 : 17 });
        ASSERT_NEAR(stage.Seconds() - last, step, 1e-6) << "image " << images;
        last = stage.Seconds();
        ++images;
    }
    EXPECT_GT(images, 60u);

    // At the end there is nothing to wait for.
    stage.Frame(std::chrono::milliseconds{ 30 });
    EXPECT_EQ(stage.Seconds(), length);
    const auto start{ std::chrono::steady_clock::now() };
    for (int image{ 0 }; image < 20; ++image) stage.Frame(std::chrono::microseconds{ 0 });
    EXPECT_LT(std::chrono::steady_clock::now() - start, k_FrameWait);
    EXPECT_TRUE(stage.m_Service.GetFilmTick()->IsOver);
}

TEST(TheaterFilmTests, FrameByFrameAGameFasterThanTheVideoShowsAnImageMoreThanOnce)
{
    const Film film{};
    FilmStage stage{ film.Folder.Path };
    stage.m_Store.ChangeControls([](TheaterControls& each) {
        each.VideoRate = k_VideoRate;
        each.IsLoop = false;
    });
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = film.Match.string() });
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > 0.1; }));

    // Many images of the game in half a second, and only the ones of the video among them.
    const double first{ stage.Seconds() };
    const auto start{ std::chrono::steady_clock::now() };
    std::size_t presents{ 0 };
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds{ 500 })
    {
        stage.Frame(std::chrono::microseconds{ 0 });
        ++presents;
    }
    const double seconds{ std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() };
    EXPECT_GT(presents, 100u);
    EXPECT_NEAR(stage.Seconds() - first, seconds, 0.06);
}

TEST(TheaterFilmTests, FrameByFrameAGameAtTwiceTheRateShowsEachImageTwice)
{
    const Film film{};
    FilmStage stage{ film.Folder.Path };
    stage.m_Store.ChangeControls([](TheaterControls& each) {
        each.VideoRate = k_VideoRate;
        each.IsLoop = false;
    });
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = film.Match.string() });
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > 0.1; }));

    // note: The frames of the game are waited for awake, because a sleep of Windows is longer than one of them.
    std::map<double, std::size_t> frames{};
    const std::chrono::duration<double> period{ 0.5 / static_cast<double>(k_VideoRate) };
    const auto start{ std::chrono::steady_clock::now() };
    // The images begin anywhere between two frames, and the first ones only bring them to one.
    constexpr int k_Settling{ 60 };
    for (int frame{ 1 }; frame <= k_Settling + 120; ++frame)
    {
        while (std::chrono::steady_clock::now() - start < period * frame) std::this_thread::yield();
        stage.Frame(std::chrono::microseconds{ 0 });
        if (frame > k_Settling) ++frames[stage.Seconds()];
    }

    // The image at each end is cut, and a machine at work may be late now and then.
    const auto twice{ std::ranges::count_if(frames, [](const auto& image) { return image.second == 2; }) };
    EXPECT_NEAR(static_cast<double>(frames.size()), 60.0, 4.0);
    EXPECT_GE(twice, static_cast<std::ptrdiff_t>(frames.size() * 8 / 10));
}

TEST(TheaterFilmTests, AVideoGoesAtTheSpeedsOfItsPlanAndStaysAtItsEnd)
{
    const Film film{};
    FilmStage stage{ film.Folder.Path };
    constexpr float k_Asked{ 75.0f };
    stage.m_Store.ChangeControls([](TheaterControls& each) {
        each.VideoSeconds = k_Asked;
        each.VideoRate = k_VideoRate;
        // Neither the speed nor the loop count.
        each.Speed = 7.0f;
        each.IsLoop = true;
    });
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = film.Match.string() });

    // Without its plan, or with the one of another film or length, it waits where it is and does not hold the game.
    ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().IsWaitingForPlan && stage.Seconds() == 0.0; }));
    const double length{ stage.m_Store.GetPlayback().Length };
    const SpeedPlan plan{ .MatchFile = film.Match, .VideoSeconds = k_Asked, .Points = { {}, { .Video = 0.5, .Film = 0.5 }, { .Video = 1.0, .Film = length } } };
    SpeedPlan other{ plan };
    other.VideoSeconds = 90.0f;
    stage.m_Store.SetSpeedPlan(std::make_shared<const SpeedPlan>(other));
    for (int image{ 0 }; image < 5; ++image) stage.Frame(std::chrono::milliseconds{ 2 });
    const auto start{ std::chrono::steady_clock::now() };
    for (int image{ 0 }; image < 20; ++image) stage.Frame(std::chrono::microseconds{ 0 });
    EXPECT_LT(std::chrono::steady_clock::now() - start, k_FrameWait);
    EXPECT_EQ(stage.Seconds(), 0.0);

    // Every image is the one of its moment of the video, first at x1 and then faster.
    stage.m_Store.SetSpeedPlan(std::make_shared<const SpeedPlan>(plan));
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > 0.0; }));
    const double step{ 1.0 / static_cast<double>(k_VideoRate) };
    double video{ stage.Seconds() };
    ASSERT_LT(video, 0.4);
    // note: The last image has just come, and the next one is not due before its time.
    std::this_thread::sleep_for(std::chrono::milliseconds{ 17 });
    while (video + step < 1.0 - 1e-6)
    {
        stage.Frame(std::chrono::milliseconds{ 17 });
        video += step;
        ASSERT_NEAR(stage.Seconds(), video <= 0.5 ? video : std::lerp(0.5, length, (video - 0.5) * 2.0), 1e-6) << "second " << video;
    }

    ASSERT_TRUE(stage.Until([&]() { return stage.m_Service.GetFilmTick()->IsOver; }));
    for (int image{ 0 }; image < 20; ++image) stage.Frame(std::chrono::milliseconds{ 1 });
    EXPECT_EQ(stage.Seconds(), length);
    EXPECT_NEAR(stage.m_Store.GetPlayback().VideoLength, 1.0 + k_VideoClosingSeconds, 1e-6);
    EXPECT_NEAR(stage.m_Store.GetPlayback().VideoSeconds, 1.0, 1e-6);

    // The map of its time is next to the .gmatch, whole: from the first tick to the last one.
    const std::filesystem::path map{ TimelineFileOf(film.Match) };
    ASSERT_TRUE(stage.Until([&]() { return std::filesystem::exists(map); }));
    std::ifstream stream{ map, std::ios::binary };
    const std::string text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
    stream.close();
    EXPECT_TRUE(text.starts_with(std::format("{{\"schema\": \"reach-video-timeline/1\", \"match\": \"{}\", ", film.Match.filename().string())));
    EXPECT_TRUE(text.contains(std::format("\"points\": [[0.000, {}], ", k_FirstTick)));
    EXPECT_TRUE(text.ends_with(std::format(", {}]]}}\n", k_LastTick)));

    // Back at its start it plays again and has a new map, though it was not paused.
    std::filesystem::remove(map);
    stage.m_Store.RequestSeek(0.0);
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() == 0.0; }));
    ASSERT_TRUE(stage.Until([&]() { return std::filesystem::exists(map); }));
    EXPECT_EQ(stage.Seconds(), length);

    // One that is stopped leaves no map.
    std::filesystem::remove(map);
    stage.m_Store.RequestSeek(0.0);
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() == 0.0; }));
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > 0.1; }));
    ASSERT_LT(stage.Seconds(), length);
    stage.m_Store.ChangeControls([](TheaterControls& each) {
        each.VideoSeconds = 0.0f;
        each.IsLoop = false;
    });
    ASSERT_TRUE(stage.Until([&]() { return stage.m_Service.GetFilmTick()->IsOver; }));
    for (int image{ 0 }; image < 20; ++image) stage.Frame(std::chrono::milliseconds{ 1 });
    EXPECT_FALSE(std::filesystem::exists(map));
}

TEST(TheaterFilmTests, TheMapOfAVideoHasTheRealTimeOfItsImages)
{
    VideoTimelineRecorder recorder{};
    const std::chrono::steady_clock::time_point begin{ std::chrono::hours{ 1 } };
    const auto see = [&](double real, double seconds) -> std::optional<VideoTimeline>
    {
        return recorder.See(TimelineImage{ .Now = begin + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>{ real }), .Seconds = seconds, .Length = 10.0,
            .Tick = 100 + static_cast<std::uint32_t>(seconds * 60.0), .MatchFile = "C:/Films/a_1.gmatch" });
    };

    // A video found in the middle has no start, so it has no map.
    EXPECT_FALSE(see(0.0, 9.0));
    EXPECT_FALSE(see(0.1, 10.0));

    // It waits five seconds at its start, goes at 20 images per second instead of 60 for a while, and then at 100, which are more than the map needs.
    EXPECT_FALSE(see(1.0, 0.0));
    EXPECT_FALSE(see(6.0, 0.0));
    EXPECT_FALSE(see(6.06, 1.0));
    EXPECT_FALSE(see(6.12, 2.0));
    for (int image{ 1 }; image < 30; ++image) EXPECT_FALSE(see(6.12 + image * 0.01, 2.0 + image * 0.1));
    const std::optional<VideoTimeline> map{ see(8.0, 10.0) };
    ASSERT_TRUE(map);
    EXPECT_NEAR(map->ClosingStart, 2.0, 1e-6);
    ASSERT_GE(map->Points.size(), 5u);
    EXPECT_EQ(map->Points[0].Video, 0.0);
    EXPECT_EQ(map->Points[0].Tick, 100u);
    EXPECT_NEAR(map->Points[1].Video, 0.06, 1e-6);
    EXPECT_EQ(map->Points[1].Tick, 160u);
    EXPECT_NEAR(map->Points.back().Video, 2.0, 1e-6);
    EXPECT_EQ(map->Points.back().Tick, 700u);
    for (std::size_t point{ 1 }; point + 1 < map->Points.size(); ++point) EXPECT_LT(map->Points[point].Video - map->Points[point - 1].Video, 0.1);
    EXPECT_LE(map->Points.size(), 10u);

    // Once: its last image stays, and a new video starts again from 0.
    EXPECT_FALSE(see(8.1, 10.0));
    EXPECT_FALSE(see(20.0, 0.0));
    EXPECT_FALSE(see(20.1, 5.0));
    // One that goes back, or is stopped, is not a whole video.
    EXPECT_FALSE(see(20.2, 4.0));
    EXPECT_FALSE(see(20.3, 10.0));
    EXPECT_FALSE(see(21.0, 0.0));
    recorder.Forget();
    EXPECT_FALSE(see(21.1, 10.0));

    EXPECT_EQ(TimelineFileOf(map->MatchFile), std::filesystem::path{ "C:/Films/a_1.timeline.json" });
    const std::string text{ FormatTimeline(*map) };
    EXPECT_TRUE(text.starts_with("{\"schema\": \"reach-video-timeline/1\", \"match\": \"a_1.gmatch\", \"seconds\": 5.000, \"closing_start\": 2.000, \"points\": [[0.000, 100], [0.060, 160], "));
    const auto reading{ Common::Json::System::ReadJson(text) };
    EXPECT_TRUE(reading.Problem.empty()) << reading.Problem;
}

TEST(TheaterFilmTests, FrameByFrameAGameThatStopsIsNotWaitedFor)
{
    const Film film{};
    FilmStage stage{ film.Folder.Path };
    stage.m_Store.ChangeControls([](TheaterControls& each) { each.VideoRate = k_VideoRate; });
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = film.Match.string() });
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > 0.2; }));

    // The ticks may be late up to k_TickGapSeconds. After that the film stands still and the images of the game come as fast as ever.
    const auto wait{ std::chrono::steady_clock::now() };
    while (std::chrono::steady_clock::now() - wait < std::chrono::milliseconds{ 800 }) stage.Frame(std::chrono::milliseconds{ 2 }, false);
    const double stopped{ stage.Seconds() };
    const auto start{ std::chrono::steady_clock::now() };
    for (int image{ 0 }; image < 20; ++image) stage.Frame(std::chrono::microseconds{ 0 }, false);
    EXPECT_LT(std::chrono::steady_clock::now() - start, k_FrameWait);
    EXPECT_EQ(stage.Seconds(), stopped);

    // And so does an unload in the middle.
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > stopped; }));
    stage.m_Store.RequestUnload();
    EXPECT_TRUE(stage.Until([&]() { return stage.Seconds() < 0.0; }));
}

TEST(TheaterFilmTests, TheSpeedsOfAFilmAreMeasuredAndTheSwitchesGoBack)
{
    const Film film{};
    FilmStage stage{ film.Folder.Path };
    stage.m_Store.ChangeControls([](TheaterControls& each) {
        each.Speed = 2.0f;
        each.IsLoop = false;
        each.IsPaused = true;
    });
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = film.Match.string() });
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() >= 0.0; }));

    stage.m_Store.RequestMeasurement(TheaterMeasurement{ .Speeds = { TheaterSpeedStep{ .Speed = 20.0f }, TheaterSpeedStep{ .Speed = 3.0f, .VideoRate = k_VideoRate } }, .SettleSeconds = 0.2,
        .HoldSeconds = 0.4 });
    const auto countOf = [&stage](std::string_view text) -> std::ptrdiff_t
    {
        return std::ranges::count_if(stage.m_Sink.m_Messages, [text](const auto& each) { return each.Message.contains(text); });
    };
    ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().MeasurementSteps == 2; }));
    ASSERT_TRUE(stage.Until([&]() { return stage.m_Store.GetPlayback().MeasurementSteps == 0; }));

    // note: The thread of the player writes the log, and it wrote the last line before the playback without a measurement.
    EXPECT_EQ(countOf("Speed step 1 of 2, x20 live:"), 1);
    EXPECT_EQ(countOf("Speed step 2 of 2, x3 at 60 images per second of video:"), 1);

    // The speed the video has is the one asked, but for the images made ahead at both ends.
    const auto line{ std::ranges::find_if(stage.m_Sink.m_Messages, [](const auto& each) { return each.Message.contains("Speed step 2 of 2"); }) };
    ASSERT_NE(line, stage.m_Sink.m_Messages.end());
    const std::string_view text{ line->Message };
    const std::size_t place{ text.find(" s, x") + 5 };
    float speed{ 0.0f };
    std::from_chars(text.data() + place, text.data() + text.size(), speed);
    EXPECT_NEAR(speed, 3.0f, 0.3f) << text;
    const TheaterControls after{ stage.m_Store.GetControls() };
    EXPECT_EQ(after.Speed, 2.0f);
    EXPECT_EQ(after.VideoRate, 0u);
    EXPECT_FALSE(after.IsLoop);
    EXPECT_TRUE(after.IsPaused);
}

// The speeds of a video over a film of this PC, read only, with a game of 60 images per second that draws nothing: what the poses alone can give. ARTEMIS_FILM is the
// name of its .gmatch, or the biggest one: the fastest speeds need a long film.
TEST(DISABLED_TheaterFilmMeasure, TheSpeedsOfAVideo)
{
    const auto read = [](const char* name) -> std::string
    {
        std::size_t size{ 0 };
        std::array<char, 512> storage{};
        return getenv_s(&size, storage.data(), storage.size(), name) == 0 && size != 0 ? std::string{ storage.data() } : std::string{};
    };
    const std::filesystem::path artemis{ std::filesystem::path{ read("LOCALAPPDATA") } / "Artemis" };
    const std::vector<std::filesystem::path> films{ ListFilms(artemis / "Matches", artemis / "Poses") };
    if (films.empty()) GTEST_SKIP() << "No film with its poses.";
    const std::string name{ read("ARTEMIS_FILM") };

    FilmStage stage{ artemis };
    const auto biggest{ std::ranges::max_element(films, {}, [](const std::filesystem::path& film) { return std::filesystem::file_size(film); }) };
    stage.m_Store.RequestLoad(TheaterLoadRequest{ .IndexPath = (name.empty() ? *biggest : artemis / "Matches" / name).string() });
    ASSERT_TRUE(stage.Until([&]() { return stage.Seconds() > 0.0; }, std::chrono::seconds{ 60 }));

    TheaterMeasurement measurement{ .SettleSeconds = 2.0, .HoldSeconds = 5.0 };
    for (const std::uint32_t rate : { 0u, k_VideoRate })
    {
        for (const float speed : { 50.0f, 80.0f, 160.0f, k_MaxFilmSpeed }) measurement.Speeds.push_back(TheaterSpeedStep{ .Speed = speed, .VideoRate = rate });
    }
    stage.m_Store.RequestMeasurement(measurement);

    auto next{ std::chrono::steady_clock::now() };
    const auto end{ next + std::chrono::seconds{ 90 } };
    bool isStarted{ false };
    while (std::chrono::steady_clock::now() < end)
    {
        stage.Frame(std::chrono::microseconds{ 0 });
        const bool isMeasuring{ stage.m_Store.GetPlayback().MeasurementSteps != 0 };
        if (isStarted && !isMeasuring) break;
        isStarted = isStarted || isMeasuring;
        next = (std::max)(next + std::chrono::microseconds{ 16667 }, std::chrono::steady_clock::now());
        std::this_thread::sleep_until(next);
    }

    for (const auto& message : stage.m_Sink.m_Messages)
    {
        if (message.Message.contains("Speed step")) std::cout << message.Message << "\n";
    }
}

// The films this PC has, read only: whether each one finds its poses, how long that takes and what its first block holds. No name of a player is printed.
TEST(DISABLED_TheaterFilmMeasure, TheFilmsOfThisPc)
{
    std::size_t size{ 0 };
    std::array<char, 512> storage{};
    if (getenv_s(&size, storage.data(), storage.size(), "LOCALAPPDATA") != 0 || size == 0) GTEST_SKIP() << "No LOCALAPPDATA.";

    const std::filesystem::path artemis{ std::filesystem::path{ storage.data() } / "Artemis" };
    const std::vector<std::filesystem::path> films{ ListFilms(artemis / "Matches", artemis / "Poses") };
    if (films.empty()) GTEST_SKIP() << "No film with its poses.";

    for (const std::filesystem::path& film : films)
    {
        const auto start{ std::chrono::steady_clock::now() };
        const TheaterLibrary library{ LoadLibrary(TheaterLoadRequest{ .IndexPath = film.string() }, artemis / "Poses") };
        const double seconds{ std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() };
        std::cout << std::format("{}: {} runs, map {}, match {}, {:.1f} s to load, {:.0f} MB, {}\n", film.filename().string(), library.Runs.size(),
            library.Runs.empty() ? 0u : library.Runs.front().MapId, library.Runs.empty() ? 0u : library.Runs.front().Entry.MatchId, seconds, static_cast<double>(library.EstimatedBytes) / 1048576.0,
            library.Reason.empty() ? library.Summary.Film->MapVariantName : library.Reason);
        if (library.Runs.empty()) continue;

        const RunLocation& world{ library.Runs.back() };
        const auto where{ world.Blocks[world.Blocks.size() / 2] };
        const std::array<const RunLocation*, 1> runs{ &world };
        std::ifstream stream{ library.Paths[where.File], std::ios::binary };
        const auto shares{ Blam::Runtime::Theater::System::DistributeBlock(
            std::make_shared<const PoseBlock>(Codec::ReadPoses(stream, library.Files[where.File], where.Block)), where, runs) };
        std::set<std::uint32_t> definitions{};
        std::size_t objects{ 0 };
        for (const auto& sample : shares.front().Samples)
        {
            objects = (std::max)(objects, sample.Objects.size());
            for (const auto* object : sample.Objects) definitions.insert(object->DefinitionIndex);
        }
        std::cout << std::format("    {} s long, loose in the middle: {} objects of {} definitions\n", library.Summary.Seconds, objects, definitions.size());
    }
}