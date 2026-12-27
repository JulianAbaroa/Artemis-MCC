#include <gtest/gtest.h>

import Common.Engine.Type;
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
    using DevTools::Viewer::Theater::System::IsMatchFile;
    using DevTools::Viewer::Theater::System::ListFilms;
    using DevTools::Viewer::Theater::System::LoadLibrary;
    using DevTools::Viewer::Theater::System::MakeFilmProbes;
    using DevTools::Viewer::Theater::System::PidOfFile;
    using DevTools::Viewer::Theater::System::TheaterService;
    using DevTools::Viewer::Theater::Type::RunsMap;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterFilm;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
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