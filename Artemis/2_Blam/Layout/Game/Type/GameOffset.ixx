export module Blam.Layout.Game.Type:Offset;

import std;

export namespace Blam::Layout::Game::Type::Offset
{
    // note: The game engine globals are at *(thread context + k_ThreadContextGameEngineOffset). Their first uint32 (+0x0) is not the phase of the
    // match: it is 12 in play and 13 from each round end to the recreation of the round and for one tick at the death of the local player (CTF, A14).
    // The phase of the match comes from the GameOver event.

    // Score of each player (int16) in the game engine globals, by player table index, one every k_PlayerScoreStride bytes.
    // note: Measured in Slayer (A5). In CTF it stays 0 after a capture (A14): the layout may depend on the game mode.
    constexpr std::uintptr_t k_GameEnginePlayerScores{ 0x3270 };
    constexpr std::uintptr_t k_PlayerScoreStride{ 0x8 };

    // Round of the match in the game engine globals: index (int16, 0..) and state (uint8: 1 in play, 2 ended, 3 between rounds) (A14).
    constexpr std::uintptr_t k_GameEngineRoundIndex{ 0xDA };
    constexpr std::uintptr_t k_GameEngineRoundState{ 0xD8 };
    constexpr std::uint8_t k_RoundStateEnded{ 2 };
    constexpr std::uint8_t k_RoundStateBetween{ 3 };

    // Team mapping in the game engine globals: one byte per side, the team that plays that side (0xFF unused), k_MaxTeams bytes (A14).
    constexpr std::uintptr_t k_GameEngineTeamMapping{ 0x1C };

    // Score of each team (int16) in the game engine globals, by team, one every k_TeamScoreStride bytes (A14).
    constexpr std::uintptr_t k_GameEngineTeamScoreRound{ 0x32F0 };
    constexpr std::uintptr_t k_GameEngineTeamScoreTotal{ 0x32F4 };
    constexpr std::uintptr_t k_TeamScoreStride{ 0x8 };

    // Round clock in the game engine globals: an engine timer (uint32, see TimerTicks). It counts down from the time limit when the
    // round has one and up from zero when it has none, and it freezes when the round ends (A14).
    constexpr std::uintptr_t k_GameEngineRoundTimer{ 0xE4 };

    // Format of an engine timer (uint32): the high byte is the rate (0 stopped, 5 backwards, 0x12 forwards, Megalo may use others) and
    // the low 24 bits the time in 1/1200 s. At the normal rate the value moves k_TimerUnitsPerTick per tick (A14).
    constexpr std::uint32_t k_TimerValueMask{ 0x00FFFFFF };
    constexpr std::uint32_t k_TimerRateShift{ 24 };
    constexpr std::uint32_t k_TimerUnitsPerTick{ 20 };

    // return: The whole ticks a timer holds.
    constexpr auto TimerTicks(std::uint32_t timer) -> std::uint32_t
    {
        return (timer & k_TimerValueMask) / k_TimerUnitsPerTick;
    }

    // return: The ticks a timer holds, rounded up (the ticks left before a countdown reaches zero).
    constexpr auto TimerTicksCeil(std::uint32_t timer) -> std::uint32_t
    {
        return ((timer & k_TimerValueMask) + k_TimerUnitsPerTick - 1) / k_TimerUnitsPerTick;
    }

    // return: Whether the timer runs (its rate is not zero).
    constexpr auto IsTimerRunning(std::uint32_t timer) -> bool
    {
        return (timer >> k_TimerRateShift) != 0;
    }

    // Game variant in the game globals (the block at k_GameModeTypeOffset): present only when the game mode is in
    // [k_VariantModeFirst, k_VariantModeLast] (A14 5.7).
    constexpr std::uintptr_t k_GameGlobalsGameVariant{ 0x14E8 };
    constexpr std::uint8_t k_VariantModeFirst{ 1 };
    constexpr std::uint8_t k_VariantModeLast{ 3 };

    // Name of the game variant and name of the map variant (from the first byte of each), UTF-16 with a 0 at the end. Read in the recordings of ctf_c and
    // ctf_d and in the films of the theater.
    constexpr std::uintptr_t k_VariantName{ 0x8C };
    constexpr std::uintptr_t k_MapVariantName{ 0x80 };
    constexpr std::size_t k_VariantNameLength{ 128 };

    // Fields of the game variant: time limit of a round in minutes (0 none) and limit of rounds, both uint8 (A14 5.7).
    constexpr std::uintptr_t k_VariantRoundTimeLimit{ 0x2BE };
    constexpr std::uintptr_t k_VariantRoundLimit{ 0x2BF };

    // Round and respawn settings of the game variant (DA0262). Seconds are stored, except the lives and the rounds to win.
    // note: Rounds to win uint8, sudden death int16 (-1 indefinite), grace period uint16, lives per round and team lives per round
    // uint8 (0 unlimited), respawn time uint8.
    constexpr std::uintptr_t k_VariantRoundsToWin{ 0x2BD };
    constexpr std::uintptr_t k_VariantSuddenDeath{ 0x2C0 };
    constexpr std::uintptr_t k_VariantGracePeriod{ 0x2C2 };
    constexpr std::uintptr_t k_VariantLivesPerRound{ 0x2C5 };
    constexpr std::uintptr_t k_VariantTeamLivesPerRound{ 0x2C6 };
    constexpr std::uintptr_t k_VariantRespawnTime{ 0x2C7 };

    // Duration in seconds (uint8) of the red, blue and yellow powerups of the game variant, one byte each (DA0262).
    constexpr std::uintptr_t k_VariantPowerupDuration{ 0x3B8 };
    constexpr std::size_t k_PowerupCount{ 3 };

    // Species of the players of the game variant (DA0264): the low 3 bits of a byte, read when a biped spawns (A19 5.1), and the value that makes all of them Elites.
    constexpr std::uintptr_t k_VariantSpecies{ 0x3BC };
    constexpr std::uint8_t k_VariantSpeciesMask{ 0x07 };
    constexpr std::uint8_t k_VariantSpeciesElites{ 2 };

    // Engine type of the game variant (uint32 at its start) and the one measured: Megalo. Other types have no score getter (A14 5.8).
    constexpr std::uintptr_t k_VariantEngineType{ 0x0 };
    constexpr std::uint32_t k_VariantEngineTypeMegalo{ 2 };

    // Score to win of a Megalo variant, uint16 (0 none): the getter of its virtual +0x48 reads 'movzx [this+0xF83C]' with this = variant + 0x4 (A14 5.8).
    constexpr std::uintptr_t k_VariantScoreToWin{ 0xF840 };

    // Trait sets of a Megalo variant (DA0264): the number of sets of the script (uint32, at the Megalo object + 0x5DC4 with the object at
    // variant + 0x4) and the first set. Each set is a block of player traits (0x2C bytes) every k_VariantMegaloTraitSetStride bytes.
    constexpr std::uintptr_t k_VariantMegaloTraitSetCount{ 0x5DC8 };
    constexpr std::uintptr_t k_VariantMegaloTraitSets{ 0x5DD0 };
    constexpr std::uintptr_t k_VariantMegaloTraitSetStride{ 0x30 };

    // Fields of an element of the megalo objects region (DA0250). The state and the timer are raw engine values.
    // note: The timer has 5 + the allies in the zone in its high byte while it runs (0 paused) and the time in 1/1200 s in the low 24 bits (A14).
    constexpr std::uintptr_t k_MegaloObjectHandle{ 0x38 };
    constexpr std::uintptr_t k_MegaloObjectState{ 0x50 };
    constexpr std::uintptr_t k_MegaloObjectResetTimer{ 0x70 };

    // Event ring in the event globals (*(thread context + k_ThreadContextEventGlobalsOffset)) (DA0104).
    // note: The entry of a sequence is at k_EventRing + (sequence % k_EventRingSlots) * k_EventEntrySize.
    constexpr std::uintptr_t k_EventRing{ 0xDB28 };
    constexpr std::uint32_t k_EventRingSlots{ 0x100 };
    constexpr std::uintptr_t k_EventEntrySize{ 0x30 };

    // Fields of an entry of the event ring.
    constexpr std::uintptr_t k_EntryKey{ 0x00 };
    constexpr std::uintptr_t k_EntryData{ 0x08 };
    // note: The engine stores only the low byte of the sequence here (sequence % k_EventRingSlots, DA0268).
    constexpr std::uintptr_t k_EntrySequence{ 0x24 };
    constexpr std::uintptr_t k_EntryGameTick{ 0x28 };

    // Bytes of the event data of an entry.
    constexpr std::size_t k_EventDataSize{ 0x1C };

    // Fields of the event data. Players and objects are full handles.
    constexpr std::uintptr_t k_DataCausePlayer{ 0x00 };
    constexpr std::uintptr_t k_DataCauseObject{ 0x04 };
    constexpr std::uintptr_t k_DataEffectPlayer{ 0x08 };
    constexpr std::uintptr_t k_DataEffectObject{ 0x0C };
    constexpr std::uintptr_t k_DataDamageReportingType{ 0x12 };
    constexpr std::uintptr_t k_DataModifier{ 0x13 };
    constexpr std::uintptr_t k_DataExtra{ 0x14 };

    // Values of the modifier of a kill.
    constexpr std::uint8_t k_ModifierHeadshot{ 0x01 };
    constexpr std::uint8_t k_ModifierStuck{ 0x04 };
}