#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Log.Type;
import Common.Log.System;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.Layout.Action.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import Blam.Layout.Interaction.Type;
import Blam.Layout.Game.Type;
import Blam.Layout.Snapshot.Type;
import Blam.Map.Layer;
import Blam.Map.Reader.Type;
import Blam.MapModel.Layer;
import Blam.MapModel.Definitions.Type;
import Blam.Runtime.Layer;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Player.Type;
import Blam.Runtime.Interaction.Type;
import Blam.Runtime.Game.Type;
import Tests.Support.Blam;
import Tests.Support.Log;
import std;

// Blam.Runtime (M5a, DA0189, DA0190, DA0197): the tables of the live objects, players, interactions and game, built from Snapshots made by
// hand and a tag index written by hand. No .map and no MCC. The expected values are what the code did on 2026-10-25 (M4b).

namespace
{
    using Common::Log::Type::LogLevel;
    using Common::Log::Type::LogMessage;
    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Common::Team::Type::Team;
    using Blam::Layout::Snapshot::Type::RegionId;
    using Blam::Layout::Snapshot::Type::RegionSize;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::Weapon::Weapon;
    using Common::Semantic::Type::ChargeState;
    using Blam::Runtime::Object::Type::Projectile::Projectile;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Blam::Runtime::Object::Type::Crate::Crate;
    using Blam::Runtime::Object::Type::Scenery::Scenery;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Runtime::Object::Type::BoneMatrix::BoneMatrixTable;
    using Blam::Runtime::Object::Type::DamageSection::DamageSectionTable;
    using Blam::Runtime::Player::Type::Alive::AlivePlayer;
    using Blam::Runtime::Player::Type::Alive::ConnectionState;
    using Blam::Layout::Player::Type::Traits::InfiniteAmmoMode;
    using Blam::Layout::Player::Type::Traits::RadarDisplayMode;
    using Blam::Layout::Player::Type::Traits::VehicleUseMode;
    using Blam::Layout::Player::Type::Traits::IdentityVisibility;
    using Blam::Layout::Player::Type::Traits::AbilityUsageMode;
    using Tests::Support::Blam::k_CtfCBaseTraits;
    using Tests::Support::Blam::CarrierTraits;
    using Blam::Runtime::Interaction::Type::Alive::InteractionDetail;
    using Blam::Runtime::Interaction::Type::Alive::InteractionKind;
    using Tests::Support::Blam::SyntheticTag;
    using Tests::Support::Blam::Fill;
    using Tests::Support::Blam::MakeHandle;
    using Tests::Support::Blam::OwnedObject;
    using Tests::Support::Blam::Put;
    using Tests::Support::Blam::PutObject;
    using Tests::Support::Blam::PutText;
    using Tests::Support::Blam::CaptureRegion;
    using Tests::Support::Log::CollectingSink;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_NoTick;
    using Common::Engine::Type::k_MaxLocalUsers;
    using Common::Engine::Type::k_MaxPlayers;
    using Blam::Map::Reader::Type::Magic::Tag::k_Bipd;
    using Blam::Map::Reader::Type::Magic::Tag::k_Weap;

    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace UnitOffset = Blam::Layout::Object::Type::Unit::Offset;
    namespace BipdOffset = Blam::Layout::Object::Type::Bipd::Offset;
    namespace WeapOffset = Blam::Layout::Object::Type::Weap::Offset;
    namespace ProjOffset = Blam::Layout::Object::Type::Proj::Offset;
    namespace PlayerOffset = Blam::Layout::Player::Type::Offset;
    namespace PlayerMapping = Blam::Layout::Player::Type::Mapping;
    namespace InteractionOffset = Blam::Layout::Interaction::Type::Offset;
    namespace GameOffset = Blam::Layout::Game::Type::Offset;

    using Blam::Layout::Player::Type::Size::k_Base;
    using Blam::Layout::Object::Type::Constant::k_TimeGlobalsEngineTickOffset;
    using Blam::Layout::Object::Type::Constant::k_EventGlobalsSequenceOffset;
    using Blam::Layout::Object::Type::Constant::k_EventGlobalsClientSequenceOffset;
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsSimulationTypeOffset;
    using Blam::Layout::Object::Type::Constant::k_SimulationTypeClient;

    // Bytes of every hand made datum: more than the last field of a biped.
    constexpr std::size_t k_DatumBytes{ 0x1000 };

    const std::array<std::uint32_t, 2> k_Groups{ k_Bipd, k_Weap };

    constexpr std::string_view k_SpartanName{ "objects\\characters\\spartans\\spartans" };
    constexpr std::string_view k_RifleName{ "objects\\weapons\\rifle\\assault_rifle\\assault_rifle" };

    const std::array<SyntheticTag, 2> k_Tags{ {
        { .Group = 0, .Salt = 0xE000, .Name = k_SpartanName },
        { .Group = 1, .Salt = 0xE001, .Name = k_RifleName },
    } };

    const std::uint32_t k_SpartanTag{ MakeHandle(0xE000, 0) };
    const std::uint32_t k_RifleTag{ MakeHandle(0xE001, 1) };

    const std::uint32_t k_BipedHandle{ MakeHandle(0xEC01, 3) };
    const std::uint32_t k_WeaponHandle{ MakeHandle(0xEC02, 4) };

    template <typename T>
    concept HasAddress = requires(const T& value) { value.Address; };
    template <typename T>
    concept HasBaseAddress = requires(const T& value) { value.BaseAddress; };
    template <typename T>
    concept HasBase = requires(const T& value) { value.Base; };

    // return: A live object of the kind with the tag, zero filled, without parent nor placement.
    auto MakeObject(std::uint32_t handle, ObjectKind kind, std::uint32_t tagHandle) -> OwnedObject
    {
        OwnedObject object{};
        object.Handle = handle;
        object.Address = 0x7FF100000000 + (static_cast<std::uintptr_t>(handle & 0xFFFF) * k_DatumBytes);
        object.KindId = static_cast<std::uint8_t>(kind);
        object.Bytes.assign(k_DatumBytes, 0);

        Put(object.Bytes, ObjeOffset::k_TagHandle, tagHandle);
        Put(object.Bytes, ObjeOffset::k_ParentHandle, k_NoHandle);
        Put(object.Bytes, ObjeOffset::k_VariantPlacementIndex, std::uint16_t{ 0xFFFF });

        return object;
    }

    // return: A biped whose four damage slots are empty, at (10, 20, 30) looking along +Y with +Z up.
    auto MakeBiped() -> OwnedObject
    {
        OwnedObject biped{ MakeObject(k_BipedHandle, ObjectKind::Biped, k_SpartanTag) };

        Put(biped.Bytes, ObjeOffset::k_Origin, Vec3{ 10.0f, 20.0f, 30.0f });
        Put(biped.Bytes, ObjeOffset::k_Forward, Vec3{ 0.0f, 1.0f, 0.0f });
        Put(biped.Bytes, ObjeOffset::k_Up, Vec3{ 0.0f, 0.0f, 1.0f });

        const std::size_t slotStride{ UnitOffset::k_Damage1Tick - UnitOffset::k_Damage0Tick };
        for (std::size_t slot{ 0 }; slot < 4; ++slot)
        {
            Put(biped.Bytes, UnitOffset::k_Damage0Tick + (slot * slotStride), k_NoTick);
        }

        return biped;
    }

    // return: A snapshot with the object table found and these objects.
    auto WithObjects(std::initializer_list<OwnedObject> objects) -> Snapshot
    {
        Snapshot snapshot{};
        snapshot.HasThreadContext = true;
        snapshot.HasObjectTable = true;
        for (const OwnedObject& object : objects)
        {
            PutObject(snapshot, object);
        }
        return snapshot;
    }

    // Writes a player in the slot of the player array: salt, connection state and the rest zero.
    auto PutPlayer(std::vector<std::uint8_t>& players, std::size_t index, std::uint16_t salt, ConnectionState state) -> std::size_t
    {
        const std::size_t entry{ index * k_Base };
        Put(players, entry + PlayerOffset::k_Handle, salt);
        Put(players, entry + PlayerOffset::k_ConnectionState, state);
        return entry;
    }

    // Captures the player mapping with no player bound to any input user nor output view.
    auto CaptureEmptyMapping(Snapshot& snapshot) -> std::vector<std::uint8_t>&
    {
        std::vector<std::uint8_t>& mapping{ CaptureRegion(snapshot, RegionId::PlayerMapping, RegionSize(RegionId::PlayerMapping)) };
        for (std::size_t index{ 0 }; index < k_MaxPlayers; ++index)
        {
            Put(mapping, PlayerMapping::k_PlayerInputUser + (index * PlayerMapping::k_EntryStride), std::int32_t{ -1 });
        }
        for (std::size_t view{ 0 }; view < k_MaxLocalUsers; ++view)
        {
            Put(mapping, PlayerMapping::k_OutputUserPlayer + (view * PlayerMapping::k_EntryStride), k_NoHandle);
        }
        return mapping;
    }

    // An event of the ring as the engine writes it.
    struct RingEvent
    {
        std::uint32_t Sequence{};
        std::uint32_t Key{};
        std::uint32_t GameTick{};
        std::uint32_t CausePlayer{};
        std::uint32_t EffectObject{};
        std::uint8_t Modifier{};
    };

    auto PutEvent(std::vector<std::uint8_t>& events, const RingEvent& event, std::uint32_t storedSequence) -> void
    {
        const std::size_t entry{ GameOffset::k_EventRing + ((event.Sequence % GameOffset::k_EventRingSlots) * GameOffset::k_EventEntrySize) };
        Put(events, entry + GameOffset::k_EntryKey, event.Key);
        Put(events, entry + GameOffset::k_EntrySequence, storedSequence);
        Put(events, entry + GameOffset::k_EntryGameTick, event.GameTick);
        Put(events, entry + GameOffset::k_EntryData + GameOffset::k_DataCausePlayer, event.CausePlayer);
        Put(events, entry + GameOffset::k_EntryData + GameOffset::k_DataEffectObject, event.EffectObject);
        Put(events, entry + GameOffset::k_EntryData + GameOffset::k_DataModifier, event.Modifier);
    }

    // A snapshot of a running game with the event ring holding the sequences first..last (last is the newest).
    auto WithEvents(std::uint32_t first, std::uint32_t last) -> Snapshot
    {
        Snapshot snapshot{};
        snapshot.HasThreadContext = true;
        CaptureRegion(snapshot, RegionId::TimeGlobals, RegionSize(RegionId::TimeGlobals));
        CaptureRegion(snapshot, RegionId::GameEngineGlobals, RegionSize(RegionId::GameEngineGlobals));

        std::vector<std::uint8_t>& events{ CaptureRegion(snapshot, RegionId::EventGlobals, RegionSize(RegionId::EventGlobals)) };
        Put(events, k_EventGlobalsSequenceOffset, last);
        for (std::uint32_t sequence{ first }; sequence <= last && sequence != 0; ++sequence)
        {
            PutEvent(events, RingEvent{ .Sequence = sequence, .Key = 0x100 + sequence, .GameTick = 1000 + sequence },
                sequence % GameOffset::k_EventRingSlots);
        }

        return snapshot;
    }

    // return: A snapshot of a client whose ring got to last and holds only the given sequences. The other entries are zero.
    auto WithClientEvents(std::initializer_list<std::uint32_t> sequences, std::uint32_t last) -> Snapshot
    {
        Snapshot snapshot{ WithEvents(1, 0) };
        CaptureRegion(snapshot, RegionId::GameGlobals, RegionSize(RegionId::GameGlobals))[k_GameGlobalsSimulationTypeOffset] = k_SimulationTypeClient;

        std::vector<std::uint8_t>& events{ snapshot.Regions[static_cast<std::size_t>(RegionId::EventGlobals)].Bytes };
        Put(events, k_EventGlobalsClientSequenceOffset, last);
        for (const std::uint32_t sequence : sequences)
        {
            PutEvent(events, RingEvent{ .Sequence = sequence, .Key = 0x100 + sequence, .GameTick = 1000 + sequence },
                sequence % GameOffset::k_EventRingSlots);
        }

        return snapshot;
    }

    // Blam::Runtime::Layer over a real Blam::Map::Layer and Blam::MapModel::Layer whose tag index is written by hand (DA0197).
    class RuntimeTests : public ::testing::Test
    {
    protected:
        auto SetUp() -> void override
        {
            Fill(m_Map.m_TagIndexStore, k_Groups, k_Tags);
            m_Map.m_FileStore.SetLoaded(true);
        }

        auto CountOf(LogLevel level, std::string_view tag, std::string_view message) const -> std::size_t
        {
            const LogMessage expected{ .Level = level, .Tag = std::string{ tag }, .Message = std::string{ message } };
            return static_cast<std::size_t>(std::ranges::count(m_Sink.m_Messages, expected));
        }

        auto UpdateObjects(const Snapshot& snapshot) -> std::shared_ptr<const Blam::Runtime::Object::Type::Alive::ObjectTable>
        {
            m_Tables.m_ObjectService.UpdateObjectTable(snapshot);
            return m_Tables.m_ObjectStore.Acquire();
        }

        auto UpdatePlayers(const Snapshot& snapshot) -> std::shared_ptr<const Blam::Runtime::Player::Type::Alive::PlayerTable>
        {
            m_Tables.m_PlayerService.UpdatePlayerTable(snapshot);
            return m_Tables.m_PlayerStore.Acquire();
        }

        auto UpdateGame(const Snapshot& snapshot) -> std::shared_ptr<const Blam::Runtime::Game::Type::Alive::AliveGame>
        {
            m_Tables.m_GameService.Update(snapshot);
            return m_Tables.m_GameStore.Acquire();
        }

        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        Blam::Map::Layer m_Map{ m_Log };
        Blam::MapModel::Layer m_Resolved{ m_Log, m_Map };
        Blam::Runtime::Layer m_Tables{ m_Log, m_Resolved };
    };
}

// --- DA0190: no address of the process in the tables ---

TEST(RuntimeTypesTest, TablesHoldNoProcessAddress)
{
    EXPECT_FALSE(HasAddress<AliveObject>);
    EXPECT_FALSE(HasAddress<AlivePlayer>);
    EXPECT_FALSE(HasBaseAddress<BoneMatrixTable>);
    EXPECT_FALSE(HasBaseAddress<DamageSectionTable>);
    EXPECT_FALSE(HasBase<Vehicle>);
    EXPECT_FALSE(HasBase<Crate>);
    EXPECT_FALSE(HasBase<Scenery>);
}

// --- Objects ---

TEST_F(RuntimeTests, ObjectsNeedTheObjectTable)
{
    Snapshot snapshot{ WithObjects({ MakeBiped() }) };
    snapshot.HasObjectTable = false;

    EXPECT_EQ(this->UpdateObjects(snapshot), nullptr);
}

TEST_F(RuntimeTests, ObjectWithAResolvedTagIsAdded)
{
    const auto table{ this->UpdateObjects(WithObjects({ MakeBiped(), MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) })) };
    ASSERT_NE(table, nullptr);
    ASSERT_EQ(table->size(), 2u);

    const AliveObject& biped{ table->at(k_BipedHandle) };
    EXPECT_EQ(biped.Handle, k_BipedHandle);
    EXPECT_EQ(biped.DatumIndex, k_SpartanTag);
    EXPECT_EQ(biped.FourCC, "bipd");
    EXPECT_EQ(biped.TagName, k_SpartanName);
    EXPECT_EQ(biped.Profile.ObjectKind, ObjectKind::Biped);
    EXPECT_FALSE(biped.Profile.HasColl);
    EXPECT_NE(std::get_if<Biped>(&biped.Specific), nullptr);

    const AliveObject& weapon{ table->at(k_WeaponHandle) };
    EXPECT_EQ(weapon.FourCC, "weap");
    EXPECT_EQ(weapon.TagName, k_RifleName);
    EXPECT_EQ(weapon.Profile.ObjectKind, ObjectKind::Weapon);
    EXPECT_NE(std::get_if<Weapon>(&weapon.Specific), nullptr);

    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 0u);
}

TEST_F(RuntimeTests, ObjectWithAnUnknownTagIsLeftOut)
{
    // Salt of the rifle with the index of the spartan: the resolver rejects it with a warning.
    const auto table{ this->UpdateObjects(WithObjects({ MakeObject(k_WeaponHandle, ObjectKind::Weapon, MakeHandle(0xE001, 0)) })) };
    ASSERT_NE(table, nullptr);
    EXPECT_TRUE(table->empty());
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 1u);
}

TEST_F(RuntimeTests, BipedFieldsComeFromTheDatum)
{
    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, ObjeOffset::k_LinearVelocity, Vec3{ 1.0f, 2.0f, 3.0f });
    Put(raw.Bytes, UnitOffset::k_TicksAlive, std::uint32_t{ 1234 });
    Put(raw.Bytes, UnitOffset::k_CurrentAim, Vec3{ 0.6f, 0.8f, 0.0f });
    Put(raw.Bytes, UnitOffset::k_PrimaryWeaponHandle, k_WeaponHandle);
    Put(raw.Bytes, UnitOffset::k_SecondaryWeaponHandle, MakeHandle(0xEC05, 7));
    Put(raw.Bytes, UnitOffset::k_ActiveWeaponSlot, std::uint8_t{ 1 });
    Put(raw.Bytes, UnitOffset::k_FragGrenadeCount, std::uint8_t{ 2 });
    Put(raw.Bytes, UnitOffset::k_PlasmaGrenadeCount, std::uint8_t{ 1 });
    Put(raw.Bytes, UnitOffset::k_Damage0Tick, std::uint32_t{ 900 });
    Put(raw.Bytes, UnitOffset::k_Damage0Health, 0.25f);
    Put(raw.Bytes, UnitOffset::k_Damage0Shield, 0.5f);
    Put(raw.Bytes, UnitOffset::k_Damage0BipedHandle, MakeHandle(0xEC06, 8));
    Put(raw.Bytes, UnitOffset::k_Damage0PlayerHandle, MakeHandle(0xE001, 1));
    Put(raw.Bytes, UnitOffset::k_Damage0ReportingType, std::uint16_t{ 3 });
    Put(raw.Bytes, UnitOffset::k_LastDamageTick, std::uint32_t{ 900 });
    Put(raw.Bytes, ObjeOffset::k_LastUpdateTick, std::uint32_t{ 960 });

    const auto table{ this->UpdateObjects(WithObjects({ raw })) };
    ASSERT_NE(table, nullptr);
    const AliveObject& object{ table->at(k_BipedHandle) };

    EXPECT_FLOAT_EQ(object.Origin.X, 10.0f);
    EXPECT_FLOAT_EQ(object.Origin.Z, 30.0f);
    EXPECT_FLOAT_EQ(object.LinearVelocity.Y, 2.0f);

    const Biped* biped{ std::get_if<Biped>(&object.Specific) };
    ASSERT_NE(biped, nullptr);
    EXPECT_EQ(biped->TicksAlive, 1234u);
    EXPECT_FLOAT_EQ(biped->Aim.Y, 0.8f);
    EXPECT_EQ(biped->PrimaryWeaponHandle, k_WeaponHandle);
    EXPECT_EQ(biped->SecondaryWeaponHandle, MakeHandle(0xEC05, 7));
    // Slot 1 is the secondary weapon.
    EXPECT_EQ(biped->EquippedWeaponHandle, MakeHandle(0xEC05, 7));
    EXPECT_EQ(biped->FragGrenades, 2);
    EXPECT_EQ(biped->PlasmaGrenades, 1);

    ASSERT_EQ(biped->Damages.size(), 1u);
    EXPECT_EQ(biped->Damages[0].Tick, 900u);
    EXPECT_FLOAT_EQ(biped->Damages[0].Health, 0.25f);
    EXPECT_FLOAT_EQ(biped->Damages[0].Shield, 0.5f);
    EXPECT_EQ(biped->Damages[0].BipedHandle, MakeHandle(0xEC06, 8));
    EXPECT_EQ(biped->Damages[0].PlayerHandle, MakeHandle(0xE001, 1));
    EXPECT_EQ(static_cast<std::uint16_t>(biped->Damages[0].ReportingType), 3);

    EXPECT_EQ(biped->LastDamageTick, 900u);
    ASSERT_TRUE(biped->TicksSinceDamage.has_value());
    EXPECT_EQ(*biped->TicksSinceDamage, 60u);
}

TEST_F(RuntimeTests, BipedGroundAndCrouchComeFromTheDatum)
{
    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, UnitOffset::k_CrouchFraction, 0.5f);
    Put(raw.Bytes, BipdOffset::k_ContactMaterial, std::uint16_t{ 121 });
    Put(raw.Bytes, BipdOffset::k_OnStructure, std::uint8_t{ 1 });

    const auto table{ this->UpdateObjects(WithObjects({ raw })) };
    ASSERT_NE(table, nullptr);
    const Biped* biped{ std::get_if<Biped>(&table->at(k_BipedHandle).Specific) };
    ASSERT_NE(biped, nullptr);
    EXPECT_FLOAT_EQ(biped->CrouchFraction, 0.5f);
    EXPECT_EQ(biped->ContactMaterial, 121u);
    EXPECT_TRUE(biped->OnStructure);
}

TEST_F(RuntimeTests, ObjectIsInPhantomWhenBit16OfTheSecondFlagsIsSet)
{
    OwnedObject inside{ MakeBiped() };
    Put(inside.Bytes, ObjeOffset::k_ObjectFlags2, std::uint32_t{ 0x18100 });
    OwnedObject outside{ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) };
    Put(outside.Bytes, ObjeOffset::k_ObjectFlags2, std::uint32_t{ 0x8100 });

    const auto table{ this->UpdateObjects(WithObjects({ inside, outside })) };
    ASSERT_NE(table, nullptr);
    EXPECT_TRUE(table->at(k_BipedHandle).IsInPhantom);
    EXPECT_FALSE(table->at(k_WeaponHandle).IsInPhantom);
}

TEST_F(RuntimeTests, WeaponInAVehicleSlotIsNotEquipped)
{
    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, UnitOffset::k_PrimaryWeaponHandle, k_WeaponHandle);
    // note: The engine writes 0xFF in a vehicle, where it hides the weapons.
    Put(raw.Bytes, UnitOffset::k_ActiveWeaponSlot, std::uint8_t{ 0xFF });

    const auto table{ this->UpdateObjects(WithObjects({ raw })) };
    ASSERT_NE(table, nullptr);
    const Biped* biped{ std::get_if<Biped>(&table->at(k_BipedHandle).Specific) };
    ASSERT_NE(biped, nullptr);
    EXPECT_EQ(biped->EquippedWeaponHandle, k_NoHandle);
}

TEST_F(RuntimeTests, ABipedInASeatIsPlacedThroughTheNodeOfItsParent)
{
    constexpr std::size_t k_BonesOffset{ k_DatumBytes - (2 * sizeof(BoneMatrix)) };
    OwnedObject parent{ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) };
    Put(parent.Bytes, ObjeOffset::k_Origin, Vec3{ 100.0f, 0.0f, 0.0f });
    Put(parent.Bytes, ObjeOffset::k_Forward, Vec3{ 1.0f, 0.0f, 0.0f });
    Put(parent.Bytes, ObjeOffset::k_Up, Vec3{ 0.0f, 0.0f, 1.0f });
    Put(parent.Bytes, ObjeOffset::k_NodeMatricesSize, static_cast<std::uint16_t>(2 * sizeof(BoneMatrix)));
    Put(parent.Bytes, ObjeOffset::k_NodeMatricesOffset, static_cast<std::uint16_t>(k_BonesOffset));
    // The node 1 looks along +Y, one unit above the origin of the parent.
    Put(parent.Bytes, k_BonesOffset + sizeof(BoneMatrix),
        BoneMatrix{ .Scale = 1.0f, .Rotation = { 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { 100.0f, 0.0f, 1.0f } });

    OwnedObject rider{ MakeBiped() };
    Put(rider.Bytes, ObjeOffset::k_ParentHandle, k_WeaponHandle);
    Put(rider.Bytes, ObjeOffset::k_ParentNodeIndex, std::int8_t{ 1 });
    Put(rider.Bytes, ObjeOffset::k_Origin, Vec3{ 1.0f, 2.0f, 3.0f });

    const auto seated{ this->UpdateObjects(WithObjects({ parent, rider })) };
    ASSERT_NE(seated, nullptr);
    const auto origin{ std::get<Biped>(seated->at(k_BipedHandle).Specific).NodeOrigin };
    ASSERT_TRUE(origin);
    EXPECT_FLOAT_EQ(origin->X, 98.0f);
    EXPECT_FLOAT_EQ(origin->Y, 1.0f);
    EXPECT_FLOAT_EQ(origin->Z, 4.0f);
    // The parent moves and the datum of the biped stays.
    Put(parent.Bytes, k_BonesOffset + sizeof(BoneMatrix),
        BoneMatrix{ .Scale = 1.0f, .Rotation = { 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { 200.0f, 0.0f, 1.0f } });
    const auto moved{ this->UpdateObjects(WithObjects({ parent, rider })) };
    ASSERT_TRUE(std::get<Biped>(moved->at(k_BipedHandle).Specific).NodeOrigin);
    EXPECT_FLOAT_EQ(std::get<Biped>(moved->at(k_BipedHandle).Specific).NodeOrigin->X, 198.0f);

    // A node the parent does not have, and no parent.
    Put(rider.Bytes, ObjeOffset::k_ParentNodeIndex, std::int8_t{ 2 });
    EXPECT_FALSE(std::get<Biped>(this->UpdateObjects(WithObjects({ parent, rider }))->at(k_BipedHandle).Specific).NodeOrigin);
    EXPECT_FALSE(std::get<Biped>(this->UpdateObjects(WithObjects({ MakeBiped() }))->at(k_BipedHandle).Specific).NodeOrigin);
}

TEST_F(RuntimeTests, ParentedObjectIsPlacedThroughItsParent)
{
    OwnedObject weapon{ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) };
    Put(weapon.Bytes, ObjeOffset::k_ParentHandle, k_BipedHandle);
    Put(weapon.Bytes, ObjeOffset::k_Origin, Vec3{ 1.0f, 2.0f, 3.0f });

    const auto table{ this->UpdateObjects(WithObjects({ MakeBiped(), weapon })) };
    ASSERT_NE(table, nullptr);

    // The parent looks along +Y with +Z up, so its left is -X: local (1, 2, 3) is world (10 - 2, 20 + 1, 30 + 3).
    const AliveObject& child{ table->at(k_WeaponHandle) };
    EXPECT_EQ(child.ParentHandle, k_BipedHandle);
    EXPECT_FLOAT_EQ(child.Origin.X, 1.0f);
    EXPECT_FLOAT_EQ(child.WorldOrigin.X, 8.0f);
    EXPECT_FLOAT_EQ(child.WorldOrigin.Y, 21.0f);
    EXPECT_FLOAT_EQ(child.WorldOrigin.Z, 33.0f);

    const AliveObject& parent{ table->at(k_BipedHandle) };
    EXPECT_FLOAT_EQ(parent.WorldOrigin.X, 10.0f);
    EXPECT_FLOAT_EQ(parent.WorldOrigin.Y, 20.0f);
    EXPECT_FLOAT_EQ(parent.WorldOrigin.Z, 30.0f);
}

TEST_F(RuntimeTests, WeaponFieldsComeFromTheDatum)
{
    OwnedObject raw{ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) };
    Put(raw.Bytes, WeapOffset::k_TotalHeat, 0.5f);
    Put(raw.Bytes, WeapOffset::k_TotalEnergy, 0.25f);
    Put(raw.Bytes, WeapOffset::k_Magazine0TotalAmmo, std::uint16_t{ 96 });
    Put(raw.Bytes, WeapOffset::k_Magazine0CurrentAmmo, std::uint16_t{ 32 });
    Put(raw.Bytes, WeapOffset::k_Magazine1TotalAmmo, std::uint16_t{ 7 });
    Put(raw.Bytes, WeapOffset::k_Magazine1CurrentAmmo, std::uint16_t{ 3 });
    Put(raw.Bytes, WeapOffset::k_BusyTimer, std::uint16_t{ 70 });
    Put(raw.Bytes, WeapOffset::k_Magazine0ReloadState, std::uint16_t{ 1 });
    Put(raw.Bytes, WeapOffset::k_Trigger0ChargeState, std::uint8_t{ 1 });
    Put(raw.Bytes, WeapOffset::k_IsTracking, std::uint8_t{ 1 });
    Put(raw.Bytes, WeapOffset::k_TrackedObjectHandle, k_BipedHandle);
    Put(raw.Bytes, WeapOffset::k_TrackingState, std::uint32_t{ 2 });

    const auto table{ this->UpdateObjects(WithObjects({ raw })) };
    ASSERT_NE(table, nullptr);
    const Weapon* weapon{ std::get_if<Weapon>(&table->at(k_WeaponHandle).Specific) };
    ASSERT_NE(weapon, nullptr);

    EXPECT_FLOAT_EQ(weapon->TotalHeat, 0.5f);
    // The engine stores the energy used: the table holds what is left.
    EXPECT_FLOAT_EQ(weapon->TotalEnergy, 0.75f);
    EXPECT_EQ(weapon->Magazines[0].Reserve, 96);
    EXPECT_EQ(weapon->Magazines[0].Loaded, 32);
    EXPECT_EQ(weapon->Magazines[1].Reserve, 7);
    EXPECT_EQ(weapon->Magazines[1].Loaded, 3);
    EXPECT_EQ(weapon->BusyTimer, 70);
    EXPECT_EQ(weapon->Magazine0ReloadState, 1);
    EXPECT_EQ(weapon->ChargeState, ChargeState::Charging);
    EXPECT_EQ(weapon->IsTracking, 1);
    EXPECT_EQ(weapon->TrackedObject, k_BipedHandle);
    EXPECT_EQ(weapon->TrackingState, 2u);
}

TEST_F(RuntimeTests, WeaponWithoutTargetHasNoTrackedObjectAndStateZero)
{
    OwnedObject raw{ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) };
    Put(raw.Bytes, WeapOffset::k_TrackedObjectHandle, k_NoHandle);

    const auto table{ this->UpdateObjects(WithObjects({ raw })) };
    ASSERT_NE(table, nullptr);
    const Weapon* weapon{ std::get_if<Weapon>(&table->at(k_WeaponHandle).Specific) };
    ASSERT_NE(weapon, nullptr);

    EXPECT_EQ(weapon->IsTracking, 0);
    EXPECT_EQ(weapon->TrackedObject, k_NoHandle);
    EXPECT_EQ(weapon->TrackingState, 0u);
}

TEST_F(RuntimeTests, OverheatedIsBitOneOfTheWeaponFlagsWhateverTheOtherBits)
{
    struct Case
    {
        std::uint16_t Flags;
        std::uint8_t Expected;
    };
    // Venting (bit 1), cooling (bit 2) and both, each alone and with the ready bits (4 and 5, 0x30 on every idle weapon), then the ready
    // bits alone, the neighbours of the two bits (0 and 3) and none.
    const std::array<Case, 10> cases{ {
        { 0x0002, 1 }, { 0x0004, 1 }, { 0x0006, 1 }, { 0x0032, 1 }, { 0x0034, 1 },
        { 0x0030, 0 }, { 0x0001, 0 }, { 0x0008, 0 }, { 0x0000, 0 }, { 0x0031, 0 },
    } };

    for (const Case& c : cases)
    {
        OwnedObject raw{ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) };
        Put(raw.Bytes, WeapOffset::k_WeaponFlags, c.Flags);
        // The engine keeps the state with the heat below the threshold: the heat does not decide it.
        Put(raw.Bytes, WeapOffset::k_TotalHeat, 0.1f);

        const auto table{ this->UpdateObjects(WithObjects({ raw })) };
        ASSERT_NE(table, nullptr);
        const Weapon* weapon{ std::get_if<Weapon>(&table->at(k_WeaponHandle).Specific) };
        ASSERT_NE(weapon, nullptr);
        EXPECT_EQ(weapon->IsOverheated, c.Expected) << "flags " << c.Flags;
    }
}

TEST_F(RuntimeTests, ProjectileOwnersShooterRootAndParentNodeComeFromTheDatum)
{
    const std::uint32_t projectileHandle{ MakeHandle(0xEC03, 5) };
    const std::uint32_t playerHandle{ MakeHandle(0xEC04, 0) };
    const std::uint32_t vehicleHandle{ MakeHandle(0xEC05, 6) };

    // Fired from a vehicle seat and stuck to node 7 of its victim: the shooter root is the vehicle, not the biped.
    OwnedObject raw{ MakeObject(projectileHandle, ObjectKind::Projectile, k_RifleTag) };
    Put(raw.Bytes, ObjeOffset::k_OwnerPlayerHandle, playerHandle);
    Put(raw.Bytes, ObjeOffset::k_OwnerBipedHandle, k_BipedHandle);
    Put(raw.Bytes, ProjOffset::k_ShooterRootHandle, vehicleHandle);
    Put(raw.Bytes, ObjeOffset::k_ParentHandle, k_WeaponHandle);
    Put(raw.Bytes, ObjeOffset::k_ParentNodeIndex, std::int8_t{ 7 });

    // In flight: no parent, node -1.
    OwnedObject flying{ MakeObject(MakeHandle(0xEC03, 6), ObjectKind::Projectile, k_RifleTag) };
    Put(flying.Bytes, ObjeOffset::k_OwnerPlayerHandle, k_NoHandle);
    Put(flying.Bytes, ObjeOffset::k_OwnerBipedHandle, k_NoHandle);
    Put(flying.Bytes, ProjOffset::k_ShooterRootHandle, k_NoHandle);
    Put(flying.Bytes, ObjeOffset::k_ParentNodeIndex, std::int8_t{ -1 });

    const auto table{ this->UpdateObjects(WithObjects({ raw, flying })) };
    ASSERT_NE(table, nullptr);

    const Projectile* stuck{ std::get_if<Projectile>(&table->at(projectileHandle).Specific) };
    ASSERT_NE(stuck, nullptr);
    EXPECT_EQ(stuck->OwnerPlayer, playerHandle);
    EXPECT_EQ(stuck->OwnerBiped, k_BipedHandle);
    EXPECT_EQ(stuck->ShooterRoot, vehicleHandle);
    EXPECT_NE(stuck->ShooterRoot, stuck->OwnerBiped);
    EXPECT_EQ(stuck->ParentNode, 7);

    const Projectile* inFlight{ std::get_if<Projectile>(&table->at(MakeHandle(0xEC03, 6)).Specific) };
    ASSERT_NE(inFlight, nullptr);
    EXPECT_EQ(inFlight->OwnerPlayer, k_NoHandle);
    EXPECT_EQ(inFlight->OwnerBiped, k_NoHandle);
    EXPECT_EQ(inFlight->ShooterRoot, k_NoHandle);
    EXPECT_EQ(inFlight->ParentNode, -1);
}

TEST_F(RuntimeTests, BoneMatricesAreCopiedForThisTickOnly)
{
    constexpr std::uint16_t k_BonesOffset{ 0xE80 };

    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesSize, static_cast<std::uint16_t>(2 * sizeof(BoneMatrix)));
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesOffset, k_BonesOffset);

    BoneMatrix first{};
    first.Scale = 1.0f;
    first.Translation = { 1.0f, 2.0f, 3.0f };
    BoneMatrix second{};
    second.Scale = 2.0f;
    Put(raw.Bytes, k_BonesOffset, first);
    Put(raw.Bytes, k_BonesOffset + sizeof(BoneMatrix), second);

    this->UpdateObjects(WithObjects({ raw }));
    const BoneMatrixTable* bones{ m_Tables.m_BoneMatricesStore.Get(k_BipedHandle) };
    ASSERT_NE(bones, nullptr);
    ASSERT_EQ(bones->Matrices.size(), 2u);
    EXPECT_FLOAT_EQ(bones->Matrices[0].Translation[2], 3.0f);
    EXPECT_FLOAT_EQ(bones->Matrices[1].Scale, 2.0f);

    // The next tick without bones leaves nothing behind.
    this->UpdateObjects(WithObjects({ MakeBiped() }));
    EXPECT_EQ(m_Tables.m_BoneMatricesStore.Get(k_BipedHandle), nullptr);
}

TEST_F(RuntimeTests, CleanObjectKeepsItsRowAndItsBoneAndDamageTables)
{
    constexpr std::uint16_t k_BonesOffset{ 0xE80 };
    constexpr std::uint16_t k_RegionsOffset{ 0xF00 };

    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesSize, static_cast<std::uint16_t>(sizeof(BoneMatrix)));
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesOffset, k_BonesOffset);
    Put(raw.Bytes, ObjeOffset::k_RegionStateSize, std::uint16_t{ 4 });
    Put(raw.Bytes, ObjeOffset::k_RegionStateOffset, k_RegionsOffset);
    Put(raw.Bytes, k_RegionsOffset, std::uint32_t{ 0xA1B2C3D4 });
    BoneMatrix bone{};
    bone.Scale = 3.0f;
    Put(raw.Bytes, k_BonesOffset, bone);

    this->UpdateObjects(WithObjects({ raw }));
    const BoneMatrixTable* bonesBefore{ m_Tables.m_BoneMatricesStore.Get(k_BipedHandle) };
    const DamageSectionTable* damageBefore{ m_Tables.m_DamageSectionsStore.Get(k_BipedHandle) };
    ASSERT_NE(bonesBefore, nullptr);
    ASSERT_NE(damageBefore, nullptr);

    for (int tick{ 0 }; tick < 3; ++tick)
    {
        const auto table{ this->UpdateObjects(WithObjects({ raw })) };
        ASSERT_NE(table, nullptr);
        EXPECT_FLOAT_EQ(table->at(k_BipedHandle).Origin.Z, 30.0f);
        EXPECT_FLOAT_EQ(table->at(k_BipedHandle).WorldOrigin.Z, 30.0f);

        const BoneMatrixTable* bones{ m_Tables.m_BoneMatricesStore.Get(k_BipedHandle) };
        const DamageSectionTable* damage{ m_Tables.m_DamageSectionsStore.Get(k_BipedHandle) };
        ASSERT_NE(bones, nullptr);
        ASSERT_NE(damage, nullptr);
        ASSERT_EQ(bones->Matrices.size(), 1u);
        EXPECT_FLOAT_EQ(bones->Matrices[0].Scale, 3.0f);
        ASSERT_EQ(damage->Regions.Bytes.size(), 4u);
        EXPECT_EQ(damage->Regions.Bytes[0], 0xD4);
    }
}

TEST_F(RuntimeTests, ChangedByteInTheBoneZoneReadsTheBonesAgain)
{
    constexpr std::uint16_t k_BonesOffset{ 0xE80 };

    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesSize, static_cast<std::uint16_t>(sizeof(BoneMatrix)));
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesOffset, k_BonesOffset);
    BoneMatrix bone{};
    bone.Scale = 1.0f;
    Put(raw.Bytes, k_BonesOffset, bone);

    this->UpdateObjects(WithObjects({ raw }));
    this->UpdateObjects(WithObjects({ raw }));
    ASSERT_NE(m_Tables.m_BoneMatricesStore.Get(k_BipedHandle), nullptr);

    bone.Scale = 5.0f;
    Put(raw.Bytes, k_BonesOffset, bone);
    this->UpdateObjects(WithObjects({ raw }));

    const BoneMatrixTable* bones{ m_Tables.m_BoneMatricesStore.Get(k_BipedHandle) };
    ASSERT_NE(bones, nullptr);
    ASSERT_EQ(bones->Matrices.size(), 1u);
    EXPECT_FLOAT_EQ(bones->Matrices[0].Scale, 5.0f);
}

TEST_F(RuntimeTests, SlotReusedUnderAnotherSaltIsANewObject)
{
    constexpr std::uint16_t k_BonesOffset{ 0xE80 };
    const std::uint32_t reused{ MakeHandle(0xEC09, 3) };

    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesSize, static_cast<std::uint16_t>(sizeof(BoneMatrix)));
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesOffset, k_BonesOffset);
    this->UpdateObjects(WithObjects({ raw }));
    ASSERT_NE(m_Tables.m_BoneMatricesStore.Get(k_BipedHandle), nullptr);

    // The same bytes in the same slot, with another salt: the old object died and a new one took the slot.
    OwnedObject other{ raw };
    other.Handle = reused;
    const auto table{ this->UpdateObjects(WithObjects({ other })) };
    ASSERT_NE(table, nullptr);
    EXPECT_EQ(table->size(), 1u);
    EXPECT_TRUE(table->contains(reused));
    EXPECT_FALSE(table->contains(k_BipedHandle));
    EXPECT_NE(m_Tables.m_BoneMatricesStore.Get(reused), nullptr);
    EXPECT_EQ(m_Tables.m_BoneMatricesStore.Get(k_BipedHandle), nullptr);
    EXPECT_FLOAT_EQ(table->at(reused).Origin.X, 10.0f);
}

TEST_F(RuntimeTests, DeadObjectLosesItsTablesAndComesBackNew)
{
    constexpr std::uint16_t k_BonesOffset{ 0xE80 };

    OwnedObject raw{ MakeBiped() };
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesSize, static_cast<std::uint16_t>(sizeof(BoneMatrix)));
    Put(raw.Bytes, ObjeOffset::k_NodeMatricesOffset, k_BonesOffset);
    this->UpdateObjects(WithObjects({ raw }));
    this->UpdateObjects(WithObjects({ raw }));
    ASSERT_NE(m_Tables.m_BoneMatricesStore.Get(k_BipedHandle), nullptr);

    const auto gone{ this->UpdateObjects(WithObjects({ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) })) };
    ASSERT_NE(gone, nullptr);
    EXPECT_FALSE(gone->contains(k_BipedHandle));
    EXPECT_EQ(m_Tables.m_BoneMatricesStore.Get(k_BipedHandle), nullptr);

    // The identical datum under the same handle is a new object: its row and tables are made again.
    const auto back{ this->UpdateObjects(WithObjects({ raw })) };
    ASSERT_NE(back, nullptr);
    ASSERT_TRUE(back->contains(k_BipedHandle));
    EXPECT_FLOAT_EQ(back->at(k_BipedHandle).Origin.X, 10.0f);
    EXPECT_NE(m_Tables.m_BoneMatricesStore.Get(k_BipedHandle), nullptr);
}

TEST_F(RuntimeTests, CleanObjectFollowsItsParentThatMoves)
{
    OwnedObject weapon{ MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) };
    Put(weapon.Bytes, ObjeOffset::k_ParentHandle, k_BipedHandle);
    Put(weapon.Bytes, ObjeOffset::k_Origin, Vec3{ 1.0f, 2.0f, 3.0f });

    OwnedObject biped{ MakeBiped() };
    this->UpdateObjects(WithObjects({ biped, weapon }));

    // Only the parent changes: the weapon datum is the same bytes, so it is clean, and its world origin still moves with the parent.
    Put(biped.Bytes, ObjeOffset::k_Origin, Vec3{ 110.0f, 20.0f, 30.0f });
    const auto table{ this->UpdateObjects(WithObjects({ biped, weapon })) };
    ASSERT_NE(table, nullptr);
    EXPECT_FLOAT_EQ(table->at(k_WeaponHandle).Origin.X, 1.0f);
    EXPECT_FLOAT_EQ(table->at(k_WeaponHandle).WorldOrigin.X, 108.0f);
    EXPECT_FLOAT_EQ(table->at(k_WeaponHandle).WorldOrigin.Y, 21.0f);
    EXPECT_FLOAT_EQ(table->at(k_WeaponHandle).WorldOrigin.Z, 33.0f);
}

TEST_F(RuntimeTests, ObjectThatLeavesTheSnapshotIsRemoved)
{
    ASSERT_EQ(this->UpdateObjects(WithObjects({ MakeBiped(), MakeObject(k_WeaponHandle, ObjectKind::Weapon, k_RifleTag) }))->size(), 2u);

    const auto table{ this->UpdateObjects(WithObjects({ MakeBiped() })) };
    ASSERT_NE(table, nullptr);
    EXPECT_EQ(table->size(), 1u);
    EXPECT_TRUE(table->contains(k_BipedHandle));
}

// --- Players ---

TEST_F(RuntimeTests, PlayersNeedThePlayerArray)
{
    const auto table{ this->UpdatePlayers(Snapshot{}) };
    ASSERT_NE(table, nullptr);
    EXPECT_TRUE(table->empty());
}

TEST_F(RuntimeTests, ConnectedPlayerIsAdded)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& players{ CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)) };
    std::vector<std::uint8_t>& mapping{ CaptureEmptyMapping(snapshot) };

    const std::size_t entry{ PutPlayer(players, 2, 0xE5A1, ConnectionState::Connected) };
    PutText(players, entry + PlayerOffset::k_GamerTag, u"Julián");
    PutText(players, entry + PlayerOffset::k_Tag, u"ART");
    Put(players, entry + PlayerOffset::k_Team, Team::Blue);
    Put(players, entry + PlayerOffset::k_AliveBipedHandle, k_BipedHandle);
    Put(players, entry + PlayerOffset::k_CurrentBipedHandle, k_BipedHandle);
    Put(players, entry + PlayerOffset::k_DeadBipedHandle, k_NoHandle);
    Put(players, entry + PlayerOffset::k_RespawnTicks, std::uint16_t{ 420 });
    Put(players, entry + PlayerOffset::k_PrimaryWeaponHandle, k_WeaponHandle);
    Put(players, entry + PlayerOffset::k_CameraPosition, Vec3{ 1.0f, 2.0f, 3.0f });
    Put(mapping, PlayerMapping::k_PlayerInputUser + (2 * PlayerMapping::k_EntryStride), std::int32_t{ 1 });

    const auto table{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(table, nullptr);
    ASSERT_EQ(table->size(), 1u);

    const std::uint32_t handle{ MakeHandle(0xE5A1, 2) };
    ASSERT_TRUE(table->contains(handle));
    const AlivePlayer& player{ table->at(handle) };

    EXPECT_EQ(player.Handle, handle);
    EXPECT_EQ(player.ConnectionState, ConnectionState::Connected);
    EXPECT_EQ(player.Gamertag, "Juli\xC3\xA1n");
    EXPECT_EQ(player.Tag, "ART");
    EXPECT_EQ(player.Team, Team::Blue);
    EXPECT_EQ(player.AliveBipedHandle, k_BipedHandle);
    EXPECT_EQ(player.CurrentBipedHandle, k_BipedHandle);
    EXPECT_EQ(player.DeadBipedHandle, k_NoHandle);
    EXPECT_EQ(player.RespawnTicks, 420u);
    EXPECT_EQ(player.PrimaryWeaponHandle, k_WeaponHandle);
    EXPECT_FLOAT_EQ(player.CameraPosition.Z, 3.0f);
    ASSERT_TRUE(player.LocalIndex.has_value());
    EXPECT_EQ(*player.LocalIndex, 1);
}

TEST_F(RuntimeTests, ACurrentBipedOfZeroBeforeTheFirstSpawnIsNoHandle)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& players{ CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)) };
    CaptureEmptyMapping(snapshot);

    // note: Measured in suelo before the first spawn: alive biped 0xFFFFFFFF and current biped 0.
    const std::size_t entry{ PutPlayer(players, 2, 0xE5A1, ConnectionState::Connected) };
    Put(players, entry + PlayerOffset::k_AliveBipedHandle, k_NoHandle);
    Put(players, entry + PlayerOffset::k_CurrentBipedHandle, std::uint32_t{ 0 });

    const std::uint32_t handle{ MakeHandle(0xE5A1, 2) };
    const auto table{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(table, nullptr);
    ASSERT_TRUE(table->contains(handle));
    EXPECT_EQ(table->at(handle).AliveBipedHandle, k_NoHandle);
    EXPECT_EQ(table->at(handle).CurrentBipedHandle, k_NoHandle);

    // The spawn writes the biped in the same entry, and the player is updated, not rebuilt.
    Put(players, entry + PlayerOffset::k_AliveBipedHandle, k_BipedHandle);
    Put(players, entry + PlayerOffset::k_CurrentBipedHandle, k_BipedHandle);
    const auto spawned{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(spawned, nullptr);
    EXPECT_EQ(spawned->at(handle).CurrentBipedHandle, k_BipedHandle);

    Put(players, entry + PlayerOffset::k_AliveBipedHandle, k_NoHandle);
    Put(players, entry + PlayerOffset::k_CurrentBipedHandle, std::uint32_t{ 0 });
    const auto reset{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(reset, nullptr);
    EXPECT_EQ(reset->at(handle).CurrentBipedHandle, k_NoHandle);
}

TEST_F(RuntimeTests, AWeaponOrObjectiveHandleOfZeroIsNoHandle)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& players{ CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)) };
    CaptureEmptyMapping(snapshot);

    // note: Measured in cgb tick 3579, the first tick of a body: the engine had not written the objective yet.
    const std::size_t entry{ PutPlayer(players, 1, 0xE5A2, ConnectionState::Connected) };
    Put(players, entry + PlayerOffset::k_PrimaryWeaponHandle, std::uint32_t{ 0 });
    Put(players, entry + PlayerOffset::k_SecondaryWeaponHandle, std::uint32_t{ 0 });
    Put(players, entry + PlayerOffset::k_ObjectiveHandle, std::uint32_t{ 0 });

    const std::uint32_t handle{ MakeHandle(0xE5A2, 1) };
    const auto built{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(built, nullptr);
    EXPECT_EQ(built->at(handle).PrimaryWeaponHandle, k_NoHandle);
    EXPECT_EQ(built->at(handle).SecondaryWeaponHandle, k_NoHandle);
    EXPECT_EQ(built->at(handle).ObjectiveHandle, k_NoHandle);

    Put(players, entry + PlayerOffset::k_PrimaryWeaponHandle, k_WeaponHandle);
    Put(players, entry + PlayerOffset::k_ObjectiveHandle, k_BipedHandle);
    const auto updated{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(updated, nullptr);
    EXPECT_EQ(updated->at(handle).PrimaryWeaponHandle, k_WeaponHandle);
    EXPECT_EQ(updated->at(handle).SecondaryWeaponHandle, k_NoHandle);
    EXPECT_EQ(updated->at(handle).ObjectiveHandle, k_BipedHandle);
}

TEST_F(RuntimeTests, PlayerTraitsAreDecodedFromTheBlockOfTheEntryAlsoWhenDead)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& players{ CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)) };
    CaptureEmptyMapping(snapshot);

    const std::size_t entry{ PutPlayer(players, 2, 0xE5A1, ConnectionState::Connected) };
    Put(players, entry + PlayerOffset::k_AliveBipedHandle, k_NoHandle);
    Put(players, entry + PlayerOffset::k_CurrentBipedHandle, k_NoHandle);
    std::ranges::copy(k_CtfCBaseTraits, players.begin() + static_cast<std::ptrdiff_t>(entry + PlayerOffset::k_Traits));

    const std::uint32_t handle{ MakeHandle(0xE5A1, 2) };
    const auto table{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(table, nullptr);
    ASSERT_TRUE(table->contains(handle));
    const auto& base{ table->at(handle).Traits };

    EXPECT_FLOAT_EQ(base.MovementSpeed, 1.1f);
    EXPECT_FLOAT_EQ(base.Gravity, 0.75f);
    EXPECT_FLOAT_EQ(base.JumpHeight, 1.0f);
    EXPECT_FLOAT_EQ(base.MeleeMultiplier, 1.0f);
    EXPECT_FLOAT_EQ(base.DamageResistance, 1.0f);
    EXPECT_EQ(base.PrimaryWeapon, 0);
    EXPECT_EQ(base.SecondaryWeapon, 1);
    EXPECT_EQ(base.Ability, 0);
    EXPECT_EQ(base.FragGrenades, 2);
    EXPECT_EQ(base.PlasmaGrenades, 2);
    EXPECT_EQ(base.InfiniteAmmo, InfiniteAmmoMode::On);
    EXPECT_EQ(base.RadarMode, RadarDisplayMode::Normal);
    EXPECT_FLOAT_EQ(base.RadarRange, 25.0f);

    // The block of the carrier replaces the old one on the next tick (the player is updated, not rebuilt).
    const std::array<std::uint8_t, 0x2C> carrier{ CarrierTraits() };
    std::ranges::copy(carrier, players.begin() + static_cast<std::ptrdiff_t>(entry + PlayerOffset::k_Traits));
    const auto next{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(next, nullptr);
    const auto& traits{ next->at(handle).Traits };

    EXPECT_FLOAT_EQ(traits.MeleeMultiplier, 1.25f);
    EXPECT_FLOAT_EQ(traits.MovementSpeed, 0.9f);
    EXPECT_FLOAT_EQ(traits.JumpHeight, 1.5f);
    EXPECT_FLOAT_EQ(traits.ShieldVampirism, 1.0f);
    EXPECT_EQ(traits.VehicleUse, VehicleUseMode::NoDriver);
    EXPECT_EQ(traits.VisibleWaypoint, IdentityVisibility::Everyone);
    EXPECT_EQ(traits.AbilityUsage, AbilityUsageMode::Disabled);
    EXPECT_FALSE(traits.AreAbilitiesInfinite);
    EXPECT_FLOAT_EQ(traits.RadarRange, 75.0f);
    EXPECT_FLOAT_EQ(traits.Gravity, 0.75f);
}

TEST_F(RuntimeTests, PowerupPickupTicksAreReadRawFromTheEntryAlsoWhenDead)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& players{ CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)) };
    CaptureEmptyMapping(snapshot);

    const std::size_t entry{ PutPlayer(players, 2, 0xE5A1, ConnectionState::Connected) };
    Put(players, entry + PlayerOffset::k_AliveBipedHandle, k_NoHandle);
    Put(players, entry + PlayerOffset::k_CurrentBipedHandle, k_NoHandle);
    const std::array<std::int32_t, 3> pickups{ 1321, 0, 4253 };
    for (std::size_t index{ 0 }; index < pickups.size(); ++index)
    {
        Put(players, entry + PlayerOffset::k_PowerupPickupTicks + (index * sizeof(std::int32_t)), pickups[index]);
    }

    const std::uint32_t handle{ MakeHandle(0xE5A1, 2) };
    const auto table{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(table, nullptr);
    ASSERT_TRUE(table->contains(handle));
    EXPECT_EQ(table->at(handle).PowerupPickupTicks, pickups);

    // The engine clears the three on death: the next tick reads zeros.
    for (std::size_t index{ 0 }; index < pickups.size(); ++index)
    {
        Put(players, entry + PlayerOffset::k_PowerupPickupTicks + (index * sizeof(std::int32_t)), std::int32_t{ 0 });
    }
    const auto next{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(next->at(handle).PowerupPickupTicks, (std::array<std::int32_t, 3>{ 0, 0, 0 }));
}

TEST_F(RuntimeTests, PlayerWithAnUnknownConnectionStateIsLeftOut)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& players{ CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)) };
    PutPlayer(players, 0, 0xE5A1, static_cast<ConnectionState>(0x04));

    const auto table{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(table, nullptr);
    EXPECT_TRUE(table->empty());
}

TEST_F(RuntimeTests, SlotWithANewSaltReplacesThePlayer)
{
    Snapshot before{};
    PutPlayer(CaptureRegion(before, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)), 5, 0xE5A1, ConnectionState::Connected);
    ASSERT_TRUE(this->UpdatePlayers(before)->contains(MakeHandle(0xE5A1, 5)));

    Snapshot after{};
    PutPlayer(CaptureRegion(after, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)), 5, 0xE5A2, ConnectionState::Connected);
    const auto table{ this->UpdatePlayers(after) };
    ASSERT_NE(table, nullptr);
    EXPECT_EQ(table->size(), 1u);
    EXPECT_TRUE(table->contains(MakeHandle(0xE5A2, 5)));
}

TEST_F(RuntimeTests, LocalIndexNeedsAValidInputUser)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& players{ CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)) };
    std::vector<std::uint8_t>& mapping{ CaptureEmptyMapping(snapshot) };
    PutPlayer(players, 0, 0xE5A1, ConnectionState::Connected);
    PutPlayer(players, 1, 0xE5A2, ConnectionState::Connected);
    Put(mapping, PlayerMapping::k_PlayerInputUser + (1 * PlayerMapping::k_EntryStride), static_cast<std::int32_t>(k_MaxLocalUsers));

    const auto table{ this->UpdatePlayers(snapshot) };
    ASSERT_NE(table, nullptr);
    EXPECT_FALSE(table->at(MakeHandle(0xE5A1, 0)).LocalIndex.has_value());
    EXPECT_FALSE(table->at(MakeHandle(0xE5A2, 1)).LocalIndex.has_value());

    // Without the mapping no player is local.
    Snapshot unmapped{};
    PutPlayer(CaptureRegion(unmapped, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)), 0, 0xE5A1, ConnectionState::Connected);
    EXPECT_FALSE(this->UpdatePlayers(unmapped)->at(MakeHandle(0xE5A1, 0)).LocalIndex.has_value());
}

// --- Interactions ---

TEST_F(RuntimeTests, InteractionsNeedBothRegions)
{
    Snapshot snapshot{};
    CaptureRegion(snapshot, RegionId::Interaction, RegionSize(RegionId::Interaction));

    m_Tables.m_InteractionService.UpdateInteractionTable(snapshot);
    const auto interactions{ m_Tables.m_InteractionStore.Acquire() };
    ASSERT_NE(interactions, nullptr);
    for (const auto& interaction : *interactions)
    {
        EXPECT_EQ(interaction.PlayerHandle, k_NoHandle);
        EXPECT_EQ(interaction.Kind, InteractionKind::None);
    }
}

TEST_F(RuntimeTests, EachViewGoesToTheLocalUserOfItsPlayer)
{
    const std::uint32_t playerHandle{ MakeHandle(0xE5A1, 3) };

    Snapshot snapshot{};
    std::vector<std::uint8_t>& mapping{ CaptureEmptyMapping(snapshot) };
    Put(mapping, PlayerMapping::k_OutputUserPlayer + (1 * PlayerMapping::k_EntryStride), playerHandle);
    Put(mapping, PlayerMapping::k_PlayerInputUser + (3 * PlayerMapping::k_EntryStride), std::int32_t{ 2 });

    std::vector<std::uint8_t>& views{ CaptureRegion(snapshot, RegionId::Interaction, RegionSize(RegionId::Interaction)) };
    const std::size_t view{ (1 * InteractionOffset::k_OutputUserStride) + InteractionOffset::k_Interaction };
    Put(views, view + InteractionOffset::k_Kind, InteractionKind::GrabWeapon);
    Put(views, view + InteractionOffset::k_TargetObjectHandle, k_WeaponHandle);
    Put(views, view + InteractionOffset::k_IsMeleeAvailable, std::uint8_t{ 0x0E });
    Put(views, view + InteractionOffset::k_AimHitLocalPosition, Vec3{ 0.5f, 0.0f, 1.0f });

    m_Tables.m_InteractionService.UpdateInteractionTable(snapshot);
    const auto interactions{ m_Tables.m_InteractionStore.Acquire() };
    ASSERT_NE(interactions, nullptr);

    const auto& local{ (*interactions)[2] };
    EXPECT_EQ(local.PlayerHandle, playerHandle);
    EXPECT_EQ(local.Kind, InteractionKind::GrabWeapon);
    EXPECT_EQ(local.TargetObjectHandle, k_WeaponHandle);
    EXPECT_EQ(local.IsMeleeAvailable, 0x0E);
    EXPECT_FLOAT_EQ(local.AimHitLocalPosition.Z, 1.0f);

    for (const std::size_t other : { 0u, 1u, 3u })
    {
        EXPECT_EQ((*interactions)[other].PlayerHandle, k_NoHandle) << "local user " << other;
    }
}

// --- Game ---

TEST_F(RuntimeTests, GameNeedsTheThreadContext)
{
    Snapshot snapshot{ WithEvents(1, 3) };
    snapshot.HasThreadContext = false;

    EXPECT_EQ(this->UpdateGame(snapshot), nullptr);
}

TEST_F(RuntimeTests, ClockAndScoresAreReadAndTheEngineGlobalsAreMarkedCaptured)
{
    Snapshot snapshot{ WithEvents(0, 0) };
    Put(snapshot.Regions[static_cast<std::size_t>(RegionId::TimeGlobals)].Bytes, k_TimeGlobalsEngineTickOffset, std::uint32_t{ 4321 });
    std::vector<std::uint8_t>& engine{ snapshot.Regions[static_cast<std::size_t>(RegionId::GameEngineGlobals)].Bytes };
    Put(engine, GameOffset::k_GameEnginePlayerScores, std::int16_t{ 5 });
    Put(engine, GameOffset::k_GameEnginePlayerScores + ((k_MaxPlayers - 1) * GameOffset::k_PlayerScoreStride), std::int16_t{ -1 });

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->EngineTick, 4321u);
    EXPECT_TRUE(game->HasEngineGlobals);
    EXPECT_EQ(game->PlayerScores[0], 5);
    EXPECT_EQ(game->PlayerScores[k_MaxPlayers - 1], -1);
    EXPECT_TRUE(game->Events.empty());
}

TEST_F(RuntimeTests, FirstReadTakesTheWholeRingWithoutCountingALoss)
{
    const std::uint32_t last{ GameOffset::k_EventRingSlots + 5 };

    const auto game{ this->UpdateGame(WithEvents(1, last)) };
    ASSERT_NE(game, nullptr);
    ASSERT_EQ(game->Events.size(), GameOffset::k_EventRingSlots);
    EXPECT_EQ(game->Events.front().Sequence, 6u);
    EXPECT_EQ(game->Events.back().Sequence, last);
    EXPECT_EQ(game->LastSequence, last);
    EXPECT_EQ(game->DroppedEvents, 0u);
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 0u);
}

TEST_F(RuntimeTests, LaterReadsTakeOnlyTheNewEvents)
{
    ASSERT_EQ(this->UpdateGame(WithEvents(1, 3))->Events.size(), 3u);

    Snapshot snapshot{ WithEvents(1, 5) };
    PutEvent(snapshot.Regions[static_cast<std::size_t>(RegionId::EventGlobals)].Bytes,
        RingEvent{ .Sequence = 5, .Key = 0x7, .GameTick = 2000, .CausePlayer = MakeHandle(0xE5A1, 2), .EffectObject = k_BipedHandle,
            .Modifier = 0x01 }, 5);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    ASSERT_EQ(game->Events.size(), 2u);
    EXPECT_EQ(game->Events[0].Sequence, 4u);
    EXPECT_EQ(game->Events[0].Key, 0x104u);
    EXPECT_EQ(game->Events[0].GameTick, 1004u);

    const auto& event{ game->Events[1] };
    EXPECT_EQ(event.Sequence, 5u);
    EXPECT_EQ(event.Key, 0x7u);
    EXPECT_EQ(event.GameTick, 2000u);
    EXPECT_EQ(event.CausePlayer, MakeHandle(0xE5A1, 2));
    EXPECT_EQ(event.EffectObject, k_BipedHandle);
    EXPECT_EQ(event.Modifier, 0x01);

    // Nothing new: no events, the cursor stays.
    EXPECT_TRUE(this->UpdateGame(snapshot)->Events.empty());
}

TEST_F(RuntimeTests, OverwrittenEventsAreCountedAndWarnedOnce)
{
    this->UpdateGame(WithEvents(1, 3));

    const std::uint32_t last{ 3 + GameOffset::k_EventRingSlots + 4 };
    const auto game{ this->UpdateGame(WithEvents(1, last)) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->Events.size(), GameOffset::k_EventRingSlots);
    EXPECT_EQ(game->Events.front().Sequence, 8u);
    EXPECT_EQ(game->DroppedEvents, 4u);
    EXPECT_EQ(this->CountOf(LogLevel::Warning, "[GameService]", "4 events of the ring were overwritten before they were read."), 1u);

    // The count is kept for the match.
    EXPECT_EQ(this->UpdateGame(WithEvents(1, last))->DroppedEvents, 4u);
}

TEST_F(RuntimeTests, SequencesPastTheFirstTurnOfTheRingAreRead)
{
    // The engine keeps only the low byte of the sequence in the entry (DA0268): 251..270 cross 255 without a loss.
    this->UpdateGame(WithEvents(1, 250));

    const auto game{ this->UpdateGame(WithEvents(1, 270)) };
    ASSERT_NE(game, nullptr);
    ASSERT_EQ(game->Events.size(), 20u);
    EXPECT_EQ(game->Events.front().Sequence, 251u);
    EXPECT_EQ(game->Events.back().Sequence, 270u);
    EXPECT_EQ(game->Events.back().Key, 0x100u + 270u);
    EXPECT_EQ(game->DroppedEvents, 0u);
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 0u);
}

TEST_F(RuntimeTests, ANewEngineStartsTheSequenceAgain)
{
    this->UpdateGame(WithEvents(1, 10));

    const auto game{ this->UpdateGame(WithEvents(1, 2)) };
    ASSERT_NE(game, nullptr);
    ASSERT_EQ(game->Events.size(), 2u);
    EXPECT_EQ(game->Events[0].Sequence, 1u);
    EXPECT_EQ(game->DroppedEvents, 0u);
}

TEST_F(RuntimeTests, EntryWithAnotherSequenceIsSkipped)
{
    Snapshot snapshot{ WithEvents(1, 3) };
    // The slot of 2 holds a sequence the engine never writes there.
    PutEvent(snapshot.Regions[static_cast<std::size_t>(RegionId::EventGlobals)].Bytes, RingEvent{ .Sequence = 2 }, 7);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    ASSERT_EQ(game->Events.size(), 2u);
    EXPECT_EQ(game->Events[0].Sequence, 1u);
    EXPECT_EQ(game->Events[1].Sequence, 3u);
    EXPECT_EQ(this->CountOf(LogLevel::Warning, "[GameService]",
        "1 entries of the event ring held another sequence (layout changed?)."), 1u);
    EXPECT_EQ(game->DroppedEvents, 1u);

    // The cursor still moved to the last sequence.
    EXPECT_TRUE(this->UpdateGame(snapshot)->Events.empty());
}

TEST_F(RuntimeTests, AClientReadsItsOwnSequenceAndItsHolesAreNotALoss)
{
    // The first sequence of a client is far from 1, as in the film of a client (259).
    const auto game{ this->UpdateGame(WithClientEvents({ 259 }, 259)) };
    ASSERT_NE(game, nullptr);
    EXPECT_TRUE(game->IsEventsPartial);
    ASSERT_EQ(game->Events.size(), 1u);
    EXPECT_EQ(game->Events[0].Sequence, 259u);
    EXPECT_EQ(game->Events[0].Key, 0x100u + 259u);
    EXPECT_EQ(game->Events[0].GameTick, 1259u);
    EXPECT_EQ(game->LastSequence, 259u);

    const auto next{ this->UpdateGame(WithClientEvents({ 259, 273, 276 }, 276)) };
    ASSERT_EQ(next->Events.size(), 2u);
    EXPECT_EQ(next->Events[0].Sequence, 273u);
    EXPECT_EQ(next->Events[1].Sequence, 276u);
    EXPECT_EQ(next->DroppedEvents, 0u);
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 0u);
    EXPECT_TRUE(this->UpdateGame(WithClientEvents({ 259, 273, 276 }, 276))->Events.empty());
}

TEST_F(RuntimeTests, AnEventThatFillsAHoleOfAClientIsReadOnce)
{
    ASSERT_EQ(this->UpdateGame(WithClientEvents({ 351, 359 }, 359))->Events.size(), 2u);

    const auto game{ this->UpdateGame(WithClientEvents({ 351, 358, 359 }, 359)) };
    ASSERT_EQ(game->Events.size(), 1u);
    EXPECT_EQ(game->Events[0].Sequence, 358u);
    EXPECT_EQ(game->LastSequence, 359u);
    EXPECT_TRUE(this->UpdateGame(WithClientEvents({ 351, 358, 359 }, 359))->Events.empty());
}

TEST_F(RuntimeTests, TheEventsOfOneReadOfAClientAreInTheOrderOfTheirTick)
{
    Snapshot snapshot{ WithClientEvents({ 358, 359 }, 359) };
    PutEvent(snapshot.Regions[static_cast<std::size_t>(RegionId::EventGlobals)].Bytes, RingEvent{ .Sequence = 358, .Key = 0x7, .GameTick = 1917 }, 102);
    PutEvent(snapshot.Regions[static_cast<std::size_t>(RegionId::EventGlobals)].Bytes, RingEvent{ .Sequence = 359, .Key = 0x8, .GameTick = 1912 }, 103);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_EQ(game->Events.size(), 2u);
    EXPECT_EQ(game->Events[0].Sequence, 359u);
    EXPECT_EQ(game->Events[1].Sequence, 358u);
}

TEST_F(RuntimeTests, AClientReadsOnlyTheRingWhenMoreThanARingPassed)
{
    // 300 and 301 were holes: their slots now hold 556 and 557, a new event and a new hole.
    this->UpdateGame(WithClientEvents({ 299, 302 }, 302));

    const auto game{ this->UpdateGame(WithClientEvents({ 556, 700 }, 700)) };
    ASSERT_EQ(game->Events.size(), 2u);
    EXPECT_EQ(game->Events[0].Sequence, 556u);
    EXPECT_EQ(game->Events[1].Sequence, 700u);
    EXPECT_EQ(game->DroppedEvents, 0u);

    // The hole of the slot of 301 is now the one of 557.
    const auto late{ this->UpdateGame(WithClientEvents({ 556, 557, 700 }, 700)) };
    ASSERT_EQ(late->Events.size(), 1u);
    EXPECT_EQ(late->Events[0].Sequence, 557u);
}

TEST_F(RuntimeTests, AClientThatGoesBackReadsItsRingAgain)
{
    this->UpdateGame(WithClientEvents({ 300, 400 }, 400));

    const auto game{ this->UpdateGame(WithClientEvents({ 300 }, 310)) };
    ASSERT_EQ(game->Events.size(), 1u);
    EXPECT_EQ(game->Events[0].Sequence, 300u);
    EXPECT_EQ(this->UpdateGame(WithClientEvents({ 300, 311 }, 311))->Events.size(), 1u);
    EXPECT_EQ(game->DroppedEvents, 0u);
}

TEST_F(RuntimeTests, AnEntryOfAClientWithAnotherSequenceIsWarnedOnce)
{
    Snapshot snapshot{ WithClientEvents({ 259, 260 }, 260) };
    PutEvent(snapshot.Regions[static_cast<std::size_t>(RegionId::EventGlobals)].Bytes, RingEvent{ .Sequence = 259, .Key = 0x7 }, 9);

    EXPECT_EQ(this->UpdateGame(snapshot)->Events.size(), 1u);
    EXPECT_EQ(this->UpdateGame(snapshot)->DroppedEvents, 1u);
    EXPECT_EQ(m_Sink.CountOf(LogLevel::Warning), 1u);
}

TEST_F(RuntimeTests, OnlyAClientReadsTheSequenceOfTheClients)
{
    // Every other type of simulation reads what it always did, whatever the counter of the clients holds.
    for (const std::uint8_t type : { std::uint8_t{ 0 }, std::uint8_t{ 1 }, std::uint8_t{ 2 }, std::uint8_t{ 3 }, std::uint8_t{ 5 } })
    {
        m_Tables.m_GameStore.Cleanup();
        Snapshot snapshot{ WithEvents(1, 3) };
        CaptureRegion(snapshot, RegionId::GameGlobals, RegionSize(RegionId::GameGlobals))[k_GameGlobalsSimulationTypeOffset] = type;
        Put(snapshot.Regions[static_cast<std::size_t>(RegionId::EventGlobals)].Bytes, k_EventGlobalsClientSequenceOffset, 200u);

        const auto game{ this->UpdateGame(snapshot) };
        EXPECT_FALSE(game->IsEventsPartial) << static_cast<int>(type);
        EXPECT_EQ(game->Events.size(), 3u) << static_cast<int>(type);
        EXPECT_EQ(game->LastSequence, 3u) << static_cast<int>(type);
    }
}

TEST_F(RuntimeTests, RoundMappingAndTeamScoresComeFromTheGameEngineGlobals)
{
    Snapshot snapshot{ WithEvents(0, 0) };
    std::vector<std::uint8_t>& engine{ snapshot.Regions[static_cast<std::size_t>(RegionId::GameEngineGlobals)].Bytes };
    Put(engine, GameOffset::k_GameEngineRoundIndex, std::int16_t{ 2 });
    Put(engine, GameOffset::k_GameEngineRoundState, std::uint8_t{ 3 });
    Put(engine, GameOffset::k_GameEngineTeamMapping, std::uint8_t{ 1 });
    Put(engine, GameOffset::k_GameEngineTeamMapping + 1, std::uint8_t{ 0 });
    Put(engine, GameOffset::k_GameEngineTeamMapping + 2, std::uint8_t{ 0xFF });
    Put(engine, GameOffset::k_GameEngineTeamScoreRound, std::int16_t{ 1 });
    Put(engine, GameOffset::k_GameEngineTeamScoreTotal, std::int16_t{ 3 });
    Put(engine, GameOffset::k_GameEngineTeamScoreRound + (7 * GameOffset::k_TeamScoreStride), std::int16_t{ -2 });
    Put(engine, GameOffset::k_GameEngineTeamScoreTotal + (7 * GameOffset::k_TeamScoreStride), std::int16_t{ 9 });

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RoundIndex, 2);
    EXPECT_EQ(game->RoundState, 3);
    EXPECT_EQ(game->TeamMapping[0], 1);
    EXPECT_EQ(game->TeamMapping[1], 0);
    EXPECT_EQ(game->TeamMapping[2], 0xFF);
    EXPECT_EQ(game->TeamScores[0].Round, 1);
    EXPECT_EQ(game->TeamScores[0].Total, 3);
    EXPECT_EQ(game->TeamScores[1].Round, 0);
    EXPECT_EQ(game->TeamScores[7].Round, -2);
    EXPECT_EQ(game->TeamScores[7].Total, 9);
}

TEST_F(RuntimeTests, MissingGameEngineGlobalsLeaveTheRoundAtZero)
{
    Snapshot snapshot{ WithEvents(0, 0) };
    snapshot.Regions[static_cast<std::size_t>(RegionId::GameEngineGlobals)].Bytes.clear();

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RoundIndex, 0);
    EXPECT_EQ(game->RoundState, 0);
    EXPECT_EQ(game->TeamMapping, (std::array<std::uint8_t, Common::Engine::Type::k_MaxTeams>{}));
    EXPECT_EQ(game->TeamScores[0].Total, 0);
}

TEST_F(RuntimeTests, MegaloObjectsKeepOnlyTheElementsWithAHandle)
{
    Snapshot snapshot{ WithEvents(0, 0) };
    std::vector<std::uint8_t>& megalo{ CaptureRegion(snapshot, RegionId::MegaloObjects, RegionSize(RegionId::MegaloObjects)) };
    const std::size_t size{ Blam::Layout::Object::Type::Constant::k_MegaloObjectSize };
    for (std::size_t element{ 0 }; element < Blam::Layout::Object::Type::Constant::k_MaxMegaloObjects; ++element)
    {
        Put(megalo, (element * size) + GameOffset::k_MegaloObjectHandle, k_NoHandle);
    }

    Put(megalo, (3 * size) + GameOffset::k_MegaloObjectHandle, MakeHandle(0xEC10, 5));
    Put(megalo, (3 * size) + GameOffset::k_MegaloObjectState, std::uint32_t{ 2 });
    Put(megalo, (3 * size) + GameOffset::k_MegaloObjectResetTimer, std::uint32_t{ 0x06011940 });
    Put(megalo, (0x1FF * size) + GameOffset::k_MegaloObjectHandle, MakeHandle(0xEC11, 6));
    Put(megalo, (0x1FF * size) + GameOffset::k_MegaloObjectState, std::uint32_t{ 1 });

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    ASSERT_EQ(game->MegaloObjects.size(), 2u);
    EXPECT_EQ(game->MegaloObjects[0].ObjectHandle, MakeHandle(0xEC10, 5));
    EXPECT_EQ(game->MegaloObjects[0].State, 2u);
    EXPECT_EQ(game->MegaloObjects[0].ResetTimer, 0x06011940u);
    EXPECT_EQ(game->MegaloObjects[1].ObjectHandle, MakeHandle(0xEC11, 6));
    EXPECT_EQ(game->MegaloObjects[1].State, 1u);
    EXPECT_EQ(game->MegaloObjects[1].ResetTimer, 0u);
}

TEST_F(RuntimeTests, MissingMegaloObjectsLeaveTheListEmpty)
{
    const auto game{ this->UpdateGame(WithEvents(0, 0)) };
    ASSERT_NE(game, nullptr);
    EXPECT_TRUE(game->MegaloObjects.empty());
}

// --- Round time and game variant ---

namespace
{
    // A snapshot with the game engine globals and the game globals captured: the mode, the time limit in minutes and the round limit of the variant.
    auto WithVariant(std::uint8_t mode, std::uint8_t minutes, std::uint8_t roundLimit, std::uint32_t engineType = 2, std::uint16_t scoreToWin = 0) -> Snapshot
    {
        Snapshot snapshot{ WithEvents(0, 0) };
        std::vector<std::uint8_t>& globals{ CaptureRegion(snapshot, RegionId::GameGlobals, RegionSize(RegionId::GameGlobals)) };
        Put(globals, Blam::Layout::Object::Type::Constant::k_GameModeTypeOffset, mode);
        Put(globals, GameOffset::k_GameGlobalsGameVariant + GameOffset::k_VariantRoundTimeLimit, minutes);
        Put(globals, GameOffset::k_GameGlobalsGameVariant + GameOffset::k_VariantRoundLimit, roundLimit);
        Put(globals, GameOffset::k_GameGlobalsGameVariant + GameOffset::k_VariantEngineType, engineType);
        Put(globals, GameOffset::k_GameGlobalsGameVariant + GameOffset::k_VariantScoreToWin, scoreToWin);
        return snapshot;
    }

    auto PutRoundTimer(Snapshot& snapshot, std::uint32_t timer) -> void
    {
        Put(snapshot.Regions[static_cast<std::size_t>(RegionId::GameEngineGlobals)].Bytes, GameOffset::k_GameEngineRoundTimer, timer);
    }
}

TEST_F(RuntimeTests, RoundWithoutLimitIsAStopwatch)
{
    Snapshot snapshot{ WithVariant(3, 0, 3) };
    PutRoundTimer(snapshot, (0x12u << 24) | 201438u);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RoundClockTicks, 10071u);
    EXPECT_EQ(game->RoundTicksRemaining, -1);
    EXPECT_EQ(game->RoundTimeLimitTicks, 0u);
    EXPECT_EQ(game->RoundLimit, 3);
}

TEST_F(RuntimeTests, RoundWithLimitCountsDown)
{
    Snapshot snapshot{ WithVariant(3, 10, 1) };
    PutRoundTimer(snapshot, (0x05u << 24) | (600u * 1200u));

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RoundTimeLimitTicks, 36000u);
    EXPECT_EQ(game->RoundTicksRemaining, 36000);
    EXPECT_EQ(game->RoundClockTicks, 0u);

    PutRoundTimer(snapshot, (0x05u << 24) | (200u * 1200u));
    const auto later{ this->UpdateGame(snapshot) };
    ASSERT_NE(later, nullptr);
    EXPECT_EQ(later->RoundTicksRemaining, 12000);
    EXPECT_EQ(later->RoundClockTicks, 24000u);
}

TEST_F(RuntimeTests, RoundWithLimitThatRanOutHoldsZeroRemaining)
{
    Snapshot snapshot{ WithVariant(3, 2, 3) };
    PutRoundTimer(snapshot, 0);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RoundTicksRemaining, 0);
    EXPECT_EQ(game->RoundClockTicks, 7200u);
}

TEST_F(RuntimeTests, StoppedRoundTimerWithoutLimitReadsZero)
{
    Snapshot snapshot{ WithVariant(3, 0, 1) };
    PutRoundTimer(snapshot, 0);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RoundClockTicks, 0u);
    EXPECT_EQ(game->RoundTicksRemaining, -1);
}

TEST_F(RuntimeTests, GameModeOutsideTheVariantModesLeavesTheSettingsAtZero)
{
    for (const std::uint8_t mode : { std::uint8_t{ 0 }, std::uint8_t{ 4 } })
    {
        Snapshot snapshot{ WithVariant(mode, 10, 3) };
        PutRoundTimer(snapshot, (0x05u << 24) | (600u * 1200u));

        const auto game{ this->UpdateGame(snapshot) };
        ASSERT_NE(game, nullptr);
        EXPECT_EQ(game->RoundTimeLimitTicks, 0u);
        EXPECT_EQ(game->RoundLimit, 0);
        EXPECT_EQ(game->RoundTicksRemaining, -1);
    }
}

TEST_F(RuntimeTests, MissingGameEngineGlobalsLeaveTheRoundClockAtZero)
{
    Snapshot snapshot{ WithVariant(3, 2, 3) };
    snapshot.Regions[static_cast<std::size_t>(RegionId::GameEngineGlobals)].Bytes.clear();

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RoundClockTicks, 0u);
    EXPECT_EQ(game->RoundTimeLimitTicks, 7200u);
    EXPECT_EQ(game->RoundLimit, 3);
}

TEST_F(RuntimeTests, MegaloVariantScoreToWinIsRead)
{
    const auto game{ this->UpdateGame(WithVariant(3, 0, 3, 2, 5)) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->ScoreToWin, 5);

    const auto none{ this->UpdateGame(WithVariant(3, 0, 3, 2, 0)) };
    ASSERT_NE(none, nullptr);
    EXPECT_EQ(none->ScoreToWin, 0);
}

namespace
{
    // Writes the respawn, round and powerup settings of the variant: respawn 5 s, 2 lives, 4 team lives, 3 rounds to win, sudden death
    // 30 s, grace 5 s, powerups 10, 15 and 90 s.
    auto PutVariantSettings(Snapshot& snapshot, std::int16_t suddenDeath = 30) -> void
    {
        auto& globals{ snapshot.Regions[static_cast<std::size_t>(RegionId::GameGlobals)].Bytes };
        const std::size_t variant{ GameOffset::k_GameGlobalsGameVariant };
        Put(globals, variant + GameOffset::k_VariantRespawnTime, std::uint8_t{ 5 });
        Put(globals, variant + GameOffset::k_VariantLivesPerRound, std::uint8_t{ 2 });
        Put(globals, variant + GameOffset::k_VariantTeamLivesPerRound, std::uint8_t{ 4 });
        Put(globals, variant + GameOffset::k_VariantRoundsToWin, std::uint8_t{ 3 });
        Put(globals, variant + GameOffset::k_VariantSuddenDeath, suddenDeath);
        Put(globals, variant + GameOffset::k_VariantGracePeriod, std::uint16_t{ 5 });
        Put(globals, variant + GameOffset::k_VariantPowerupDuration, std::uint8_t{ 10 });
        Put(globals, variant + GameOffset::k_VariantPowerupDuration + 1, std::uint8_t{ 15 });
        Put(globals, variant + GameOffset::k_VariantPowerupDuration + 2, std::uint8_t{ 90 });
    }
}

TEST_F(RuntimeTests, VariantRespawnRoundAndPowerupSettingsAreReadInTicks)
{
    Snapshot snapshot{ WithVariant(3, 0, 3) };
    PutVariantSettings(snapshot);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->RespawnTimeTicks, 300u);
    EXPECT_EQ(game->LivesPerRound, 2);
    EXPECT_EQ(game->TeamLivesPerRound, 4);
    EXPECT_EQ(game->RoundsToWin, 3);
    EXPECT_EQ(game->SuddenDeathTicks, 1800);
    EXPECT_EQ(game->GracePeriodTicks, 300u);
    EXPECT_EQ(game->PowerupDurationTicks[0], 600u);
    EXPECT_EQ(game->PowerupDurationTicks[1], 900u);
    EXPECT_EQ(game->PowerupDurationTicks[2], 5400u);
}

TEST_F(RuntimeTests, IndefiniteSuddenDeathStaysMinusOne)
{
    Snapshot snapshot{ WithVariant(3, 0, 3) };
    PutVariantSettings(snapshot, -1);

    const auto game{ this->UpdateGame(snapshot) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->SuddenDeathTicks, -1);
}

TEST_F(RuntimeTests, VariantSettingsAreZeroOutsideTheVariantModes)
{
    for (const std::uint8_t mode : { std::uint8_t{ 0 }, std::uint8_t{ 4 } })
    {
        Snapshot snapshot{ WithVariant(mode, 0, 3) };
        PutVariantSettings(snapshot);

        const auto game{ this->UpdateGame(snapshot) };
        ASSERT_NE(game, nullptr);
        EXPECT_EQ(game->RespawnTimeTicks, 0u);
        EXPECT_EQ(game->LivesPerRound, 0);
        EXPECT_EQ(game->TeamLivesPerRound, 0);
        EXPECT_EQ(game->RoundsToWin, 0);
        EXPECT_EQ(game->SuddenDeathTicks, 0);
        EXPECT_EQ(game->GracePeriodTicks, 0u);
        EXPECT_EQ(game->PowerupDurationTicks, (std::array<std::uint32_t, 3>{ 0, 0, 0 }));
    }
}

TEST_F(RuntimeTests, ScoreToWinIsZeroForAVariantThatIsNotMegalo)
{
    const auto game{ this->UpdateGame(WithVariant(3, 0, 3, 1, 5)) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->ScoreToWin, 0);
}

TEST_F(RuntimeTests, ScoreToWinIsZeroOutsideTheVariantModes)
{
    for (const std::uint8_t mode : { std::uint8_t{ 0 }, std::uint8_t{ 4 } })
    {
        const auto game{ this->UpdateGame(WithVariant(mode, 0, 3, 2, 5)) };
        ASSERT_NE(game, nullptr);
        EXPECT_EQ(game->ScoreToWin, 0) << static_cast<int>(mode);
    }
}

TEST_F(RuntimeTests, MissingGameGlobalsLeaveTheScoreToWinAtZero)
{
    const auto game{ this->UpdateGame(WithEvents(0, 0)) };
    ASSERT_NE(game, nullptr);
    EXPECT_EQ(game->ScoreToWin, 0);
}

// --- Layer (DA0178: pure, the owner calls Cleanup) ---

TEST_F(RuntimeTests, CleanupForgetsEveryTable)
{
    Snapshot snapshot{ WithEvents(1, 3) };
    snapshot.HasObjectTable = true;
    PutObject(snapshot, MakeBiped());
    PutPlayer(CaptureRegion(snapshot, RegionId::PlayerArray, RegionSize(RegionId::PlayerArray)), 0, 0xE5A1, ConnectionState::Connected);
    CaptureEmptyMapping(snapshot);
    CaptureRegion(snapshot, RegionId::Interaction, RegionSize(RegionId::Interaction));

    m_Tables.m_ObjectService.UpdateObjectTable(snapshot);
    m_Tables.m_PlayerService.UpdatePlayerTable(snapshot);
    m_Tables.m_InteractionService.UpdateInteractionTable(snapshot);
    m_Tables.m_GameService.Update(snapshot);

    m_Tables.Cleanup();

    EXPECT_EQ(m_Tables.m_ObjectStore.Acquire(), nullptr);
    EXPECT_EQ(m_Tables.m_PlayerStore.Acquire(), nullptr);
    EXPECT_EQ(m_Tables.m_InteractionStore.Acquire(), nullptr);
    EXPECT_EQ(m_Tables.m_GameStore.Acquire(), nullptr);
    EXPECT_EQ(m_Tables.m_GameStore.GetEventCursor(), 0u);

    EXPECT_EQ(this->CountOf(LogLevel::Info, "[ObjectTableService]", "Cleanup completed."), 1u);
    EXPECT_EQ(this->CountOf(LogLevel::Info, "[PlayerTableService]", "Cleanup completed."), 1u);
    EXPECT_EQ(this->CountOf(LogLevel::Info, "[InteractionService]", "Cleanup completed."), 1u);

    // After a cleanup the same objects are discovered again (a new map).
    EXPECT_EQ(this->UpdateObjects(snapshot)->size(), 1u);
    EXPECT_EQ(this->UpdateGame(snapshot)->Events.size(), 3u);
}

// --- Object selections of the applied actions (F5.1 A, DA0371) ---

namespace
{
    // Writes the first interaction record of the applied action of the player index into the region PlayerActions.
    auto PutSelection(std::vector<std::uint8_t>& region, std::size_t player, InteractionKind kind, InteractionDetail detail, std::uint32_t handle) -> void
    {
        namespace ActionOffset = Blam::Layout::Action::Type::Offset;
        const std::size_t record{ ActionOffset::k_AppliedActionsOffset + (player * Blam::Layout::Action::Type::Size::k_PlayerActionSize) +
            ActionOffset::k_ActionInteractionOffset };
        Put(region, record + InteractionOffset::k_Kind, static_cast<std::uint8_t>(kind));
        Put(region, record + InteractionOffset::k_Detail, static_cast<std::uint8_t>(detail));
        Put(region, record + InteractionOffset::k_TargetObjectHandle, handle);
    }
}

TEST_F(RuntimeTests, ObjectSelectionIsTheFirstRecordOfEachAppliedActionWithItsMaskBit)
{
    Snapshot snapshot{};
    std::vector<std::uint8_t>& actions{ CaptureRegion(snapshot, RegionId::PlayerActions, RegionSize(RegionId::PlayerActions)) };
    PutSelection(actions, 1, InteractionKind::GrabWeapon, InteractionDetail::GrabWeapon, 0xAA010021);
    PutSelection(actions, 5, InteractionKind::GrabObjective, InteractionDetail::None, 0xF1A60001);
    PutSelection(actions, 9, InteractionKind::EnterVehicle, InteractionDetail::FirstSeat, 0xBB010031);
    // Player 3 has data but no bit in the mask: no action this tick.
    PutSelection(actions, 3, InteractionKind::Hijack, InteractionDetail::ZeroSeat, 0xCC010041);
    // The second record of an action is not the selection of the engine.
    namespace ActionOffset = Blam::Layout::Action::Type::Offset;
    Put(actions, ActionOffset::k_AppliedActionsOffset + Blam::Layout::Action::Type::Size::k_PlayerActionSize + ActionOffset::k_ActionInteractionOffset + 0xC,
        static_cast<std::uint8_t>(InteractionKind::Hijack));
    Put(actions, ActionOffset::k_AppliedMaskOffset, static_cast<std::uint32_t>((1u << 1) | (1u << 5) | (1u << 9)));

    m_Tables.m_InteractionService.UpdateObjectSelections(snapshot);
    const auto selections{ m_Tables.m_InteractionStore.AcquireSelections() };
    ASSERT_NE(selections, nullptr);

    EXPECT_EQ((*selections)[1].Kind, InteractionKind::GrabWeapon);
    EXPECT_EQ((*selections)[1].Detail, InteractionDetail::GrabWeapon);
    EXPECT_EQ((*selections)[1].TargetHandle, 0xAA010021u);
    EXPECT_EQ((*selections)[5].Kind, InteractionKind::GrabObjective);
    EXPECT_EQ((*selections)[5].TargetHandle, 0xF1A60001u);
    EXPECT_EQ((*selections)[9].Kind, InteractionKind::EnterVehicle);
    EXPECT_EQ((*selections)[9].Detail, InteractionDetail::FirstSeat);
    EXPECT_EQ((*selections)[9].TargetHandle, 0xBB010031u);

    for (const std::size_t player : { std::size_t{ 0 }, std::size_t{ 3 }, std::size_t{ 15 } })
    {
        EXPECT_EQ((*selections)[player].Kind, InteractionKind::None) << player;
        EXPECT_EQ((*selections)[player].Detail, InteractionDetail::None) << player;
        EXPECT_EQ((*selections)[player].TargetHandle, k_NoHandle) << player;
    }
}

TEST_F(RuntimeTests, ObjectSelectionsAreNoneWithAnEmptyRegionOrAnEmptyMask)
{
    // Not captured: a tick without published actions, no port, or a recording made before the region existed.
    m_Tables.m_InteractionService.UpdateObjectSelections(Snapshot{});
    auto selections{ m_Tables.m_InteractionStore.AcquireSelections() };
    ASSERT_NE(selections, nullptr);
    for (const auto& selection : *selections)
    {
        EXPECT_EQ(selection.Kind, InteractionKind::None);
        EXPECT_EQ(selection.TargetHandle, k_NoHandle);
    }

    // Captured, mask 0.
    Snapshot snapshot{};
    std::vector<std::uint8_t>& actions{ CaptureRegion(snapshot, RegionId::PlayerActions, RegionSize(RegionId::PlayerActions)) };
    PutSelection(actions, 2, InteractionKind::GrabWeapon, InteractionDetail::GrabWeapon, 0xAA010021);
    m_Tables.m_InteractionService.UpdateObjectSelections(snapshot);
    selections = m_Tables.m_InteractionStore.AcquireSelections();
    ASSERT_NE(selections, nullptr);
    for (const auto& selection : *selections) EXPECT_EQ(selection.Kind, InteractionKind::None);

    m_Tables.m_InteractionService.Cleanup();
    EXPECT_EQ(m_Tables.m_InteractionStore.AcquireSelections(), nullptr);
}