#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.Layout.MatchFile.System;
import Blam.Layout.MatchFile.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Game.System;
import Blam.Runtime.Game.Type;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Player.Type;
import Perception.Details.Type;
import Perception.Entities.Type;
import Perception.Events.Type;
import Perception.Match.Type;
import Perception.Players.Type;
import Bridge.Codec.Match.System;
import Bridge.Codec.Match.Type;
import Bridge.Codec.Tick.Type;
import Tests.Support.FilmPass;
import Tests.Support.FilmPool;
import Tests.Support.Pipeline;
import std;

// The rows a .gmatch keeps of each Tick (BOT1): the rules over Ticks made by hand, and two golden films with flags recorded from the replay, written, read
// back and compared field by field with the Tick, and with the raw datum for the attacker slots, the seat and the xuid.

namespace
{
    namespace FileCodec = Blam::Layout::MatchFile::System;
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace RowCodec = Bridge::Codec::Match::System;
    namespace UnitOffset = Blam::Layout::Object::Type::Unit::Offset;

    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::Binding;
    using Common::Semantic::Type::Event;
    using Common::Semantic::Type::FlagState;
    using Common::Semantic::Type::MatchPhase;
    using Common::Team::Type::Team;
    using Blam::Layout::MatchFile::Type::MatchDamageRow;
    using Blam::Layout::MatchFile::Type::MatchEnd;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchFlagRow;
    using Blam::Layout::MatchFile::Type::MatchGap;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchReading;
    using Blam::Layout::MatchFile::Type::MatchSample;
    using Blam::Layout::MatchFile::Type::MatchWriterState;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Snapshot::Type::RawObject;
    using Blam::Layout::Snapshot::Type::RegionId;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Alive::ObjectTable;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::Biped::Damage;
    using Blam::Runtime::Player::Type::Alive::AlivePlayer;
    using Blam::Runtime::Player::Type::Alive::ConnectionState;
    using Blam::Runtime::Player::Type::Alive::PlayerTable;
    using Bridge::Codec::Match::Type::MatchMemory;
    using Bridge::Codec::Match::Type::MatchRows;
    using Bridge::Codec::Tick::Type::Tick;
    using Perception::Details::Type::ObjectiveDetail;
    using Perception::Details::Type::ObjectiveDetails;
    using Perception::Details::Type::StandDetail;
    using Perception::Entities::Type::Entities;
    using Perception::Entities::Type::Entity;
    using Perception::Events::Type::EventLog;
    using Perception::Events::Type::GameEvent;
    using Perception::Match::Type::MatchStatus;
    using Perception::Players::Type::Body;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using Tests::Support::FilmPass::FilmOutcome;
    using Tests::Support::FilmPass::RunFilmPass;
    using Tests::Support::FilmPool::IsTestSelected;
    using Tests::Support::FilmPool::MakeTask;
    using Tests::Support::FilmPool::PoolTask;
    using Tests::Support::FilmPool::SharedPool;
    using Tests::Support::FilmPool::SizeOfFilm;
    using Tests::Support::Pipeline::Chain;

    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using Blam::Layout::MatchFile::Type::k_NoValue;
    using Blam::Layout::Player::Type::Offset::k_Xuid;
    using Blam::Layout::Player::Type::Size::k_Base;
    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_NoTick;

    constexpr std::uint32_t k_One{ 0xEC70'0000 };
    constexpr std::uint32_t k_Two{ 0xEC71'0001 };
    constexpr std::uint32_t k_BipedOne{ 0xE5D0'0010 };
    constexpr std::uint32_t k_BipedTwo{ 0xE5D1'0011 };
    constexpr std::uint32_t k_Car{ 0xE600'0020 };
    constexpr std::uint32_t k_Flag{ 0xE700'0030 };
    constexpr std::uint32_t k_Stand{ 0xE800'0040 };

    // The parts of a Tick the rows come from, to change before each tick.
    struct Scene
    {
        MatchStatus Match{ .Phase = MatchPhase::InGame };
        Players Table{};
        PlayerTable Raw{};
        Entities Things{};
        ObjectTable Objects{};
        ObjectiveDetails Objectives{};
        EventLog Log{};

        auto At(std::uint32_t gameTick) -> Tick
        {
            Match.GameTick = gameTick;
            Tick tick{};
            tick.Match = std::make_shared<const MatchStatus>(Match);
            tick.Players = std::make_shared<const Players>(Table);
            tick.PlayerTable = std::make_shared<const PlayerTable>(Raw);
            tick.Entities = std::make_shared<const Entities>(Things);
            tick.ObjectTable = std::make_shared<const ObjectTable>(Objects);
            tick.ObjectiveDetails = std::make_shared<const ObjectiveDetails>(Objectives);
            tick.Events = std::make_shared<const EventLog>(Log);
            return tick;
        }

        auto AddEvent(std::uint32_t gameTick, Event kind) -> void
        {
            Log.Rows.push_back(GameEvent{ .Sequence = ++Log.LastSequence, .GameTick = gameTick, .Kind = kind, .Key = 7, .CausePlayer = k_One,
                .CauseObject = k_NoHandle, .EffectPlayer = k_NoHandle, .EffectObject = k_BipedTwo });
        }

        auto BipedOf(std::uint32_t handle) -> Biped&
        {
            return std::get<Biped>(Objects.at(handle).Specific);
        }
    };

    // return: Two players with a body, the second one on the seat 2 of a vehicle, and a flag of the team 1 on its stand.
    auto MakeScene() -> Scene
    {
        Scene scene{};
        scene.Table.Rows.push_back(Player{ .Handle = k_One, .Name = "Uno", .Team = Team::Red, .BipedHandle = k_BipedOne, .CameraPosition = { 1.0f, 2.0f, 3.0f },
            .Body = Body{ .Aim = { 1.0f, 0.0f, -1.0f }, .Shield = 0.5f, .IsCrouching = true } });
        scene.Table.Rows.push_back(Player{ .Handle = k_Two, .Name = "Dos", .Team = Team::Blue, .BipedHandle = k_BipedTwo, .Body = Body{ .Shield = 3.0f } });
        scene.Raw.emplace(k_One, AlivePlayer{ .Handle = k_One, .Xuid = 2533274800000001ull });
        scene.Raw.emplace(k_Two, AlivePlayer{ .Handle = k_Two, .Xuid = 18446744073709551615ull });

        scene.Things.Rows = { Entity{ .Handle = k_BipedOne, .Vitality = 0.25f },
            Entity{ .Handle = k_BipedTwo, .Binding = Binding::Seated, .BoundTo = k_Car, .Vitality = 1.0f },
            Entity{ .Handle = k_Flag, .WorldOrigin = { 7.0f, 8.0f, 9.0f } } };
        std::ranges::sort(scene.Things.Rows, {}, &Entity::Handle);

        AliveObject one{ .ParentHandle = k_NoHandle, .WorldOrigin = { 4.0f, 5.0f, 6.0f }, .MaxHealth = 45.0f, .MaxShield = 70.0f };
        one.Specific = Biped{};
        AliveObject two{ .ParentHandle = k_Car, .WorldOrigin = { 10.0f, 11.0f, 12.0f }, .MaxHealth = 45.0f, .MaxShield = 70.0f };
        two.Specific = Biped{ .SeatIndex = 2, .NodeOrigin = Vec3{ 10.0f, 11.0f, 13.0f } };
        scene.Objects.emplace(k_BipedOne, one);
        scene.Objects.emplace(k_BipedTwo, two);

        scene.Objectives.Flags.emplace(k_Flag, ObjectiveDetail{ .Handle = k_Flag, .BaseTeam = Team::Blue, .State = FlagState::Home, .HomeStand = k_Stand });
        scene.Objectives.Stands.emplace(k_Stand, StandDetail{ .Handle = k_Stand, .BaseTeam = Team::Blue, .WorldOrigin = { 7.0f, 8.0f, 8.5f } });
        return scene;
    }

    // What the pass over a film found.
    struct FilmMatch
    {
        FilmOutcome Outcome{};
        // The first differences between the rows and the Tick, and how many there were.
        std::vector<std::string> Differences{};
        std::size_t DifferenceCount{};
        // Everything given to the writer, and the file it made.
        std::vector<MatchSample> Samples{};
        std::vector<MatchEventRow> Events{};
        std::vector<MatchDamageRow> Damage{};
        MatchMeta Meta{};
        MatchEnd End{};
        std::optional<Blam::Runtime::Game::Type::Alive::MatchDescription> Description{};
        std::string Bytes{};
        // Values compared, so that a test with nothing to compare does not pass.
        std::size_t Seated{};
        std::size_t FlagsAway{};
        // Rows with each connection state.
        std::map<int, std::size_t> Connections{};
        // Distances from the position of the living players, in world units, by what they are measured to.
        std::map<std::string, std::vector<float>> Distances{};
        // Largest distance between a flag at home and its stand.
        float StandDistance{};
        double Milliseconds{};
        double WorstMilliseconds{};
        std::size_t Ticks{};

        auto Check(bool isEqual, std::uint32_t gameTick, std::string_view what) -> void
        {
            if (isEqual) return;
            if (++DifferenceCount <= 20) Differences.push_back(std::format("tick {}: {}", gameTick, what));
        }
    };

    auto IsNear(std::uint16_t steps, std::optional<float> value) -> bool
    {
        if (!value) return steps == k_NoValue;
        return std::abs((static_cast<float>(steps) / 1000.0f) - (std::max)(*value, 0.0f)) <= 0.00051f;
    }

    auto DistanceOf(const Vec3& left, const Vec3& right) -> float
    {
        return std::hypot(left.X - right.X, left.Y - right.Y, left.Z - right.Z);
    }

    // return: The matrix of a node of an object, read from its raw datum.
    auto RawNode(const RawObject& object, int node) -> BoneMatrix
    {
        return object.Read<BoneMatrix>(object.Read<std::uint16_t>(ObjeOffset::k_NodeMatricesOffset) + (static_cast<std::size_t>(node) * sizeof(BoneMatrix)));
    }

    // Compares the position of a player with the raw datum of its biped, and measures it against the camera and against the root of
    // its skeleton, which the engine places in the world.
    auto ComparePosition(const Tick& tick, const Player& player, const Snapshot& snapshot, const MatchPlayerRow& row, std::uint32_t at, FilmMatch& film) -> void
    {
        const RawObject* biped{ player.BipedHandle == k_NoHandle ? nullptr : snapshot.RawObjects.Find(player.BipedHandle) };
        if (biped == nullptr)
        {
            film.Check(row.Position.X == 0.0f && row.Position.Y == 0.0f && row.Position.Z == 0.0f, at, "position without a biped");
            return;
        }

        const Vec3 local{ biped->Read<Vec3>(ObjeOffset::k_Origin) };
        const std::uint32_t parentHandle{ biped->Read<std::uint32_t>(ObjeOffset::k_ParentHandle) };
        const RawObject* parent{ parentHandle == k_NoHandle ? nullptr : snapshot.RawObjects.Find(parentHandle) };
        // Without its parent a local origin is no place.
        Vec3 wanted{ parentHandle == k_NoHandle ? local : Vec3{} };
        if (parent != nullptr)
        {
            const BoneMatrix node{ RawNode(*parent, biped->Read<std::int8_t>(ObjeOffset::k_ParentNodeIndex)) };
            const auto axis{ [&](std::size_t index) {
                return (node.Rotation[index] * local.X) + (node.Rotation[index + 3] * local.Y) + (node.Rotation[index + 6] * local.Z) + node.Translation[index]; } };
            wanted = { axis(0), axis(1), axis(2) };
        }
        film.Check(DistanceOf(row.Position, wanted) < 0.001f, at, "position");
        if (!player.Body) return;

        const std::string where{ parent == nullptr ? (player.Body->IsCrouching ? "crouching" : "standing")
            : std::format("seat {} node {}", biped->Read<std::int16_t>(UnitOffset::k_ParentSeatIndex), biped->Read<std::int8_t>(ObjeOffset::k_ParentNodeIndex)) };
        const BoneMatrix node{ RawNode(*biped, 0) };
        const Vec3 root{ node.Translation[0], node.Translation[1], node.Translation[2] };
        film.Distances[where + ", camera"].push_back(DistanceOf(row.Position, player.CameraPosition));
        film.Distances[where + ", root"].push_back(DistanceOf(row.Position, root));
        if (parent == nullptr) return;

        // What it would be without the node of the seat.
        film.Distances[where + ", world origin"].push_back(DistanceOf(row.Position, tick.ObjectTable->at(player.BipedHandle).WorldOrigin));
    }

    // Compares a sample with the Tick it came from.
    auto CompareSample(const Tick& tick, const Snapshot& snapshot, const MatchMemory& memory, const MatchSample& sample, FilmMatch& film) -> void
    {
        const std::uint32_t at{ tick.Match->GameTick };
        const auto slotOf{ [&](std::uint32_t handle) {
            const auto it{ std::ranges::find(memory.Players, handle, &Blam::Layout::MatchFile::Type::MatchPlayer::Handle) };
            return it == memory.Players.end() ? k_NoSlot : it->Slot;
        } };

        film.Check(sample.Row.Tick == at && sample.Row.Phase == static_cast<std::uint8_t>(tick.Match->Phase) && sample.Row.Round == tick.Match->RoundIndex &&
            sample.Row.Score[0] == tick.Match->TeamScores[0].Round && sample.Row.Score[1] == tick.Match->TeamScores[1].Round &&
            sample.Row.RoundTicksRemaining == tick.Match->RoundTicksRemaining, at, "match");
        film.Check(sample.Players.size() == tick.Players->Rows.size(), at, "number of players");
        for (std::size_t index{ 0 }; index < (std::min)(sample.Players.size(), tick.Players->Rows.size()); ++index)
        {
            const Player& player{ tick.Players->Rows[index] };
            const MatchPlayerRow& row{ sample.Players[index] };
            const Entity* entity{ player.BipedHandle == k_NoHandle ? nullptr : tick.Entities->Find(player.BipedHandle) };
            const bool hasBody{ player.Body.has_value() };

            film.Check(row.Slot == slotOf(player.Handle) && row.Slot != k_NoSlot && row.Team == static_cast<std::uint8_t>(player.Team) &&
                row.Connection == static_cast<std::uint8_t>(player.Connection) && row.Biped == player.BipedHandle && row.RespawnTicks == player.RespawnTicks, at, "player");
            ++film.Connections[row.Connection];
            ComparePosition(tick, player, snapshot, row, at, film);
            film.Check(row.Bits == (hasBody ? 3 + (player.Body->IsCrouching ? 4 : 0) : 0), at, "bits");
            film.Check(IsNear(row.Shield, hasBody ? player.Body->Shield : std::nullopt), at, "shield");
            film.Check(IsNear(row.Health, hasBody && entity != nullptr ? entity->Vitality : std::nullopt), at, "health");
            if (hasBody)
            {
                film.Check(std::abs((row.Aim[0] / 32767.0f) - player.Body->Aim.X) < 1e-4f && std::abs((row.Aim[1] / 32767.0f) - player.Body->Aim.Y) < 1e-4f &&
                    std::abs((row.Aim[2] / 32767.0f) - player.Body->Aim.Z) < 1e-4f, at, "aim");
            }

            const bool isSeated{ hasBody && entity != nullptr && entity->Binding == Binding::Seated };
            film.Check(row.Vehicle == (isSeated ? entity->BoundTo : k_NoHandle), at, "vehicle");
            if (isSeated)
            {
                ++film.Seated;
                const RawObject* biped{ snapshot.RawObjects.Find(player.BipedHandle) };
                film.Check(biped != nullptr && row.Seat == biped->Read<std::uint16_t>(UnitOffset::k_ParentSeatIndex), at, "seat");
            }
            else film.Check(row.Seat == k_NoValue, at, "seat on foot");
        }

        film.Check(sample.Flags.size() == tick.ObjectiveDetails->Flags.size(), at, "number of flags");
        for (const MatchFlagRow& row : sample.Flags)
        {
            const auto it{ std::ranges::find_if(tick.ObjectiveDetails->Flags, [&](const auto& flag) { return static_cast<std::uint8_t>(flag.second.BaseTeam) == row.BaseTeam; }) };
            if (it == tick.ObjectiveDetails->Flags.end()) { film.Check(false, at, "flag of no team"); continue; }

            const ObjectiveDetail& flag{ it->second };
            film.Check(row.State == static_cast<std::uint8_t>(flag.State) && row.AlliesInZone == flag.AlliesInZone && (row.IsResetRunning != 0) == flag.IsResetRunning &&
                row.CarrierSlot == slotOf(flag.CarrierPlayer) && row.ResetTicks == static_cast<std::int32_t>(flag.ResetTicks), at, "flag");

            const Entity* entity{ tick.Entities->Find(flag.Handle) };
            film.Check(entity != nullptr && std::memcmp(&row.Position, &entity->WorldOrigin, sizeof(Vec3)) == 0, at, "position of the flag");
            const auto stand{ tick.ObjectiveDetails->Stands.find(flag.HomeStand) };
            film.Check(stand != tick.ObjectiveDetails->Stands.end() && std::memcmp(&row.Stand, &stand->second.WorldOrigin, sizeof(Vec3)) == 0, at, "stand");
            if (flag.State == FlagState::Home)
            {
                film.StandDistance = (std::max)(film.StandDistance,
                    std::hypot(row.Position.X - row.Stand.X, row.Position.Y - row.Stand.Y, row.Position.Z - row.Stand.Z));
            }
            else ++film.FlagsAway;
        }
    }

    // One attacker slot of the raw datum of a biped.
    using RawSlot = std::tuple<std::uint32_t, float, float, std::uint32_t, std::uint32_t>;

    // return: The attacker slots of the bipeds of the players that changed, read from the raw datum without the tables.
    auto RawDamage(const Tick& tick, const Snapshot& snapshot, const MatchMemory& memory, std::map<std::uint32_t, std::array<RawSlot, 4>>& known) -> std::vector<MatchDamageRow>
    {
        constexpr std::size_t k_Stride{ UnitOffset::k_Damage1Tick - UnitOffset::k_Damage0Tick };
        std::vector<MatchDamageRow> rows{};
        for (const Player& player : tick.Players->Rows)
        {
            const RawObject* biped{ player.BipedHandle == k_NoHandle ? nullptr : snapshot.RawObjects.Find(player.BipedHandle) };
            if (biped == nullptr) continue;

            std::array<RawSlot, 4>& slots{ known.try_emplace(player.BipedHandle, std::array<RawSlot, 4>{ RawSlot{ k_NoTick, 0.0f, 0.0f, 0, 0 },
                RawSlot{ k_NoTick, 0.0f, 0.0f, 0, 0 }, RawSlot{ k_NoTick, 0.0f, 0.0f, 0, 0 }, RawSlot{ k_NoTick, 0.0f, 0.0f, 0, 0 } }).first->second };
            const auto attackerOf{ [&memory](const RawSlot& slot)
            {
                const auto attacker{ memory.Slots.find(std::get<4>(slot)) };
                return attacker == memory.Slots.end() ? k_NoSlot : attacker->second;
            } };
            const std::array<RawSlot, 4> before{ slots };
            std::vector<MatchDamageRow> changed{};
            for (std::size_t index{ 0 }; index < slots.size(); ++index)
            {
                const std::size_t offset{ index * k_Stride };
                const RawSlot slot{ biped->Read<std::uint32_t>(UnitOffset::k_Damage0Tick + offset), biped->Read<float>(UnitOffset::k_Damage0Health + offset),
                    biped->Read<float>(UnitOffset::k_Damage0Shield + offset), biped->Read<std::uint32_t>(UnitOffset::k_Damage0BipedHandle + offset),
                    biped->Read<std::uint32_t>(UnitOffset::k_Damage0PlayerHandle + offset) };
                if (std::get<0>(slot) != k_NoTick && slot != slots[index])
                {
                    changed.push_back(MatchDamageRow{ .Tick = tick.Match->GameTick, .Biped = player.BipedHandle,
                        .AttackerSlot = attackerOf(slot), .HealthFraction = std::get<1>(slot),
                        .ShieldFraction = std::get<2>(slot), .MaxHealth = biped->Read<float>(0x10C), .MaxShield = biped->Read<float>(0x110) });
                }
                slots[index] = slot;
            }

            // Who had damage and has none left, by attacker.
            for (std::size_t attacker{ 0 }; attacker <= k_NoSlot; ++attacker)
            {
                const auto hasDamage{ [&](const RawSlot& slot) { return std::get<0>(slot) != k_NoTick && attackerOf(slot) == attacker; } };
                if (!std::ranges::any_of(before, hasDamage) || std::ranges::any_of(slots, hasDamage)) continue;

                rows.push_back(MatchDamageRow{ .Tick = tick.Match->GameTick, .Biped = player.BipedHandle, .AttackerSlot = static_cast<std::uint8_t>(attacker),
                    .MaxHealth = biped->Read<float>(0x10C), .MaxShield = biped->Read<float>(0x110) });
            }
            rows.insert(rows.end(), changed.begin(), changed.end());
        }
        return rows;
    }

    template <typename T>
    auto IsSame(std::span<const T> got, std::span<const T> wanted) -> bool
    {
        return got.size() == wanted.size() && std::memcmp(got.data(), wanted.data(), got.size_bytes()) == 0;
    }

    // Records the film from its replay as the Mod does, and compares each tick on the way.
    auto RecordFilm(const std::string& name) -> FilmMatch
    {
        FilmMatch film{};
        MatchMemory memory{};
        MatchWriterState state{};
        std::ostringstream stream{};
        FileCodec::WriteFileHeader(stream, state);

        const Snapshot* current{ nullptr };
        std::map<std::uint32_t, std::array<RawSlot, 4>> rawSlots{};
        std::uint32_t lastSequence{ 0 };
        std::optional<std::uint32_t> lastStep{};

        film.Outcome = RunFilmPass(name, false, [&](const Chain& chain, std::size_t) {
            const auto tick{ chain.m_Export.m_TickStore.Acquire() };
            if (!tick || !tick->Match || !tick->Players) return;

            const auto start{ std::chrono::steady_clock::now() };
            MatchRows rows{ RowCodec::Advance(*tick, 0, memory) };
            const double milliseconds{ std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() };
            film.Milliseconds += milliseconds;
            film.WorstMilliseconds = (std::max)(film.WorstMilliseconds, milliseconds);
            ++film.Ticks;
            if (!rows.IsNew) return;

            const std::uint32_t at{ tick->Match->GameTick };
            film.Check(rows.Sample.has_value() == (!lastStep || at / 6 != *lastStep), at, "when it samples");
            lastStep = at / 6;
            if (rows.Sample) CompareSample(*tick, *current, memory, *rows.Sample, film);

            const std::vector<MatchDamageRow> damage{ RawDamage(*tick, *current, memory, rawSlots) };
            film.Check(IsSame<MatchDamageRow>(rows.Damage, damage), at, std::format("damage: {} rows, {} raw", rows.Damage.size(), damage.size()));

            std::size_t index{ 0 };
            // The first ticks have no log yet.
            for (const GameEvent& event : tick->Events ? tick->Events->Rows : decltype(tick->Events->Rows){})
            {
                if (event.Sequence <= lastSequence) continue;
                lastSequence = event.Sequence;
                if (index >= rows.Events.size()) { film.Check(false, at, "an event is missing"); break; }

                const MatchEventRow& row{ rows.Events[index++] };
                const auto slot{ [&](std::uint32_t handle) { return memory.Slots.contains(handle) ? memory.Slots.at(handle) : k_NoSlot; } };
                film.Check(row.Tick == event.GameTick && row.Key == event.Key && row.Kind == static_cast<std::uint8_t>(event.Kind) &&
                    row.CauseSlot == slot(event.CausePlayer) && row.EffectSlot == slot(event.EffectPlayer) && row.EffectObject == event.EffectObject, at, "event");
            }
            film.Check(index == rows.Events.size(), at, "an event too many");

            for (const Player& player : tick->Players->Rows)
            {
                const auto xuid{ current->Read<std::uint64_t>(RegionId::PlayerArray, ((player.Handle & k_HandleIndexMask) * k_Base) + k_Xuid) };
                film.Check(xuid == 0 || memory.Players[memory.Slots.at(player.Handle)].Xuid == std::to_string(xuid), at, "xuid");
            }

            for (const MatchEventRow& row : rows.Events) FileCodec::AddEvent(state, row);
            for (const MatchDamageRow& row : rows.Damage) FileCodec::AddDamage(state, row);
            film.Events.insert(film.Events.end(), rows.Events.begin(), rows.Events.end());
            film.Damage.insert(film.Damage.end(), rows.Damage.begin(), rows.Damage.end());
            if (!rows.Sample) return;

            FileCodec::WriteSample(stream, state, *rows.Sample);
            film.Samples.push_back(std::move(*rows.Sample));
        }, [&](const Chain&, const Snapshot& snapshot, std::size_t) {
            current = &snapshot;
            if (!film.Description) film.Description = Blam::Runtime::Game::System::DescribeMatch(snapshot);
            return std::function<void()>{};
        });

        RowCodec::FillRoster(memory, film.Meta);
        film.End = RowCodec::MakeEnd(memory, "film_end", true);
        FileCodec::WriteMeta(stream, state, film.Meta);
        film.End.Samples = film.Samples.size();
        film.End.Events = film.Events.size();
        film.End.Damage = film.Damage.size();
        FileCodec::WriteEnd(stream, state, film.End);
        film.Bytes = std::move(stream).str();
        return film;
    }

    // A film to record, and what it has to compare.
    struct FilmCase
    {
        std::string Name{};
        // Recorded while the theater played a film.
        bool IsFilm{ false };
        bool HasFlags{ false };
        bool HasDamage{ false };
    };

    const std::array<FilmCase, 3> k_Films{ FilmCase{ .Name = "ctf_c", .HasFlags = true }, FilmCase{ .Name = "ctf_d", .HasFlags = true },
        FilmCase{ .Name = "cgb_displace_1min", .IsFilm = true, .HasDamage = true } };

    auto KeyOf(const std::string& film) -> std::string
    {
        return "match rows " + film;
    }

    auto MatchTasks() -> std::vector<PoolTask>
    {
        std::vector<PoolTask> tasks{};
        if (!IsTestSelected("MatchReplayTests", "AFilmIsRecordedAsItsTicksSay")) return tasks;

        for (const FilmCase& film : k_Films)
        {
            tasks.push_back(MakeTask<FilmMatch>(KeyOf(film.Name), SizeOfFilm(film.Name), [name = film.Name] { return RecordFilm(name); }));
        }
        return tasks;
    }

    [[maybe_unused]] const bool s_IsRegistered{ SharedPool().Register(MatchTasks) };

    class MatchReplayTests : public ::testing::Test
    {
    protected:
        static auto SetUpTestSuite() -> void
        {
            SharedPool().Start();
        }

        static auto TearDownTestSuite() -> void
        {
            SharedPool().Join();
        }
    };
}

TEST_F(MatchReplayTests, AFilmIsRecordedAsItsTicksSay)
{
    std::size_t replayed{ 0 };
    std::string skipped{};
    for (const FilmCase& wantedFilm : k_Films)
    {
        const std::string& name{ wantedFilm.Name };
        SCOPED_TRACE(name);
        const FilmMatch& film{ SharedPool().Get<FilmMatch>(KeyOf(name), [&name] { return RecordFilm(name); }) };
        if (!film.Outcome.Error.empty()) { ADD_FAILURE() << film.Outcome.Error; continue; }
        if (!film.Outcome.Skip.empty()) { skipped += film.Outcome.Skip + " "; continue; }

        ++replayed;
        const auto isEmptied{ [](const MatchDamageRow& row) { return row.HealthFraction == 0.0f && row.ShieldFraction == 0.0f; } };
        const auto emptied{ std::ranges::count_if(film.Damage, isEmptied) };
        std::cout << std::format("[  GMATCH  ] {}: players {}, ticks {}, samples {}, events {}, damage {} ({} emptied), seated {}, flags away {}, stand distance {:.3f}, dropped {}, jumped {}, "
            "{:.0f} KB, {:.2f} us per tick, worst {:.3f} ms\n", name, film.Meta.Players.size(), film.Ticks, film.Samples.size(), film.Events.size(), film.Damage.size(), emptied, film.Seated, film.FlagsAway,
            film.StandDistance, film.End.DroppedTicks, film.End.JumpedTicks, film.Bytes.size() / 1024.0,
            film.Milliseconds * 1000.0 / static_cast<double>((std::max)(film.Ticks, std::size_t{ 1 })), film.WorstMilliseconds) << std::flush;

        ASSERT_TRUE(film.Description);
        std::cout << std::format("[  GMATCH  ] {}: map variant '{}', game type '{}'\n", name, film.Description->MapVariant, film.Description->GameType) << std::flush;
        EXPECT_EQ(film.Description->IsFilm, wantedFilm.IsFilm);
        EXPECT_FALSE(film.Description->GameType.empty());

        for (const auto& [state, rows] : film.Connections) std::cout << std::format("[  GMATCH  ] {}: connection {} in {} rows\n", name, state, rows);

        for (auto [where, distances] : film.Distances)
        {
            std::ranges::sort(distances);
            std::cout << std::format("[  GMATCH  ] {}: {} at {:.3f} (median), {:.3f} (95%), {:.3f} (largest) in {} rows\n", name, where, distances[distances.size() / 2],
                distances[distances.size() * 95 / 100], distances.back(), distances.size()) << std::flush;
            // The root leaves the seat only while the player gets in or out, and the feet only around a teleporter.
            if (where.ends_with(", root")) EXPECT_LT(distances[distances.size() / 2], 0.01f) << where;
        }

        for (const std::string& difference : film.Differences) ADD_FAILURE() << difference;
        EXPECT_EQ(film.DifferenceCount, 0u);
        EXPECT_GT(film.Samples.size(), 100u);
        EXPECT_GT(film.Events.size(), 0u);
        EXPECT_EQ(film.End.JumpedTicks, 0u);
        if (wantedFilm.HasFlags) EXPECT_GT(film.FlagsAway, 0u);
        if (wantedFilm.HasDamage)
        {
            EXPECT_GT(film.Damage.size(), 0u);
            EXPECT_GT(emptied, 0);
        }

        // The file gives back what went into it.
        std::istringstream stream{ film.Bytes };
        const MatchReading reading{ FileCodec::ReadMatch(stream) };
        EXPECT_EQ(reading.Problem + reading.CutReason, "");
        ASSERT_TRUE(reading.Recording.Meta && reading.Recording.End);
        EXPECT_EQ(*reading.Recording.Meta, film.Meta);
        EXPECT_EQ(*reading.Recording.End, film.End);
        EXPECT_TRUE(IsSame<MatchEventRow>(reading.Recording.Events, film.Events));
        EXPECT_TRUE(IsSame<MatchDamageRow>(reading.Recording.Damage, film.Damage));
        ASSERT_EQ(reading.Recording.Samples.size(), film.Samples.size());
        for (std::size_t index{ 0 }; index < film.Samples.size(); ++index)
        {
            const auto& got{ reading.Recording.Samples[index] };
            const MatchSample& wanted{ film.Samples[index] };
            ASSERT_EQ(got.Row.Tick, wanted.Row.Tick);
            ASSERT_EQ(got.Row.Score, wanted.Row.Score);
            ASSERT_TRUE(IsSame<MatchPlayerRow>(reading.Recording.PlayersOf(got), wanted.Players)) << got.Row.Tick;
            ASSERT_TRUE(IsSame<MatchFlagRow>(reading.Recording.FlagsOf(got), wanted.Flags)) << got.Row.Tick;
        }
    }

    if (replayed < k_Films.size()) GTEST_SKIP() << skipped;
}

TEST(MatchRowsTests, ASampleSaysWhatTheTickSays)
{
    Scene scene{ MakeScene() };
    scene.Match.TeamScores[0].Round = 2;
    scene.Match.RoundTicksRemaining = 600;
    MatchMemory memory{};
    const MatchRows rows{ RowCodec::Advance(scene.At(0), 0, memory) };

    ASSERT_TRUE(rows.IsNew && rows.IsRosterChanged && rows.Sample);
    EXPECT_EQ(rows.Sample->Row.Score, (std::array<std::int16_t, 2>{ 2, 0 }));
    EXPECT_EQ(rows.Sample->Row.RoundTicksRemaining, 600);

    ASSERT_EQ(rows.Sample->Players.size(), 2u);
    const MatchPlayerRow& one{ rows.Sample->Players[0] };
    EXPECT_EQ(one.Slot, 0);
    EXPECT_EQ(one.Bits, 7);
    EXPECT_EQ(one.Shield, 500);
    EXPECT_EQ(one.Health, 250);
    EXPECT_EQ(one.Seat, k_NoValue);
    EXPECT_EQ(one.Vehicle, k_NoHandle);
    // Its biped, not its camera.
    EXPECT_EQ(one.Position.X, 4.0f);
    EXPECT_EQ(one.Position.Z, 6.0f);
    EXPECT_EQ(one.Aim, (std::array<std::int16_t, 3>{ 32767, 0, -32767 }));

    const MatchPlayerRow& two{ rows.Sample->Players[1] };
    EXPECT_EQ(two.Shield, 3000);
    EXPECT_EQ(two.Vehicle, k_Car);
    EXPECT_EQ(two.Seat, 2);
    EXPECT_EQ(two.Position.Z, 13.0f);

    // The vehicle of the second one is not there: its origin is local, so it is no place.
    scene.BipedOf(k_BipedTwo).NodeOrigin.reset();
    MatchMemory alone{};
    const MatchRows lost{ RowCodec::Advance(scene.At(0), 0, alone) };
    ASSERT_TRUE(lost.Sample);
    EXPECT_EQ(lost.Sample->Players[1].Position.X, 0.0f);

    // The object of the biped is gone: no position, and not the one of the camera.
    scene.Objects.erase(k_BipedOne);
    MatchMemory other{};
    const MatchRows gone{ RowCodec::Advance(scene.At(0), 0, other) };
    ASSERT_TRUE(gone.Sample);
    EXPECT_EQ(gone.Sample->Players[0].Position.X, 0.0f);

    ASSERT_EQ(rows.Sample->Flags.size(), 1u);
    EXPECT_EQ(rows.Sample->Flags[0].CarrierSlot, k_NoSlot);
    EXPECT_EQ(rows.Sample->Flags[0].Position.Z, 9.0f);
    EXPECT_EQ(rows.Sample->Flags[0].Stand.Z, 8.5f);
}

TEST(MatchRowsTests, TheConnectionIsTheRawValueAlsoOneTheEnumDoesNotKnow)
{
    Scene scene{ MakeScene() };
    scene.Table.Rows[0].Connection = ConnectionState::Disconnected;
    scene.Table.Rows[1].Connection = static_cast<ConnectionState>(113);
    MatchMemory memory{};
    const MatchRows rows{ RowCodec::Advance(scene.At(0), 0, memory) };

    ASSERT_TRUE(rows.Sample);
    EXPECT_EQ(rows.Sample->Players[0].Connection, 2);
    EXPECT_EQ(rows.Sample->Players[1].Connection, 113);
}

TEST(MatchRowsTests, ADeadPlayerHasNoVitality)
{
    Scene scene{ MakeScene() };
    scene.Table.Rows[0].Body.reset();
    scene.Table.Rows[0].RespawnTicks = 300;
    MatchMemory memory{};
    const MatchRows rows{ RowCodec::Advance(scene.At(0), 0, memory) };

    ASSERT_TRUE(rows.Sample);
    const MatchPlayerRow& row{ rows.Sample->Players[0] };
    EXPECT_EQ(row.Bits, 0);
    EXPECT_EQ(row.Shield, k_NoValue);
    EXPECT_EQ(row.Health, k_NoValue);
    EXPECT_EQ(row.RespawnTicks, 300);
}

TEST(MatchRowsTests, OneSampleEverySixTicksAlsoWithLostTicks)
{
    Scene scene{ MakeScene() };
    MatchMemory memory{};
    std::vector<std::uint32_t> sampled{};
    for (const std::uint32_t tick : { 0u, 1u, 5u, 6u, 7u, 13u, 14u, 18u, 30u, 31u })
    {
        if (RowCodec::Advance(scene.At(tick), 0, memory).Sample) sampled.push_back(tick);
    }
    EXPECT_EQ(sampled, (std::vector<std::uint32_t>{ 0, 6, 13, 18, 30 }));
}

TEST(MatchRowsTests, ARepeatedTickOrARewindWritesNothingTwice)
{
    Scene scene{ MakeScene() };
    MatchMemory memory{};
    scene.AddEvent(100, Event::Kill);
    RowCodec::Advance(scene.At(100), 0, memory);

    // An event that shows up while the tick repeats waits for the next one.
    scene.AddEvent(100, Event::Death);
    EXPECT_FALSE(RowCodec::Advance(scene.At(100), 0, memory).IsNew);
    EXPECT_EQ(RowCodec::Advance(scene.At(101), 0, memory).Events.size(), 1u);

    // The events played again after a rewind are not new, the ones after it are.
    scene.AddEvent(60, Event::Kill);
    EXPECT_FALSE(RowCodec::Advance(scene.At(60), 5, memory).IsNew);
    scene.AddEvent(101, Event::Kill);
    EXPECT_FALSE(RowCodec::Advance(scene.At(101), 0, memory).IsNew);
    scene.AddEvent(102, Event::Medal);
    const MatchRows rows{ RowCodec::Advance(scene.At(102), 0, memory) };
    ASSERT_EQ(rows.Events.size(), 1u);
    EXPECT_EQ(rows.Events[0].Kind, static_cast<std::uint8_t>(Event::Medal));
    EXPECT_EQ(memory.DroppedTicks + memory.JumpedTicks, 0u);
}

TEST(MatchRowsTests, AnAttackerSlotIsWrittenWhenItChanges)
{
    Scene scene{ MakeScene() };
    MatchMemory memory{};
    EXPECT_TRUE(RowCodec::Advance(scene.At(0), 0, memory).Damage.empty());

    scene.BipedOf(k_BipedTwo).Damages = { Damage{ .Tick = 1, .Shield = 0.5f, .BipedHandle = k_BipedOne, .PlayerHandle = k_One } };
    const MatchRows first{ RowCodec::Advance(scene.At(1), 0, memory) };
    ASSERT_EQ(first.Damage.size(), 1u);
    EXPECT_EQ(first.Damage[0].Biped, k_BipedTwo);
    EXPECT_EQ(first.Damage[0].AttackerSlot, 0);
    EXPECT_EQ(first.Damage[0].ShieldFraction, 0.5f);
    EXPECT_EQ(first.Damage[0].MaxHealth, 45.0f);
    EXPECT_EQ(first.Damage[0].MaxShield, 70.0f);
    EXPECT_TRUE(RowCodec::Advance(scene.At(2), 0, memory).Damage.empty());

    // A second attacker that is no player, and the first one unchanged.
    scene.BipedOf(k_BipedTwo).Damages.push_back(Damage{ .Tick = 3, .Health = 0.1f, .BipedHandle = k_NoHandle, .PlayerHandle = k_NoHandle });
    const MatchRows second{ RowCodec::Advance(scene.At(3), 0, memory) };
    ASSERT_EQ(second.Damage.size(), 1u);
    EXPECT_EQ(second.Damage[0].AttackerSlot, k_NoSlot);

    // The shield recharges: one row at 0 for each attacker, once. The same hit again after it is a change.
    const std::vector<Damage> before{ scene.BipedOf(k_BipedTwo).Damages };
    scene.BipedOf(k_BipedTwo).Damages.clear();
    const MatchRows emptied{ RowCodec::Advance(scene.At(4), 0, memory) };
    ASSERT_EQ(emptied.Damage.size(), 2u);
    EXPECT_EQ(emptied.Damage[0].AttackerSlot, 0);
    EXPECT_EQ(emptied.Damage[1].AttackerSlot, k_NoSlot);
    for (const MatchDamageRow& row : emptied.Damage)
    {
        EXPECT_EQ(row.Tick, 4u);
        EXPECT_EQ(row.Biped, k_BipedTwo);
        EXPECT_EQ(row.HealthFraction, 0.0f);
        EXPECT_EQ(row.ShieldFraction, 0.0f);
        EXPECT_EQ(row.MaxHealth, 45.0f);
    }
    EXPECT_TRUE(RowCodec::Advance(scene.At(5), 0, memory).Damage.empty());
    scene.BipedOf(k_BipedTwo).Damages = before;
    EXPECT_EQ(RowCodec::Advance(scene.At(6), 0, memory).Damage.size(), 2u);

    // The first attacker takes the place of the other one: the other one is over, and the first one is only a change.
    scene.BipedOf(k_BipedTwo).Damages = { Damage{ .Tick = 7, .Shield = 0.2f, .BipedHandle = k_BipedOne, .PlayerHandle = k_One } };
    const MatchRows replaced{ RowCodec::Advance(scene.At(7), 0, memory) };
    ASSERT_EQ(replaced.Damage.size(), 2u);
    EXPECT_EQ(replaced.Damage[0].AttackerSlot, k_NoSlot);
    EXPECT_EQ(replaced.Damage[0].ShieldFraction, 0.0f);
    EXPECT_EQ(replaced.Damage[1].AttackerSlot, 0);
    EXPECT_EQ(replaced.Damage[1].ShieldFraction, 0.2f);
}

TEST(MatchRowsTests, APlayerThatComesBackHasAnotherSlotAndTheSameXuid)
{
    constexpr std::uint32_t k_Back{ 0xEC99'0001 };
    Scene scene{ MakeScene() };
    MatchMemory memory{};
    RowCodec::Advance(scene.At(0), 0, memory);
    EXPECT_FALSE(RowCodec::Advance(scene.At(1), 0, memory).IsRosterChanged);

    scene.Table.Rows[1].Handle = k_Back;
    scene.Raw.emplace(k_Back, AlivePlayer{ .Handle = k_Back, .Xuid = 18446744073709551615ull });
    const MatchRows rows{ RowCodec::Advance(scene.At(6), 0, memory) };
    EXPECT_TRUE(rows.IsRosterChanged);
    ASSERT_TRUE(rows.Sample);
    EXPECT_EQ(rows.Sample->Players[1].Slot, 2);

    MatchMeta meta{};
    RowCodec::FillRoster(memory, meta);
    ASSERT_EQ(meta.Players.size(), 3u);
    EXPECT_EQ(meta.Players[1].Xuid, "18446744073709551615");
    EXPECT_EQ(meta.Players[1].LastTick, 1u);
    EXPECT_EQ(meta.Players[2].Xuid, meta.Players[1].Xuid);
    EXPECT_EQ(meta.Players[2].FirstTick, 6u);
    ASSERT_EQ(meta.Teams.size(), 2u);
    EXPECT_EQ(meta.Teams[1].Name, "Blue");
}

TEST(MatchRowsTests, LostTicksDoNotMakeItIncompleteAndJumpsDo)
{
    Scene scene{ MakeScene() };
    MatchMemory memory{};
    RowCodec::Advance(scene.At(2), 0, memory);
    RowCodec::Advance(scene.At(3), 0, memory);
    // Three ticks missing, all of them lost by Artemis.
    RowCodec::Advance(scene.At(7), 3, memory);

    MatchEnd end{ RowCodec::MakeEnd(memory, "film_end", true) };
    EXPECT_TRUE(end.IsComplete);
    EXPECT_EQ(end.DroppedTicks, 5u);
    EXPECT_EQ(end.Drops, (std::vector<MatchGap>{ { .Tick = 2, .Count = 2 }, { .Tick = 7, .Count = 3 } }));
    EXPECT_FALSE(RowCodec::MakeEnd(memory, "unload", false).IsComplete);

    // Of these 92 Artemis lost two: the theater jumped the rest.
    RowCodec::Advance(scene.At(100), 2, memory);
    end = RowCodec::MakeEnd(memory, "film_end", true);
    EXPECT_FALSE(end.IsComplete);
    EXPECT_EQ(end.DroppedTicks, 7u);
    EXPECT_EQ(end.JumpedTicks, 90u);
    EXPECT_EQ(end.Jumps, (std::vector<MatchGap>{ { .Tick = 100, .Count = 90 } }));
}

TEST(MatchRowsTests, ARecordingThatStartsLateIsNotComplete)
{
    Scene scene{ MakeScene() };
    MatchMemory memory{};
    RowCodec::Advance(scene.At(5000), 0, memory);
    const MatchEnd end{ RowCodec::MakeEnd(memory, "film_end", true) };
    EXPECT_FALSE(end.IsComplete);
    EXPECT_EQ(end.FirstTick, 5000u);
    EXPECT_EQ(end.DroppedTicks, 0u);
    EXPECT_FALSE(RowCodec::MakeEnd(MatchMemory{}, "film_end", true).IsComplete);
}