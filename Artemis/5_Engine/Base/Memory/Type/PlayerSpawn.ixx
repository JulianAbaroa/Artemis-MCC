export module Engine.Base.Memory.Type:PlayerSpawn;

import std;

export namespace Engine::Base::Memory::Type::PlayerSpawn
{
    // The engine function that gives a player his biped (Q128): bool(uint32 playerHandle, void* overridePosition), the result in AL. The game
    // calls it for every player that is active, has no unit and is ready, from the player update of each tick and from two more places. A false
    // leaves the player without a unit, and he is a candidate again in the next tick.
    // note: The first argument is the player handle or only its index, depending on the caller: only the low 16 bits are compared.
    using PlayerSpawnBipedFunction = auto(__fastcall*)(std::uint32_t playerHandle, void* overridePosition) -> bool;

    // The input user whose player the hook keeps out of the match (the first local player).
    inline constexpr std::uint32_t k_LocalInputUser{ 0 };
}