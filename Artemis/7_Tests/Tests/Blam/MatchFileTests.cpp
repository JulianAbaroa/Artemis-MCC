#include <gtest/gtest.h>
#include <cstdlib>

import Common.Math.Type;
import Blam.Layout.MatchFile.Type;
import Blam.Layout.MatchFile.System;
import std;

// The .gmatch format of Blam.Layout (BOT1): written and read back in memory, cut, corrupt and with blocks a reader does not know. The file
// Tools/Tests/gmatch/sample.gmatch is read by the Python reader too (Tools/Tests/test_gmatch.py), with the same values expected.

namespace
{
    namespace Codec = Blam::Layout::MatchFile::System;

    using Common::Math::Type::Vec3;

    using Blam::Layout::MatchFile::Type::MatchDamageRow;
    using Blam::Layout::MatchFile::Type::MatchEnd;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchFlagRow;
    using Blam::Layout::MatchFile::Type::MatchGap;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchPlayer;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchReading;
    using Blam::Layout::MatchFile::Type::MatchSample;
    using Blam::Layout::MatchFile::Type::MatchSampleIndex;
    using Blam::Layout::MatchFile::Type::MatchTeam;
    using Blam::Layout::MatchFile::Type::MatchWriterOptions;
    using Blam::Layout::MatchFile::Type::MatchWriterState;

    using Blam::Layout::MatchFile::Type::k_MatchMaxGaps;
    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using Blam::Layout::MatchFile::Type::k_NoValue;

    // Bytes of the file header and of the header of a block.
    constexpr std::size_t k_FileHeaderBytes{ 8 };
    constexpr std::size_t k_BlockHeaderBytes{ 16 };

    // Everything a file is written from.
    struct Match
    {
        MatchMeta Meta{};
        std::vector<MatchSample> Samples{};
        std::vector<MatchEventRow> Events{};
        std::vector<MatchDamageRow> Damage{};
        MatchEnd End{};
    };

    // return: The match of the shared file: five samples, the second player joins in the third, and a flag that is taken.
    auto MakeMatch() -> Match
    {
        Match match{};
        match.Meta = MatchMeta{ .Source = "test", .Map = "forge_halo", .MapVariant = "Desert Bus: \"Displace\"", .GameType = "CTF",
            .Missing = { "film" }, .Teams = { MatchTeam{ .Id = 0, .Name = "Red" }, MatchTeam{ .Id = 1, .Name = "Blue" } },
            .Players = { MatchPlayer{ .Slot = 0, .Handle = 0xEC70'0000, .Gamertag = "Uno", .Xuid = "2533274800000001", .FirstTick = 3, .LastTick = 27 },
                MatchPlayer{ .Slot = 1, .Handle = 0xEC71'0001, .Gamertag = "D\xC3\xB3s", .Xuid = "18446744073709551615", .FirstTick = 15, .LastTick = 27 } } };

        for (std::uint32_t index{ 0 }; index < 5; ++index)
        {
            const float step{ static_cast<float>(index) };
            MatchSample sample{ .Row = { .Tick = 3 + (6 * index), .Phase = 2, .Round = 1, .Score = { -1, 3 },
                .RoundTicksRemaining = 7200 - static_cast<std::int32_t>(6 * index) } };
            sample.Players.push_back(MatchPlayerRow{ .Slot = 0, .Team = 0, .Bits = 3, .Connection = 1, .Shield = 1000, .Health = 850, .Position = { 1.5f + step, -2.0f, 3.25f },
                .Aim = { 32767, 0, -32767 }, .Biped = 0xE5D0'0010 });
            if (index >= 2)
            {
                sample.Players.push_back(MatchPlayerRow{ .Slot = 1, .Team = 1, .Bits = 7,
                    .Connection = static_cast<std::uint8_t>(index == 4 ? 2 : 113), .Shield = 3000, .Health = 1000, .Seat = 2,
                    .Position = { 10.0f, 20.0f, 30.0f + step }, .Biped = 0xE5D1'0011, .Vehicle = 0xE600'0020 });
            }
            sample.Flags.push_back(MatchFlagRow{ .BaseTeam = 1, .State = static_cast<std::uint8_t>(index >= 3 ? 1 : 0),
                .CarrierSlot = index >= 3 ? std::uint8_t{ 0 } : k_NoSlot, .Position = { 5.0f + step, 6.0f, 7.0f }, .Stand = { 5.0f, 6.0f, 7.5f } });
            match.Samples.push_back(std::move(sample));
        }

        match.Events.push_back(MatchEventRow{ .Tick = 16, .Key = 0x78'0000, .Kind = 0, .CauseSlot = 0, .EffectSlot = 1, .EffectObject = 0xE5D1'0011 });
        match.Events.push_back(MatchEventRow{ .Tick = 20, .Key = 0, .Kind = 16, .CauseSlot = 0 });
        match.Damage.push_back(MatchDamageRow{ .Tick = 14, .Biped = 0xE5D1'0011, .AttackerSlot = 0, .HealthFraction = 0.25f, .ShieldFraction = 1.0f,
            .MaxHealth = 45.0f, .MaxShield = 70.0f });
        match.End = MatchEnd{ .IsComplete = true, .Reason = "film_end", .FirstTick = 0, .LastTick = 27, .Samples = 5, .Events = 2, .Damage = 1,
            .DroppedTicks = 3, .Drops = { MatchGap{ .Tick = 9, .Count = 1 }, MatchGap{ .Tick = 24, .Count = 2 } } };
        return match;
    }

    // return: Whether the rows are the same, bit by bit. The rows have no padding the format does not name.
    template <typename T>
    auto IsSame(std::span<const T> got, const std::vector<T>& wanted) -> bool
    {
        static_assert(std::is_trivially_copyable_v<T>);
        return got.size() == wanted.size() && std::memcmp(got.data(), wanted.data(), got.size_bytes()) == 0;
    }

    // return: The bytes of the file. Without its END block, as after a crash, when it is not closed.
    auto WriteAll(const Match& match, const MatchWriterOptions& options = {}, bool isClosed = true) -> std::string
    {
        std::ostringstream stream{};
        MatchWriterState state{};
        std::uint64_t bytes{ Codec::WriteFileHeader(stream, state, options) };
        bytes += Codec::WriteMeta(stream, state, match.Meta);
        for (const MatchEventRow& event : match.Events) Codec::AddEvent(state, event);
        for (const MatchDamageRow& damage : match.Damage) Codec::AddDamage(state, damage);
        for (const MatchSample& sample : match.Samples) bytes += Codec::WriteSample(stream, state, sample);
        bytes += isClosed ? Codec::WriteEnd(stream, state, match.End) : Codec::Flush(stream, state);

        EXPECT_EQ(bytes, stream.str().size());
        return stream.str();
    }

    auto ReadAll(const std::string& bytes) -> MatchReading
    {
        std::istringstream stream{ bytes };
        return Codec::ReadMatch(stream);
    }

    auto ExpectSamples(const MatchReading& reading, const Match& match, std::size_t count) -> void
    {
        ASSERT_EQ(reading.Recording.Samples.size(), count);
        for (std::size_t index{ 0 }; index < count; ++index)
        {
            const MatchSampleIndex& got{ reading.Recording.Samples[index] };
            const MatchSample& wanted{ match.Samples[index] };
            EXPECT_EQ(got.Row.Tick, wanted.Row.Tick);
            EXPECT_EQ(got.Row.Phase, wanted.Row.Phase);
            EXPECT_EQ(got.Row.Round, wanted.Row.Round);
            EXPECT_EQ(got.Row.Score, wanted.Row.Score);
            EXPECT_EQ(got.Row.RoundTicksRemaining, wanted.Row.RoundTicksRemaining);
            EXPECT_TRUE(IsSame(reading.Recording.PlayersOf(got), wanted.Players)) << "sample " << index;
            EXPECT_TRUE(IsSame(reading.Recording.FlagsOf(got), wanted.Flags)) << "sample " << index;
        }
    }

    auto ExpectWhole(const MatchReading& reading, const Match& match) -> void
    {
        EXPECT_EQ(reading.Problem, "");
        EXPECT_EQ(reading.CutReason, "");
        ASSERT_TRUE(reading.Recording.Meta.has_value());
        EXPECT_EQ(*reading.Recording.Meta, match.Meta);
        ExpectSamples(reading, match, match.Samples.size());
        EXPECT_TRUE(IsSame(std::span<const MatchEventRow>{ reading.Recording.Events }, match.Events));
        EXPECT_TRUE(IsSame(std::span<const MatchDamageRow>{ reading.Recording.Damage }, match.Damage));
        ASSERT_TRUE(reading.Recording.End.has_value());
        EXPECT_EQ(*reading.Recording.End, match.End);
    }

    // return: Where each block starts, and the end of the file.
    auto BlockOffsets(const std::string& bytes) -> std::vector<std::size_t>
    {
        std::vector<std::size_t> offsets{ k_FileHeaderBytes };
        while (offsets.back() + k_BlockHeaderBytes <= bytes.size())
        {
            std::uint32_t compressed{};
            std::memcpy(&compressed, bytes.data() + offsets.back() + 12, sizeof(compressed));
            offsets.push_back(offsets.back() + k_BlockHeaderBytes + compressed);
        }
        return offsets;
    }

    // This file is Artemis/7_Tests/Tests/Blam/MatchFileTests.cpp.
    auto SharedFile() -> std::filesystem::path
    {
        const std::filesystem::path source{ std::source_location::current().file_name() };
        return source.parent_path().parent_path().parent_path().parent_path().parent_path() / "Tools" / "Tests" / "gmatch" / "sample.gmatch";
    }
}

TEST(MatchFileTests, AFileReadsBackAsItWasWritten)
{
    const Match match{ MakeMatch() };
    ExpectWhole(ReadAll(WriteAll(match)), match);
}

TEST(MatchFileTests, TheBlocksCloseEveryFewSamplesAndReadTheSame)
{
    const Match match{ MakeMatch() };
    const std::string bytes{ WriteAll(match, MatchWriterOptions{ .BlockSamples = 2 }) };

    // META, then events, damage and samples, two more of samples, and END.
    EXPECT_EQ(BlockOffsets(bytes).size() - 1, 7u);
    ExpectWhole(ReadAll(bytes), match);
}

TEST(MatchFileTests, TheSharedFileIsTheOneThePythonReaderReads)
{
    std::ifstream file{ SharedFile(), std::ios::binary };
    ASSERT_TRUE(file.good()) << SharedFile().string();
    ExpectWhole(Codec::ReadMatch(file), MakeMatch());
}

// Writes the shared file again, by hand after changing MakeMatch or the format.
TEST(DISABLED_MatchFileShared, Write)
{
    std::ofstream file{ SharedFile(), std::ios::binary | std::ios::trunc };
    const std::string bytes{ WriteAll(MakeMatch(), MatchWriterOptions{ .BlockSamples = 2 }) };
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    EXPECT_TRUE(file.good());
}

// Reads the file of ARTEMIS_GMATCH and prints what it holds, by hand to compare it with the Python reader over a real match.
TEST(DISABLED_MatchFileShared, Show)
{
    char* value{ nullptr };
    std::size_t length{};
    if (_dupenv_s(&value, &length, "ARTEMIS_GMATCH") != 0 || value == nullptr) GTEST_SKIP() << "ARTEMIS_GMATCH is not set.";
    std::ifstream file{ std::filesystem::path{ value }, std::ios::binary };
    std::free(value);

    const auto start{ std::chrono::steady_clock::now() };
    const MatchReading reading{ Codec::ReadMatch(file) };
    const double milliseconds{ std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() };
    EXPECT_EQ(reading.Problem, "");

    double sum{ 0.0 };
    for (const MatchPlayerRow& player : reading.Recording.Players) sum += player.Position.X;
    std::cout << std::format("samples {} players {} flags {} events {} damage {} slots {} sum x {:.3f} complete {} cut '{}' in {:.0f} ms\n",
        reading.Recording.Samples.size(), reading.Recording.Players.size(), reading.Recording.Flags.size(), reading.Recording.Events.size(),
        reading.Recording.Damage.size(), reading.Recording.Meta ? reading.Recording.Meta->Players.size() : 0, sum,
        reading.Recording.End && reading.Recording.End->IsComplete, reading.CutReason, milliseconds);
}

TEST(MatchFileTests, AFileWithoutEndKeepsEverythingItHas)
{
    const Match match{ MakeMatch() };
    const MatchReading reading{ ReadAll(WriteAll(match, {}, false)) };

    EXPECT_EQ(reading.Problem, "");
    EXPECT_EQ(reading.CutReason, "");
    EXPECT_FALSE(reading.Recording.End.has_value());
    ExpectSamples(reading, match, match.Samples.size());
    EXPECT_TRUE(IsSame(std::span<const MatchEventRow>{ reading.Recording.Events }, match.Events));
}

TEST(MatchFileTests, AFileCutAtAnyByteKeepsItsCompleteBlocks)
{
    const Match match{ MakeMatch() };
    const std::string bytes{ WriteAll(match, MatchWriterOptions{ .BlockSamples = 2 }) };
    const std::vector<std::size_t> offsets{ BlockOffsets(bytes) };

    // The samples there are after each complete block: META, events, damage, samples, samples, samples, END.
    constexpr std::array<std::size_t, 8> k_SamplesAfter{ 0, 0, 0, 0, 2, 4, 5, 5 };
    ASSERT_EQ(offsets.size(), k_SamplesAfter.size());

    for (std::size_t size{ k_FileHeaderBytes }; size < bytes.size(); ++size)
    {
        const MatchReading reading{ ReadAll(bytes.substr(0, size)) };
        const std::size_t complete{ static_cast<std::size_t>(std::ranges::upper_bound(offsets, size) - offsets.begin()) - 1 };

        ASSERT_EQ(reading.Problem, "") << size;
        ASSERT_EQ(reading.CutReason.empty(), offsets[complete] == size) << size;
        ASSERT_EQ(reading.Recording.Meta.has_value(), complete >= 1) << size;
        ASSERT_EQ(reading.Recording.Events.size(), complete >= 2 ? 2u : 0u) << size;
        ASSERT_FALSE(reading.Recording.End.has_value()) << size;
        ExpectSamples(reading, match, k_SamplesAfter[complete]);
    }
}

TEST(MatchFileTests, TheKindsItDoesNotKnowAreSkipped)
{
    const Match match{ MakeMatch() };
    const std::string bytes{ WriteAll(match) };

    // Content that is not even zstd: a reader does not look inside a kind it does not know.
    std::string unknown{ "GMAT" };
    for (const std::uint32_t number : { 6u, 1000u, 5u }) unknown.append(reinterpret_cast<const char*>(&number), sizeof(number));
    unknown += "abcde";

    std::string mixed{ bytes };
    mixed.insert(BlockOffsets(bytes)[1], unknown);
    ExpectWhole(ReadAll(mixed), match);
}

TEST(MatchFileTests, TheLastMetaCounts)
{
    Match match{ MakeMatch() };
    std::ostringstream stream{};
    MatchWriterState state{};
    Codec::WriteFileHeader(stream, state);
    Codec::WriteMeta(stream, state, match.Meta);
    match.Meta.Players.push_back(MatchPlayer{ .Slot = 2, .Handle = 0xEC72'0002, .Gamertag = "Tres" });
    Codec::WriteMeta(stream, state, match.Meta);

    const MatchReading reading{ ReadAll(stream.str()) };
    ASSERT_TRUE(reading.Recording.Meta.has_value());
    EXPECT_EQ(*reading.Recording.Meta, match.Meta);
}

TEST(MatchFileTests, ACorruptBlockStopsTheReadingAndKeepsWhatCameBefore)
{
    const Match match{ MakeMatch() };
    const std::string bytes{ WriteAll(match, MatchWriterOptions{ .BlockSamples = 2 }) };
    const std::vector<std::size_t> offsets{ BlockOffsets(bytes) };

    // The marker, the magic of zstd and an absurd size of the second block of samples.
    for (const std::size_t byte : { std::size_t{ 0 }, k_BlockHeaderBytes, std::size_t{ 11 } })
    {
        std::string corrupt{ bytes };
        corrupt[offsets[4] + byte] = '\x7F';
        const MatchReading reading{ ReadAll(corrupt) };
        EXPECT_EQ(reading.Problem, "");
        EXPECT_NE(reading.CutReason, "") << byte;
        ExpectSamples(reading, match, 2);
    }
}

TEST(MatchFileTests, WhatIsNotAMatchFileHasAProblem)
{
    EXPECT_NE(ReadAll("").Problem, "");
    EXPECT_NE(ReadAll("GMT").Problem, "");
    EXPECT_NE(ReadAll("GPOS\x01\0\0\0").Problem, "");

    std::string other{ WriteAll(MakeMatch()) };
    other[4] = 2;
    EXPECT_NE(ReadAll(other).Problem, "");
}

TEST(MatchFileTests, AClosedStateWritesNothing)
{
    const Match match{ MakeMatch() };
    std::ostringstream stream{};
    MatchWriterState state{};
    EXPECT_EQ(Codec::WriteSample(stream, state, match.Samples[0]), 0u);
    EXPECT_EQ(Codec::WriteEnd(stream, state, match.End), 0u);
    EXPECT_EQ(stream.str().size(), 0u);
}

TEST(MatchFileTests, TheEndCountsWhatWasWrittenAndListsALimitedNumberOfGaps)
{
    Match match{ MakeMatch() };
    match.End.Samples = 99;
    match.End.Drops.assign(k_MatchMaxGaps + 10, MatchGap{ .Tick = 1, .Count = 1 });

    const MatchReading reading{ ReadAll(WriteAll(match)) };
    ASSERT_TRUE(reading.Recording.End.has_value());
    EXPECT_EQ(reading.Recording.End->Samples, 5u);
    EXPECT_EQ(reading.Recording.End->Drops.size(), k_MatchMaxGaps);
}

TEST(MatchFileTests, TheRowsWithoutDataSayIt)
{
    const MatchPlayerRow player{};
    EXPECT_EQ(player.Slot, k_NoSlot);
    EXPECT_EQ(player.Health, k_NoValue);
    EXPECT_EQ(player.Seat, k_NoValue);
    EXPECT_EQ(player.Vehicle, 0xFFFF'FFFFu);
}