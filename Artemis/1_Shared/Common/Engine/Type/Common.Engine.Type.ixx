export module Common.Engine.Type;

import std;

export namespace Common::Engine::Type
{
    // Handle of no datum. The engine writes -1 (NONE).
    inline constexpr std::uint32_t k_NoHandle{ 0xFFFFFFFF };

    // Tick of something that has not happened. The engine writes -1 (NONE).
    inline constexpr std::uint32_t k_NoTick{ 0xFFFFFFFF };

    // Input user and local index of something that has none (an agent of Artemis, not a local player). The engine writes -1 (NONE).
    inline constexpr std::int32_t k_NoInputUser{ -1 };
    inline constexpr std::uint32_t k_NoLocalIndex{ 0xFFFFFFFF };

    // TEMPORAL RE-H1: index of no palette in the palette cache of the render, and the last argument the pass list of objects gives the model render. The
    // engine writes -1 (NONE) in both. Here with the other NONE values so the value has one home.
    inline constexpr std::uint32_t k_NoPalette{ 0xFFFFFFFF };
    inline constexpr std::uint32_t k_ModelRenderExtra{ 0xFFFFFFFF };

    // Low half of a handle: the index of the datum in its table. The high half is the salt.
    inline constexpr std::uint32_t k_HandleIndexMask{ 0xFFFF };

    // Bits the salt is shifted by inside a handle.
    inline constexpr std::uint32_t k_SaltShift{ 16 };

    // Players the engine tracks.
    // note: Assumed from the maximum players of a match. Not read from the engine.
    inline constexpr std::size_t k_MaxPlayers{ 16 };

    // Teams of a team game (0 red, 1 blue, 2 green, 3 orange, 4 purple, 5 gold, 6 brown, 7 pink).
    inline constexpr std::size_t k_MaxTeams{ 8 };

    // Local players (split-screen) the engine supports.
    inline constexpr std::size_t k_MaxLocalUsers{ 4 };

    // The local player the Viewer shows when it follows nobody, the one whose interaction the Tick carries and who always gets a View (DA0307).
    // note: One agent of the process until every local player gets its own.
    inline constexpr std::uint8_t k_PrimaryLocalUser{ 0 };

    // Slots of the object table: Artemis scans at most this many objects per tick and the bridge exports this many entities.
    // note: The capacity of the engine table (data array +0x2C), assumed and checked once per map load. Not read from it.
    inline constexpr std::uint32_t k_MaxObjects{ 2048 };

    // Characters of a gamertag, terminator included.
    inline constexpr std::size_t k_GamerTagLength{ 16 };

    // Logic ticks per second of the engine at x1 (fixed step of 1/60 s, DA0105).
    inline constexpr float k_TicksPerSecond{ 60.0f };
}