export module Blam.Layout.MatchFile.Type:Row;

import Common.Engine.Type;
import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Common::Engine::Type::k_NoHandle;
}

// The rows of a .gmatch file, as they are on disk (little endian, no padding the format does not name).
export namespace Blam::Layout::MatchFile::Type
{
    // First bytes of a .gmatch file, followed by the version (u32).
    inline constexpr std::array<char, 4> k_MatchFileMagic{ 'G', 'M', 'T', 'H' };

    // Marker of each block.
    inline constexpr std::array<char, 4> k_MatchBlockMarker{ 'G', 'M', 'A', 'T' };

    // Version of the format. A reader skips the kinds of block it does not know, so a new kind does not raise it.
    inline constexpr std::uint32_t k_MatchFileVersion{ 1 };

    // Name of the format in the META block.
    inline constexpr std::string_view k_MatchSchema{ "gmatch/1" };

    // Game ticks between two samples (10 Hz).
    inline constexpr std::uint32_t k_MatchSampleEveryTicks{ 6 };

    // The folder of the matches inside the Artemis folder of LOCALAPPDATA, and the extension of the file of one.
    inline constexpr std::string_view k_MatchesFolderName{ "Matches" };
    inline constexpr std::string_view k_MatchExtension{ ".gmatch" };

    // Slot that is nobody, and a u16 without data.
    inline constexpr std::uint8_t k_NoSlot{ 255 };
    inline constexpr std::uint16_t k_NoValue{ 65535 };

    // Steps of the shield and the health per unit: 1000 is full, an overshield goes over it.
    inline constexpr float k_MatchVitalityScale{ 1000.0f };

    // Steps of a component of the aim, a unit vector.
    inline constexpr float k_MatchAimScale{ 32767.0f };

    // Largest block (raw or compressed) a reader accepts, so a corrupt size cannot ask for gigabytes.
    inline constexpr std::uint32_t k_MatchMaxBlockBytes{ 64u << 20 };

    enum class MatchBlockKind : std::uint32_t
    {
        // JSON. It can come more than once: the last one counts.
        Meta = 1,
        Samples = 2,
        Events = 3,
        Damage = 4,
        // JSON. The last block of a file that was closed.
        End = 5
    };

    // Start of a block, followed by CompressedBytes of zstd.
    struct MatchBlockHeader
    {
        std::array<char, 4> Marker{};
        MatchBlockKind Kind{};
        std::uint32_t RawBytes{};
        std::uint32_t CompressedBytes{};
    };

    static_assert(sizeof(MatchBlockHeader) == 16);

    // Bits of MatchPlayerRow::Bits.
    namespace MatchPlayerBit
    {
        inline constexpr std::uint8_t k_HasBody{ 1 };
        inline constexpr std::uint8_t k_IsAlive{ 2 };
        inline constexpr std::uint8_t k_IsCrouching{ 4 };
        // Both of a player that is in the map.
        inline constexpr std::uint8_t k_Living{ k_HasBody | k_IsAlive };
    }

    // Start of a sample, followed by PlayerCount MatchPlayerRow and FlagCount MatchFlagRow.
    struct MatchSampleRow
    {
        std::uint32_t Tick{};
        std::uint8_t PlayerCount{};
        std::uint8_t FlagCount{};
        std::uint8_t Phase{};
        std::uint8_t Round{};
        // Score of the round of teams 0 and 1.
        std::array<std::int16_t, 2> Score{};
        // -1 when the round has no time limit.
        std::int32_t RoundTicksRemaining{ -1 };
    };

    static_assert(sizeof(MatchSampleRow) == 16);

    struct MatchPlayerRow
    {
        std::uint8_t Slot{ k_NoSlot };
        std::uint8_t Team{};
        std::uint8_t Bits{};
        // Connection state as the engine has it. Bits: 1 connected, 2 gone (the engine keeps the row until another player takes it), 8 not in play yet.
        // note: Look at the bit, not at the value: who leaves before the first spawn is 10. Values with other bits come for a moment (0, 17 and 113 seen)
        // and are kept as they are.
        std::uint8_t Connection{};
        // In steps of 1 / k_MatchVitalityScale.
        std::uint16_t Shield{ k_NoValue };
        std::uint16_t Health{ k_NoValue };
        std::uint16_t RespawnTicks{};
        // Index of the seat in the tag of the vehicle, k_NoValue on foot.
        std::uint16_t Seat{ k_NoValue };
        // World position of the biped, alive or a corpse: its feet on foot, and its place in the seat when it hangs from a vehicle.
        // note: 0, 0, 0 is no place: there is no biped (Biped is k_NoHandle, or its object is gone), or what it hangs from is gone.
        Vec3 Position{};
        // In steps of 1 / k_MatchAimScale.
        std::array<std::int16_t, 3> Aim{};
        std::uint16_t Pad1{};
        std::uint32_t Biped{ k_NoHandle };
        std::uint32_t Vehicle{ k_NoHandle };
    };

    static_assert(sizeof(MatchPlayerRow) == 40);

    struct MatchFlagRow
    {
        // Team of the placement of the flag, what identifies it.
        std::uint8_t BaseTeam{};
        // Common FlagState.
        std::uint8_t State{};
        std::uint8_t AlliesInZone{};
        std::uint8_t IsResetRunning{};
        std::uint8_t CarrierSlot{ k_NoSlot };
        std::array<std::uint8_t, 3> Pad{};
        // Where the flag object is, also while it is carried or dropped.
        Vec3 Position{};
        // Where its stand is.
        Vec3 Stand{};
        std::int32_t ResetTicks{};
    };

    static_assert(sizeof(MatchFlagRow) == 36);

    struct MatchEventRow
    {
        std::uint32_t Tick{};
        // Key of the engine (Semantic.xml eventkeys).
        std::uint32_t Key{};
        // Common Event.
        std::uint8_t Kind{};
        std::uint8_t CauseSlot{ k_NoSlot };
        std::uint8_t EffectSlot{ k_NoSlot };
        std::uint8_t Pad{};
        std::uint32_t EffectObject{ k_NoHandle };
        // Zero: the events of the Tick have neither yet.
        Vec3 Position{};
        float Amount{};
    };

    static_assert(sizeof(MatchEventRow) == 32);

    // One of the attacker slots of a biped, written when it changes.
    // note: The fractions add up every hit of that attacker until its slot empties, when the shield of the biped starts to recharge or another attacker takes
    // it. Then a row with that AttackerSlot and both fractions at 0 says that its damage does not count anymore. A biped that goes away writes none.
    struct MatchDamageRow
    {
        // Tick in which the change is seen.
        std::uint32_t Tick{};
        // The biped that was hurt.
        std::uint32_t Biped{ k_NoHandle };
        std::uint8_t AttackerSlot{ k_NoSlot };
        std::array<std::uint8_t, 3> Pad{};
        float HealthFraction{};
        float ShieldFraction{};
        float MaxHealth{};
        float MaxShield{};
    };

    static_assert(sizeof(MatchDamageRow) == 28);
}