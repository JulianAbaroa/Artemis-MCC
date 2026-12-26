export module Bridge.Codec.Match.Type;

import Blam.Layout.MatchFile.Type;
import Blam.Runtime.Object.Type;
import std;

namespace
{
    using Blam::Layout::MatchFile::Type::MatchDamageRow;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchGap;
    using Blam::Layout::MatchFile::Type::MatchPlayer;
    using Blam::Layout::MatchFile::Type::MatchSample;
    using Blam::Runtime::Object::Type::Biped::Damage;
}

export namespace Bridge::Codec::Match::Type
{
    // Last tick a recording may start at and still have the start of the match (one second).
    inline constexpr std::uint32_t k_MatchStartTicks{ 60 };

    // What the rows of a tick need from the ticks before. One per recording.
    struct MatchMemory
    {
        // First and last tick recorded, none before the first one.
        std::optional<std::uint32_t> FirstTick{};
        std::uint32_t LastTick{};
        // The match went back (a rewind of the theater) and did not pass LastTick again yet.
        bool IsRewound{ false };
        // Ticks Artemis lost since the last one recorded.
        std::uint64_t PendingDropped{};

        // Every player seen, in the order of their slots, and the slot of each handle.
        std::vector<MatchPlayer> Players{};
        std::unordered_map<std::uint32_t, std::uint8_t> Slots{};
        // Teams with players, by id.
        std::set<std::uint8_t> Teams{};

        // Sequence of the last event of the log handled.
        std::uint32_t EventSequence{};
        // The attacker slots of each biped as last seen.
        std::unordered_map<std::uint32_t, std::vector<Damage>> Damages{};

        // The match reached its GameOver.
        bool IsGameOver{ false };

        // Ticks lost by Artemis and ticks the match itself skipped, with where.
        std::uint64_t DroppedTicks{};
        std::vector<MatchGap> Drops{};
        std::uint64_t JumpedTicks{};
        std::vector<MatchGap> Jumps{};
    };

    // What one tick adds to a recording.
    struct MatchRows
    {
        // Only in the ticks that are sampled.
        std::optional<MatchSample> Sample{};
        std::vector<MatchEventRow> Events{};
        std::vector<MatchDamageRow> Damage{};
        // A player, a team or a name is new since the last tick.
        bool IsRosterChanged{ false };
        // The tick is after the last one recorded. When it is not, there are no rows.
        bool IsNew{ false };
    };
}