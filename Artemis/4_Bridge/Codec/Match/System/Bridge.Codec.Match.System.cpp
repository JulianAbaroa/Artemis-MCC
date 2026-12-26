module Bridge.Codec.Match.System;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Player.Type;
import Perception.Details.Type;
import Perception.Entities.Type;
import Perception.Events.Type;
import Perception.Players.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::Binding;
    using Common::Semantic::Type::MatchPhase;
    using Common::Team::Type::Team;
    using Blam::Layout::MatchFile::Type::MatchDamageRow;
    using Blam::Layout::MatchFile::Type::MatchEnd;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchFlagRow;
    using Blam::Layout::MatchFile::Type::MatchGap;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchPlayer;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchSample;
    using Blam::Layout::MatchFile::Type::MatchTeam;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::Biped::Damage;
    using Blam::Runtime::Player::Type::Alive::AlivePlayer;
    using Bridge::Codec::Match::Type::MatchMemory;
    using Bridge::Codec::Match::Type::MatchRows;
    using Bridge::Codec::Tick::Type::Tick;
    using Perception::Details::Type::ObjectiveDetail;
    using Perception::Entities::Type::Entity;
    using Perception::Events::Type::GameEvent;
    using Perception::Players::Type::Player;

    using Blam::Layout::MatchFile::Type::k_MatchAimScale;
    using Blam::Layout::MatchFile::Type::k_MatchMaxGaps;
    using Blam::Layout::MatchFile::Type::k_MatchSampleEveryTicks;
    using Blam::Layout::MatchFile::Type::k_MatchVitalityScale;
    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using Blam::Layout::MatchFile::Type::k_NoValue;
    using Bridge::Codec::Match::Type::k_MatchStartTicks;
    using Common::Engine::Type::k_NoHandle;

    namespace MatchPlayerBit = Blam::Layout::MatchFile::Type::MatchPlayerBit;

    // Names of the teams, by the value of Team.
    constexpr std::array<std::string_view, 9> k_TeamNames{ "Red", "Blue", "Green", "Orange", "Purple", "Gold", "Brown", "Pink", "Neutral" };

    // return: The value limited to what a u16 with k_NoValue holds.
    template <typename T>
    auto ToU16(T value) -> std::uint16_t
    {
        return static_cast<std::uint16_t>(std::clamp<T>(value, T{ 0 }, static_cast<T>(k_NoValue - 1)));
    }

    // return: A vitality in steps, or no data when there is none.
    auto ToSteps(const std::optional<float>& vitality) -> std::uint16_t
    {
        if (!vitality || !std::isfinite(*vitality)) return k_NoValue;
        return ToU16(std::round(*vitality * k_MatchVitalityScale));
    }

    auto ToSteps(const Vec3& direction) -> std::array<std::int16_t, 3>
    {
        const auto step{ [](float value) {
            return static_cast<std::int16_t>(std::isfinite(value) ? std::round(std::clamp(value, -1.0f, 1.0f) * k_MatchAimScale) : 0.0f);
        } };
        return { step(direction.X), step(direction.Y), step(direction.Z) };
    }

    auto SlotOf(const MatchMemory& memory, std::uint32_t handle) -> std::uint8_t
    {
        const auto it{ memory.Slots.find(handle) };
        return it == memory.Slots.end() ? k_NoSlot : it->second;
    }

    auto FindEntity(const Tick& tick, std::uint32_t handle) -> const Entity*
    {
        return tick.Entities && handle != k_NoHandle ? tick.Entities->Find(handle) : nullptr;
    }

    // return: The biped of the handle in the object table, or null.
    auto FindBiped(const Tick& tick, std::uint32_t handle) -> const AliveObject*
    {
        if (!tick.ObjectTable || handle == k_NoHandle) return nullptr;

        const auto it{ tick.ObjectTable->find(handle) };
        return it != tick.ObjectTable->end() && std::holds_alternative<Biped>(it->second.Specific) ? &it->second : nullptr;
    }

    auto AddGap(std::vector<MatchGap>& gaps, std::uint64_t& total, std::uint32_t tick, std::uint64_t count) -> void
    {
        if (count == 0) return;

        total += count;
        if (gaps.size() < k_MatchMaxGaps) gaps.push_back(MatchGap{ .Tick = tick, .Count = static_cast<std::uint32_t>(count) });
    }

    // Counts the ticks between the last one recorded and this one: lost by Artemis up to what it says it lost, skipped by the match the rest.
    auto CountGap(MatchMemory& memory, std::uint32_t gameTick) -> void
    {
        if (memory.FirstTick)
        {
            const std::uint64_t missing{ gameTick - memory.LastTick - 1 };
            const std::uint64_t dropped{ (std::min)(missing, memory.PendingDropped) };
            AddGap(memory.Drops, memory.DroppedTicks, gameTick, dropped);
            AddGap(memory.Jumps, memory.JumpedTicks, gameTick, missing - dropped);
        }
        // The ticks before the first one are lost only when the recording has the start. Otherwise FirstTick says it.
        else if (gameTick <= k_MatchStartTicks)
        {
            AddGap(memory.Drops, memory.DroppedTicks, gameTick, gameTick);
        }

        memory.PendingDropped = 0;
    }

    // Gives a slot to the players that have none.
    // return: Whether something of the META block changed besides the last ticks.
    auto UpdateRoster(const Tick& tick, std::uint32_t gameTick, MatchMemory& memory) -> bool
    {
        bool isChanged{ false };
        for (const Player& player : tick.Players->Rows)
        {
            isChanged |= memory.Teams.insert(static_cast<std::uint8_t>(player.Team)).second;

            auto slot{ memory.Slots.find(player.Handle) };
            if (slot == memory.Slots.end())
            {
                // note: More players than slots stay without one, as nobody.
                if (memory.Players.size() >= k_NoSlot) continue;

                slot = memory.Slots.emplace(player.Handle, static_cast<std::uint8_t>(memory.Players.size())).first;
                memory.Players.push_back(MatchPlayer{ .Slot = slot->second, .Handle = player.Handle, .FirstTick = gameTick });
                isChanged = true;
            }

            MatchPlayer& known{ memory.Players[slot->second] };
            known.LastTick = gameTick;
            if (!player.Name.empty() && known.Gamertag != player.Name)
            {
                known.Gamertag = player.Name;
                isChanged = true;
            }

            if (!tick.PlayerTable) continue;

            const auto alive{ tick.PlayerTable->find(player.Handle) };
            if (alive == tick.PlayerTable->end() || alive->second.Xuid == 0) continue;

            if (std::string xuid{ std::to_string(alive->second.Xuid) }; known.Xuid != xuid)
            {
                known.Xuid = std::move(xuid);
                isChanged = true;
            }
        }
        return isChanged;
    }

    // return: The world position of a biped, or 0, 0, 0 when the object it hangs from is gone: its own origin is local then.
    auto PlaceOf(const Tick& tick, const AliveObject& biped) -> Vec3
    {
        const std::optional<Vec3>& nodeOrigin{ std::get<Biped>(biped.Specific).NodeOrigin };
        if (nodeOrigin) return *nodeOrigin;

        return biped.ParentHandle == k_NoHandle || tick.ObjectTable->contains(biped.ParentHandle) ? biped.WorldOrigin : Vec3{};
    }

    auto MakePlayerRow(const Tick& tick, const MatchMemory& memory, const Player& player) -> MatchPlayerRow
    {
        MatchPlayerRow row{ .Slot = SlotOf(memory, player.Handle), .Team = static_cast<std::uint8_t>(player.Team),
            .Connection = static_cast<std::uint8_t>(player.Connection), .RespawnTicks = ToU16(player.RespawnTicks),
            .Biped = player.BipedHandle };

        const AliveObject* object{ FindBiped(tick, player.BipedHandle) };
        if (object != nullptr) row.Position = PlaceOf(tick, *object);
        if (!player.Body) return row;

        row.Bits = MatchPlayerBit::k_HasBody;
        if (player.IsAlive()) row.Bits |= MatchPlayerBit::k_IsAlive;
        if (player.Body->IsCrouching) row.Bits |= MatchPlayerBit::k_IsCrouching;
        row.Shield = ToSteps(player.Body->Shield);
        row.Aim = ToSteps(player.Body->Aim);

        const Entity* entity{ FindEntity(tick, player.BipedHandle) };
        if (entity == nullptr) return row;

        row.Health = ToSteps(entity->Vitality);
        if (entity->Binding != Binding::Seated) return row;

        row.Vehicle = entity->BoundTo;
        if (object != nullptr && std::get<Biped>(object->Specific).SeatIndex >= 0)
        {
            row.Seat = static_cast<std::uint16_t>(std::get<Biped>(object->Specific).SeatIndex);
        }
        return row;
    }

    auto MakeFlagRow(const Tick& tick, const MatchMemory& memory, const ObjectiveDetail& flag) -> MatchFlagRow
    {
        MatchFlagRow row{ .BaseTeam = static_cast<std::uint8_t>(flag.BaseTeam), .State = static_cast<std::uint8_t>(flag.State),
            .AlliesInZone = flag.AlliesInZone, .IsResetRunning = static_cast<std::uint8_t>(flag.IsResetRunning ? 1 : 0),
            .CarrierSlot = SlotOf(memory, flag.CarrierPlayer), .ResetTicks = static_cast<std::int32_t>(flag.ResetTicks) };

        const auto stand{ tick.ObjectiveDetails->Stands.find(flag.HomeStand) };
        if (stand != tick.ObjectiveDetails->Stands.end()) row.Stand = stand->second.WorldOrigin;

        if (const Entity* entity{ FindEntity(tick, flag.Handle) }) row.Position = entity->WorldOrigin;
        return row;
    }

    auto MakeSample(const Tick& tick, const MatchMemory& memory) -> MatchSample
    {
        MatchSample sample{ .Row = { .Tick = tick.Match->GameTick, .Phase = static_cast<std::uint8_t>(tick.Match->Phase),
            .Round = static_cast<std::uint8_t>(tick.Match->RoundIndex), .Score = { tick.Match->TeamScores[0].Round, tick.Match->TeamScores[1].Round },
            .RoundTicksRemaining = tick.Match->RoundTicksRemaining } };

        sample.Players.reserve(tick.Players->Rows.size());
        for (const Player& player : tick.Players->Rows) sample.Players.push_back(MakePlayerRow(tick, memory, player));

        if (!tick.ObjectiveDetails) return sample;

        // In a fixed order: the map of the flags has none.
        std::vector<const ObjectiveDetail*> flags{};
        for (const auto& [handle, flag] : tick.ObjectiveDetails->Flags) flags.push_back(&flag);
        std::ranges::sort(flags, {}, [](const ObjectiveDetail* flag) { return std::pair{ flag->BaseTeam, flag->Handle }; });
        for (const ObjectiveDetail* flag : flags) sample.Flags.push_back(MakeFlagRow(tick, memory, *flag));
        return sample;
    }

    auto AddEvents(const Tick& tick, MatchMemory& memory, MatchRows& rows) -> void
    {
        if (!tick.Events) return;

        for (const GameEvent& event : tick.Events->Rows)
        {
            if (event.Sequence <= memory.EventSequence) continue;

            rows.Events.push_back(MatchEventRow{ .Tick = event.GameTick, .Key = event.Key, .Kind = static_cast<std::uint8_t>(event.Kind),
                .CauseSlot = SlotOf(memory, event.CausePlayer), .EffectSlot = SlotOf(memory, event.EffectPlayer), .EffectObject = event.EffectObject });
        }
        memory.EventSequence = tick.Events->LastSequence;
    }

    auto IsSameSlot(const Damage& left, const Damage& right) -> bool
    {
        return left.Tick == right.Tick && left.Health == right.Health && left.Shield == right.Shield &&
            left.PlayerHandle == right.PlayerHandle && left.BipedHandle == right.BipedHandle;
    }

    // Adds the attacker slots of the bipeds of the players, alive or corpses, that are not as they were. An attacker that had a slot and has none anymore
    // gets one row with both fractions at 0, before the others of its biped: without it a reader would keep counting damage that is over.
    auto AddDamage(const Tick& tick, std::uint32_t gameTick, MatchMemory& memory, MatchRows& rows) -> void
    {
        for (const Player& player : tick.Players->Rows)
        {
            const AliveObject* object{ FindBiped(tick, player.BipedHandle) };
            if (object == nullptr) continue;

            const std::vector<Damage>& damages{ std::get<Biped>(object->Specific).Damages };
            const auto known{ memory.Damages.find(player.BipedHandle) };
            if (damages.empty() && known == memory.Damages.end()) continue;

            std::vector<Damage>& previous{ known != memory.Damages.end() ? known->second : memory.Damages[player.BipedHandle] };
            if (std::ranges::equal(previous, damages, IsSameSlot)) continue;

            std::set<std::uint8_t> gone{};
            for (const Damage& before : previous) gone.insert(SlotOf(memory, before.PlayerHandle));
            for (const Damage& damage : damages) gone.erase(SlotOf(memory, damage.PlayerHandle));
            for (const std::uint8_t attacker : gone)
            {
                rows.Damage.push_back(MatchDamageRow{ .Tick = gameTick, .Biped = player.BipedHandle, .AttackerSlot = attacker,
                    .MaxHealth = object->MaxHealth, .MaxShield = object->MaxShield });
            }

            for (const Damage& damage : damages)
            {
                if (std::ranges::any_of(previous, [&](const Damage& before) { return IsSameSlot(before, damage); })) continue;

                rows.Damage.push_back(MatchDamageRow{ .Tick = gameTick, .Biped = player.BipedHandle, .AttackerSlot = SlotOf(memory, damage.PlayerHandle),
                    .HealthFraction = damage.Health, .ShieldFraction = damage.Shield, .MaxHealth = object->MaxHealth, .MaxShield = object->MaxShield });
            }
            previous = damages;
        }
    }
}

namespace Bridge::Codec::Match::System
{
    auto Advance(const Bridge::Codec::Tick::Type::Tick& tick, std::uint64_t droppedBefore, MatchMemory& memory) -> MatchRows
    {
        MatchRows rows{};
        memory.PendingDropped += droppedBefore;
        if (!tick.Match || !tick.Players) return rows;

        const std::uint32_t gameTick{ tick.Match->GameTick };
        if (memory.FirstTick && gameTick <= memory.LastTick)
        {
            if (gameTick < memory.LastTick) memory.IsRewound = true;
            if (memory.IsRewound)
            {
                // The events of the ticks played again are already in the recording.
                if (tick.Events) memory.EventSequence = tick.Events->LastSequence;
                memory.PendingDropped = 0;
            }
            return rows;
        }

        CountGap(memory, gameTick);

        const bool isSampled{ !memory.FirstTick || gameTick / k_MatchSampleEveryTicks != memory.LastTick / k_MatchSampleEveryTicks };
        if (!memory.FirstTick) memory.FirstTick = gameTick;
        memory.LastTick = gameTick;
        memory.IsRewound = false;
        memory.IsGameOver = tick.Match->Phase == MatchPhase::Ended;

        rows.IsNew = true;
        rows.IsRosterChanged = UpdateRoster(tick, gameTick, memory);
        AddEvents(tick, memory, rows);
        AddDamage(tick, gameTick, memory, rows);
        if (isSampled) rows.Sample = MakeSample(tick, memory);
        return rows;
    }

    auto DropLast(MatchMemory& memory) -> void
    {
        AddGap(memory.Drops, memory.DroppedTicks, memory.LastTick + 1, 1);
    }

    auto FillRoster(const MatchMemory& memory, MatchMeta& meta) -> void
    {
        meta.Players = memory.Players;
        meta.Teams.clear();
        for (const std::uint8_t team : memory.Teams)
        {
            meta.Teams.push_back(MatchTeam{ .Id = team, .Name = team < k_TeamNames.size() ? std::string{ k_TeamNames[team] } : std::format("Team {}", team) });
        }
    }

    auto MakeEnd(const MatchMemory& memory, std::string_view reason, bool isAtEnd) -> MatchEnd
    {
        const bool hasStart{ memory.FirstTick && *memory.FirstTick <= k_MatchStartTicks };
        return MatchEnd{ .IsComplete = isAtEnd && hasStart && memory.JumpedTicks == 0, .Reason = std::string{ reason },
            .FirstTick = memory.FirstTick.value_or(0), .LastTick = memory.LastTick, .DroppedTicks = memory.DroppedTicks, .Drops = memory.Drops,
            .JumpedTicks = memory.JumpedTicks, .Jumps = memory.Jumps };
    }
}