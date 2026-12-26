export module Blam.Runtime.Player.Type:Alive;

import Common.Team.Type;
import Common.Math.Type;
import Blam.Layout.Player.Type;
import Blam.Layout.Game.Type;
import std;

namespace
{
    using Common::Team::Type::Team;
    using Common::Math::Type::Vec3;
    using Blam::Layout::Player::Type::Traits::PlayerTraits;
    using Blam::Layout::Game::Type::Offset::k_PowerupCount;
}

export namespace Blam::Runtime::Player::Type::Alive
{
    enum class ConnectionState : std::uint8_t
    {
        Connected = 0x01,
        Disconnected = 0x02,
        Connecting = 0x08,
    };

    // Snapshot of one entry of the engine player table.
    struct AlivePlayer
    {
        // The salt is in the high 16 bits and the table index in the low 16 bits.
        std::uint32_t Handle{};

        // Identity of the person, the same when they leave and come back with another handle. 0 without one (a bot).
        std::uint64_t Xuid{};

        ConnectionState ConnectionState{};
        Team Team{};

        std::string Gamertag{};
        std::string Tag{};

        Vec3 CameraPosition{};
        Vec3 CameraForward{};

        // note: The aim hit of the raycast replaced it. Kept as raw engine data.
        Vec3 AimOffset{};

        std::uint32_t PrimaryWeaponHandle{};
        std::uint32_t SecondaryWeaponHandle{};
        std::uint32_t ObjectiveHandle{};

        std::uint32_t AliveBipedHandle{};
        std::uint32_t DeadBipedHandle{};
        std::uint32_t CurrentBipedHandle{};

        // Ticks left until the player respawns, 0 while alive or without wait (player +0x1BC, DA0258).
        std::uint32_t RespawnTicks{};

        // Traits the engine applies to the player now, decoded from player +0x328 (DA0262). Valid dead or alive.
        PlayerTraits Traits{};

        // Game time of the last pickup of the red, blue and yellow powerup as stored in player +0x300, 0 for never or deleted (DA0263).
        // note: Raw: the active powerup needs the game time and the durations of the variant, which this table does not have.
        std::array<std::int32_t, k_PowerupCount> PowerupPickupTicks{};

        // Local player (split-screen input user, 0 to 3) the player is, or empty when it is not local.
        std::optional<std::uint8_t> LocalIndex{};
    };

    // Players by handle.
    struct PlayerTable : std::unordered_map<std::uint32_t, AlivePlayer>
    {
        using unordered_map::unordered_map;
    };
}