module Blam.Runtime.Game.System;

import Common.Engine.Type;
import Common.Text.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Game.Type;
import Blam.Layout.Snapshot.Type;

namespace
{
    using Blam::Runtime::Game::Type::Alive::AliveEvent;

    // Ticks in a minute of a round time limit (60 s of 60 ticks).
    constexpr std::uint32_t k_TicksPerMinute{ 3600 };

    using Blam::Layout::Snapshot::Type::RegionId;
    using Blam::Layout::Snapshot::Type::Snapshot;

    using Blam::Runtime::Game::Type::Alive::AliveMegaloObject;
    using Blam::Runtime::Game::Type::Alive::MatchDescription;

    using Common::Engine::Type::k_MaxPlayers;
    using Common::Engine::Type::k_MaxTeams;
    using Common::Engine::Type::k_TicksPerSecond;
    using Common::Engine::Type::k_NoHandle;
    using Common::Text::System::WideToUtf8;
    using Blam::Layout::Object::Type::Constant::k_TimeGlobalsEngineTickOffset;
    using Blam::Layout::Object::Type::Constant::k_EventGlobalsSequenceOffset;
    using Blam::Layout::Object::Type::Constant::k_EventGlobalsClientSequenceOffset;
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsSimulationTypeOffset;
    using Blam::Layout::Object::Type::Constant::k_SimulationTypeClient;
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsTheaterOffset;
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsMapVariant;
    using Blam::Layout::Object::Type::Constant::k_MaxMegaloObjects;
    using Blam::Layout::Object::Type::Constant::k_MegaloObjectSize;
    using Blam::Layout::Game::Type::Offset::k_GameEnginePlayerScores;
    using Blam::Layout::Game::Type::Offset::k_PlayerScoreStride;
    using Blam::Layout::Game::Type::Offset::k_GameEngineRoundIndex;
    using Blam::Layout::Game::Type::Offset::k_GameEngineRoundState;
    using Blam::Layout::Game::Type::Offset::k_GameEngineTeamMapping;
    using Blam::Layout::Game::Type::Offset::k_GameEngineTeamScoreRound;
    using Blam::Layout::Game::Type::Offset::k_GameEngineTeamScoreTotal;
    using Blam::Layout::Game::Type::Offset::k_TeamScoreStride;
    using Blam::Layout::Game::Type::Offset::k_GameEngineRoundTimer;
    using Blam::Layout::Game::Type::Offset::k_GameGlobalsGameVariant;
    using Blam::Layout::Game::Type::Offset::k_VariantModeFirst;
    using Blam::Layout::Game::Type::Offset::k_VariantModeLast;
    using Blam::Layout::Game::Type::Offset::k_VariantName;
    using Blam::Layout::Game::Type::Offset::k_MapVariantName;
    using Blam::Layout::Game::Type::Offset::k_VariantNameLength;
    using Blam::Layout::Game::Type::Offset::k_VariantRoundLimit;
    using Blam::Layout::Game::Type::Offset::k_VariantRoundTimeLimit;
    using Blam::Layout::Game::Type::Offset::k_VariantRoundsToWin;
    using Blam::Layout::Game::Type::Offset::k_VariantSuddenDeath;
    using Blam::Layout::Game::Type::Offset::k_VariantGracePeriod;
    using Blam::Layout::Game::Type::Offset::k_VariantLivesPerRound;
    using Blam::Layout::Game::Type::Offset::k_VariantTeamLivesPerRound;
    using Blam::Layout::Game::Type::Offset::k_VariantRespawnTime;
    using Blam::Layout::Game::Type::Offset::k_VariantPowerupDuration;
    using Blam::Layout::Game::Type::Offset::k_PowerupCount;
    using Blam::Layout::Game::Type::Offset::k_VariantEngineType;
    using Blam::Layout::Game::Type::Offset::k_VariantEngineTypeMegalo;
    using Blam::Layout::Game::Type::Offset::k_VariantScoreToWin;
    using Blam::Layout::Game::Type::Offset::TimerTicks;
    using Blam::Layout::Object::Type::Constant::k_GameModeTypeOffset;
    using Blam::Layout::Game::Type::Offset::k_MegaloObjectHandle;
    using Blam::Layout::Game::Type::Offset::k_MegaloObjectState;
    using Blam::Layout::Game::Type::Offset::k_MegaloObjectResetTimer;
    using Blam::Layout::Game::Type::Offset::k_EventRing;
    using Blam::Layout::Game::Type::Offset::k_EventRingSlots;
    using Blam::Layout::Game::Type::Offset::k_EventEntrySize;
    using Blam::Layout::Game::Type::Offset::k_EntryKey;
    using Blam::Layout::Game::Type::Offset::k_EntryData;
    using Blam::Layout::Game::Type::Offset::k_EntrySequence;
    using Blam::Layout::Game::Type::Offset::k_EntryGameTick;
    using Blam::Layout::Game::Type::Offset::k_EventDataSize;
    using Blam::Layout::Game::Type::Offset::k_DataCausePlayer;
    using Blam::Layout::Game::Type::Offset::k_DataCauseObject;
    using Blam::Layout::Game::Type::Offset::k_DataEffectPlayer;
    using Blam::Layout::Game::Type::Offset::k_DataEffectObject;
    using Blam::Layout::Game::Type::Offset::k_DataDamageReportingType;
    using Blam::Layout::Game::Type::Offset::k_DataModifier;
    using Blam::Layout::Game::Type::Offset::k_DataExtra;

    // return: The field of type T at the offset of the event data.
    template <typename T>
    auto FieldOf(const std::array<std::uint8_t, k_EventDataSize>& data, std::uintptr_t offset) -> T
    {
        T value{};
        std::memcpy(&value, data.data() + offset, sizeof(T));
        return value;
    }

    // return: Whether the engine runs the match as a client, or plays a film a client recorded.
    auto IsClient(const Snapshot& snapshot) -> bool
    {
        return snapshot.IsCaptured(RegionId::GameGlobals) &&
            snapshot.Read<std::uint8_t>(RegionId::GameGlobals, k_GameGlobalsSimulationTypeOffset) == k_SimulationTypeClient;
    }

    // return: Offset in the event globals of the entry of the sequence.
    auto EntryOf(std::uint32_t sequence) -> std::size_t
    {
        return k_EventRing + (sequence % k_EventRingSlots) * k_EventEntrySize;
    }

    // return: The event of the entry at the offset.
    auto ReadEntry(const Snapshot& snapshot, std::size_t entry, std::uint32_t sequence) -> AliveEvent
    {
        AliveEvent event{};
        event.Sequence = sequence;
        event.GameTick = snapshot.Read<std::uint32_t>(RegionId::EventGlobals, entry + k_EntryGameTick);
        event.Key = snapshot.Read<std::uint32_t>(RegionId::EventGlobals, entry + k_EntryKey);
        event.Data = snapshot.ReadArray<std::uint8_t, k_EventDataSize>(RegionId::EventGlobals, entry + k_EntryData);

        event.CausePlayer = FieldOf<std::uint32_t>(event.Data, k_DataCausePlayer);
        event.CauseObject = FieldOf<std::uint32_t>(event.Data, k_DataCauseObject);
        event.EffectPlayer = FieldOf<std::uint32_t>(event.Data, k_DataEffectPlayer);
        event.EffectObject = FieldOf<std::uint32_t>(event.Data, k_DataEffectObject);
        event.DamageReportingType = FieldOf<std::uint8_t>(event.Data, k_DataDamageReportingType);
        event.Modifier = FieldOf<std::uint8_t>(event.Data, k_DataModifier);
        event.Extra = FieldOf<std::uint32_t>(event.Data, k_DataExtra);
        return event;
    }

    // return: The ticks of a duration the game variant stores in seconds.
    auto SecondsToTicks(std::uint32_t seconds) -> std::uint32_t
    {
        return static_cast<std::uint32_t>(static_cast<float>(seconds) * k_TicksPerSecond);
    }
}

namespace Blam::Runtime::Game::System
{
    auto DescribeMatch(const Snapshot& snapshot) -> std::optional<MatchDescription>
    {
        if (!snapshot.IsCaptured(RegionId::GameGlobals)) return std::nullopt;

        const auto nameAt{ [&snapshot](std::size_t offset) {
            return WideToUtf8(snapshot.ReadArray<char16_t, k_VariantNameLength>(RegionId::GameGlobals, offset));
        } };
        return MatchDescription{ .IsFilm = snapshot.Read<std::uint8_t>(RegionId::GameGlobals, k_GameGlobalsTheaterOffset) != 0,
            .MapVariant = nameAt(k_GameGlobalsMapVariant + k_MapVariantName), .GameType = nameAt(k_GameGlobalsGameVariant + k_VariantName) };
    }

    auto GameService::Update(const Snapshot& snapshot) -> void
    {
        if (!snapshot.HasThreadContext) return;

        AliveGame game{};

        if (snapshot.IsCaptured(RegionId::TimeGlobals)) game.EngineTick = snapshot.Read<std::uint32_t>(RegionId::TimeGlobals, k_TimeGlobalsEngineTickOffset);

        if (snapshot.IsCaptured(RegionId::GameEngineGlobals))
        {
            game.HasEngineGlobals = true;

            for (std::size_t index{ 0 }; index < k_MaxPlayers; ++index)
            {
                game.PlayerScores[index] = snapshot.Read<std::int16_t>(RegionId::GameEngineGlobals, k_GameEnginePlayerScores + index * k_PlayerScoreStride);
            }

            game.RoundIndex = snapshot.Read<std::int16_t>(RegionId::GameEngineGlobals, k_GameEngineRoundIndex);
            game.RoundState = snapshot.Read<std::uint8_t>(RegionId::GameEngineGlobals, k_GameEngineRoundState);
            game.TeamMapping = snapshot.ReadArray<std::uint8_t, k_MaxTeams>(RegionId::GameEngineGlobals, k_GameEngineTeamMapping);

            for (std::size_t team{ 0 }; team < k_MaxTeams; ++team)
            {
                game.TeamScores[team].Round = snapshot.Read<std::int16_t>(RegionId::GameEngineGlobals, k_GameEngineTeamScoreRound + team * k_TeamScoreStride);
                game.TeamScores[team].Total = snapshot.Read<std::int16_t>(RegionId::GameEngineGlobals, k_GameEngineTeamScoreTotal + team * k_TeamScoreStride);
            }
        }

        if (snapshot.IsCaptured(RegionId::MegaloObjects))
        {
            for (std::size_t element{ 0 }; element < k_MaxMegaloObjects; ++element)
            {
                const std::size_t start{ element * k_MegaloObjectSize };
                const auto handle{ snapshot.Read<std::uint32_t>(RegionId::MegaloObjects, start + k_MegaloObjectHandle) };
                if (handle == k_NoHandle) continue;

                game.MegaloObjects.push_back(AliveMegaloObject{
                    .ObjectHandle = handle,
                    .State = snapshot.Read<std::uint32_t>(RegionId::MegaloObjects, start + k_MegaloObjectState),
                    .ResetTimer = snapshot.Read<std::uint32_t>(RegionId::MegaloObjects, start + k_MegaloObjectResetTimer) });
            }
        }

        this->ReadRoundTime(snapshot, game);

        if (snapshot.IsCaptured(RegionId::EventGlobals))
        {
            game.IsEventsPartial = IsClient(snapshot);
            if (game.IsEventsPartial) this->ReadClientEvents(snapshot, game);
            else this->ReadEvents(snapshot, game);
        }

        game.DroppedEvents = m_GameStore.GetDroppedEvents();
        m_GameStore.Publish(std::move(game));
    }

    auto GameService::ReadRoundTime(const Snapshot& snapshot, AliveGame& game) -> void
    {
        // The game variant is only valid in the modes that have one.
        if (snapshot.IsCaptured(RegionId::GameGlobals))
        {
            const auto mode{ snapshot.Read<std::uint8_t>(RegionId::GameGlobals, k_GameModeTypeOffset) };
            if (mode >= k_VariantModeFirst && mode <= k_VariantModeLast)
            {
                game.RoundTimeLimitTicks = snapshot.Read<std::uint8_t>(RegionId::GameGlobals, k_GameGlobalsGameVariant + k_VariantRoundTimeLimit) * k_TicksPerMinute;
                game.RoundLimit = snapshot.Read<std::uint8_t>(RegionId::GameGlobals, k_GameGlobalsGameVariant + k_VariantRoundLimit);

                const auto variant{ k_GameGlobalsGameVariant };
                game.RoundsToWin = snapshot.Read<std::uint8_t>(RegionId::GameGlobals, variant + k_VariantRoundsToWin);
                game.LivesPerRound = snapshot.Read<std::uint8_t>(RegionId::GameGlobals, variant + k_VariantLivesPerRound);
                game.TeamLivesPerRound = snapshot.Read<std::uint8_t>(RegionId::GameGlobals, variant + k_VariantTeamLivesPerRound);
                game.RespawnTimeTicks = SecondsToTicks(snapshot.Read<std::uint8_t>(RegionId::GameGlobals, variant + k_VariantRespawnTime));
                game.GracePeriodTicks = SecondsToTicks(snapshot.Read<std::uint16_t>(RegionId::GameGlobals, variant + k_VariantGracePeriod));

                // Indefinite sudden death (-1 seconds) stays -1.
                const auto suddenDeath{ snapshot.Read<std::int16_t>(RegionId::GameGlobals, variant + k_VariantSuddenDeath) };
                game.SuddenDeathTicks = suddenDeath < 0 ? -1 : static_cast<std::int32_t>(SecondsToTicks(static_cast<std::uint32_t>(suddenDeath)));

                for (std::size_t powerup{ 0 }; powerup < k_PowerupCount; ++powerup)
                {
                    game.PowerupDurationTicks[powerup] = SecondsToTicks(snapshot.Read<std::uint8_t>(RegionId::GameGlobals, variant + k_VariantPowerupDuration + powerup));
                }

                // Only the Megalo variant is measured to have the score to win at that offset.
                if (snapshot.Read<std::uint32_t>(RegionId::GameGlobals, k_GameGlobalsGameVariant + k_VariantEngineType) == k_VariantEngineTypeMegalo)
                {
                    game.ScoreToWin = snapshot.Read<std::uint16_t>(RegionId::GameGlobals, k_GameGlobalsGameVariant + k_VariantScoreToWin);
                }
            }
        }

        const bool hasLimit{ game.RoundTimeLimitTicks > 0 };
        game.RoundTicksRemaining = hasLimit ? 0 : -1;
        if (!snapshot.IsCaptured(RegionId::GameEngineGlobals)) return;

        const std::uint32_t ticks{ TimerTicks(snapshot.Read<std::uint32_t>(RegionId::GameEngineGlobals, k_GameEngineRoundTimer)) };
        if (!hasLimit)
        {
            game.RoundClockTicks = ticks;
            return;
        }

        game.RoundTicksRemaining = static_cast<std::int32_t>(ticks);
        game.RoundClockTicks = ticks < game.RoundTimeLimitTicks ? game.RoundTimeLimitTicks - ticks : 0;
    }

    auto GameService::Cleanup() -> void
    {
        m_GameStore.Cleanup();
    }

    auto GameService::ReadEvents(const Snapshot& snapshot, AliveGame& game) -> void
    {
        const auto last{ snapshot.Read<std::uint32_t>(RegionId::EventGlobals, k_EventGlobalsSequenceOffset) };
        std::uint32_t cursor{ m_GameStore.GetEventCursor() };

        // A new engine starts the sequence again.
        if (last < cursor) cursor = 0;

        game.LastSequence = last;
        if (last == cursor) return;

        std::uint32_t first{ cursor + 1 };
        if (last - cursor > k_EventRingSlots)
        {
            first = last - k_EventRingSlots + 1;

            // On the first read of an engine the older entries are from before Artemis saw the match, not a loss.
            if (cursor != 0)
            {
                const std::uint64_t dropped{ first - cursor - 1 };
                m_GameStore.AddDroppedEvents(dropped);
                m_Log.Message("[GameService] WARNING: {} events of the ring were overwritten before they were read.", dropped);
            }
        }

        game.Events.reserve(last - first + 1);
        std::size_t mismatches{ 0 };

        for (std::uint32_t sequence{ first }; sequence <= last; ++sequence)
        {
            const std::size_t entry{ EntryOf(sequence) };
            if (snapshot.Read<std::uint32_t>(RegionId::EventGlobals, entry + k_EntrySequence) != sequence % k_EventRingSlots)
            {
                ++mismatches;
                continue;
            }

            game.Events.push_back(ReadEntry(snapshot, entry, sequence));
        }

        this->ReportMismatches(mismatches);
        m_GameStore.SetEventCursor(last);
    }

    auto GameService::ReportMismatches(std::size_t mismatches) -> void
    {
        if (mismatches == 0) return;

        m_GameStore.AddDroppedEvents(mismatches);
        m_Log.Message("[GameService] WARNING: {} entries of the event ring held another sequence (layout changed?).", mismatches);
    }

    auto GameService::ReadClientEvents(const Snapshot& snapshot, AliveGame& game) -> void
    {
        const auto last{ snapshot.Read<std::uint32_t>(RegionId::EventGlobals, k_EventGlobalsClientSequenceOffset) };
        std::uint32_t cursor{ m_GameStore.GetEventCursor() };

        // A new engine starts the sequence again, and a jump back in a film returns to an earlier one.
        if (last < cursor)
        {
            cursor = 0;
            m_GameStore.ClearEventHoles();
        }

        game.LastSequence = last;

        // The whole ring, not only what is above the cursor: an event may fill a hole behind it.
        std::size_t mismatches{ 0 };
        const std::uint32_t first{ last >= k_EventRingSlots ? last - k_EventRingSlots + 1 : 1 };
        for (std::uint32_t sequence{ first }; sequence <= last; ++sequence)
        {
            const std::uint32_t slot{ sequence % k_EventRingSlots };
            if (sequence <= cursor && !m_GameStore.IsEventHole(slot)) continue;

            // note: The client fills with zeros the entries it skips. Before the first event it has not written even their sequence.
            const std::size_t entry{ EntryOf(sequence) };
            const bool isHole{ snapshot.Read<std::uint32_t>(RegionId::EventGlobals, entry + k_EntryKey) == 0 };
            m_GameStore.SetEventHole(slot, isHole);
            if (isHole) continue;

            if (snapshot.Read<std::uint32_t>(RegionId::EventGlobals, entry + k_EntrySequence) != slot)
            {
                ++mismatches;
                continue;
            }

            game.Events.push_back(ReadEntry(snapshot, entry, sequence));
        }

        // A late event has an earlier sequence and a later tick than the ones after it.
        std::ranges::stable_sort(game.Events, {}, &AliveEvent::GameTick);

        this->ReportMismatches(mismatches);
        m_GameStore.SetEventCursor(last);
    }
}