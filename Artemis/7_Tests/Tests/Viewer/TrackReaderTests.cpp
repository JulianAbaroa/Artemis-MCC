#include <gtest/gtest.h>

import Common.Log.System;
import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Blam.Map.Reader.State;
import Blam.MapModel.Definitions.State;
import Blam.MapModel.Definitions.Type;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import Tests.Support.Blam;
import Tests.Support.Log;
import Tests.Support.Pose;
import Tests.Support.Theater;
import std;

// The reader of the tracks of the ghosts (TV4 D2): which ones it reads and when, that what it reads from a file is what the pure functions make of the same frames,
// and the skeletons whose heading node is known (DA0545).

namespace
{
    namespace VecMath = Common::Math::System;

    using Common::Math::Type::Node;
    using Common::Math::Type::Vec3;
    using Blam::Map::Reader::State::TagIndexStore;
    using Blam::MapModel::Definitions::State::DefinitionsStore;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::System::AddBlock;
    using DevTools::Viewer::Director::System::FindHeads;
    using DevTools::Viewer::Director::System::FinishTrack;
    using DevTools::Viewer::Director::System::GhostSubject;
    using DevTools::Viewer::Director::System::HeadNodeService;
    using DevTools::Viewer::Director::System::HeadOf;
    using DevTools::Viewer::Director::System::LiveSubject;
    using DevTools::Viewer::Director::System::LookFrom;
    using DevTools::Viewer::Director::System::MakeTrack;
    using DevTools::Viewer::Director::System::ReadTracks;
    using DevTools::Viewer::Director::System::TrackService;
    using DevTools::Viewer::Director::Type::MapHeads;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackFlag;
    using DevTools::Viewer::Director::Type::TrackJob;
    using DevTools::Viewer::Director::Type::TrackResult;
    using DevTools::Viewer::Director::Type::TrackSample;
    using DevTools::Viewer::Director::Type::TrackStatus;
    using DevTools::Viewer::Director::Type::TrackUser;
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::System::LoadLibrary;
    using DevTools::Viewer::Theater::Type::LoadedRuns;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using Tests::Support::Blam::MakeHandle;
    using Tests::Support::Blam::SyntheticTag;
    using Tests::Support::Theater::MakePoseBlock;
    using Tests::Support::Theater::SceneBlocks;
    using Tests::Support::Theater::SceneIndex;
    using Tests::Support::Theater::SceneRun;
    using Tests::Support::Theater::TemporaryFolder;
    using Tests::Support::Theater::WalkScene;
    using Tests::Support::Theater::WriteScene;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Viewer::Director::Type::k_SpartanHeadingNode;
    using DevTools::Viewer::Director::Type::k_SpartanParents;

    // The map of the scenes of Tests.Support.Theater.
    constexpr std::uint32_t k_SceneMap{ 0x10 };

    constexpr std::uint32_t k_BipdMagic{ 0x62697064 };
    constexpr std::uint32_t k_WeapMagic{ 0x77656170 };

    // return: A load with a run per entry of blocks, each of its own player, on the map.
    auto LibraryOf(const std::vector<std::vector<RunBlock>>& blocks, std::uint32_t mapId = k_SceneMap) -> std::shared_ptr<const TheaterLibrary>
    {
        auto library{ std::make_shared<TheaterLibrary>() };
        for (std::size_t run{ 0 }; run < blocks.size(); ++run)
        {
            library->Runs.push_back(RunLocation{ .Entry = { .Pid = 1, .MatchId = 1, .TickStart = 10, .TickEnd = 20, .Player = static_cast<std::uint32_t>(run + 1) },
                .Blocks = blocks[run], .MapId = mapId });
        }
        return library;
    }

    auto HeadsOf(std::uint32_t mapId = k_SceneMap) -> std::shared_ptr<const MapHeads>
    {
        return std::make_shared<const MapHeads>(MapHeads{ .MapId = mapId });
    }

    auto KeysOf(const TheaterLibrary& library, std::initializer_list<std::size_t> runs) -> std::vector<SubjectKey>
    {
        std::vector<SubjectKey> keys{};
        for (const std::size_t run : runs) keys.push_back(GhostSubject(library.Runs.at(run).Entry));
        return keys;
    }

    // return: The next job, none after waiting this long for one.
    auto TakeNow(TrackStore& store, std::chrono::milliseconds longest = std::chrono::seconds{ 10 }) -> std::optional<TrackJob>
    {
        std::stop_source stop{};
        const std::jthread timer{ [&stop, longest](std::stop_token isTaken)
        {
            const auto start{ std::chrono::steady_clock::now() };
            while (!isTaken.stop_requested() && std::chrono::steady_clock::now() - start < longest) std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
            stop.request_stop();
        } };
        return store.Take(stop.get_token());
    }

    auto IsIdle(TrackStore& store) -> bool
    {
        return !TakeNow(store, std::chrono::milliseconds{ 30 }).has_value();
    }

    auto EmptyTracks(std::size_t count) -> std::vector<TrackResult>
    {
        return std::vector<TrackResult>(count, TrackResult{ .Track = std::make_shared<const SubjectTrack>() });
    }

    auto IsSameVector(const Vec3& a, const Vec3& b) -> bool
    {
        return a.X == b.X && a.Y == b.Y && a.Z == b.Z;
    }

    auto IsSameFlag(const TrackFlag& a, const TrackFlag& b) -> bool
    {
        return a.Handle == b.Handle && a.IsThere == b.IsThere && a.IsCarried == b.IsCarried && IsSameVector(a.Position, b.Position) && IsSameVector(a.Velocity, b.Velocity);
    }

    auto IsSameTrack(const SubjectTrack& a, const SubjectTrack& b) -> bool
    {
        const bool areStandsSame{ std::ranges::equal(a.Stands, b.Stands, [](const auto& x, const auto& y) { return x.has_value() == y.has_value() && (!x || IsSameVector(*x, *y)); }) };
        return a.Key == b.Key && a.TickEnd == b.TickEnd && a.Team == b.Team && a.OwnFlag == b.OwnFlag && areStandsSame && std::ranges::equal(a.Samples, b.Samples, [](const TrackSample& x, const TrackSample& y) {
            return x.GameTick == y.GameTick && x.Biped == y.Biped && IsSameVector(x.Root, y.Root) && IsSameVector(x.Eye, y.Eye) && IsSameVector(x.Look, y.Look) &&
                IsSameVector(x.Velocity, y.Velocity) && std::ranges::equal(x.Flags, y.Flags, IsSameFlag);
        });
    }

    // A training of three runs in four blocks, in a file.
    struct Recording
    {
        TemporaryFolder Folder{ "Tracks" };
        SceneBlocks Blocks{};
        std::shared_ptr<const TheaterLibrary> Library{};
        std::shared_ptr<const MapHeads> Heads{};

        Recording()
        {
            std::mt19937 random{ 11 };
            constexpr std::array<std::size_t, 2> nodes{ 20, 2 };
            std::vector<SceneRun> runs{};
            for (std::uint32_t run{ 0 }; run < 3; ++run) runs.emplace_back(run, nodes, random);
            MapHeads heads{ .MapId = k_SceneMap };
            for (const SceneRun& run : runs) heads.Nodes[run.m_Objects.front().DefinitionIndex] = { .Node = 5 };
            Heads = std::make_shared<const MapHeads>(std::move(heads));

            // Both flags, far from each other: the runs are born next to the first one.
            for (std::uint8_t team{ 0 }; team < 2; ++team)
            {
                PoseObject flag{ Tests::Support::Pose::MakeObject(0xF0000000u + team, 1, random, 40.0f * static_cast<float>(team), 0.0f, 0.0f) };
                flag.OwnerPlayer = k_NoHandle;
                flag.ParentHandle = k_NoHandle;
                flag.Role = PoseRole::World;
                flag.Team = team;
                runs.front().m_Objects.push_back(std::move(flag));
            }

            Blocks = WalkScene(runs, 4, 30, {});
            Folder.Touch("a.gpose", WriteScene(Blocks).Bytes);
            const std::filesystem::path index{ Folder.Touch("t.gidx", SceneIndex(std::vector<std::array<std::uint32_t, 2>>{ { 4, 230 }, { 4, 200 }, { 130, 230 } })) };
            Library = std::make_shared<const TheaterLibrary>(LoadLibrary(TheaterLoadRequest{ .IndexPath = index.string(), .Best = 0 }, Folder.Path));
        }

        // return: The track of a run made from the frames in memory, without some block.
        auto Expected(std::size_t run, std::optional<std::size_t> without = {}) const -> SubjectTrack
        {
            SubjectTrack track{ MakeTrack(Library->Runs.at(run).Entry) };
            for (std::size_t block{ 0 }; block < Blocks.size(); ++block)
            {
                if (block != without) AddBlock(track, *MakePoseBlock(Blocks[block]), Heads->Nodes);
            }
            FinishTrack(track);
            return track;
        }

        auto PathOf() const -> std::filesystem::path { return Folder.Path / "a.gpose"; }
    };

    auto SpartanNodes() -> std::vector<Node>
    {
        std::vector<Node> nodes{};
        for (const std::int16_t parent : k_SpartanParents) nodes.push_back(Node{ .ParentIndex = parent });
        return nodes;
    }
}

TEST(TrackStoreTests, TheRunsOfTheSameBlocksAreOneJobAndTheFirstWantedGoesFirst)
{
    const auto library{ LibraryOf({ { { 0, 1 }, { 0, 2 } }, { { 0, 5 } }, { { 0, 1 }, { 0, 2 } }, { { 0, 1 } } }) };
    TrackStore store{};
    store.SetHeads(HeadsOf());
    store.Want(TrackUser::Director, KeysOf(*library, { 0 }));
    EXPECT_EQ(store.GetStatus(TrackUser::Director).Wanted, 0u) << "nothing is wanted without runs";

    store.SetRuns(library);
    store.Want(TrackUser::Director, KeysOf(*library, { 1, 2, 3, 0 }));

    const auto first{ TakeNow(store) };
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->Indices, (std::vector<std::size_t>{ 1 }));
    const auto second{ TakeNow(store) };
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->Indices, (std::vector<std::size_t>{ 2, 0 }));
    const auto third{ TakeNow(store) };
    ASSERT_TRUE(third.has_value());
    EXPECT_EQ(third->Indices, (std::vector<std::size_t>{ 3 }));
    EXPECT_TRUE(IsIdle(store));

    store.Complete(*second, EmptyTracks(2), 4.0f);
    EXPECT_NE(store.Find(KeysOf(*library, { 0 }).front()), nullptr);
    EXPECT_EQ(store.Find(KeysOf(*library, { 1 }).front()), nullptr);
    const TrackStatus status{ store.GetStatus(TrackUser::Director) };
    EXPECT_EQ(status.Wanted, 4u);
    EXPECT_EQ(status.Ready, 2u);
    EXPECT_EQ(status.Milliseconds, 4.0f);
}

TEST(TrackStoreTests, ARunWaitsForTheHeadsOfItsMap)
{
    const auto library{ LibraryOf({ { { 0, 1 } } }) };
    TrackStore store{};
    store.SetRuns(library);
    store.Want(TrackUser::Director, KeysOf(*library, { 0 }));
    EXPECT_EQ(store.GetStatus(TrackUser::Director).WaitingForMap, 1u);
    EXPECT_TRUE(IsIdle(store));

    store.SetHeads(HeadsOf(k_SceneMap + 1));
    EXPECT_EQ(store.GetStatus(TrackUser::Director).WaitingForMap, 1u);
    EXPECT_TRUE(IsIdle(store));

    store.SetHeads(HeadsOf());
    EXPECT_EQ(store.GetStatus(TrackUser::Director).WaitingForMap, 0u);
    EXPECT_TRUE(TakeNow(store).has_value());
}

TEST(TrackStoreTests, OnlyWhatIsWantedIsKeptAndAskingTheSameChangesNothing)
{
    const auto library{ LibraryOf({ { { 0, 1 } }, { { 0, 2 } } }) };
    TrackStore store{};
    store.SetHeads(HeadsOf());
    store.SetRuns(library);
    store.Want(TrackUser::Director, KeysOf(*library, { 0, 1 }));
    const auto job{ TakeNow(store) };
    ASSERT_TRUE(job.has_value());
    EXPECT_TRUE(store.IsWanted(*job));

    // It stays the same job while the list has it, in any order, and it is no job of anybody without it.
    store.Want(TrackUser::Director, KeysOf(*library, { 1, 0 }));
    EXPECT_TRUE(store.IsWanted(*job));
    store.Want(TrackUser::Director, KeysOf(*library, { 1 }));
    EXPECT_FALSE(store.IsWanted(*job));
    store.Complete(*job, EmptyTracks(1), 1.0f);
    EXPECT_EQ(store.Find(KeysOf(*library, { 0 }).front()), nullptr);

    // Wanted again it is read again, and once it is there it stays while it is wanted.
    store.Want(TrackUser::Director, KeysOf(*library, { 0 }));
    const auto again{ TakeNow(store) };
    ASSERT_TRUE(again.has_value());
    store.Complete(*again, EmptyTracks(1), 1.0f);
    const auto track{ store.Find(KeysOf(*library, { 0 }).front()) };
    ASSERT_NE(track, nullptr);
    store.Want(TrackUser::Director, KeysOf(*library, { 0, 1, 0 }));
    EXPECT_EQ(store.GetStatus(TrackUser::Director).Wanted, 2u);
    EXPECT_EQ(store.Find(KeysOf(*library, { 0 }).front()), track);
}

TEST(TrackStoreTests, AJobWithoutResultsFailsAndDoesNotStayAsBeingRead)
{
    const auto library{ LibraryOf({ { { 0, 1 } }, { { 0, 1 } } }) };
    TrackStore store{};
    store.SetHeads(HeadsOf());
    store.SetRuns(library);
    store.Want(TrackUser::Director, KeysOf(*library, { 0, 1 }));
    const auto job{ TakeNow(store) };
    ASSERT_TRUE(job.has_value());
    store.Complete(*job, {}, 1.0f);

    const TrackStatus status{ store.GetStatus(TrackUser::Director) };
    EXPECT_EQ(status.Failed, 2u);
    EXPECT_EQ(status.Reason, "reading failed");
    EXPECT_TRUE(IsIdle(store));
}

TEST(TrackStoreTests, ATrackNobodyWantsIsLetGoByTheReader)
{
    const auto library{ LibraryOf({ { { 0, 1 } } }) };
    TrackStore store{};
    store.SetHeads(HeadsOf());
    store.SetRuns(library);
    store.Want(TrackUser::Director, KeysOf(*library, { 0 }));
    const auto job{ TakeNow(store) };
    ASSERT_TRUE(job.has_value());
    store.Complete(*job, EmptyTracks(1), 1.0f);

    const std::weak_ptr<const SubjectTrack> track{ store.Find(KeysOf(*library, { 0 }).front()) };
    store.Want(TrackUser::Director, {});
    EXPECT_FALSE(track.expired());
    EXPECT_TRUE(IsIdle(store));
    EXPECT_TRUE(track.expired());
}

TEST(TrackStoreTests, AnotherLoadForgetsEverythingAlsoWhatIsBeingRead)
{
    const auto library{ LibraryOf({ { { 0, 1 } } }) };
    TrackStore store{};
    store.SetHeads(HeadsOf());
    store.SetRuns(library);
    store.Want(TrackUser::Director, KeysOf(*library, { 0 }));
    const auto job{ TakeNow(store) };
    ASSERT_TRUE(job.has_value());

    const auto other{ LibraryOf({ { { 0, 1 } } }) };
    store.SetRuns(other);
    store.Want(TrackUser::Director, KeysOf(*other, { 0 }));
    EXPECT_FALSE(store.IsWanted(*job));
    store.Complete(*job, EmptyTracks(1), 1.0f);
    EXPECT_EQ(store.Find(KeysOf(*other, { 0 }).front()), nullptr);
    EXPECT_TRUE(TakeNow(store).has_value());

    // The runs of before are let go by the reader.
    const std::weak_ptr<const TheaterLibrary> gone{ [&store]()
    {
        const auto brief{ LibraryOf({ {} }) };
        store.SetRuns(brief);
        store.SetRuns(nullptr);
        return std::weak_ptr<const TheaterLibrary>{ brief };
    }() };
    EXPECT_FALSE(gone.expired());
    EXPECT_TRUE(IsIdle(store));
    EXPECT_TRUE(gone.expired());
}

TEST(TrackStoreTests, AGhostThatIsNotLoadedSaysSo)
{
    const auto library{ LibraryOf({ { { 0, 1 } } }) };
    TrackStore store{};
    store.SetHeads(HeadsOf());
    store.SetRuns(library);
    SubjectKey other{ KeysOf(*library, { 0 }).front() };
    ++other.TickStart;
    store.Want(TrackUser::Director, std::vector<SubjectKey>{ other, LiveSubject(1) });

    const TrackStatus status{ store.GetStatus(TrackUser::Director) };
    EXPECT_EQ(status.Failed, 2u);
    EXPECT_EQ(status.Reason, "the run is not loaded");
    EXPECT_TRUE(IsIdle(store));
}

TEST(TrackReaderTests, TheFileGivesTheTracksOfItsFrames)
{
    const Recording recording{};
    ASSERT_EQ(recording.Library->Runs.size(), 3u) << recording.Library->Reason;
    ASSERT_EQ(recording.Library->Runs[0].Blocks.size(), 4u);

    const auto results{ ReadTracks(TrackJob{ .Runs = recording.Library, .Heads = recording.Heads, .Indices = { 0, 1 } }, []() { return true; }) };
    ASSERT_TRUE(results.has_value());
    ASSERT_EQ(results->size(), 2u);
    for (std::size_t run{ 0 }; run < results->size(); ++run)
    {
        ASSERT_NE((*results)[run].Track, nullptr) << (*results)[run].Reason;
        EXPECT_EQ((*results)[run].Reason, "");
        EXPECT_GT((*results)[run].Track->Samples.size(), 90u);
        EXPECT_EQ((*results)[run].Track->OwnFlag, std::optional<std::size_t>{ 0 });
        EXPECT_TRUE((*results)[run].Track->Samples.front().Flags[1].IsThere);
        EXPECT_TRUE(IsSameTrack(*(*results)[run].Track, recording.Expected(run))) << run;
    }
}

TEST(TrackReaderTests, ABrokenBlockIsAHoleAndAFileThatIsGoneIsNoTrack)
{
    const Recording recording{};
    const TrackJob job{ .Runs = recording.Library, .Heads = recording.Heads, .Indices = { 0 } };
    const auto& second{ recording.Library->Files.at(0).Blocks.at(1) };
    {
        std::fstream file{ recording.PathOf(), std::ios::in | std::ios::out | std::ios::binary };
        file.seekp(static_cast<std::streamoff>(second.Offset + (second.CompressedBytes / 2) + 120));
        file << "not what was there";
    }

    const auto holed{ ReadTracks(job, []() { return true; }) };
    ASSERT_TRUE(holed && holed->front().Track);
    EXPECT_TRUE(holed->front().Reason.starts_with("block 1 of file 0: ")) << holed->front().Reason;
    EXPECT_TRUE(IsSameTrack(*holed->front().Track, recording.Expected(0, 1)));

    std::filesystem::remove(recording.PathOf());
    const auto none{ ReadTracks(job, []() { return true; }) };
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(none->front().Track, nullptr);
    EXPECT_NE(none->front().Reason.find("cannot be opened"), std::string::npos) << none->front().Reason;
}

TEST(TrackReaderTests, ItStopsBetweenTwoBlocks)
{
    const Recording recording{};
    std::size_t asked{ 0 };
    const auto results{ ReadTracks(TrackJob{ .Runs = recording.Library, .Heads = recording.Heads, .Indices = { 0 } }, [&asked]() { return ++asked < 3; }) };
    EXPECT_FALSE(results.has_value());
    EXPECT_EQ(asked, 3u);
}

TEST(TrackReaderTests, TheThreadReadsWhatIsWantedAndEndsWithTheService)
{
    const Recording recording{};
    Tests::Support::Log::CollectingSink sink{};
    Common::Log::System::Log log{ sink };
    TheaterStore theater{};
    TrackStore tracks{};
    tracks.SetHeads(recording.Heads);
    const std::vector<SubjectKey> keys{ KeysOf(*recording.Library, { 2, 0, 1 }) };
    const auto until{ [&](const std::function<bool()>& isDone)
    {
        const auto start{ std::chrono::steady_clock::now() };
        while (!isDone() && std::chrono::steady_clock::now() - start < std::chrono::seconds{ 10 }) std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
        return isDone();
    } };

    {
        TrackService service{ log, theater, tracks };
        service.OnFrame();
        theater.PublishRuns(LoadedRuns{ .Load = 1, .Runs = recording.Library });
        service.OnFrame();
        tracks.Want(TrackUser::Director, keys);
        ASSERT_TRUE(until([&tracks]() { return tracks.GetStatus(TrackUser::Director).Ready == 3; }));
        EXPECT_TRUE(IsSameTrack(*tracks.Find(keys[0]), recording.Expected(2)));

        // An unload takes them away, and a load brings them back when they are asked for.
        theater.PublishRuns(LoadedRuns{});
        service.OnFrame();
        EXPECT_EQ(tracks.Find(keys[0]), nullptr);
        theater.PublishRuns(LoadedRuns{ .Load = 2, .Runs = recording.Library });
        service.OnFrame();

        // Changes of mind while it reads: the last one counts.
        for (std::size_t turn{ 0 }; turn < 200; ++turn) tracks.Want(TrackUser::Director, std::span{ keys }.subspan(turn % 3, 1));
        tracks.Want(TrackUser::Director, std::span{ keys }.first(1));
        ASSERT_TRUE(until([&tracks]() { return tracks.GetStatus(TrackUser::Director).Ready == 1; }));
        EXPECT_NE(tracks.Find(keys[0]), nullptr);
        tracks.Want(TrackUser::Director, keys);
    }
    EXPECT_TRUE(sink.m_Messages.empty());
}

TEST(HeadNodeTests, OnlyTheSkeletonOfTheSpartanHasAHeadingNode)
{
    std::vector<Node> nodes{ SpartanNodes() };
    ASSERT_TRUE(HeadOf(38, nodes).has_value());
    EXPECT_EQ(HeadOf(38, nodes)->Node, 38u);
    EXPECT_EQ(HeadOf(38, nodes)->Heading, k_SpartanHeadingNode);
    EXPECT_FALSE(HeadOf(-1, nodes).has_value());

    // As many nodes with one parent changed, one node less, and no render model.
    std::vector<Node> other{ nodes };
    other[40].ParentIndex = 5;
    ASSERT_TRUE(HeadOf(38, other).has_value());
    EXPECT_FALSE(HeadOf(38, other)->Heading.has_value());
    nodes.pop_back();
    EXPECT_FALSE(HeadOf(38, nodes)->Heading.has_value());
    EXPECT_FALSE(HeadOf(38, {})->Heading.has_value());
}

TEST(HeadNodeTests, TheLookHasTheHeadingOfTheNodeAndTheInclinationOfTheHead)
{
    const Vec3 head{ 0.6f, 0.0f, -0.8f };
    const auto near{ [](const Vec3& a, const Vec3& b) { return VecMath::Distance(a, b) < 0.001f; } };

    EXPECT_TRUE(near(LookFrom(head, Vec3{ 0.0f, 1.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f }), Vec3{ 0.0f, 0.6f, -0.8f }));
    EXPECT_NEAR(VecMath::Length(LookFrom(Vec3{ 0.0f, 0.0f, -1.0f }, Vec3{ 0.0f, 1.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f })), 1.0f, 0.001f);

    // A node that leans, or that points up, is not the one it should be: the head is all there is.
    EXPECT_TRUE(near(LookFrom(head, Vec3{ 0.0f, 0.995f, 0.1f }, Vec3{ 0.0f, -0.1f, 0.995f }), head));
    EXPECT_TRUE(near(LookFrom(head, Vec3{ 0.0f, 0.0f, 1.0f }, Vec3{ 1.0f, 0.0f, 0.0f }), head));
    EXPECT_TRUE(near(LookFrom(head, Vec3{}, Vec3{ 0.0f, 0.0f, 1.0f }), head));
}

TEST(HeadNodeTests, TheHeadsAreFoundByTheHandleOfTheTagOncePerMap)
{
    // Names are shared between groups, so a weapon with the name of a biped is not one.
    const std::array<std::uint32_t, 2> groups{ k_WeapMagic, k_BipdMagic };
    const std::array<SyntheticTag, 4> tags{ { { .Group = 0, .Salt = 0xE100, .Name = "spartan" }, { .Group = 1, .Salt = 0xE200, .Name = "spartan" },
        { .Group = 1, .Salt = 0xE300, .Name = "monitor" }, { .Group = 1, .Salt = 0xE400, .Name = "elite" } } };
    TagIndexStore index{};
    Tests::Support::Blam::Fill(index, groups, tags);

    DefinitionsStore definitions{};
    const auto add{ [&definitions](const std::string& name, std::int16_t head)
    {
        Blam::MapModel::Definitions::Type::Bipd::Bipd biped{ .HeadNodeIndex = head };
        biped.Base.ModelTagName = name + "_model";
        definitions.m_Bipd.Add(name, std::move(biped));
        definitions.m_Hlmt.Add(name + "_model", { .RenderModelTagName = name + "_render" });
    } };
    add("spartan", 38);
    add("monitor", -1);
    add("elite", 31);
    definitions.m_Mode.Add("spartan_render", { .Nodes = SpartanNodes() });
    definitions.m_Scnr.Add("map", { .MapId = static_cast<std::int32_t>(k_SceneMap) });

    TrackStore store{};
    const auto library{ LibraryOf({ { { 0, 1 } } }) };
    store.SetRuns(library);
    store.Want(TrackUser::Director, KeysOf(*library, { 0 }));
    HeadNodeService service{ index, definitions, store };
    service.Update(false);
    EXPECT_EQ(store.GetStatus(TrackUser::Director).WaitingForMap, 1u) << "the definitions are not built yet";

    definitions.Freeze();
    const MapHeads heads{ FindHeads(index, definitions) };
    EXPECT_EQ(heads.MapId, k_SceneMap);
    ASSERT_EQ(heads.Nodes.size(), 2u);
    EXPECT_EQ(heads.Nodes.at(MakeHandle(0xE200, 1)).Heading, k_SpartanHeadingNode);
    EXPECT_EQ(heads.Nodes.at(MakeHandle(0xE400, 3)).Node, 31u);
    EXPECT_FALSE(heads.Nodes.at(MakeHandle(0xE400, 3)).Heading.has_value());

    service.Update(false);
    const auto job{ TakeNow(store) };
    ASSERT_TRUE(job.has_value());
    EXPECT_EQ(job->Heads->Nodes.size(), 2u);

    // The same map again gives nothing new until it is cleaned up.
    const auto headsNow{ [&]()
    {
        store.Want(TrackUser::Director, {});
        store.Want(TrackUser::Director, KeysOf(*library, { 0 }));
        const auto next{ TakeNow(store) };
        return next ? next->Heads : nullptr;
    } };
    service.Update(false);
    EXPECT_EQ(headsNow(), job->Heads);
    service.Cleanup();
    EXPECT_FALSE(store.HasHeads()) << "the ones of the map that goes away say nothing of the next";
    service.Update(false);
    const auto cleaned{ headsNow() };
    EXPECT_NE(cleaned, job->Heads);

    // Nor does it miss a map whose cleanup came before a late tick of the one before.
    service.Update(true);
    EXPECT_NE(headsNow(), cleaned);
}