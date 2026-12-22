export module Blam.Layout.Player.Type:Offset;

import std;

export namespace Blam::Layout::Player::Type::Offset
{
    // Salt of the player handle (uint32).
    // note: The handle is the salt in the high 16 bits and the table index in the low 16 bits. The networking systems generate the salt.
    constexpr std::uintptr_t k_Handle{ 0x000 };

    // Connection state (uint8). 0x01 is Connected, 0x02 is Disconnected and 0x08 is Connecting.
    constexpr std::uintptr_t k_ConnectionState{ 0x004 };

    // Xuid of the player (uint64).
    constexpr std::uintptr_t k_Xuid{ 0x008 };

    // Network ID of the player (uint32).
    constexpr std::uintptr_t k_NetworkID{ 0x014 };

    // Handle of the biped the player controls (uint32).
    constexpr std::uintptr_t k_AliveBipedHandle{ 0x028 };

    // Handle of the last biped the player controlled (uint32).
    // note: Kept while the player is dead.
    constexpr std::uintptr_t k_DeadBipedHandle{ 0x02C };

    // Handle of the biped the player is using (uint32).
    // note: Changes when the game assigns another biped to the player.
    constexpr std::uintptr_t k_CurrentBipedHandle{ 0x034 };

    // Position of the camera (3 floats).
    constexpr std::uintptr_t k_CameraPosition{ 0x038 };

    // Forward vector of the camera (3 floats).
    constexpr std::uintptr_t k_CameraForward{ 0x044 };

    // Related to the aim, not fully understood (3 floats).
    constexpr std::uintptr_t k_AimOffset{ 0x050 };

    // Handle of the primary weapon (uint32).
    // note: It does not change when the weapons are swapped in game. The unit has the equipped weapon (Players Loadout).
    constexpr std::uintptr_t k_PrimaryWeaponHandle{ 0x05C };

    // Handle of the secondary weapon (uint32).
    // note: Same as the primary weapon handle.
    constexpr std::uintptr_t k_SecondaryWeaponHandle{ 0x060 };

    // Handle of the objective while the player carries it (uint32).
    constexpr std::uintptr_t k_ObjectiveHandle{ 0x064 };

    // Second copy of the camera position (3 floats).
    constexpr std::uintptr_t k_CameraPosition2{ 0x08C };

    // Team of the player (uint8).
    constexpr std::uintptr_t k_Team{ 0x0AD };

    // Gamertag as 16 wide characters (32 bytes).
    constexpr std::uintptr_t k_GamerTag{ 0x0B0 };

    // Service tag as 4 wide characters (8 bytes).
    constexpr std::uintptr_t k_Tag{ 0x0F4 };

    // Ticks left until the player respawns (uint16, widened to uint32 by the readers). 0 while alive or without wait (DA0103).
    constexpr std::uintptr_t k_RespawnTicks{ 0x1BC };

    // Traits the engine applies to the player right now (k_Size bytes, decoded by the Traits module) (DA0262).
    // note: It exists for dead players too.
    constexpr std::uintptr_t k_Traits{ 0x328 };

    // Game time (int32) at which the player picked up the red, blue and yellow powerup, one value each in that order. 0 for never or
    // deleted (the engine clears the three when the unit is released, that is, on death) (DA0263).
    constexpr std::uintptr_t k_PowerupPickupTicks{ 0x0300 };

    // Loadout the player chose (uint8) (VW.9a.x, DA0345).
    // note: The loadout prompt opens while it differs from k_LoadoutAcknowledged.
    constexpr std::uintptr_t k_Loadout{ 0x3E0 };

    // Loadout the UI has acknowledged (uint8) (VW.9a.x, DA0345).
    // note: The engine sets it equal to k_Loadout when it opens the prompt, but on the player of the controller, not on the one of the view.
    constexpr std::uintptr_t k_LoadoutAcknowledged{ 0x3E1 };
}