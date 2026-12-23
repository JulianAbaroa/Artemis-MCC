module;

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

module Engine.Match.Hook;
import :LobbyProbe;

import Engine.Base.Host.Type;
import Engine.Base.Hook.System;
import std;

namespace
{
    using Engine::Base::Host::Type::k_HostModuleName;

    using Engine::Base::Hook::System::k_DrainTimeout;
    using Engine::Match::Type::LobbyProbe::k_GetSessionMapPrologue;
    using Engine::Match::Type::LobbyProbe::k_GetSessionMapRva;
    using Engine::Match::Type::LobbyProbe::k_LobbyProbeWindow;
    using Engine::Match::Type::LobbyProbe::k_OpenCustomGamesPrologue;
    using Engine::Match::Type::LobbyProbe::k_OpenCustomGamesRva;
    using Engine::Match::Type::LobbyProbe::k_StartSignInPrologue;
    using Engine::Match::Type::LobbyProbe::k_StartSignInRva;

    using std::chrono::milliseconds;
    using std::chrono::steady_clock;

    // Changes the probe logs at most, so a value that changes on every frame cannot fill the log.
    constexpr std::uint32_t k_MaxProbeChanges{ 2000 };
}

namespace Engine::Match::Hook
{
    auto __fastcall LobbyProbeDetour::HookedOpenCustomGames(void* controller, std::uint8_t isCreate, std::uint8_t isMods) -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        if (LobbyProbeDetour* self{ s_Instance.load() }; self != nullptr)
        {
            // An exception of the probe never reaches MCC: it only loses a line. The same in the other two entries.
            try
            {
                self->WriteLine(std::format("custom games click: title {}, param_2 {}, mods {}",
                    self->m_LobbyProbeService.ReadControllerTitle(controller), isCreate, isMods));
            }
            catch (const std::exception&)
            {
            }
        }

        s_OriginalOpenCustomGames(controller, isCreate, isMods);
    }

    auto __fastcall LobbyProbeDetour::HookedStartSignIn(void* signIn, std::int32_t user) -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        if (LobbyProbeDetour* self{ s_Instance.load() }; self != nullptr)
        {
            try
            {
                self->WriteLine(std::format("sign in: user {}", user));
            }
            catch (const std::exception&)
            {
            }
        }

        s_OriginalStartSignIn(signIn, user);
    }

    auto LobbyProbeDetour::Install() -> bool
    {
        if (m_IsInstalled.load()) return true;
        if (!m_LobbyProbeService.IsRequested()) return false;

        const std::uintptr_t openCustomGames{ m_AOBService.FindFunctionAtRva(k_OpenCustomGamesPrologue, k_OpenCustomGamesRva,
            k_LobbyProbeWindow, k_HostModuleName) };
        const std::uintptr_t startSignIn{ m_AOBService.FindFunctionAtRva(k_StartSignInPrologue, k_StartSignInRva, k_LobbyProbeWindow,
            k_HostModuleName) };
        const std::uintptr_t getSessionMap{ m_AOBService.FindFunctionAtRva(k_GetSessionMapPrologue, k_GetSessionMapRva, k_LobbyProbeWindow,
            k_HostModuleName) };

        if (openCustomGames == 0 || startSignIn == 0 || getSessionMap == 0
            || !m_LobbyProbeService.IsExpectedBuild(openCustomGames - k_OpenCustomGamesRva))
        {
            m_Log.Message("[LobbyProbeDetour] ERROR: MCC is not the build the lobby probe knows, the probe is not installed.");
            return false;
        }

        m_ModuleBase = openCustomGames - k_OpenCustomGamesRva;
        m_GetSessionMap = reinterpret_cast<GetSessionMapFunction>(getSessionMap);
        m_StartTime = steady_clock::now();
        s_Instance.store(this);

        if (!Engine::Base::Hook::System::InstallDetour(reinterpret_cast<void*>(openCustomGames),
            reinterpret_cast<void*>(&HookedOpenCustomGames), reinterpret_cast<void**>(&s_OriginalOpenCustomGames),
            "[LobbyProbeDetour]", m_Log))
        {
            s_Instance.store(nullptr);
            return false;
        }

        m_OpenCustomGamesAddress.store(reinterpret_cast<void*>(openCustomGames));

        if (!Engine::Base::Hook::System::InstallDetour(reinterpret_cast<void*>(startSignIn), reinterpret_cast<void*>(&HookedStartSignIn),
            reinterpret_cast<void**>(&s_OriginalStartSignIn), "[LobbyProbeDetour]", m_Log))
        {
            Engine::Base::Hook::System::DisableDetour(m_OpenCustomGamesAddress.load());
            this->Drain();
            Engine::Base::Hook::System::RemoveDetour(m_OpenCustomGamesAddress.exchange(nullptr), "[LobbyProbeDetour]", m_Log);
            s_Instance.store(nullptr);
            return false;
        }

        m_StartSignInAddress.store(reinterpret_cast<void*>(startSignIn));
        m_Log.Message("[LobbyProbeDetour] INFO: The lobby probe is on: it only reads MCC and logs what changes.");

        // Last: from here LifecycleUpdateDetour calls Observe on the MCC thread.
        m_IsInstalled.store(true);
        return true;
    }

    auto LobbyProbeDetour::Uninstall() -> void
    {
        if (!m_IsInstalled.exchange(false)) return;

        Engine::Base::Hook::System::DisableDetour(m_OpenCustomGamesAddress.load());
        Engine::Base::Hook::System::DisableDetour(m_StartSignInAddress.load());
        this->Drain();
        Engine::Base::Hook::System::RemoveDetour(m_OpenCustomGamesAddress.exchange(nullptr), "[LobbyProbeDetour]", m_Log);
        Engine::Base::Hook::System::RemoveDetour(m_StartSignInAddress.exchange(nullptr), "[LobbyProbeDetour]", m_Log);

        s_Instance.store(nullptr);
    }

    auto LobbyProbeDetour::IsInstalled() const -> bool
    {
        return m_IsInstalled.load();
    }

    auto LobbyProbeDetour::Observe() -> void
    {
        try
        {
            this->LogChanges();
        }
        catch (const std::exception&)
        {
        }
    }

    auto LobbyProbeDetour::LogChanges() -> void
    {
        if (m_ChangeCount > k_MaxProbeChanges) return;

        const ProbeSnapshot snapshot{ m_LobbyProbeService.ReadSnapshot(m_ModuleBase, m_GetSessionMap) };
        if (snapshot != m_Snapshot)
        {
            this->WriteChange(m_Snapshot ? LobbyProbeService::DescribeChanges(*m_Snapshot, snapshot)
                : LobbyProbeService::DescribeSnapshot(snapshot));
            m_Snapshot = snapshot;
        }

        std::vector<std::string> screens{ m_LobbyProbeService.ReadScreens(m_ModuleBase) };
        if (screens != m_Screens)
        {
            std::string text{ "open:" };
            for (const std::string& screen : screens) text += " " + screen;
            this->WriteChange(text);
            m_Screens = std::move(screens);
        }
    }

    auto LobbyProbeDetour::WriteChange(std::string_view text) -> void
    {
        if (m_ChangeCount < k_MaxProbeChanges)
        {
            this->WriteLine(text);
        }
        else if (m_ChangeCount == k_MaxProbeChanges)
        {
            m_Log.Message("[LobbyProbeDetour] WARNING: The probe wrote {} changes and only logs the clicks from now on.", k_MaxProbeChanges);
        }

        ++m_ChangeCount;
    }

    auto LobbyProbeDetour::WriteLine(std::string_view text) -> void
    {
        const milliseconds elapsed{ std::chrono::duration_cast<milliseconds>(steady_clock::now() - m_StartTime) };
        m_Log.Message("[LobbyProbeDetour] INFO: +{} ms, thread {}, {}.", elapsed.count(), GetCurrentThreadId(), text);
    }

    auto LobbyProbeDetour::Drain() -> void
    {
        if (Engine::Base::Hook::System::WaitForDrain(s_InFlight, k_DrainTimeout)) return;

        m_Log.Message("[LobbyProbeDetour] WARNING: A call was still inside the hooks when they were removed.");
    }
}