#include <gtest/gtest.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// The macro would rename the LoadLibrary of the theater.
#undef LoadLibrary

import Common.Log.System;
import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Services.Settings.State;
import Services.Telemetry.State;
import Engine.Render.DrawCapture.State;
import Blam.Map.Layer;
import Blam.MapModel.Layer;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import Tests.Support.Bench;
import Tests.Support.Log;
import Tests.Support.Maps;
import std;

// The tracks of the ghosts with the recordings of a training (TV4 D2), without the game: what is in them, how long they take to be read and whether reading them
// disturbs the theater. By hand, one at a time on a quiet machine, with
//   Artemis.Tests.exe --gtest_also_run_disabled_tests --gtest_filter=DISABLED_GhostTrackBench.Read   (then .Playback, .Pick, .Start)
// They read the .gpose of %LOCALAPPDATA%\\Artemis\\Poses (never written), the .gidx of ARTEMIS_THEATER_INDEX and the maps of the game, and skip without them. Each
// writes its report to build/bench/track_<name>.txt, and Read also some samples to build/bench/track_samples.tsv, to compare them with another reader.

namespace
{
    namespace VecMath = Common::Math::System;
    namespace Player = DevTools::Viewer::Theater::System;

    using Common::Math::Type::Vec3;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::System::FindHeads;
    using DevTools::Viewer::Director::System::FirstBodySeconds;
    using DevTools::Viewer::Director::System::GhostStartSeconds;
    using DevTools::Viewer::Director::System::GhostSubject;
    using DevTools::Viewer::Director::System::PickGhost;
    using DevTools::Viewer::Director::System::ReadTracks;
    using DevTools::Viewer::Director::System::StartOfGhost;
    using DevTools::Viewer::Director::System::SubjectAt;
    using DevTools::Viewer::Director::System::TrackService;
    using DevTools::Viewer::Director::Type::TrackUser;
    using DevTools::Viewer::Director::Type::GhostChoice;
    using DevTools::Viewer::Director::Type::GhostPick;
    using DevTools::Viewer::Director::Type::GhostScope;
    using DevTools::Viewer::Director::Type::MapHeads;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackFlag;
    using DevTools::Viewer::Director::Type::TrackJob;
    using DevTools::Viewer::Director::Type::TrackSample;
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::Type::LoadedRuns;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using Tests::Support::Bench::Micros;
    using Tests::Support::Bench::Series;
    using Tests::Support::Bench::Stats;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Viewer::Director::Type::k_TrackTeams;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;

    using Clock = std::chrono::steady_clock;

    constexpr double k_FrameSeconds{ 1.0 / 60.0 };

    // The most ghosts the director follows in a sequence.
    constexpr std::size_t k_Cast{ 12 };

    // The runs read one by one, and how many of them and of their samples are written.
    constexpr std::size_t k_ReadRuns{ 80 };
    constexpr std::size_t k_WrittenRuns{ 24 };
    constexpr std::size_t k_WrittenStride{ 37 };

    // A flag this near the root of a ghost, while somebody carries it, is on the ghost.
    constexpr float k_CarriedReach{ 1.0f };

    constexpr std::uint64_t k_SpareBytes{ 3ull << 30 };

    auto Variable(const char* name) -> std::string
    {
        char* value{ nullptr };
        std::size_t size{ 0 };
        if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) return {};

        std::string text{ value };
        std::free(value);
        return text;
    }

    auto Millis(Clock::time_point from) -> double
    {
        return Micros(from, Clock::now()) / 1000.0;
    }

    auto Line(std::string_view name, const Series& series) -> std::string
    {
        const Stats stats{ series.Summary() };
        return std::format("{:<44} n {:>5}  mean {:>8.3f}  p50 {:>8.3f}  p99 {:>8.3f}  max {:>8.3f}", name, stats.N, stats.Mean, stats.P50, stats.P99, stats.Max);
    }

    // Asks Windows for the speed it gives to the process in front, as the game is.
    auto AskFullSpeed() -> void
    {
        PROCESS_POWER_THROTTLING_STATE state{ .Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION, .ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED };
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
    }

    auto FreeBytes() -> std::uint64_t
    {
        MEMORYSTATUSEX memory{ .dwLength = sizeof(MEMORYSTATUSEX) };
        return GlobalMemoryStatusEx(&memory) == FALSE ? 0 : memory.ullAvailPhys;
    }

    auto ArtemisFolder() -> std::filesystem::path
    {
        return std::filesystem::path{ Variable("LOCALAPPDATA") } / "Artemis";
    }

    // return: The heads of a map of the game as the mod finds them, null without the map.
    // param millis: What finding them took, which the AI thread pays once per map.
    auto LoadHeads(const std::string& name, double& millis) -> std::shared_ptr<const MapHeads>
    {
        const std::filesystem::path folder{ Tests::Support::Maps::MapsFolder() };
        if (!std::filesystem::exists(folder / (name + ".map"))) return nullptr;

        Tests::Support::Log::CollectingSink sink{};
        Common::Log::System::Log log{ sink };
        const auto map{ std::make_unique<Blam::Map::Layer>(log) };
        const auto model{ std::make_unique<Blam::MapModel::Layer>(log, *map) };
        for (const std::string& file : { std::string{ "shared" }, std::string{ "campaign" }, name }) map->m_MapLoaderService.OpenFile((folder / (file + ".map")).string());
        map->m_MapBuilderService.LoadForMap();
        model->m_DefinitionsBuilder.BuildForMap();

        const auto start{ Clock::now() };
        auto heads{ std::make_shared<const MapHeads>(FindHeads(map->m_TagIndexStore, model->m_DefinitionsStore)) };
        millis = Millis(start);
        return heads;
    }

    // return: Some of the runs of the map, the same ones each time.
    auto PickRuns(const TheaterLibrary& library, std::uint32_t mapId, std::size_t count, std::mt19937& random) -> std::vector<std::size_t>
    {
        std::vector<std::size_t> all{};
        for (std::size_t run{ 0 }; run < library.Runs.size(); ++run)
        {
            if (library.Runs[run].MapId == mapId && library.Runs[run].IsComplete && !library.Runs[run].IsAmbiguous) all.push_back(run);
        }
        std::ranges::shuffle(all, random);
        all.resize((std::min)(all.size(), count));
        return all;
    }

    auto KeysOf(const TheaterLibrary& library, std::span<const std::size_t> runs) -> std::vector<SubjectKey>
    {
        std::vector<SubjectKey> keys{};
        for (const std::size_t run : runs) keys.push_back(GhostSubject(library.Runs[run].Entry));
        return keys;
    }

    auto TextOf(const Vec3& vector) -> std::string
    {
        return std::format("{:.5f}\t{:.5f}\t{:.5f}", vector.X, vector.Y, vector.Z);
    }

    // What the tracks have, against what R2 measured with another reader.
    struct Findings
    {
        std::size_t Tracks{ 0 };
        std::size_t Samples{ 0 };
        std::size_t WithBody{ 0 };
        std::size_t WithBothFlags{ 0 };
        std::size_t BothFromTheStart{ 0 };
        std::size_t BothStands{ 0 };
        std::size_t SameTook{ 0 };
        std::size_t WithSide{ 0 };
        std::size_t Crossed{ 0 };
        std::map<std::pair<std::string, std::size_t>, std::map<std::string, std::size_t>> Stands{};

        auto Add(const SubjectTrack& track, const RunLocation& run) -> void
        {
            const auto hasBoth{ [](const TrackSample& sample) { return std::ranges::all_of(sample.Flags, &TrackFlag::IsThere); } };
            bool isTaken{ false };
            for (const TrackSample& sample : track.Samples)
            {
                if (hasBoth(sample)) ++WithBothFlags;
                if (sample.Biped == k_NoHandle) continue;

                ++WithBody;
                const TrackFlag& enemy{ sample.Flags[k_TrackTeams - 1 - track.OwnFlag.value_or(0)] };
                isTaken = isTaken || (enemy.IsCarried && VecMath::Distance(enemy.Position, sample.Root) < k_CarriedReach);
            }

            ++Tracks;
            Samples += track.Samples.size();
            if (hasBoth(track.Samples.front())) ++BothFromTheStart;
            if (std::ranges::all_of(track.Stands, [](const auto& stand) { return stand.has_value(); })) ++BothStands;
            if (isTaken == run.Entry.Took) ++SameTook;
            if (track.OwnFlag) ++WithSide;
            if (track.OwnFlag && *track.OwnFlag != track.Team) ++Crossed;
            for (std::size_t team{ 0 }; team < k_TrackTeams; ++team)
            {
                if (track.Stands[team]) ++Stands[{ run.MapVariantName, team }][std::format("({:.1f}, {:.1f}, {:.1f})", track.Stands[team]->X, track.Stands[team]->Y, track.Stands[team]->Z)];
            }
        }
    };

    auto Finish(std::string_view file, const std::vector<std::string>& report) -> void
    {
        EXPECT_FALSE(Tests::Support::Bench::WriteReport(file, report).empty());
        for (const std::string& line : report) std::println("{}", line);
    }
}

// What the tracks of a night have and how long one takes, alone and in a cast of twelve on the thread of the mod.
TEST(DISABLED_GhostTrackBench, Read)
{
    const std::string index{ Variable("ARTEMIS_THEATER_INDEX") };
    if (index.empty() || !std::filesystem::exists(index)) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX.";
    double findMillis{ 0.0 };
    const std::shared_ptr<const MapHeads> heads{ LoadHeads("forge_halo", findMillis) };
    if (!heads) GTEST_SKIP() << "No forge_halo.map.";

    AskFullSpeed();
    std::vector<std::string> report{};
    std::size_t known{ 0 };
    for (const auto& [handle, head] : heads->Nodes) known += head.Heading ? 1 : 0;
    report.push_back(std::format("forge_halo is map {}: {} bipeds with a head, {} of them with the skeleton of the spartan. Found in {:.2f} ms.", heads->MapId, heads->Nodes.size(), known,
        findMillis));
    EXPECT_GT(known, 0u);

    const auto library{ std::make_shared<const TheaterLibrary>(Player::LoadLibrary(TheaterLoadRequest{ .IndexPath = index, .Best = 0 }, ArtemisFolder() / "Poses", 0)) };
    ASSERT_EQ(library->Reason, "");
    std::map<std::uint32_t, std::size_t> maps{};
    for (const RunLocation& run : library->Runs) ++maps[run.MapId];
    std::string places{};
    for (const auto& [map, count] : maps) places += std::format(" {} runs of map {}.", count, map);
    report.push_back(std::format("{}: {} runs.{}", library->Summary.TrainingName, library->Runs.size(), places));

    std::mt19937 random{ 20261223 };
    const std::vector<std::size_t> runs{ PickRuns(*library, heads->MapId, k_ReadRuns, random) };
    ASSERT_FALSE(runs.empty());

    // Alone, twice: the second time the files are in the memory of Windows.
    Findings findings{};
    std::vector<std::string> written{};
    std::array<Series, 2> alone{};
    Series byBlock{};
    Series blocks{};
    Series kilobytes{};
    for (std::size_t pass{ 0 }; pass < alone.size(); ++pass)
    {
        for (std::size_t each{ 0 }; each < runs.size(); ++each)
        {
            const RunLocation& run{ library->Runs[runs[each]] };
            const auto start{ Clock::now() };
            const auto results{ ReadTracks(TrackJob{ .Runs = library, .Heads = heads, .Indices = { runs[each] } }, []() { return true; }) };
            alone[pass].Add(Millis(start));
            ASSERT_TRUE(results && results->front().Track) << results->front().Reason;
            EXPECT_EQ(results->front().Reason, "");
            if (pass > 0)
            {
                byBlock.Add(Millis(start) / static_cast<double>(run.Blocks.size()));
                continue;
            }

            const SubjectTrack& track{ *results->front().Track };
            blocks.Add(static_cast<double>(run.Blocks.size()));
            kilobytes.Add(static_cast<double>(track.Samples.size() * sizeof(TrackSample)) / 1024.0);
            findings.Add(track, run);
            if (each >= k_WrittenRuns) continue;

            const auto lineOf{ [&run](std::string_view kind) { return std::format("{}\t{}\t{}\t{}\t{}\t0x{:08X}", kind, run.Entry.Pid, run.Entry.MatchId, run.Entry.TickStart,
                run.Entry.TickEnd, run.Entry.Player); } };
            for (std::size_t sample{ 0 }; sample < track.Samples.size(); sample += k_WrittenStride)
            {
                const TrackSample& at{ track.Samples[sample] };
                std::string line{ std::format("{}\t{}\t{}\t{}\t{}\t{}", lineOf("sample"), at.GameTick, at.Biped, TextOf(at.Root), TextOf(at.Eye), TextOf(at.Look)) };
                for (const TrackFlag& flag : at.Flags) line += std::format("\t{:d}\t{:d}\t{}", flag.IsThere, flag.IsCarried, TextOf(flag.Position));
                written.push_back(std::move(line));
            }
            if (track.OwnFlag) written.push_back(std::format("{}\t{}", lineOf("side"), *track.OwnFlag));
            for (std::size_t team{ 0 }; team < k_TrackTeams; ++team)
            {
                if (track.Stands[team]) written.push_back(std::format("{}\t{}\t{}", lineOf("stand"), team, TextOf(*track.Stands[team])));
            }
        }
    }
    report.push_back(std::format("{} tracks, {} samples: a body in {:.2f} %, both flags in {:.3f} %. Both flags from the first sample in {} and both stands in {}. "
        "Its side is known in {}, and in {} of them the number of its flag is not the one of its team. Whether it took the flag is what the index says in {}.", findings.Tracks, findings.Samples, 100.0 * static_cast<double>(findings.WithBody) / static_cast<double>(findings.Samples),
        100.0 * static_cast<double>(findings.WithBothFlags) / static_cast<double>(findings.Samples), findings.BothFromTheStart, findings.BothStands, findings.WithSide, findings.Crossed, findings.SameTook));
    for (const auto& [place, seen] : findings.Stands)
    {
        std::string line{ std::format("  stand of team {} on {}:", place.second, place.first) };
        for (const auto& [text, count] : seen) line += std::format(" {} x{}", text, count);
        report.push_back(std::move(line));
    }
    report.push_back(Line("Blocks of a run", blocks));
    report.push_back(Line("Track in memory, KB", kilobytes));
    report.push_back(Line("A run alone, ms, first time", alone[0]));
    report.push_back(Line("A run alone, ms, again", alone[1]));
    report.push_back(Line("  by block, ms, which is what a cancel waits", byBlock));

    // The casts, on the thread of the mod. Each one is of other runs, so the files of most are not in memory.
    Tests::Support::Log::CollectingSink sink{};
    Common::Log::System::Log log{ sink };
    TheaterStore theater{};
    TrackStore tracks{};
    tracks.SetHeads(heads);
    TrackService service{ log, theater, tracks };
    theater.PublishRuns(LoadedRuns{ .Load = 1, .Runs = library });
    service.OnFrame();
    Series first{};
    Series whole{};
    for (std::size_t cast{ 0 }; cast < 12; ++cast)
    {
        const std::vector<SubjectKey> keys{ KeysOf(*library, PickRuns(*library, heads->MapId, k_Cast, random)) };
        const auto start{ Clock::now() };
        tracks.Want(TrackUser::Director, keys);
        while (!tracks.Find(keys.front()) && Millis(start) < 30'000.0) std::this_thread::sleep_for(std::chrono::microseconds{ 200 });
        first.Add(Millis(start));
        while (tracks.GetStatus(TrackUser::Director).Ready < keys.size() && Millis(start) < 30'000.0) std::this_thread::sleep_for(std::chrono::microseconds{ 200 });
        whole.Add(Millis(start));
        EXPECT_EQ(tracks.GetStatus(TrackUser::Director).Ready, keys.size()) << tracks.GetStatus(TrackUser::Director).Reason;
    }
    report.push_back(Line("A cast of 12, ms, until the first is there", first));
    report.push_back(Line("A cast of 12, ms, whole", whole));
    EXPECT_TRUE(sink.m_Messages.empty());

    EXPECT_FALSE(Tests::Support::Bench::WriteReport("track_samples.tsv", written).empty());
    Finish("track_read.txt", report);
}

// The theater at 60 frames a second with the runs of a night, with the reader of the tracks still and reading cast after cast without a rest, in turns.
TEST(DISABLED_GhostTrackBench, Playback)
{
    const std::string index{ Variable("ARTEMIS_THEATER_INDEX") };
    if (index.empty() || !std::filesystem::exists(index)) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX.";
    double findMillis{ 0.0 };
    const std::shared_ptr<const MapHeads> heads{ LoadHeads("forge_halo", findMillis) };
    if (!heads) GTEST_SKIP() << "No forge_halo.map.";

    AskFullSpeed();
    std::vector<std::string> report{};
    Tests::Support::Log::CollectingSink sink{};
    Common::Log::System::Log log{ sink };
    Services::Settings::State::SettingsStore settings{};
    settings.SetAppDataDirectory(ArtemisFolder().string());
    Services::Telemetry::State::TelemetryStore telemetry{};
    TheaterStore store{};
    DevTools::Viewer::Theater::State::TheaterWindowStore windows{};
    Engine::Render::DrawCapture::State::GhostFrameStore ghosts{};
    TrackStore tracks{};
    tracks.SetHeads(heads);
    Player::TheaterService theater{ log, settings, telemetry, store, windows, ghosts };
    TrackService reader{ log, store, tracks };

    std::mt19937 random{ 20261223 };
    std::uint64_t seen{ 0 };
    double shown{ 0.0 };
    auto next{ Clock::now() };

    // One frame of the game: Present, and the ghosts taken when it draws, a few milliseconds later.
    // return: What Present took, in milliseconds.
    const auto step{ [&]() -> double {
        while (Clock::now() < next) std::this_thread::yield();
        next = (std::max)(next + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(k_FrameSeconds)), Clock::now());
        const auto present{ Clock::now() };
        telemetry.m_TotalTicks.fetch_add(1, std::memory_order_relaxed);
        theater.OnFrame();
        reader.OnFrame();
        const double millis{ Millis(present) };
        while (Millis(present) < 5.0) std::this_thread::yield();
        if (const auto newer{ ghosts.ShareIfNewer(seen) })
        {
            seen = newer->Version;
            if (!newer->Ghosts.empty()) shown = newer->Seconds;
        }
        return millis;
    } };

    store.ChangeControls([](TheaterControls& controls) { controls = { .IsRealTime = false }; });
    store.RequestLoad({ .IndexPath = index, .Best = k_MaxGhostRuns });
    const auto loading{ Clock::now() };
    while (shown <= 0.0 && Millis(loading) < 40'000.0 && FreeBytes() > k_SpareBytes / 2) step();
    const LoadedRuns loaded{ store.GetRuns() };
    ASSERT_NE(loaded.Runs, nullptr) << store.GetStatus().Message;
    for (int frame{ 0 }; frame < 120; ++frame) step();

    for (int turn{ 0 }; turn < 6; ++turn)
    {
        const bool isReading{ turn % 2 == 1 };
        Series presents{};
        Series steps{};
        Series makes{};
        std::size_t still{ 0 };
        std::size_t uneven{ 0 };
        std::size_t waits{ 0 };
        std::size_t casts{ 0 };
        double before{ shown };
        const double first{ shown };
        const auto start{ Clock::now() };
        while (Millis(start) < 7'000.0 && FreeBytes() > k_SpareBytes / 2)
        {
            const auto status{ tracks.GetStatus(TrackUser::Director) };
            if (isReading && status.Ready + status.Failed == status.Wanted)
            {
                tracks.Want(TrackUser::Director, KeysOf(*loaded.Runs, PickRuns(*loaded.Runs, heads->MapId, k_Cast, random)));
                ++casts;
            }

            presents.Add(step());
            const double moved{ (shown - before) / k_FrameSeconds };
            before = shown;
            steps.Add(moved);
            if (moved < 0.05) ++still;
            else if (moved < 0.75 || moved > 1.25) ++uneven;
            if (store.GetPlayback().Pending != 0) ++waits;
            makes.Add(static_cast<double>(store.GetPlayback().MakeMicroseconds) / 1000.0);
        }

        const double elapsed{ Millis(start) / 1000.0 };
        report.push_back(std::format("{}: {:.1f} s, clock at {:.1f} % of its pace, {} frames: {} did not move, {} moved more than a quarter off an even step, {} waited for poses. "
            "{} runs play, {:.0f} MB, {} casts asked for.", isReading ? "READING" : "Still", elapsed, 100.0 * (shown - first) / elapsed, steps.Summary().N, still, uneven, waits,
            store.GetPlayback().Playing, static_cast<double>(store.GetPlayback().PoseBytes) / 1048576.0, casts));
        report.push_back(Line("  Present (theater and reader), ms", presents));
        report.push_back(Line("  making the ghosts, ms", makes));
        if (isReading) EXPECT_GT(casts, 1u);
        tracks.Want(TrackUser::Director, {});
    }

    Finish("track_playback.txt", report);
}

// Which run each pick takes of a whole training and how long the choice takes, which is on the thread of the game at the start of a shot. The runs it takes go to the
// report with their numbers, to compare them with the index read by something else.
TEST(DISABLED_GhostTrackBench, Pick)
{
    const std::string index{ Variable("ARTEMIS_THEATER_INDEX") };
    if (index.empty() || !std::filesystem::exists(index)) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX.";

    AskFullSpeed();
    const TheaterLibrary library{ Player::LoadLibrary(TheaterLoadRequest{ .IndexPath = index, .Best = 0 }, ArtemisFolder() / "Poses", 0) };
    ASSERT_EQ(library.Reason, "");
    ASSERT_FALSE(library.Runs.empty());

    std::vector<std::string> report{ std::format("{}: {} runs.", library.Summary.TrainingName, library.Runs.size()) };
    const auto [low, high]{ std::ranges::minmax(library.Runs | std::views::transform([](const RunLocation& run) { return run.Entry.Update; })) };
    const std::uint64_t middle{ low + (high - low) / 2 };
    constexpr std::array k_Picks{ GhostPick::Turn, GhostPick::Best, GhostPick::First, GhostPick::Random };
    for (const GhostPick pick : k_Picks)
    {
        for (const auto& [first, last] : { std::pair<std::uint64_t, std::uint64_t>{ 0, 0 }, { low, middle }, { middle + 1, 0 } })
        {
            const GhostChoice choice{ .Pick = pick, .Seed = pick == GhostPick::Random ? 7u : 0u, .Updates = { .First = first, .Last = last } };
            Series series{};
            std::optional<std::size_t> run{};
            for (int pass{ 0 }; pass < 50; ++pass)
            {
                const auto start{ Clock::now() };
                run = PickGhost(library, choice, GhostScope{ .IsRealTime = false }, SubjectKey{});
                series.Add(Millis(start));
            }

            const std::string name{ std::format("{} {}-{}", DevTools::Viewer::Director::System::GhostPickName(pick), first, last) };
            report.push_back(Line(name, series));
            if (!run)
            {
                report.push_back("  none");
                continue;
            }
            const auto& entry{ library.Runs[*run].Entry };
            report.push_back(std::format("  episode {} update {} return {:.6f} captured {}", entry.Episode, entry.Update, entry.Return, entry.Captured ? 1 : 0));
        }
    }
    Finish("track_pick.txt", report);
}

// Whether a shot of a chosen ghost starts with it on screen in a training: its run, picked by many choices, has a body at the second the clock goes to.
TEST(DISABLED_GhostTrackBench, Start)
{
    const std::string index{ Variable("ARTEMIS_THEATER_INDEX") };
    if (index.empty() || !std::filesystem::exists(index)) GTEST_SKIP() << "No ARTEMIS_THEATER_INDEX.";
    double findMillis{ 0.0 };
    const std::shared_ptr<const MapHeads> heads{ LoadHeads("forge_halo", findMillis) };
    if (!heads) GTEST_SKIP() << "No forge_halo.map.";

    const auto library{ std::make_shared<const TheaterLibrary>(Player::LoadLibrary(TheaterLoadRequest{ .IndexPath = index, .Best = 0 }, ArtemisFolder() / "Poses", 0)) };
    ASSERT_EQ(library->Reason, "");
    const std::ptrdiff_t whole{ std::ranges::count_if(library->Summary.Runs, [](const auto& run) { return run.IsComplete; }) };
    std::vector<std::string> report{ std::format("{}: {} runs, {} of them whole.", library->Summary.TrainingName, library->Runs.size(), whole) };

    std::map<std::size_t, std::shared_ptr<const SubjectTrack>> tracks{};
    std::map<std::string, std::array<int, 4>> counts{};
    for (std::uint32_t seed{ 0 }; seed < 42; ++seed)
    {
        const GhostPick pick{ seed == 0 ? GhostPick::Best : seed == 1 ? GhostPick::First : GhostPick::Random };
        for (const std::optional<double> mark : { std::optional<double>{}, std::optional<double>{ 5.0 }, std::optional<double>{ 60.0 } })
        {
            Shot shot{ .Kind = ShotKind::Follow, .Ghost = { .Pick = pick, .Seed = pick == GhostPick::Random ? seed : 0u } };
            shot.Mark.StartSeconds = mark;
            const GhostScope scope{ .Seconds = 12.0, .IsRealTime = true };
            const std::optional<std::size_t> run{ PickGhost(*library, shot.Ghost, scope, SubjectKey{}) };
            ASSERT_TRUE(run.has_value());
            if (library->Runs[*run].MapId != heads->MapId) continue;

            if (!tracks.contains(*run))
            {
                const auto results{ ReadTracks(TrackJob{ .Runs = library, .Heads = heads, .Indices = { *run } }, []() { return true; }) };
                ASSERT_TRUE(results && results->size() == 1);
                tracks[*run] = results->front().Track;
            }
            ASSERT_NE(tracks[*run], nullptr);

            const auto start{ StartOfGhost(*library, *run, shot, scope) };
            const double seconds{ start.Seconds - GhostStartSeconds(*library, *run, true) };
            const std::optional<double> seen{ FirstBodySeconds(*tracks[*run], seconds) };
            ASSERT_TRUE(seen.has_value());
            auto& count{ counts[mark ? std::format("mark {:.0f} s", *mark) : "no mark"] };
            ++count[0];
            if (start.IsMoved) ++count[1];
            if (*seen == seconds) ++count[2];
            if (SubjectAt(*tracks[*run], *seen)) ++count[3];
        }
    }
    for (const auto& [name, count] : counts)
    {
        report.push_back(std::format("{:<12} {} starts: {} moved to the start of the run, {} with a body there, {} with a body after looking for one", name, count[0], count[1], count[2], count[3]));
        EXPECT_EQ(count[3], count[0]) << name;
    }
    Finish("track_start.txt", report);
}