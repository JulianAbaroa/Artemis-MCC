export module Blam.Runtime.Pose.System;

import Blam.Layout.Pose.Type;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Game.Type;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Object.State;
import Blam.Runtime.Player.Type;
import std;

export namespace Blam::Runtime::Pose::System
{
    // Builds the PoseFrame of a tick (DA0429) from the Snapshot and the tables the pipeline already decoded.
    // param matchId: The id of the match of the bridge, which is not in the Snapshot.
    // param mapId: The MapId of the scnr tag of the loaded map, which Blam.Runtime does not keep.
    // return: The GameTick is the engine tick of the game globals. The objects are, in this order: for each player by table index with a live biped, the
    // biped (Biped), the object it is attached to (Parent, once even with two players in it) and the chain of its children, recursively and in the
    // order of the engine (Child), then the flags by handle (World). Each object comes out once, with the matrices of the bone store and, always, its
    // appearance. An object without matrices is left out. A Child carries its part (ChoosePart) when its biped is decoded in the table, else Unknown.
    // note: A flag is a weapon the megalo script of the game keeps in its objects array (the same the objective details read), without the tag
    // classification of Perception. It is World whether it lies on the ground or a player carries it, so its role does not change when it is picked
    // up, and it is not repeated in the children of the carrier. A weapon the script tracks that is not a flag is World too.
    // param isFilm: The tick is of a film. No object is a Parent then, and a flag is followed by what hangs from it, Neutral. After the flags come, as World, without owner and Neutral, the trees of what a biped
    // hangs from (a gunner hangs from the turret and the turret from its vehicle: the tree starts at the vehicle) and of every loose object (IsLoose), by the
    // handle of their root (the highest loose object of the chain of parents) and each root followed by its chain of children. So a vehicle comes out once and keeps its role whoever gets in or out.
    // Only a full Snapshot has them all.
    auto BuildPoseFrame(const Blam::Layout::Snapshot::Type::Snapshot& snapshot, const Blam::Runtime::Object::Type::Alive::ObjectTable& objects,
        const Blam::Runtime::Object::State::BoneMatricesStore& bones, const Blam::Runtime::Player::Type::Alive::PlayerTable& players,
        const Blam::Runtime::Game::Type::Alive::AliveGame& game, std::uint32_t matchId, std::uint32_t mapId, bool isFilm = false)
        -> Blam::Layout::Pose::Type::PoseFrame;

    // return: Whether the engine moves the object by itself: a vehicle, a weapon, an equipment (the powerups are), a biped (a body, when no player has it), a
    // projectile (grenades, rockets and the shots that are objects, BOT7) or a crate whose physics in the map variant is not Fixed nor Phased. A film records it
    // also while it is still, and the map of the film leaves it out.
    // note: There are one or two projectiles alive at a time in a match of 16, and almost all are in two samples or more: a line between the samples is good
    // for all but the shots that cross the map in a few ticks. The scenery and the machines (doors and lifts, which do move) belong to the map. The placement
    // comes from the region Placements: without it every crate is loose.
    auto IsLoose(const Blam::Runtime::Object::Type::Alive::AliveObject& object) -> bool;

    // return: Whether the Snapshot has all the frame of a film needs. A light one has not the objects without a player, which would vanish for that sample, and
    // in multiplayer one without the placements would take the fixed crates of the map for loose ones. The other game modes have no placements.
    auto IsFilmSample(const Blam::Layout::Snapshot::Type::Snapshot& snapshot) -> bool;

    // Decides what a child of a biped is (GL1): the weapon in its hand, a weapon it carries and does not hold, its armor ability, or anything else.
    // param handle: Complete handle of the child.
    // param holder: The biped the child hangs from, as the object table decoded it (the same handles the perception reads).
    // return: EquippedWeapon when it is the weapon in the hand (whatever slot), UnequippedWeapon when it is in a slot and not in the hand,
    // ArmorAbility, else OtherChild (the knife, the children of the children). Never Unknown. In a vehicle the equipped handle is k_NoHandle, so both
    // weapons are unequipped.
    auto ChoosePart(std::uint32_t handle, const Blam::Runtime::Object::Type::Biped::Biped& holder) -> Blam::Layout::Pose::Type::PosePart;

    // return: A hash (FNV-1a, 64 bits) of the map variant block the game globals of a full Snapshot hold, which the engine runs (DA0426, the identity of the map
    // variant of a block of the .gpose). Nothing when the Snapshot has not the region GameGlobals (a light one) or it is shorter than the block.
    auto HashMapVariant(const Blam::Layout::Snapshot::Type::Snapshot& snapshot) -> std::optional<std::uint64_t>;

    // The full samples ChooseMapVariantHash waits for another hash after a hot reload.
    inline constexpr std::uint32_t k_MaxReplacedSamples{ 16 };

    // return: The hash the poses say after a map variant was written between rounds (DA0486), or 0 while the Snapshot may still be one captured before the
    // write: it has the replaced hash and less than k_MaxReplacedSamples full samples passed. After those the two map variants are taken as equal.
    // param hash: The HashMapVariant of the Snapshot.
    // param replacedHash: The hash the poses said before the write, 0 when the match is new.
    // param samples: The full samples hashed since the write, before this one.
    auto ChooseMapVariantHash(std::uint64_t hash, std::uint64_t replacedHash, std::uint32_t samples) -> std::uint64_t;

    // return: The name of the map variant the poses of a match say (DA0426): the one the setup asked for, else the recorded configuration the start
    // transplanted, else the name of the last named match when its map variant is this one (a match the training starts again with no configuration).
    // Empty when none applies.
    // param hash: The HashMapVariant of the match, 0 while it is not known.
    // param lastName, lastHash: The name and the hash of the last match that had both.
    auto ChooseMapVariantName(std::string_view setupName, std::string_view startConfigName, std::uint64_t hash, std::string_view lastName,
        std::uint64_t lastHash) -> std::string;
}