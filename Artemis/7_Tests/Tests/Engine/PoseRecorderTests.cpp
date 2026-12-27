#include <gtest/gtest.h>

import Common.Log.System;
import Common.Log.Type;
import Services.Telemetry.State;
import Services.Telemetry.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Mod.Pose.State;
import Mod.Pose.System;
import Mod.Pose.Type;
import Tests.Support.Log;
import Tests.Support.Pose;
import std;

// The pose recorder (GRAB.2, DA0426): the queue bounded in bytes, the file the writer makes, a file cut by a crash, the rotation, the cycling of old files
// and the options that turn it off. Everything runs without a thread: the test calls Pump where the writer thread would.

namespace
{
    namespace PoseCodec = Blam::Layout::Pose::System;

    using Common::Log::System::Log;
    using Common::Log::Type::LogLevel;
    using Services::Telemetry::State::TelemetryStore;
    using Services::Telemetry::Type::PerfSnapshot;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseWriterOptions;
    using Blam::Layout::Pose::Type::k_SampleEveryTicks;
    using Mod::Pose::State::PoseQueueStore;
    using Mod::Pose::System::PoseRecorderService;
    using Mod::Pose::Type::PoseItem;
    using Mod::Pose::Type::PoseRecorderOptions;
    using Mod::Pose::Type::k_DefaultQueueBytes;
    using Tests::Support::Log::CollectingSink;
    using Tests::Support::Pose::IsSameFrame;
    using Tests::Support::Pose::MakeObject;

    using std::chrono::milliseconds;

    constexpr std::uint32_t k_Pid{ 4321 };
    constexpr std::size_t k_NoLimit{ 1u << 30 };

    // A frame of two objects at the tick of the match.
    auto MakeFrame(std::uint32_t matchId, std::uint32_t tick, std::uint32_t seed = 1) -> PoseFrame
    {
        std::mt19937 random{ seed + tick };
        PoseFrame frame{ .MatchId = matchId, .GameTick = tick, .MapId = 77 };
        for (std::uint32_t index{ 0 }; index < 2; ++index) frame.Objects.push_back(MakeObject(0xE000'0000u + index, 30, random, 10.0f * index, 1.0f * tick, 5.0f));
        return frame;
    }

    class PoseRecorderTests : public testing::Test
    {
    protected:
        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        TelemetryStore m_Telemetry{};
        std::filesystem::path m_Directory{ std::filesystem::temp_directory_path() / std::format("artemis_pose_tests_{}", std::chrono::steady_clock::now().time_since_epoch().count()) };
        std::unique_ptr<PoseQueueStore> m_Queue{ std::make_unique<PoseQueueStore>(k_NoLimit) };
        std::unique_ptr<PoseRecorderService> m_Recorder{};
        // A new second for every file, so the names do not repeat.
        std::int64_t m_Clock{ 1'700'000'000 };

        auto SetUp() -> void override
        {
            this->Make(k_NoLimit);
        }

        auto TearDown() -> void override
        {
            m_Recorder.reset();
            std::error_code error{};
            std::filesystem::remove_all(m_Directory, error);
        }

        // A recorder with a queue of the given bytes, configured on the folder of the test.
        auto Make(std::size_t queueBytes, std::uint64_t maxFileBytes = Mod::Pose::Type::k_DefaultMaxFileBytes, PoseWriterOptions writer = {}) -> void
        {
            m_Queue = std::make_unique<PoseQueueStore>(queueBytes);
            m_Recorder = std::make_unique<PoseRecorderService>(m_Log, m_Telemetry, *m_Queue);
            m_Recorder->Configure(PoseRecorderOptions{ .Directory = m_Directory, .Pid = k_Pid, .MaxFileBytes = maxFileBytes, .Writer = writer,
                .Now = [this] { return std::chrono::system_clock::time_point{ std::chrono::seconds{ m_Clock++ } }; } });
        }

        // Writes the frames queued, like the writer thread.
        auto Drain() -> void
        {
            while (m_Queue->GetBytes() > 0) m_Recorder->Pump(milliseconds{ 0 });
            m_Recorder->Pump(milliseconds{ 0 });
        }

        // Writes what is queued, closes the queue and the file.
        auto Close() -> void
        {
            m_Recorder->Stop();
            while (m_Recorder->Pump(milliseconds{ 0 })) {}
            m_Recorder->Finish();
        }

        auto Files() const -> std::vector<std::filesystem::path>
        {
            std::vector<std::filesystem::path> files{};
            std::error_code error{};
            if (!std::filesystem::exists(m_Directory, error)) return files;

            for (const auto& entry : std::filesystem::directory_iterator{ m_Directory }) files.push_back(entry.path());
            std::ranges::sort(files);
            return files;
        }

        // return: The frames of the file in order, as the reader gives them. The state tells whether the file was cut.
        auto Read(const std::filesystem::path& path, PoseReaderState& state) -> std::vector<PoseFrame>
        {
            std::ifstream stream{ path, std::ios::binary };
            EXPECT_EQ(PoseCodec::OpenReader(stream, state), "");

            std::vector<PoseFrame> frames{};
            for (std::size_t block{ 0 }; block < state.Blocks.size(); ++block)
            {
                const auto result{ PoseCodec::ReadBlock(stream, state, block) };
                EXPECT_EQ(result.Reason, "");
                for (const auto& frame : result.Frames) frames.push_back(PoseCodec::Dequantize(frame));
            }
            return frames;
        }

        auto Perf() -> PerfSnapshot
        {
            PerfSnapshot photo{};
            m_Telemetry.CopyPerf(photo);
            return photo;
        }

        auto LogLines() const -> std::vector<std::string>
        {
            std::vector<std::string> lines{};
            for (const auto& message : m_Sink.m_Messages) lines.push_back(message.Message);
            return lines;
        }
    };
}

TEST_F(PoseRecorderTests, QueueRefusesWhatDoesNotFitInItsBytesButAlwaysTakesAFlush)
{
    PoseQueueStore queue{ 100 };
    EXPECT_TRUE(queue.TryPush(PoseItem{ .Bytes = 60 }));
    EXPECT_FALSE(queue.TryPush(PoseItem{ .Bytes = 60 }));
    EXPECT_TRUE(queue.TryPush(PoseItem{ .Bytes = 40 }));
    EXPECT_TRUE(queue.TryPush(PoseItem{ .IsFlush = true }));
    EXPECT_EQ(queue.GetBytes(), 100u);

    EXPECT_EQ(queue.Pop(milliseconds{ 0 })->Bytes, 60u);
    EXPECT_TRUE(queue.TryPush(PoseItem{ .Bytes = 60 }));

    queue.Close();
    EXPECT_FALSE(queue.TryPush(PoseItem{ .Bytes = 1 }));
    EXPECT_FALSE(queue.IsDrained());
    for (int index{ 0 }; index < 3; ++index) EXPECT_TRUE(queue.Pop(milliseconds{ 0 }).has_value());
    EXPECT_TRUE(queue.IsDrained());
    EXPECT_FALSE(queue.Pop(milliseconds{ 0 }).has_value());
}

TEST_F(PoseRecorderTests, ASessionWritesOneFileWithTheNamePatternAndEveryFrameOfEveryMatch)
{
    std::vector<PoseFrame> sent{};
    for (const std::uint32_t match : { 1u, 1u, 1u, 2u, 2u, 3u })
    {
        sent.push_back(MakeFrame(match, static_cast<std::uint32_t>(sent.size() * k_SampleEveryTicks)));
        m_Recorder->Submit(sent.back());
    }
    this->Close();

    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 1u);
    const std::string name{ files[0].filename().string() };
    EXPECT_TRUE(name.ends_with(std::format("_{}.gpose", k_Pid))) << name;
    ASSERT_EQ(name.size(), std::string{ "yyyyMMdd_HHmmss_" }.size() + std::to_string(k_Pid).size() + 6) << name;
    EXPECT_EQ(name[8], '_');

    PoseReaderState state{};
    const auto frames{ this->Read(files[0], state) };
    EXPECT_FALSE(state.IsCut);
    EXPECT_EQ(state.Info.Pid, k_Pid);
    EXPECT_EQ(state.Info.StartUnixSeconds, 1'700'000'000u);
    EXPECT_EQ(state.Info.SampleEveryTicks, k_SampleEveryTicks);

    // A block per match.
    EXPECT_EQ(state.Blocks.size(), 3u);
    ASSERT_EQ(frames.size(), sent.size());
    for (std::size_t index{ 0 }; index < frames.size(); ++index)
    {
        EXPECT_TRUE(IsSameFrame(frames[index], PoseCodec::Dequantize(PoseCodec::Quantize(sent[index])))) << index;
    }
    EXPECT_EQ(this->Perf().PoseSamples, sent.size());
    EXPECT_EQ(this->Perf().PoseDropped, 0u);
    EXPECT_GT(this->Perf().PoseWrittenBytes, 0u);
}

TEST_F(PoseRecorderTests, AFullQueueDropsTheSampleCountsItAndLogsOnceForTheMatch)
{
    // The queue holds about two frames: nothing is pumped, so the rest does not fit.
    const std::size_t one{ [&] { PoseQueueStore probe{ k_NoLimit }; PoseRecorderService service{ m_Log, m_Telemetry, probe }; service.Configure(PoseRecorderOptions{ .Directory = m_Directory });
        service.Submit(MakeFrame(1, 0)); return probe.GetBytes(); }() };
    this->Make((2 * one) + 1);
    const std::uint64_t before{ this->Perf().PoseSamples };

    for (std::uint32_t tick{ 0 }; tick < 10; ++tick) m_Recorder->Submit(MakeFrame(1, tick * k_SampleEveryTicks));
    EXPECT_EQ(this->Perf().PoseSamples - before, 10u);
    EXPECT_EQ(this->Perf().PoseDropped, 8u);

    // The log comes when the match ends, once, with the count.
    EXPECT_TRUE(std::ranges::none_of(this->LogLines(), [](const std::string& line) { return line.contains("Dropped"); }));
    m_Recorder->EndMatch();
    this->Drain();
    m_Recorder->Submit(MakeFrame(2, 0));
    this->Close();
    const auto lines{ this->LogLines() };
    EXPECT_EQ(std::ranges::count_if(lines, [](const std::string& line) { return line.contains("Dropped 8 pose samples of match 1"); }), 1);
    EXPECT_EQ(std::ranges::count_if(lines, [](const std::string& line) { return line.contains("Dropped"); }), 1);

    // What was accepted is in the file.
    PoseReaderState state{};
    EXPECT_EQ(this->Read(this->Files().front(), state).size(), 3u);
}

TEST_F(PoseRecorderTests, TheEndOfAMatchLeavesTheFileReadableWithoutTheFooter)
{
    for (std::uint32_t tick{ 0 }; tick < 5; ++tick) m_Recorder->Submit(MakeFrame(1, tick * k_SampleEveryTicks));
    m_Recorder->EndMatch();
    for (std::uint32_t tick{ 0 }; tick < 3; ++tick) m_Recorder->Submit(MakeFrame(2, tick * k_SampleEveryTicks));
    this->Drain();

    // The recorder is still open (a crash): the first match is complete on disk, the second one is lost, the file is cut but readable.
    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 1u);
    PoseReaderState state{};
    const auto frames{ this->Read(files[0], state) };
    EXPECT_TRUE(state.IsCut);
    ASSERT_GE(frames.size(), 5u);
    EXPECT_EQ(frames[0].MatchId, 1u);
    EXPECT_EQ(frames[4].MatchId, 1u);

    this->Close();
    PoseReaderState closed{};
    EXPECT_EQ(this->Read(files[0], closed).size(), 8u);
    EXPECT_FALSE(closed.IsCut);
}

TEST_F(PoseRecorderTests, AFileThatPassesTheSizeIsClosedWithItsFooterAndAnotherOneStarts)
{
    // Blocks of a frame and files of a block: every block goes to its own file.
    this->Make(k_NoLimit, 1, PoseWriterOptions{ .BlockBytes = 1 });
    for (std::uint32_t tick{ 0 }; tick < 4; ++tick) m_Recorder->Submit(MakeFrame(1, tick * k_SampleEveryTicks));
    this->Close();

    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 4u);
    std::size_t total{ 0 };
    for (const auto& file : files)
    {
        PoseReaderState state{};
        total += this->Read(file, state).size();
        EXPECT_FALSE(state.IsCut) << file.string();
    }
    EXPECT_EQ(total, 4u);
}

TEST_F(PoseRecorderTests, EachFilmHasAFileOfItsOwnThatIsWholeWhenTheFilmIsOver)
{
    // Files of a block and blocks of a frame: a match is cut in files and a film is not.
    m_Queue = std::make_unique<PoseQueueStore>(k_NoLimit);
    m_Recorder = std::make_unique<PoseRecorderService>(m_Log, m_Telemetry, *m_Queue);
    std::vector<std::filesystem::path> told{};
    m_Recorder->Configure(PoseRecorderOptions{ .Directory = m_Directory, .Pid = k_Pid, .MaxFileBytes = 1, .Writer = PoseWriterOptions{ .BlockBytes = 1 },
        .OnFilmFile = [&](const std::filesystem::path& file) { told.push_back(file); },
        .Now = [this] { return std::chrono::system_clock::time_point{ std::chrono::seconds{ m_Clock++ } }; } });

    const auto send{ [&](std::uint32_t match, std::uint32_t frames, bool isFilm) {
        for (std::uint32_t tick{ 0 }; tick < frames; ++tick) m_Recorder->Submit(MakeFrame(match, tick * k_SampleEveryTicks), isFilm);
    } };
    send(1, 2, false);
    send(2, 4, true);
    m_Recorder->EndMatch();
    this->Drain();

    // The first film is over and the game goes on.
    ASSERT_EQ(told.size(), 1u);
    PoseReaderState first{};
    EXPECT_EQ(this->Read(told[0], first).size(), 4u);
    EXPECT_FALSE(first.IsCut);

    // Another one without the end of the one before, and a match.
    send(3, 3, true);
    send(4, 5, true);
    send(5, 1, false);
    this->Close();

    ASSERT_EQ(told.size(), 3u);
    const std::array<std::size_t, 3> sizes{ 4, 3, 5 };
    for (std::size_t film{ 0 }; film < told.size(); ++film)
    {
        PoseReaderState state{};
        const auto frames{ this->Read(told[film], state) };
        EXPECT_FALSE(state.IsCut);
        EXPECT_EQ(frames.size(), sizes[film]);
        for (const PoseFrame& frame : frames) EXPECT_EQ(frame.MatchId, film + 2);
    }
    EXPECT_EQ(this->Files().size(), 6u);
}

TEST_F(PoseRecorderTests, AMatchDoesNotShareItsFileWithAFilm)
{
    m_Recorder->Submit(MakeFrame(1, 0));
    m_Recorder->Submit(MakeFrame(2, 0), true);
    m_Recorder->Submit(MakeFrame(3, 0));
    m_Recorder->Submit(MakeFrame(4, 0));
    this->Close();

    const auto files{ this->Files() };
    ASSERT_EQ(files.size(), 3u);
    const std::array<std::size_t, 3> sizes{ 1, 1, 2 };
    for (std::size_t file{ 0 }; file < files.size(); ++file)
    {
        PoseReaderState state{};
        EXPECT_EQ(this->Read(files[file], state).size(), sizes[file]);
        EXPECT_FALSE(state.IsCut);
    }
}

TEST_F(PoseRecorderTests, CyclingDeletesTheOldestPoseFilesOfTheFolderNeverTheOpenOneNorOtherFiles)
{
    std::filesystem::create_directories(m_Directory);
    const auto make = [&](std::string_view name, std::size_t bytes)
    {
        std::ofstream{ m_Directory / name, std::ios::binary } << std::string(bytes, 'x');
    };
    make("20200101_000000_1.gpose", 1000);
    make("20200102_000000_1.gpose", 1000);
    make("20200103_000000_1.gpose", 1000);
    make("notes.txt", 5000);

    this->Make(k_NoLimit, 1500);
    m_Recorder->SetKeepBytes(1500);
    m_Recorder->Submit(MakeFrame(1, 0));
    this->Close();

    std::vector<std::string> names{};
    for (const auto& file : this->Files()) names.push_back(file.filename().string());
    EXPECT_EQ(std::ranges::count(names, "20200101_000000_1.gpose"), 0);
    EXPECT_EQ(std::ranges::count(names, "20200102_000000_1.gpose"), 0);
    EXPECT_EQ(std::ranges::count(names, "20200103_000000_1.gpose"), 1);
    EXPECT_EQ(std::ranges::count(names, "notes.txt"), 1);
    EXPECT_EQ(names.size(), 3u);

    // The one just written is there and complete.
    const auto opened{ std::ranges::find_if(names, [](const std::string& name) { return name.starts_with("2023"); }) };
    ASSERT_NE(opened, names.end());
    PoseReaderState state{};
    EXPECT_EQ(this->Read(m_Directory / *opened, state).size(), 1u);
}

TEST_F(PoseRecorderTests, AKeepLimitUnderTheSizeOfAFileCountsAsOneFileSoTheSessionNeverDeletesItsOwn)
{
    std::filesystem::create_directories(m_Directory);
    for (const char* name : { "20200101_000000_1.gpose", "20200102_000000_1.gpose", "20200103_000000_1.gpose" })
    {
        std::ofstream{ m_Directory / name, std::ios::binary } << std::string(1000, 'x');
    }

    // Files of up to a million bytes: a limit of 1 byte is one file of that size, which holds all the old ones.
    this->Make(k_NoLimit, 1'000'000);
    m_Recorder->SetKeepBytes(1);
    m_Recorder->Submit(MakeFrame(1, 0));
    this->Close();

    EXPECT_EQ(this->Files().size(), 4u);
}

TEST_F(PoseRecorderTests, ASessionKeepsItsFilmsAndItsLastTwoFilesOfMatchesOverTheLimit)
{
    std::filesystem::create_directories(m_Directory);
    std::ofstream{ m_Directory / "20200101_000000_1.gpose", std::ios::binary } << std::string(1000, 'x');

    // Every match closes its file, and every file is over the limit.
    this->Make(k_NoLimit, 1, PoseWriterOptions{ .BlockBytes = 1 });
    m_Recorder->SetKeepBytes(1);
    for (const std::uint32_t film : { 1u, 2u, 3u }) m_Recorder->Submit(MakeFrame(film, 0), true);
    for (const std::uint32_t match : { 4u, 5u, 6u, 7u }) m_Recorder->Submit(MakeFrame(match, 0));
    this->Close();

    std::vector<std::uint32_t> matches{};
    for (const auto& file : this->Files())
    {
        PoseReaderState state{};
        for (const PoseFrame& frame : this->Read(file, state)) matches.push_back(frame.MatchId);
    }
    EXPECT_EQ(matches, (std::vector<std::uint32_t>{ 1, 2, 3, 6, 7 }));
}

TEST_F(PoseRecorderTests, WhenEveryNameOfTheSecondIsTakenItLogsOneWarningAndWritesNoFileNorOverwritesOne)
{
    const auto fixed = [] { return std::chrono::system_clock::time_point{ std::chrono::seconds{ 1'700'000'000 } }; };
    m_Recorder->Configure(PoseRecorderOptions{ .Directory = m_Directory, .Pid = k_Pid, .Now = fixed });
    m_Recorder->Submit(MakeFrame(1, 0));
    this->Close();
    ASSERT_EQ(this->Files().size(), 1u);

    // The first name and its copies _2 to _999 exist: the first one holds a frame, the others are empty.
    const std::filesystem::path first{ this->Files().front() };
    const std::uintmax_t firstSize{ std::filesystem::file_size(first) };
    for (int copy{ 2 }; copy <= 999; ++copy)
    {
        std::ofstream{ m_Directory / std::format("{}_{}.gpose", first.stem().string(), copy), std::ios::binary };
    }

    PoseQueueStore queue{ k_NoLimit };
    PoseRecorderService again{ m_Log, m_Telemetry, queue };
    again.Configure(PoseRecorderOptions{ .Directory = m_Directory, .Pid = k_Pid, .Now = fixed });
    for (std::uint32_t tick{ 0 }; tick < 3; ++tick) again.Submit(MakeFrame(1, tick * k_SampleEveryTicks));
    again.Stop();
    while (again.Pump(milliseconds{ 0 })) {}
    again.Finish();

    EXPECT_EQ(this->Files().size(), 999u);
    EXPECT_EQ(std::filesystem::file_size(first), firstSize);
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 1u);
}

TEST_F(PoseRecorderTests, WithoutAKeepLimitNothingIsDeleted)
{
    std::filesystem::create_directories(m_Directory);
    std::ofstream{ m_Directory / "20200101_000000_1.gpose", std::ios::binary } << std::string(10'000, 'x');
    m_Recorder->Submit(MakeFrame(1, 0));
    this->Close();
    EXPECT_EQ(this->Files().size(), 2u);
}

TEST_F(PoseRecorderTests, ARecorderWithoutAFolderCostsNothingAndWritesNoFile)
{
    PoseQueueStore queue{ k_NoLimit };
    PoseRecorderService off{ m_Log, m_Telemetry, queue };
    EXPECT_FALSE(off.IsConfigured());

    for (std::uint32_t tick{ 0 }; tick < 5; ++tick) off.Submit(MakeFrame(1, tick));
    off.EndMatch();
    EXPECT_EQ(queue.GetBytes(), 0u);
    EXPECT_EQ(this->Perf().PoseSamples, 0u);
    off.Finish();
    EXPECT_TRUE(this->Files().empty());
}

TEST_F(PoseRecorderTests, AFolderThatCannotBeWrittenLogsTheErrorAndTheRecorderGoesOn)
{
    // The "folder" is a file: no file can be opened in it.
    std::filesystem::create_directories(m_Directory);
    const std::filesystem::path blocker{ m_Directory / "blocker" };
    std::ofstream{ blocker } << "x";
    m_Recorder->Configure(PoseRecorderOptions{ .Directory = blocker, .Pid = k_Pid });

    for (std::uint32_t tick{ 0 }; tick < 3; ++tick) m_Recorder->Submit(MakeFrame(1, tick));
    this->Close();

    EXPECT_GE(m_Sink.CountOf(LogLevel::Error), 1u);
    EXPECT_EQ(this->Files().size(), 1u);
}