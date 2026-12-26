export module Blam.Layout.MatchFile.Type:Data;

import :Row;

import Common.Engine.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
}

export namespace Blam::Layout::MatchFile::Type
{
    // Level of zstd a writer uses when the caller does not choose.
    inline constexpr int k_MatchDefaultLevel{ 6 };

    // Samples after which a writer closes its blocks when the caller does not choose: one minute of the match, what a crash can lose.
    inline constexpr std::uint32_t k_MatchDefaultBlockSamples{ 600 };

    // Most gaps the END block lists. The total counts all of them.
    inline constexpr std::size_t k_MatchMaxGaps{ 4096 };

    struct MatchTeam
    {
        std::uint8_t Id{};
        std::string Name{};

        auto operator==(const MatchTeam&) const -> bool = default;
    };

    // An entry of the player table. A person that comes back has another slot and the same Xuid.
    struct MatchPlayer
    {
        std::uint8_t Slot{ k_NoSlot };
        std::uint32_t Handle{ k_NoHandle };
        std::string Gamertag{};
        // Decimal.
        std::string Xuid{};
        std::uint32_t FirstTick{};
        std::uint32_t LastTick{};

        auto operator==(const MatchPlayer&) const -> bool = default;
    };

    // The META block.
    struct MatchMeta
    {
        std::uint32_t TickRate{ 60 };
        std::uint32_t SampleEvery{ k_MatchSampleEveryTicks };
        // What wrote the file.
        std::string Source{};
        // Empty when the recorder does not know it (then "film" is in Missing).
        std::string Film{};
        // File of the map, without extension.
        std::string Map{};
        std::string MapVariant{};
        std::string GameType{};
        // Fields the file does not have: their rows hold the value without data.
        std::vector<std::string> Missing{};
        std::vector<MatchTeam> Teams{};
        std::vector<MatchPlayer> Players{};

        auto operator==(const MatchMeta&) const -> bool = default;
    };

    // Ticks in a row that are not in the recording.
    struct MatchGap
    {
        // First tick recorded after the gap.
        std::uint32_t Tick{};
        std::uint32_t Count{};

        auto operator==(const MatchGap&) const -> bool = default;
    };

    // The END block.
    struct MatchEnd
    {
        // Recorded from the first tick of the match to its end, without jumps. Lost ticks do not change it.
        bool IsComplete{ false };
        // Why the recording ended (film_end, game_over, unload, off, shutdown).
        std::string Reason{};
        std::uint32_t FirstTick{};
        std::uint32_t LastTick{};
        std::uint64_t Samples{};
        std::uint64_t Events{};
        std::uint64_t Damage{};
        // Ticks Artemis lost, and where.
        std::uint64_t DroppedTicks{};
        std::vector<MatchGap> Drops{};
        // Ticks the match itself skipped (a jump of the theater), and where.
        std::uint64_t JumpedTicks{};
        std::vector<MatchGap> Jumps{};

        auto operator==(const MatchEnd&) const -> bool = default;
    };

    // One sample to write.
    // note: The writer fills PlayerCount and FlagCount of the row.
    struct MatchSample
    {
        MatchSampleRow Row{};
        std::vector<MatchPlayerRow> Players{};
        std::vector<MatchFlagRow> Flags{};
    };

    struct MatchWriterOptions
    {
        int Level{ k_MatchDefaultLevel };
        std::uint32_t BlockSamples{ k_MatchDefaultBlockSamples };
    };

    // What the writer keeps between rows. The caller owns it, one per file.
    struct MatchWriterState
    {
        MatchWriterOptions Options{};
        // Set once the file header was written and until the END block.
        bool IsOpen{ false };

        // The blocks being built.
        std::vector<std::uint8_t> Samples{};
        std::uint32_t PendingSamples{};
        std::vector<MatchEventRow> Events{};
        std::vector<MatchDamageRow> Damage{};

        // Rows given to the writer so far.
        std::uint64_t SampleCount{};
        std::uint64_t EventCount{};
        std::uint64_t DamageCount{};
    };

    // A sample read back: its row and where its players and flags are in the MatchRecording.
    struct MatchSampleIndex
    {
        MatchSampleRow Row{};
        std::uint32_t FirstPlayer{};
        std::uint32_t FirstFlag{};
    };

    // A whole match in memory.
    struct MatchRecording
    {
        // Empty when the file was cut before its first META block.
        std::optional<MatchMeta> Meta{};
        std::vector<MatchSampleIndex> Samples{};
        // The rows of all the samples, one sample after the other.
        std::vector<MatchPlayerRow> Players{};
        std::vector<MatchFlagRow> Flags{};
        std::vector<MatchEventRow> Events{};
        std::vector<MatchDamageRow> Damage{};
        // Empty when the recording was not closed.
        std::optional<MatchEnd> End{};

        // return: The players of a sample of this recording.
        auto PlayersOf(const MatchSampleIndex& sample) const -> std::span<const MatchPlayerRow>
        {
            return std::span{ Players }.subspan(sample.FirstPlayer, sample.Row.PlayerCount);
        }

        // return: The flags of a sample of this recording.
        auto FlagsOf(const MatchSampleIndex& sample) const -> std::span<const MatchFlagRow>
        {
            return std::span{ Flags }.subspan(sample.FirstFlag, sample.Row.FlagCount);
        }
    };

    // What reading a file gave.
    struct MatchReading
    {
        // Why the file cannot be read, empty when it was. The recording is then empty.
        std::string Problem{};
        // Why the reading stopped before the end of the file, empty when it did not: a cut or corrupt block. What came before it is in the recording.
        std::string CutReason{};
        MatchRecording Recording{};
    };
}