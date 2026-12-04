export module Engine.Base.Memory.Hook:PlayerSpawn;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import std;

export namespace Engine::Base::Memory::Hook
{
    // Hooks the function that gives a player his biped (Q128). While the store asks for it, the player of the first local input user gets no biped:
    // the hook answers false without calling the game, so he stays without a unit and the game tries again in the next tick. Every other player
    // goes to the game untouched. The local player is read from the player mapping of the engine, not from the machine, because the bots share
    // the identifier of the local machine.
    // note: Turning it on with the local player alive does not kill him: it holds from his next spawn. It only acts in multiplayer. The first spawn of a
    // match whose local player the mapping does not resolve logs a WARNING (he may spawn) and is counted by the store.
    class PlayerSpawnDetour
    {
    private:
        using Log = Common::Log::System::Log;

        using PlayerSpawnBipedFunction = Engine::Base::Memory::Type::PlayerSpawn::PlayerSpawnBipedFunction;

        using LocalSpawnStore = Engine::Base::Memory::State::LocalSpawnStore;

        using AOBService = Engine::Base::Memory::System::AOBService;

    public:
        PlayerSpawnDetour(Log& log, AOBService& aobService, LocalSpawnStore& localSpawnStore) :
            m_Log(log), m_AOBService(aobService), m_LocalSpawnStore(localSpawnStore) {}
        ~PlayerSpawnDetour() = default;

        // Finds the function by its RVA and prologue and hooks it. A prologue that does not match, or no TLS slot of the thread context, is logged
        // as an ERROR and nothing is hooked: the local player then spawns as in the game. Does nothing if already installed. Can be called again
        // after Uninstall.
        // return: True if the function is hooked.
        // note: The function is code of the game module, loaded again for every match: install it with the engine, remove it with the unhook.
        auto Install() -> bool;

        // Waits for the calls in flight to drain, then removes the hook. Does nothing if not installed.
        // note: Can be called from two threads (the unhook of the game thread and the shutdown of the main thread), serialized by a mutex.
        auto Uninstall() -> void;

        // param isMultiplayer: The game mode is multiplayer (VW.22 B2): in campaign or firefight the player would never spawn, so nothing is refused.
        // param playerHandle: What the caller of the spawn passed (handle or index).
        // param localHandle: The player handle of the first local input user, or no handle.
        // return: Whether this spawn is refused: the store asks for it, the mode is multiplayer and the player is the local one (same table index).
        static auto IsLocalSpawnRefused(bool isKeptOut, bool isMultiplayer, std::uint32_t playerHandle, std::uint32_t localHandle) -> bool;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        LocalSpawnStore& m_LocalSpawnStore;

        static inline std::atomic<PlayerSpawnDetour*> s_Instance{ nullptr };
        static inline std::atomic<int> s_InFlight{ 0 };
        static inline PlayerSpawnBipedFunction s_OriginalFunction{ nullptr };

        std::atomic<void*> m_FunctionAddress{ nullptr };
        std::atomic<bool> m_IsInstalled{ false };
        std::atomic<const std::uint32_t*> m_EngineTlsIndex{ nullptr };
        std::mutex m_Mutex{};

        static auto __fastcall HookedPlayerSpawn(std::uint32_t playerHandle, void* overridePosition) -> bool;
    };
}