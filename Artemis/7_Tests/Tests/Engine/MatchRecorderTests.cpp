#include <gtest/gtest.h>

import Common.Log.System;
import Common.Log.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Services.Settings.State;
import Blam.Layout.MatchFile.System;
import Blam.Layout.MatchFile.Type;
import Perception.Match.Type;
import Perception.Players.Type;
import Bridge.Codec.Tick.Type;
import Mod.Match.System;
import Mod.Match.Type;
import Tests.Support.Log;
import std;

// The match recorder (BOT1): the file while it is written and once it ends, what END says of each way to end, the queue that never makes the AI thread
// wait, the end of a film and the options. Everything runs without a thread: the test calls Pump where the writer thread would.

namespace
{
    using Common::Log::System::Log;
    using Common::Log::Type::LogLevel;
    using Common::Semantic::Type::MatchPhase;
    using Common::Team::Type::Team;
    using Services::Settings::State::SettingsStore;
    using Blam::Layout::MatchFile::Type::MatchGap;
    using Blam::Layout::MatchFile::Type::MatchReading;
    using Bridge::Codec::Tick::Type::Tick;
    using Mod::Match::System::IsFilmAtEnd;
    using Mod::Match::System::MatchRecorderService;
    using Mod::Match::Type::MatchQueue;
    using Mod::Match::Type::MatchRecorderOptions;
    using Mod::Match::Type::k_DefaultQueueItems;
    using Perception::Match::Type::MatchStatus;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using Tests::Support::Log::CollectingSink;

    using std::chrono::milliseconds;
    using std::chrono::steady_clock;

    constexpr std::uint32_t k_Pid{ 4321 };
    constexpr std::uint32_t k_One{ 0xEC70'0000 };
    constexpr std::uint32_t k_Two{ 0xEC71'0001 };

    // A tick with the given players.
    auto MakeTick(std::uint32_t gameTick, std::vector<std::uint32_t> handles = { k_One }, MatchPhase phase = MatchPhase::InGame) -> Tick
    {
        Players table{};
        for (const std::uint32_t handle : handles) table.Rows.push_back(Player{ .Handle = handle, .Name = std::format("Player {}", handle & 0xFFFF), .Team = Team::Red });

        Tick tick{};
        tick.Match = std::make_shared<const MatchStatus>(MatchStatus{ .Phase = phase, .GameTick = gameTick });
        tick.Players = std::make_shared<const Players>(std::move(table));
        return tick;
    }

    class MatchRecorderTests : public testing::Test
    {
    protected:
        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        std::filesystem::path m_Directory{ std::filesystem::temp_directory_path() / std::format("artemis_match_tests_{}", steady_clock::now().time_since_epoch().count()) };
        std::unique_ptr<MatchQueue> m_Queue{};
        std::unique_ptr<MatchRecorderService> m_Recorder{};
        // The same second for every file, so the names repeat.
        std::int64_t m_Clock{ 1'700'000'000 };

        auto SetUp() -> void override
        {
            this->Make(k_DefaultQueueItems);
        }

        auto TearDown() -> void override
        {
            m_Recorder.reset();
            std::error_code error{};
            std::filesystem::remove_all(m_Directory, error);
        }

        auto Make(std::size_t queueItems) -> void
        {
            m_Queue = std::make_unique<MatchQueue>(queueItems);
            m_Recorder = std::make_unique<MatchRecorderService>(m_Log, *m_Queue);
            // A block per sample, so that what is written so far can be read.
            m_Recorder->Configure(MatchRecorderOptions{ .Directory = m_Directory, .Pid = k_Pid, .Writer = { .BlockSamples = 1 },
                .Now = [this] { return std::chrono::system_clock::time_point{ std::chrono::seconds{ m_Clock } }; } });
        }

        auto Begin() -> void
        {
            m_Recorder->Begin({ .Map = "forge_halo", .MapVariant = "Hemorrhage", .GameType = "Multi Flag" });
        }

        auto Drain() -> void
        {
            while (m_Recorder->Pump(milliseconds{ 0 })) {}
        }

        // return: The files of the folder, in order.
        auto Files() const -> std::vector<std::filesystem::path>
        {
            std::vector<std::filesystem::path> files{};
            std::error_code error{};
            for (const auto& entry : std::filesystem::directory_iterator{ m_Directory, error }) files.push_back(entry.path());
            std::ranges::sort(files);
            return files;
        }

        static auto ReadFile(const std::filesystem::path& path) -> MatchReading
        {
            std::ifstream stream{ path, std::ios::binary };
            return Blam::Layout::MatchFile::System::ReadMatch(stream);
        }
    };
}

TEST_F(MatchRecorderTests, AFilmUpToItsEndIsACompleteFile)
{
    this->Begin();
    for (std::uint32_t tick{ 0 }; tick < 60; ++tick) EXPECT_TRUE(m_Recorder->Record(MakeTick(tick, tick < 30 ? std::vector{ k_One } : std::vector{ k_One, k_Two }), 0));
    // The film stands at its last frame.
    EXPECT_FALSE(m_Recorder->Record(MakeTick(59), 0));
    this->Drain();

    // While it is written it has another extension, and what it has can be read.
    ASSERT_EQ(this->Files().size(), 1u);
    EXPECT_EQ(this->Files()[0].extension(), ".part");
    EXPECT_EQ(ReadFile(this->Files()[0]).Recording.Samples.size(), 10u);
    EXPECT_FALSE(ReadFile(this->Files()[0]).Recording.End);

    m_Recorder->End("film_end", true);
    EXPECT_FALSE(m_Recorder->IsRecording());
    this->Drain();

    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 1u);
    EXPECT_EQ(files[0].extension(), ".gmatch");
    EXPECT_TRUE(files[0].stem().string().ends_with("_4321")) << files[0];

    const MatchReading reading{ ReadFile(files[0]) };
    EXPECT_EQ(reading.Problem + reading.CutReason, "");
    ASSERT_TRUE(reading.Recording.Meta && reading.Recording.End);
    EXPECT_TRUE(reading.Recording.End->IsComplete);
    EXPECT_EQ(reading.Recording.End->Reason, "film_end");
    EXPECT_EQ(reading.Recording.End->LastTick, 59u);
    EXPECT_EQ(reading.Recording.End->Samples, 10u);
    EXPECT_EQ(reading.Recording.Meta->Map, "forge_halo");
    EXPECT_EQ(reading.Recording.Meta->MapVariant, "Hemorrhage");
    EXPECT_EQ(reading.Recording.Meta->GameType, "Multi Flag");
    EXPECT_EQ(reading.Recording.Meta->Missing, std::vector<std::string>{ "film" });
    // The player that came later, with its last tick.
    ASSERT_EQ(reading.Recording.Meta->Players.size(), 2u);
    EXPECT_EQ(reading.Recording.Meta->Players[1].FirstTick, 30u);
    EXPECT_EQ(reading.Recording.Meta->Players[1].LastTick, 59u);
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning) + m_Sink.CountOf(LogLevel::Error), 0u);
}

TEST_F(MatchRecorderTests, TheUnloadIsTheEndOnlyAfterTheGameOver)
{
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    m_Recorder->End("unload", false);
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    m_Recorder->Record(MakeTick(1, { k_One }, MatchPhase::Ended), 0);
    m_Recorder->End("unload", false);
    this->Drain();

    // Two matches in the same second are two files.
    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 2u);
    std::map<std::string, bool> ends{};
    for (const auto& file : files)
    {
        const MatchReading reading{ ReadFile(file) };
        ASSERT_TRUE(reading.Recording.End) << file;
        ends[reading.Recording.End->Reason] = reading.Recording.End->IsComplete;
    }
    EXPECT_EQ(ends, (std::map<std::string, bool>{ { "game_over", true }, { "unload", false } }));
}

TEST_F(MatchRecorderTests, AFullQueueLosesTicksAndSaysWhichOnes)
{
    this->Make(2);
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    m_Recorder->Record(MakeTick(6), 1);
    const auto start{ steady_clock::now() };
    m_Recorder->Record(MakeTick(12), 0);
    EXPECT_LT(steady_clock::now() - start, milliseconds{ 50 });
    this->Drain();
    m_Recorder->Record(MakeTick(13), 0);
    m_Recorder->Record(MakeTick(18), 0);
    m_Recorder->End("film_end", true);
    this->Drain();

    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 1u);
    const MatchReading reading{ ReadFile(files[0]) };
    ASSERT_TRUE(reading.Recording.End);
    // Tick 5 or before was lost by Artemis, 12 did not fit. The rest the test jumped.
    EXPECT_EQ(reading.Recording.End->Drops, (std::vector{ MatchGap{ .Tick = 6, .Count = 1 }, MatchGap{ .Tick = 13, .Count = 1 } }));
    EXPECT_EQ(reading.Recording.End->DroppedTicks, 2u);
    EXPECT_EQ(reading.Recording.Samples.size(), 3u);
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 1u);
}

TEST_F(MatchRecorderTests, AnEndThatDoesNotFitGoesInLaterAndBeforeTheNextMatch)
{
    this->Make(1);
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    m_Recorder->End("film_end", true);
    EXPECT_FALSE(m_Recorder->IsRecording());
    this->Drain();
    EXPECT_EQ(this->Files()[0].extension(), ".part");

    // The AI thread asks for the end of a film all the time: that tries again.
    m_Recorder->EndMarkedFilm(steady_clock::now());
    this->Drain();
    ASSERT_EQ(this->Files().size(), 1u);
    EXPECT_EQ(this->Files()[0].extension(), ".gmatch");

    // The end still waits when the next match starts: its first tick is the one that does not fit.
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    m_Recorder->End("film_end", true);
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    this->Drain();
    m_Recorder->Record(MakeTick(6), 5);
    this->Drain();
    m_Recorder->Record(MakeTick(12), 5);
    this->Drain();
    m_Recorder->End("film_end", true);
    this->Drain();
    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 3u);
    for (const auto& file : files)
    {
        EXPECT_EQ(file.extension(), ".gmatch");
        ASSERT_TRUE(ReadFile(file).Recording.End) << file;
        EXPECT_TRUE(ReadFile(file).Recording.End->IsComplete) << file;
    }
}

TEST_F(MatchRecorderTests, TheLastEndWaitsForRoomAlsoWhenItsMatchIsOver)
{
    this->Make(1);
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    m_Recorder->End("unload", false);
    EXPECT_FALSE(m_Recorder->IsRecording());
    {
        const std::jthread writer{ [this]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
            m_Recorder->Pump(std::chrono::milliseconds{ 1000 });
        } };
        m_Recorder->End("shutdown", false, std::chrono::milliseconds{ 5000 });
    }
    this->Drain();
    ASSERT_EQ(this->Files().size(), 1u);
    EXPECT_EQ(this->Files()[0].extension(), ".gmatch");
    ASSERT_TRUE(ReadFile(this->Files()[0]).Recording.End);
    EXPECT_EQ(ReadFile(this->Files()[0]).Recording.End->Reason, "unload");
}

TEST_F(MatchRecorderTests, WithoutAnEndTheFileStaysAsAPart)
{
    this->Begin();
    for (std::uint32_t tick{ 0 }; tick < 12; ++tick) m_Recorder->Record(MakeTick(tick), 0);
    this->Drain();
    m_Recorder->Finish();

    ASSERT_EQ(this->Files().size(), 1u);
    EXPECT_EQ(this->Files()[0].extension(), ".part");
    const MatchReading reading{ ReadFile(this->Files()[0]) };
    EXPECT_EQ(reading.Problem + reading.CutReason, "");
    EXPECT_EQ(reading.Recording.Samples.size(), 2u);
}

TEST_F(MatchRecorderTests, NothingRecordedIsNoFile)
{
    EXPECT_FALSE(m_Recorder->Record(MakeTick(0), 0));
    m_Recorder->End("unload", false);
    this->Begin();
    m_Recorder->End("off", false);
    this->Drain();
    EXPECT_TRUE(this->Files().empty());

    // Without a folder it does not start.
    MatchQueue queue{ k_DefaultQueueItems };
    MatchRecorderService recorder{ m_Log, queue };
    recorder.Begin({});
    EXPECT_FALSE(recorder.IsRecording());
}

TEST_F(MatchRecorderTests, AFilmThatStandsAtItsLastFrameEndsWithoutATick)
{
    m_Recorder->Begin({ .IsFilm = true });
    const auto later{ [] { return steady_clock::now() + milliseconds{ 600 }; } };
    m_Recorder->Record(MakeTick(0), 0);
    EXPECT_FALSE(m_Recorder->IsFilmStill(steady_clock::now()));
    EXPECT_TRUE(m_Recorder->IsFilmStill(later()));
    // Paused: nobody marked it.
    EXPECT_FALSE(m_Recorder->EndMarkedFilm(later()));

    // A mark is forgotten when the film moves on.
    m_Recorder->MarkFilmEnd();
    m_Recorder->Record(MakeTick(1), 0);
    EXPECT_FALSE(m_Recorder->EndMarkedFilm(later()));

    m_Recorder->MarkFilmEnd();
    m_Recorder->Record(MakeTick(1), 0);
    EXPECT_FALSE(m_Recorder->EndMarkedFilm(steady_clock::now()));
    EXPECT_TRUE(m_Recorder->EndMarkedFilm(later()));
    EXPECT_FALSE(m_Recorder->IsRecording());
    EXPECT_FALSE(m_Recorder->EndMarkedFilm(later()));
    this->Drain();
    ASSERT_EQ(this->Files().size(), 1u);
    EXPECT_EQ(this->Files()[0].extension(), ".gmatch");

    // A match that is not a film never is still.
    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    EXPECT_FALSE(m_Recorder->IsFilmStill(later()));
}

TEST_F(MatchRecorderTests, TellsEachFileThatGotItsName)
{
    std::vector<std::pair<std::string, bool>> saved{};
    m_Recorder->Configure(MatchRecorderOptions{ .Directory = m_Directory, .Pid = k_Pid,
        .OnSaved = [&saved](const std::filesystem::path& file, bool isComplete, std::string_view reason) {
            saved.emplace_back(std::format("{} {}", file.extension().string(), reason), isComplete);
        } });

    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    this->Drain();
    EXPECT_TRUE(saved.empty());
    m_Recorder->End("film_end", true);
    this->Drain();

    this->Begin();
    m_Recorder->Record(MakeTick(0), 0);
    m_Recorder->End("unload", false);
    this->Drain();
    EXPECT_EQ(saved, (std::vector<std::pair<std::string, bool>>{ { ".gmatch film_end", true }, { ".gmatch unload", false } }));
}

TEST(FilmEndTests, OnlyAFilmWithEverythingShownAndStoppedIsAtItsEnd)
{
    // The numbers of a real film (DA0548): at its end, at its start with everything read, paused in the middle, and once it was left.
    EXPECT_TRUE(IsFilmAtEnd(260742, 260743, 260743, 0.0f));
    EXPECT_FALSE(IsFilmAtEnd(0, 260743, 0, 1.0f));
    EXPECT_FALSE(IsFilmAtEnd(1000, 260743, 1010, 0.0f));
    EXPECT_FALSE(IsFilmAtEnd(0, 0, 0, 0.0f));
    EXPECT_FALSE(IsFilmAtEnd(260742, 260743, 260743, 1.0f));
}

TEST(MatchRecordingOptionTests, OnlyFilmsByDefaultAndTheBenchDecidesItsMatch)
{
    SettingsStore settings{};
    EXPECT_TRUE(settings.IsMatchRecordingActive(true));
    EXPECT_FALSE(settings.IsMatchRecordingActive(false));
    EXPECT_TRUE(settings.IsPoseRecordingInFilmsEnabled());

    settings.SetMatchRecordingBench(true);
    EXPECT_TRUE(settings.IsMatchRecordingActive(false));
    settings.SetMatchRecordingBench(false);
    EXPECT_FALSE(settings.IsMatchRecordingActive(true));
    settings.SetMatchRecordingBench(std::nullopt);
    EXPECT_TRUE(settings.IsMatchRecordingActive(true));

    settings.SetMatchRecordingEverywhereEnabled(true);
    EXPECT_TRUE(settings.IsMatchRecordingActive(false));
    settings.SetMatchRecordingEnabled(false);
    EXPECT_FALSE(settings.IsMatchRecordingActive(true));
    EXPECT_FALSE(settings.IsMatchRecordingActive(false));

    // The poses of the matches do not look at the option of the films.
    settings.SetPoseRecordingInFilmsEnabled(false);
    EXPECT_TRUE(settings.IsPoseRecordingActive());
}