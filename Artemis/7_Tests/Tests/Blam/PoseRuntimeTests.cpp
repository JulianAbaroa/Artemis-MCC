#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Game.Type;
import Blam.Runtime.Object.State;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Player.Type;
import Blam.Runtime.Pose.System;
import Tests.Support.Blam;
import Tests.Support.Pose;
import std;

// The pose frame of a tick of Blam.Runtime (GRAB.1 A, DA0429): the players, their children, their parents and the flags, from tables built by hand.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Semantic::Type::Physics;
    using Common::Team::Type::Team;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::Runtime::Game::Type::Alive::AliveGame;
    using Blam::Runtime::Game::Type::Alive::AliveMegaloObject;
    using Blam::Runtime::Object::State::BoneMatricesStore;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Alive::ObjectTable;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::Crate::Crate;
    using Blam::Runtime::Object::Type::Equipment::Equipment;
    using Blam::Runtime::Object::Type::Placement::Placement;
    using Blam::Runtime::Object::Type::Projectile::Projectile;
    using Blam::Runtime::Object::Type::Scenery::Scenery;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Blam::Runtime::Object::Type::Weapon::Weapon;
    using Blam::Runtime::Pose::System::ChoosePart;
    using Blam::Runtime::Player::Type::Alive::AlivePlayer;
    using Blam::Runtime::Player::Type::Alive::PlayerTable;
    using Tests::Support::Blam::OwnedObject;
    using Tests::Support::Blam::Put;
    using Tests::Support::Blam::PutObject;
    using Tests::Support::Pose::NodeOf;

    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;

    constexpr std::uint32_t k_P0{ 0x1000'0000u };
    constexpr std::uint32_t k_P1{ 0x1001'0001u };
    constexpr std::uint32_t k_P2{ 0x1002'0002u };

    constexpr std::uint32_t k_Biped0{ 0x2000'0010u };
    constexpr std::uint32_t k_Vehicle{ 0x2001'0011u };
    constexpr std::uint32_t k_Weapon0{ 0x2002'0012u };
    constexpr std::uint32_t k_Ability{ 0x2003'0013u };
    constexpr std::uint32_t k_Attachment{ 0x2004'0014u };
    constexpr std::uint32_t k_DeadBiped{ 0x2005'0015u };
    constexpr std::uint32_t k_Biped2{ 0x2006'0016u };
    constexpr std::uint32_t k_CarriedFlag{ 0x2007'0017u };
    constexpr std::uint32_t k_GroundFlag{ 0x2008'0018u };
    constexpr std::uint32_t k_LooseWeapon{ 0x2009'0019u };
    constexpr std::uint32_t k_Pistol{ 0x200A'001Au };
    constexpr std::uint32_t k_Turret{ 0x200B'001Bu };
    constexpr std::uint32_t k_EmptyVehicle{ 0x200C'001Cu };
    constexpr std::uint32_t k_EmptyTurret{ 0x200D'001Du };
    constexpr std::uint32_t k_Biped1{ 0x200E'001Eu };

    // Bytes of a datum with the two appearance blocks at 0x300 and 0x340: colors (size, bytes) and regions.
    auto MakeDatum(std::uint32_t handle, std::uint8_t seed) -> OwnedObject
    {
        OwnedObject datum{ .Handle = handle, .Address = static_cast<std::uintptr_t>(0x7FF000000000) + handle, .KindId = 0, .Bytes = std::vector<std::uint8_t>(0x400, 0) };
        Put(datum.Bytes, ObjeOffset::k_Block188Size, std::uint16_t{ 8 });
        Put(datum.Bytes, ObjeOffset::k_Block188Offset, std::uint16_t{ 0x300 });
        Put(datum.Bytes, ObjeOffset::k_RegionStateSize, std::uint16_t{ 6 });
        Put(datum.Bytes, ObjeOffset::k_RegionStateOffset, std::uint16_t{ 0x340 });
        for (std::size_t index{ 0 }; index < 8; ++index) datum.Bytes[0x300 + index] = static_cast<std::uint8_t>(seed + index);
        for (std::size_t index{ 0 }; index < 6; ++index) datum.Bytes[0x340 + index] = static_cast<std::uint8_t>(0x80 + seed + index);
        return datum;
    }

    // A tick of a match: tables, bone matrices and the Snapshot with the datums.
    struct Scene
    {
        ObjectTable Objects{};
        BoneMatricesStore Bones{};
        PlayerTable Players{};
        AliveGame Game{};
        Snapshot Raw{};

        // Adds an object with one node at (x, 0, 0), its datum in the Snapshot and its links.
        auto AddObject(std::uint32_t handle, std::uint32_t parent, std::uint32_t child, std::uint32_t sibling, float x, bool isWeapon = false, bool isBones = true) -> void
        {
            AliveObject object{ .DatumIndex = 0x3000'0000u + handle };
            object.Handle = handle;
            object.ParentHandle = parent;
            object.ChildHandle = child;
            object.NextSiblingHandle = sibling;
            if (isWeapon) object.Specific = Weapon{};
            Objects.emplace(handle, object);

            if (isBones) Bones.Write(handle).Matrices = { NodeOf({ 1, 0, 0, 0, 1, 0, 0, 0, 1 }, x, 0, 0), NodeOf({ 1, 0, 0, 0, 1, 0, 0, 0, 1 }, x, 1, 0) };
            PutObject(Raw, MakeDatum(handle, static_cast<std::uint8_t>(handle & 0xFF)));
        }

        auto AddPlayer(std::uint32_t handle, Team team, std::uint32_t biped) -> void
        {
            AlivePlayer player{};
            player.Handle = handle;
            player.Team = team;
            player.AliveBipedHandle = biped;
            player.CurrentBipedHandle = biped;
            player.DeadBipedHandle = k_NoHandle;
            Players.emplace(handle, player);
        }

        auto Build(bool isFilm = false) const -> PoseFrame
        {
            return Blam::Runtime::Pose::System::BuildPoseFrame(Raw, Objects, Bones, Players, Game, 77, 3006, isFilm);
        }
    };

    // Player 0 with a biped that holds a weapon (which has an attachment) and an armor ability and rides a vehicle, a dead player 1, player 2 whose
    // biped carries a flag, a flag on the ground and a weapon on the ground that nobody tracks.
    auto MakeScene() -> Scene
    {
        Scene scene{};
        scene.Game.EngineTick = 1234;

        scene.AddObject(k_Biped0, k_Vehicle, k_Weapon0, k_NoHandle, 10);
        scene.AddObject(k_Vehicle, k_NoHandle, k_NoHandle, k_NoHandle, 11);
        scene.AddObject(k_Weapon0, k_Biped0, k_Attachment, k_Ability, 12, true);
        scene.AddObject(k_Attachment, k_Weapon0, k_NoHandle, k_NoHandle, 13);
        scene.AddObject(k_Ability, k_Biped0, k_NoHandle, k_NoHandle, 14);

        scene.AddObject(k_DeadBiped, k_NoHandle, k_NoHandle, k_NoHandle, 15);
        scene.AddObject(k_Biped2, k_NoHandle, k_CarriedFlag, k_NoHandle, 16);
        scene.AddObject(k_CarriedFlag, k_Biped2, k_NoHandle, k_Pistol, 17, true);
        scene.AddObject(k_Pistol, k_Biped2, k_NoHandle, k_NoHandle, 20, true);
        scene.AddObject(k_GroundFlag, k_NoHandle, k_NoHandle, k_NoHandle, 18, true);
        scene.AddObject(k_LooseWeapon, k_NoHandle, k_NoHandle, k_NoHandle, 19, true);

        // The biped 0 holds weapon 0 in slot 0 and its ability. The biped 2 holds the flag (in Reach the flag is the weapon in the hand) and keeps a pistol.
        scene.Objects.at(k_Biped0).Specific = Biped{ .PrimaryWeaponHandle = k_Weapon0, .SecondaryWeaponHandle = k_NoHandle, .EquippedWeaponHandle = k_Weapon0,
            .ArmorAbilityHandle = k_Ability };
        scene.Objects.at(k_Biped2).Specific = Biped{ .PrimaryWeaponHandle = k_CarriedFlag, .SecondaryWeaponHandle = k_Pistol,
            .EquippedWeaponHandle = k_CarriedFlag, .ArmorAbilityHandle = k_NoHandle };

        scene.AddPlayer(k_P0, Team::Red, k_Biped0);
        scene.AddPlayer(k_P1, Team::Blue, k_NoHandle);
        scene.Players[k_P1].DeadBipedHandle = k_DeadBiped;
        scene.AddPlayer(k_P2, Team::Blue, k_Biped2);

        scene.Game.MegaloObjects.push_back(AliveMegaloObject{ .ObjectHandle = k_GroundFlag, .State = 0 });
        scene.Game.MegaloObjects.push_back(AliveMegaloObject{ .ObjectHandle = k_CarriedFlag, .State = 1 });
        return scene;
    }

    // A vehicle with a driver (player 0), a passenger (player 1) and a gunner (player 2), who hangs from its turret, and an empty one with its turret.
    auto MakeCrew() -> Scene
    {
        Scene scene{};
        scene.AddObject(k_Vehicle, k_NoHandle, k_Biped0, k_NoHandle, 1);
        scene.AddObject(k_Biped0, k_Vehicle, k_Weapon0, k_Turret, 2);
        scene.AddObject(k_Weapon0, k_Biped0, k_NoHandle, k_NoHandle, 3, true);
        scene.AddObject(k_Turret, k_Vehicle, k_Biped2, k_Biped1, 4);
        scene.AddObject(k_Biped2, k_Turret, k_NoHandle, k_NoHandle, 5);
        scene.AddObject(k_Biped1, k_Vehicle, k_NoHandle, k_NoHandle, 6);
        scene.AddObject(k_EmptyVehicle, k_NoHandle, k_EmptyTurret, k_NoHandle, 7);
        scene.AddObject(k_EmptyTurret, k_EmptyVehicle, k_NoHandle, k_NoHandle, 8);
        for (const std::uint32_t handle : { k_Vehicle, k_Turret, k_EmptyVehicle, k_EmptyTurret }) scene.Objects.at(handle).Specific = Vehicle{};

        scene.AddPlayer(k_P0, Team::Red, k_Biped0);
        scene.AddPlayer(k_P1, Team::Red, k_Biped1);
        scene.AddPlayer(k_P2, Team::Red, k_Biped2);
        return scene;
    }

    auto HandlesOf(const PoseFrame& frame) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> handles{};
        for (const PoseObject& object : frame.Objects) handles.push_back(object.Handle);
        return handles;
    }

    auto Find(const PoseFrame& frame, std::uint32_t handle) -> const PoseObject*
    {
        for (const PoseObject& object : frame.Objects)
        {
            if (object.Handle == handle) return &object;
        }
        return nullptr;
    }
}

TEST(PoseRuntimeTests, ThePlayersTheirChildrenTheirParentsAndTheFlagsComeOutInOrder)
{
    const PoseFrame frame{ MakeScene().Build() };

    EXPECT_EQ(frame.MatchId, 77u);
    EXPECT_EQ(frame.MapId, 3006u);
    EXPECT_EQ(frame.GameTick, 1234u);

    // Player 0: biped, vehicle, then the chain of children (the weapon, its attachment, then its sibling the ability). The dead player has no
    // biped. Player 2: biped and its pistol (the flag it carries is World). Then the flags by handle. The loose weapon is nobody's.
    const std::vector<std::uint32_t> expected{ k_Biped0, k_Vehicle, k_Weapon0, k_Attachment, k_Ability, k_Biped2, k_Pistol, k_CarriedFlag, k_GroundFlag };
    EXPECT_EQ(HandlesOf(frame), expected);
}

TEST(PoseRuntimeTests, EachObjectHasItsRoleOwnerTeamAndDefinition)
{
    const PoseFrame frame{ MakeScene().Build() };

    const auto expect{ [&](std::uint32_t handle, PoseRole role, std::uint32_t owner, Team team, std::uint32_t parent) {
        const PoseObject* object{ Find(frame, handle) };
        ASSERT_NE(object, nullptr) << std::format("{:08X}", handle);
        EXPECT_EQ(object->Role, role) << std::format("{:08X}", handle);
        EXPECT_EQ(object->OwnerPlayer, owner) << std::format("{:08X}", handle);
        EXPECT_EQ(object->Team, static_cast<std::uint8_t>(team)) << std::format("{:08X}", handle);
        EXPECT_EQ(object->ParentHandle, parent) << std::format("{:08X}", handle);
        EXPECT_EQ(object->DefinitionIndex, 0x3000'0000u + handle) << std::format("{:08X}", handle);
        EXPECT_EQ(object->Nodes.size(), 2u);
    } };

    expect(k_Biped0, PoseRole::Biped, k_P0, Team::Red, k_Vehicle);
    expect(k_Vehicle, PoseRole::Parent, k_P0, Team::Red, k_NoHandle);
    expect(k_Weapon0, PoseRole::Child, k_P0, Team::Red, k_Biped0);
    expect(k_Attachment, PoseRole::Child, k_P0, Team::Red, k_Weapon0);
    expect(k_Ability, PoseRole::Child, k_P0, Team::Red, k_Biped0);
    expect(k_Biped2, PoseRole::Biped, k_P2, Team::Blue, k_NoHandle);
    expect(k_Pistol, PoseRole::Child, k_P2, Team::Blue, k_Biped2);
    expect(k_CarriedFlag, PoseRole::World, k_NoHandle, Team::Neutral, k_Biped2);
    expect(k_GroundFlag, PoseRole::World, k_NoHandle, Team::Neutral, k_NoHandle);
}

TEST(PoseRuntimeTests, EachChildHasItsPartAndTheOthersHaveNone)
{
    const PoseFrame frame{ MakeScene().Build() };

    EXPECT_EQ(Find(frame, k_Weapon0)->Part, PosePart::EquippedWeapon);
    EXPECT_EQ(Find(frame, k_Attachment)->Part, PosePart::OtherChild);
    EXPECT_EQ(Find(frame, k_Ability)->Part, PosePart::ArmorAbility);
    // The flag in the hand stays World and has no part, and the weapon in a slot behind it is unequipped.
    EXPECT_EQ(Find(frame, k_Pistol)->Part, PosePart::UnequippedWeapon);
    EXPECT_EQ(Find(frame, k_CarriedFlag)->Part, PosePart::Unknown);
    EXPECT_EQ(Find(frame, k_Biped0)->Part, PosePart::Unknown);
    EXPECT_EQ(Find(frame, k_Vehicle)->Part, PosePart::Unknown);
}

TEST(PoseRuntimeTests, AChildOfABipedTheTableDidNotDecodeHasAnUnknownPart)
{
    Scene scene{ MakeScene() };
    scene.Objects.at(k_Biped0).Specific = {};

    EXPECT_EQ(Find(scene.Build(), k_Weapon0)->Part, PosePart::Unknown);
}

TEST(PoseRuntimeTests, ThePartOfAChildFollowsTheHandlesOfItsBiped)
{
    constexpr std::uint32_t k_A{ 0x3000'0001u };
    constexpr std::uint32_t k_B{ 0x3001'0002u };
    constexpr std::uint32_t k_Ability2{ 0x3002'0003u };
    constexpr std::uint32_t k_Knife{ 0x3003'0004u };

    // Weapon A in slot 0 and in the hand, B in slot 1.
    const Biped slot0{ .PrimaryWeaponHandle = k_A, .SecondaryWeaponHandle = k_B, .EquippedWeaponHandle = k_A, .ArmorAbilityHandle = k_Ability2 };
    EXPECT_EQ(ChoosePart(k_A, slot0), PosePart::EquippedWeapon);
    EXPECT_EQ(ChoosePart(k_B, slot0), PosePart::UnequippedWeapon);
    EXPECT_EQ(ChoosePart(k_Ability2, slot0), PosePart::ArmorAbility);
    EXPECT_EQ(ChoosePart(k_Knife, slot0), PosePart::OtherChild);

    // The secondary weapon in the hand.
    const Biped slot1{ .PrimaryWeaponHandle = k_A, .SecondaryWeaponHandle = k_B, .EquippedWeaponHandle = k_B, .ArmorAbilityHandle = k_NoHandle };
    EXPECT_EQ(ChoosePart(k_A, slot1), PosePart::UnequippedWeapon);
    EXPECT_EQ(ChoosePart(k_B, slot1), PosePart::EquippedWeapon);

    // In a vehicle nothing is in the hand: both are put away.
    const Biped vehicle{ .PrimaryWeaponHandle = k_A, .SecondaryWeaponHandle = k_B, .EquippedWeaponHandle = k_NoHandle, .ArmorAbilityHandle = k_NoHandle };
    EXPECT_EQ(ChoosePart(k_A, vehicle), PosePart::UnequippedWeapon);
    EXPECT_EQ(ChoosePart(k_B, vehicle), PosePart::UnequippedWeapon);

    // Empty handles never match a child.
    const Biped empty{ .PrimaryWeaponHandle = k_NoHandle, .SecondaryWeaponHandle = k_NoHandle, .EquippedWeaponHandle = k_NoHandle,
        .ArmorAbilityHandle = k_NoHandle };
    EXPECT_EQ(ChoosePart(k_Knife, empty), PosePart::OtherChild);
    EXPECT_EQ(ChoosePart(k_NoHandle, empty), PosePart::OtherChild);
}

TEST(PoseRuntimeTests, ADeadPlayerALooseWeaponAndTheDeadBodyAreLeftOut)
{
    const PoseFrame frame{ MakeScene().Build() };

    EXPECT_EQ(Find(frame, k_DeadBiped), nullptr);
    EXPECT_EQ(Find(frame, k_LooseWeapon), nullptr);
}

TEST(PoseRuntimeTests, ACarriedFlagIsWorldOnceAndNotAChildOfItsCarrier)
{
    const PoseFrame frame{ MakeScene().Build() };

    const std::size_t count{ static_cast<std::size_t>(std::ranges::count(HandlesOf(frame), k_CarriedFlag)) };
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(Find(frame, k_CarriedFlag)->Role, PoseRole::World);
}

TEST(PoseRuntimeTests, TheOrderDoesNotDependOnTheOrderOfTheTables)
{
    Scene forward{ MakeScene() };

    Scene reverse{};
    reverse.Game = forward.Game;
    const std::array<std::uint32_t, 3> players{ k_P2, k_P1, k_P0 };
    for (const std::uint32_t handle : players) reverse.Players.emplace(handle, forward.Players.at(handle));
    for (const auto& [handle, object] : forward.Objects) reverse.Objects.emplace(handle, object);
    reverse.Raw = forward.Raw;
    for (const auto& [handle, object] : forward.Objects) reverse.Bones.Write(handle).Matrices = forward.Bones.Get(handle)->Matrices;
    std::ranges::reverse(reverse.Game.MegaloObjects);

    EXPECT_EQ(Blam::Layout::Pose::System::Quantize(forward.Build()), Blam::Layout::Pose::System::Quantize(reverse.Build()));
}

TEST(PoseRuntimeTests, TwoPlayersInOneVehicleGiveItOnce)
{
    Scene scene{};
    scene.AddObject(k_Biped0, k_Vehicle, k_NoHandle, k_NoHandle, 1);
    scene.AddObject(k_Biped2, k_Vehicle, k_NoHandle, k_NoHandle, 2);
    scene.AddObject(k_Vehicle, k_NoHandle, k_Biped0, k_NoHandle, 3);
    scene.AddPlayer(k_P0, Team::Red, k_Biped0);
    scene.AddPlayer(k_P2, Team::Blue, k_Biped2);

    const PoseFrame frame{ scene.Build() };
    const std::vector<std::uint32_t> expected{ k_Biped0, k_Vehicle, k_Biped2 };
    EXPECT_EQ(HandlesOf(frame), expected);
    EXPECT_EQ(Find(frame, k_Vehicle)->OwnerPlayer, k_P0) << "the first player by index is the owner";
}

TEST(PoseRuntimeTests, AFilmHasEachVehicleOnceWithItsTurretWhoeverIsInIt)
{
    const PoseFrame frame{ MakeCrew().Build(true) };

    const std::vector<std::uint32_t> expected{ k_Biped0, k_Weapon0, k_Biped1, k_Biped2, k_Vehicle, k_Turret, k_EmptyVehicle, k_EmptyTurret };
    EXPECT_EQ(HandlesOf(frame), expected);
    for (const std::uint32_t handle : { k_Vehicle, k_Turret, k_EmptyVehicle, k_EmptyTurret })
    {
        const PoseObject* object{ Find(frame, handle) };
        ASSERT_NE(object, nullptr);
        EXPECT_EQ(object->Role, PoseRole::World);
        EXPECT_EQ(object->OwnerPlayer, k_NoHandle);
        EXPECT_EQ(object->Team, static_cast<std::uint8_t>(Team::Neutral));
        EXPECT_EQ(object->Part, PosePart::Unknown);
    }
    EXPECT_EQ(Find(frame, k_Turret)->ParentHandle, k_Vehicle);
    EXPECT_EQ(Find(frame, k_Biped2)->ParentHandle, k_Turret);
}

TEST(PoseRuntimeTests, AFilmHasTheVehicleOfAGunnerAlone)
{
    Scene scene{ MakeCrew() };
    scene.Players.erase(k_P0);
    scene.Players.erase(k_P1);

    const PoseFrame frame{ scene.Build(true) };
    EXPECT_NE(Find(frame, k_Vehicle), nullptr);
    EXPECT_NE(Find(frame, k_Turret), nullptr);

    // With nothing loose above the player, what it hangs from is there anyway, as in a match.
    scene.Objects.at(k_Vehicle).Specific = {};
    scene.Objects.at(k_Turret).Specific = {};
    EXPECT_NE(Find(scene.Build(true), k_Turret), nullptr);
}

TEST(PoseRuntimeTests, AMatchHasOnlyWhatEachBipedHangsFrom)
{
    const PoseFrame frame{ MakeCrew().Build() };

    const std::vector<std::uint32_t> expected{ k_Biped0, k_Vehicle, k_Weapon0, k_Biped1, k_Biped2, k_Turret };
    EXPECT_EQ(HandlesOf(frame), expected);
    EXPECT_EQ(Find(frame, k_Vehicle)->Role, PoseRole::Parent);
    EXPECT_EQ(Find(frame, k_Turret)->Role, PoseRole::Parent);
}

TEST(PoseRuntimeTests, AFlagCarriedInAVehicleKeepsItsTeamInAFilm)
{
    Scene scene{ MakeScene() };
    scene.Objects.at(k_Vehicle).ChildHandle = k_GroundFlag;
    scene.Objects.at(k_GroundFlag).ParentHandle = k_Vehicle;
    scene.Objects.at(k_GroundFlag).Multiplayer.emplace().Team = Team::Blue;

    const PoseFrame frame{ scene.Build(true) };
    EXPECT_EQ(std::ranges::count(HandlesOf(frame), k_GroundFlag), 1);
    EXPECT_EQ(Find(frame, k_GroundFlag)->Team, static_cast<std::uint8_t>(Team::Blue));
}

TEST(PoseRuntimeTests, AFilmHasTheLooseWeaponAndTheBodyAndAMatchDoesNot)
{
    Scene scene{ MakeScene() };
    scene.Objects.at(k_DeadBiped).Specific = Biped{};

    const PoseFrame film{ scene.Build(true) };
    ASSERT_NE(Find(film, k_LooseWeapon), nullptr);
    EXPECT_EQ(Find(film, k_LooseWeapon)->Role, PoseRole::World);
    ASSERT_NE(Find(film, k_DeadBiped), nullptr);
    EXPECT_EQ(Find(film, k_DeadBiped)->Role, PoseRole::World);
    // What a player has stays his.
    EXPECT_EQ(Find(film, k_Weapon0)->Role, PoseRole::Child);

    const PoseFrame match{ scene.Build() };
    EXPECT_EQ(Find(match, k_LooseWeapon), nullptr);
    EXPECT_EQ(Find(match, k_DeadBiped), nullptr);
}

// One in the air is of the world. One that is stuck goes with what it is stuck to, and a biped has it as a child.
TEST(PoseRuntimeTests, AFilmHasTheProjectilesAndAMatchOnlyTheOneStuckToABiped)
{
    constexpr std::uint32_t k_Flying{ 0x2010'0020u };
    constexpr std::uint32_t k_Stuck{ 0x2011'0021u };
    constexpr std::uint32_t k_OnVehicle{ 0x2012'0022u };

    Scene scene{ MakeScene() };
    scene.AddObject(k_Flying, k_NoHandle, k_NoHandle, k_NoHandle, 30);
    scene.AddObject(k_Stuck, k_Biped0, k_NoHandle, k_NoHandle, 31);
    scene.AddObject(k_OnVehicle, k_Vehicle, k_NoHandle, k_NoHandle, 32);
    scene.Objects.at(k_Ability).NextSiblingHandle = k_Stuck;
    scene.Objects.at(k_Vehicle).ChildHandle = k_OnVehicle;
    scene.Objects.at(k_Vehicle).Specific = Vehicle{};
    for (const std::uint32_t handle : { k_Flying, k_Stuck, k_OnVehicle }) scene.Objects.at(handle).Specific = Projectile{};

    const PoseFrame film{ scene.Build(true) };
    ASSERT_NE(Find(film, k_Flying), nullptr);
    EXPECT_EQ(Find(film, k_Flying)->Role, PoseRole::World);
    ASSERT_NE(Find(film, k_OnVehicle), nullptr);
    EXPECT_EQ(Find(film, k_OnVehicle)->Role, PoseRole::World);
    ASSERT_NE(Find(film, k_Stuck), nullptr);
    EXPECT_EQ(Find(film, k_Stuck)->Role, PoseRole::Child);
    EXPECT_EQ(Find(film, k_Stuck)->Part, PosePart::OtherChild);

    const PoseFrame match{ scene.Build() };
    EXPECT_EQ(Find(match, k_Flying), nullptr);
    EXPECT_EQ(Find(match, k_OnVehicle), nullptr);
    EXPECT_NE(Find(match, k_Stuck), nullptr);
}

TEST(PoseRuntimeTests, AWeaponTheEngineHidesComesHidden)
{
    using Blam::Layout::Object::Type::Constant::k_ObjectFlagsOffset;

    Scene scene{ MakeScene() };
    scene.Raw = Snapshot{};
    OwnedObject datum{ MakeDatum(k_LooseWeapon, 1) };
    // Other flags next to the one of object_hide.
    Put(datum.Bytes, k_ObjectFlagsOffset, std::uint32_t{ 0x103 });
    PutObject(scene.Raw, datum);
    datum = MakeDatum(k_Weapon0, 1);
    Put(datum.Bytes, k_ObjectFlagsOffset, std::uint32_t{ 0x102 });
    PutObject(scene.Raw, datum);

    const PoseFrame film{ scene.Build(true) };
    for (const PoseObject& object : film.Objects) EXPECT_EQ(object.IsHidden, object.Handle == k_LooseWeapon) << object.Handle;
}

TEST(PoseRuntimeTests, WhatTheEngineCanMoveIsLoose)
{
    using Blam::Runtime::Pose::System::IsLoose;

    AliveObject object{};
    EXPECT_FALSE(IsLoose(object));
    object.Specific = Scenery{};
    EXPECT_FALSE(IsLoose(object));
    object.Specific = Projectile{};
    EXPECT_TRUE(IsLoose(object));
    object.Specific = Equipment{};
    EXPECT_TRUE(IsLoose(object));

    // A crate of the map itself has no placement.
    object.Specific = Crate{};
    EXPECT_TRUE(IsLoose(object));
    for (const auto& [physics, isLoose] : { std::pair{ Physics::Normal, true }, std::pair{ Physics::Fixed, false }, std::pair{ Physics::Phased, false } })
    {
        object.Placement = Placement{ .Physics = physics };
        EXPECT_EQ(IsLoose(object), isLoose) << static_cast<int>(physics);
    }
}

TEST(PoseRuntimeTests, WhatHangsFromAFlagIsInAFilmWithoutItsTeam)
{
    constexpr std::uint32_t k_Beacon{ 0x200F'001Fu };

    Scene scene{ MakeScene() };
    scene.AddObject(k_Beacon, k_GroundFlag, k_NoHandle, k_NoHandle, 21);
    scene.Objects.at(k_GroundFlag).ChildHandle = k_Beacon;
    scene.Objects.at(k_GroundFlag).Multiplayer.emplace().Team = Team::Blue;

    const PoseFrame film{ scene.Build(true) };
    ASSERT_NE(Find(film, k_Beacon), nullptr);
    EXPECT_EQ(Find(film, k_Beacon)->Role, PoseRole::World);
    EXPECT_EQ(Find(film, k_Beacon)->Team, static_cast<std::uint8_t>(Team::Neutral));
    EXPECT_EQ(Find(scene.Build(), k_Beacon), nullptr);
}

TEST(PoseRuntimeTests, ATurretOnAFixedCrateIsInAFilmRiddenOrEmptyAndTheCrateIsNot)
{
    constexpr std::uint32_t k_Crate{ 0x200F'001Fu };

    Scene scene{ MakeCrew() };
    scene.AddObject(k_Crate, k_NoHandle, k_EmptyTurret, k_NoHandle, 9);
    scene.Objects.at(k_Crate).Specific = Crate{};
    scene.Objects.at(k_Crate).Placement = Placement{ .Physics = Physics::Fixed };
    scene.Objects.at(k_EmptyVehicle).ChildHandle = k_NoHandle;
    scene.Objects.at(k_EmptyTurret).ParentHandle = k_Crate;

    const PoseFrame empty{ scene.Build(true) };
    EXPECT_NE(Find(empty, k_EmptyTurret), nullptr);
    EXPECT_EQ(Find(empty, k_Crate), nullptr);

    scene.Objects.at(k_Biped0).ParentHandle = k_EmptyTurret;
    scene.Objects.at(k_EmptyTurret).ChildHandle = k_Biped0;
    const PoseFrame ridden{ scene.Build(true) };
    EXPECT_NE(Find(ridden, k_EmptyTurret), nullptr);
    EXPECT_EQ(Find(ridden, k_Crate), nullptr);
}

TEST(PoseRuntimeTests, ABodyInASeatIsInAFilmOnce)
{
    Scene scene{ MakeCrew() };
    scene.Players.erase(k_P1);
    scene.Objects.at(k_Biped1).Specific = Biped{};

    const PoseFrame frame{ scene.Build(true) };
    EXPECT_EQ(std::ranges::count(HandlesOf(frame), k_Biped1), 1);
    EXPECT_EQ(Find(frame, k_Biped1)->Role, PoseRole::World);
}

TEST(PoseRuntimeTests, ALooseObjectAfterASiblingTheTableHasNotGotIsInAFilm)
{
    Scene scene{ MakeCrew() };
    // The turret of the empty vehicle comes after a sibling that is not in the table.
    scene.Objects.at(k_EmptyVehicle).ChildHandle = k_Pistol;

    const PoseFrame frame{ scene.Build(true) };
    EXPECT_EQ(std::ranges::count(HandlesOf(frame), k_EmptyTurret), 1);
}

TEST(PoseRuntimeTests, AFilmSampleHasTheObjectsAndInMultiplayerThePlacements)
{
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsSize;
    using Blam::Layout::Object::Type::Constant::k_GameModeMultiplayer;
    using Blam::Layout::Object::Type::Constant::k_GameModeTypeOffset;
    using Blam::Layout::Snapshot::Type::RegionId;
    using Blam::Layout::Snapshot::Type::RegionSize;
    using Blam::Runtime::Pose::System::IsFilmSample;

    Snapshot snapshot{};
    EXPECT_FALSE(IsFilmSample(snapshot)) << "nothing says the mode";

    std::vector<std::uint8_t>& globals{ snapshot.Regions[static_cast<std::size_t>(RegionId::GameGlobals)].Bytes };
    globals.assign(k_GameGlobalsSize, std::uint8_t{ 0 });
    globals[k_GameModeTypeOffset] = 1;
    EXPECT_TRUE(IsFilmSample(snapshot)) << "a campaign has no placements";

    globals[k_GameModeTypeOffset] = k_GameModeMultiplayer;
    EXPECT_FALSE(IsFilmSample(snapshot));
    snapshot.Regions[static_cast<std::size_t>(RegionId::Placements)].Bytes.assign(RegionSize(RegionId::Placements), std::uint8_t{ 0 });
    EXPECT_TRUE(IsFilmSample(snapshot));

    snapshot.IsLight = true;
    EXPECT_FALSE(IsFilmSample(snapshot));
}

TEST(PoseRuntimeTests, AParentLoopEnds)
{
    Scene scene{ MakeCrew() };
    scene.Objects.at(k_Vehicle).ParentHandle = k_Turret;

    const std::vector<std::uint32_t> handles{ HandlesOf(scene.Build(true)) };
    EXPECT_EQ(std::ranges::count(handles, k_Vehicle), 1);
    EXPECT_EQ(std::ranges::count(handles, k_Turret), 1);
}

TEST(PoseRuntimeTests, AnObjectWithoutMatricesIsLeftOutButItsChildrenAreNot)
{
    Scene scene{};
    scene.AddObject(k_Biped0, k_NoHandle, k_Weapon0, k_NoHandle, 1, false, false);
    scene.AddObject(k_Weapon0, k_Biped0, k_NoHandle, k_NoHandle, 2, true);
    scene.AddPlayer(k_P0, Team::Red, k_Biped0);

    EXPECT_EQ(HandlesOf(scene.Build()), std::vector<std::uint32_t>{ k_Weapon0 });
}

TEST(PoseRuntimeTests, TheAppearanceIsTheTwoBlocksOfTheDatum)
{
    const PoseFrame frame{ MakeScene().Build() };

    const PoseObject* biped{ Find(frame, k_Biped0) };
    ASSERT_NE(biped, nullptr);
    ASSERT_TRUE(biped->Appearance.has_value());

    const std::uint8_t seed{ static_cast<std::uint8_t>(k_Biped0 & 0xFF) };
    ASSERT_EQ(biped->Appearance->Colors.size(), 8u);
    ASSERT_EQ(biped->Appearance->Regions.size(), 6u);
    EXPECT_EQ(biped->Appearance->Colors[0], seed);
    EXPECT_EQ(biped->Appearance->Colors[7], static_cast<std::uint8_t>(seed + 7));
    EXPECT_EQ(biped->Appearance->Regions[0], static_cast<std::uint8_t>(0x80 + seed));
}

TEST(PoseRuntimeTests, ABlockThatDoesNotFitInTheDatumGivesAnEmptyAppearance)
{
    Scene scene{};
    scene.AddObject(k_Biped0, k_NoHandle, k_NoHandle, k_NoHandle, 1);
    scene.AddPlayer(k_P0, Team::Red, k_Biped0);

    // Replace the datum: the colors block points past the end, the regions block does not exist.
    scene.Raw = Snapshot{};
    OwnedObject datum{ MakeDatum(k_Biped0, 1) };
    Put(datum.Bytes, ObjeOffset::k_Block188Offset, std::uint16_t{ 0x3FF });
    Put(datum.Bytes, ObjeOffset::k_RegionStateOffset, std::uint16_t{ 0xFFFF });
    PutObject(scene.Raw, datum);

    const PoseFrame frame{ scene.Build() };
    ASSERT_EQ(frame.Objects.size(), 1u);
    ASSERT_TRUE(frame.Objects[0].Appearance.has_value());
    EXPECT_TRUE(frame.Objects[0].Appearance->Colors.empty());
    EXPECT_TRUE(frame.Objects[0].Appearance->Regions.empty());
}

TEST(PoseRuntimeTests, ANoPlayerSceneGivesTheFlagsOnly)
{
    Scene scene{ MakeScene() };
    scene.Players.clear();

    const std::vector<std::uint32_t> expected{ k_CarriedFlag, k_GroundFlag };
    EXPECT_EQ(HandlesOf(scene.Build()), expected);
}

TEST(PoseRuntimeTests, TheMapVariantHashFollowsTheBlockOfTheGameGlobalsAndIsNothingWithoutThem)
{
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsMapVariant;
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsSize;
    using Blam::Layout::Object::Type::Constant::k_MapVariantSize;
    using Blam::Layout::Snapshot::Type::RegionId;

    Snapshot snapshot{};
    EXPECT_FALSE(Blam::Runtime::Pose::System::HashMapVariant(snapshot).has_value());

    std::vector<std::uint8_t>& globals{ snapshot.Regions[static_cast<std::size_t>(RegionId::GameGlobals)].Bytes };
    globals.assign(k_GameGlobalsSize, std::uint8_t{ 7 });
    const std::optional<std::uint64_t> first{ Blam::Runtime::Pose::System::HashMapVariant(snapshot) };
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(Blam::Runtime::Pose::System::HashMapVariant(snapshot), first);

    // Outside the block nothing counts, inside it every byte does.
    globals[k_GameGlobalsMapVariant - 1] = 9;
    globals[k_GameGlobalsMapVariant + k_MapVariantSize] = 9;
    EXPECT_EQ(Blam::Runtime::Pose::System::HashMapVariant(snapshot), first);
    globals[k_GameGlobalsMapVariant + k_MapVariantSize - 1] = 9;
    EXPECT_NE(Blam::Runtime::Pose::System::HashMapVariant(snapshot), first);

    // A region shorter than the block gives nothing.
    globals.resize(k_GameGlobalsMapVariant + 10);
    EXPECT_FALSE(Blam::Runtime::Pose::System::HashMapVariant(snapshot).has_value());
}
TEST(PoseRuntimeTests, TheMapVariantHashAfterAHotReloadWaitsForTheSnapshotsCapturedBeforeIt)
{
    using Blam::Runtime::Pose::System::ChooseMapVariantHash;
    using Blam::Runtime::Pose::System::k_MaxReplacedSamples;

    constexpr std::uint64_t k_Old{ 0x1234 };
    constexpr std::uint64_t k_New{ 0x5678 };

    // A new match has nothing to wait for.
    EXPECT_EQ(ChooseMapVariantHash(k_Old, 0, 0), k_Old);

    EXPECT_EQ(ChooseMapVariantHash(k_Old, k_Old, 0), 0u);
    EXPECT_EQ(ChooseMapVariantHash(k_Old, k_Old, k_MaxReplacedSamples - 1), 0u);
    EXPECT_EQ(ChooseMapVariantHash(k_New, k_Old, 0), k_New);

    // Two names over the same map variant: the hash is not left at 0.
    EXPECT_EQ(ChooseMapVariantHash(k_Old, k_Old, k_MaxReplacedSamples), k_Old);
}

TEST(PoseRuntimeTests, TheMapVariantNameIsTheSetupThenTheConfigurationThenTheLastMatchOnTheSameMapVariant)
{
    using Blam::Runtime::Pose::System::ChooseMapVariantName;

    constexpr std::uint64_t k_Hash{ 0x1234 };
    constexpr std::uint64_t k_OtherHash{ 0x5678 };

    EXPECT_EQ(ChooseMapVariantName("Map M.1", "Map B6", k_Hash, "Map C", k_Hash), "Map M.1");
    EXPECT_EQ(ChooseMapVariantName("", "Map B6", k_Hash, "Map C", k_Hash), "Map B6");

    // A match started again with no configuration: the name of the last match, only on the same map variant and once the hash is known.
    EXPECT_EQ(ChooseMapVariantName("", "", k_Hash, "Map B6", k_Hash), "Map B6");
    EXPECT_EQ(ChooseMapVariantName("", "", k_OtherHash, "Map B6", k_Hash), "");
    EXPECT_EQ(ChooseMapVariantName("", "", 0, "Map B6", k_Hash), "");
    EXPECT_EQ(ChooseMapVariantName("", "", 0, "", 0), "");
}