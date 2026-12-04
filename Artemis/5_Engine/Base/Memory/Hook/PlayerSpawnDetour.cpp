module;

#include <windows.h>

module Engine.Base.Memory.Hook;
import :PlayerSpawn;

import Common.Engine.Type;
import Engine.Base.Hook.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import std;

namespace
{
    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_NoHandle;

    using Blam::Layout::Object::Type::Constant::k_GameModeMultiplayer;
    using Blam::Layout::Object::Type::Constant::k_GameModeTypeOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextGameModeOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextMappingOffset;
    using Blam::Layout::Player::Type::Mapping::k_EntryStride;
    using Blam::Layout::Player::Type::Mapping::k_InputUserPlayer;

    using Engine::Base::Hook::System::k_DrainTimeout;
    using Engine::Base::Memory::Type::PlayerSpawn::k_LocalInputUser;
    using Engine::Base::Memory::Type::Signature::k_PlayerSpawnBipedPrologue;
    using Engine::Base::Memory::Type::Signature::k_PlayerSpawnBipedRva;
    using Engine::Base::Memory::Type::Signature::k_PlayerSpawnBipedWindow;

    // return: Whether the game mode of the game globals of the calling thread is multiplayer. False when it cannot be read.
    // note: Game thread only. Guarded like ReadLocalHandle.
    auto ReadIsMultiplayer(const std::uint32_t* tlsIndex) -> bool
    {
        if (tlsIndex == nullptr) return false;

        __try
        {
            const std::uintptr_t context{ Engine::Base::Hook::System::ReadThreadContext(*tlsIndex) };
            if (context == 0) return false;

            const std::uintptr_t globals{ *reinterpret_cast<const std::uintptr_t*>(context + k_ThreadContextGameModeOffset) };
            if (globals == 0) return false;

            return *reinterpret_cast<const std::uint8_t*>(globals + k_GameModeTypeOffset) == k_GameModeMultiplayer;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // return: The player handle of the first local input user in the mapping of the calling thread, or no handle when there is none or reading faults.
    // note: Game thread only. Guarded: a wrong slot or a stale context must not crash the game.
    auto ReadLocalHandle(const std::uint32_t* tlsIndex) -> std::uint32_t
    {
        if (tlsIndex == nullptr) return k_NoHandle;

        __try
        {
            const std::uintptr_t context{ Engine::Base::Hook::System::ReadThreadContext(*tlsIndex) };
            if (context == 0) return k_NoHandle;

            const std::uintptr_t mapping{ *reinterpret_cast<const std::uintptr_t*>(context + k_ThreadContextMappingOffset) };
            if (mapping == 0) return k_NoHandle;

            return *reinterpret_cast<const std::uint32_t*>(mapping + k_InputUserPlayer + (k_LocalInputUser * k_EntryStride));
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return k_NoHandle;
        }
    }
}

namespace Engine::Base::Memory::Hook
{
    auto PlayerSpawnDetour::IsLocalSpawnRefused(bool isKeptOut, bool isMultiplayer, std::uint32_t playerHandle, std::uint32_t localHandle) -> bool
    {
        if (!isKeptOut || !isMultiplayer || playerHandle == k_NoHandle || localHandle == k_NoHandle) return false;

        return (playerHandle & k_HandleIndexMask) == (localHandle & k_HandleIndexMask);
    }

    // note: The in flight scope spans the call of the original, so Uninstall waits for the threads inside the trampoline too. The only log is the
    // first refusal of a match. The mapping is read only while the store asks for it.
    auto __fastcall PlayerSpawnDetour::HookedPlayerSpawn(std::uint32_t playerHandle, void* overridePosition) -> bool
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        PlayerSpawnDetour* self{ s_Instance.load() };
        const PlayerSpawnBipedFunction original{ s_OriginalFunction };
        if (original == nullptr) return false;

        // note: Only in multiplayer (the campaign and firefight would never spawn the player). The mapping and the mode are read only while the store
        // asks for it. A mapping that gives no local player at a spawn is counted and logged once per match: the local player may have spawned.
        if (self != nullptr && self->m_LocalSpawnStore.IsKeptOut() && ReadIsMultiplayer(self->m_EngineTlsIndex.load()))
        {
            const std::uint32_t localHandle{ ReadLocalHandle(self->m_EngineTlsIndex.load()) };

            if (localHandle == k_NoHandle)
            {
                if (self->m_LocalSpawnStore.CountUnresolved()) self->m_Log.Message("[PlayerSpawnDetour] WARNING: The local player was not resolved at a spawn, he may spawn.");
            }
            else if (PlayerSpawnDetour::IsLocalSpawnRefused(true, true, playerHandle, localHandle))
            {
                if (self->m_LocalSpawnStore.CountBlocked()) self->m_Log.Message("[PlayerSpawnDetour] INFO: Local player kept out of the match.");
                return false;
            }
        }

        return original(playerHandle, overridePosition);
    }

    auto PlayerSpawnDetour::Install() -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (m_IsInstalled.load()) return true;

        const std::uint32_t* tlsIndex{ Engine::Base::Hook::System::FindTlsIndex(m_AOBService) };
        if (tlsIndex == nullptr)
        {
            m_Log.Message("[PlayerSpawnDetour] ERROR: The TLS slot of the thread context was not found, the spawn is not hooked.");
            return false;
        }

        // The window is 0: the prologue must begin exactly at the RVA.
        void* functionAddress{ reinterpret_cast<void*>(m_AOBService.FindFunctionAtRva(
            k_PlayerSpawnBipedPrologue, k_PlayerSpawnBipedRva, k_PlayerSpawnBipedWindow)) };

        if (functionAddress == nullptr)
        {
            m_Log.Message("[PlayerSpawnDetour] ERROR: The player spawn was not found at rva {:X}, its hook is not installed.", k_PlayerSpawnBipedRva);
            return false;
        }

        m_EngineTlsIndex.store(tlsIndex);
        s_Instance.store(this);

        if (!Engine::Base::Hook::System::InstallDetour(functionAddress, reinterpret_cast<void*>(&HookedPlayerSpawn),
            reinterpret_cast<void**>(&s_OriginalFunction), "[PlayerSpawnDetour]", m_Log))
        {
            s_Instance.store(nullptr);
            s_OriginalFunction = nullptr;
            m_EngineTlsIndex.store(nullptr);
            return false;
        }

        m_FunctionAddress.store(functionAddress);
        m_IsInstalled.store(true);
        m_Log.Message("[PlayerSpawnDetour] INFO: The player spawn is hooked at rva {:X}.", k_PlayerSpawnBipedRva);
        return true;
    }

    auto PlayerSpawnDetour::Uninstall() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (!m_IsInstalled.load()) return;

        void* functionAddress{ m_FunctionAddress.exchange(nullptr) };

        if (functionAddress != nullptr)
        {
            Engine::Base::Hook::System::DisableDetour(functionAddress);

            if (!Engine::Base::Hook::System::WaitForDrain(s_InFlight, k_DrainTimeout))
            {
                m_Log.Message("[PlayerSpawnDetour] WARNING: A call was still running when the hook was removed.");
            }

            Engine::Base::Hook::System::RemoveDetour(functionAddress, "[PlayerSpawnDetour]", m_Log);
        }

        // Only now: until the hook is removed a thread can still be inside the detour.
        s_OriginalFunction = nullptr;
        s_Instance.store(nullptr);
        m_EngineTlsIndex.store(nullptr);
        m_IsInstalled.store(false);
    }
}