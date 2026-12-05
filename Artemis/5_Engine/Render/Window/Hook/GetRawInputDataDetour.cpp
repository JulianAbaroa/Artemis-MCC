module;

#include <windows.h>
#include "External/minhook/include/MinHook.h"

module Engine.Render.Window.Hook;
import :GetRawInputData;

import Engine.Render.Window.Type;
import Engine.Base.Hook.System;
import std;

namespace
{
    using Engine::Base::Hook::System::k_DrainTimeout;
}

namespace Engine::Render::Window::Hook
{
    auto WINAPI GetRawInputDataDetour::HookedGetRawInputData(HRAWINPUT hRawInput,
        UINT command, LPVOID data, PUINT dataSize, UINT headerSize) -> UINT
    {
        auto* self = s_Instance;

        const UINT size = s_OriginalFunction(
            hRawInput, command, data, dataSize, headerSize);

        if (!self) return size;

        Engine::Base::Hook::System::InFlightScope scope(s_InFlight);

        if (size == static_cast<UINT>(-1) || !data || command != RID_INPUT) return size;

        auto* raw = static_cast<RAWINPUT*>(data);
        if (raw->header.dwType != RIM_TYPEMOUSE) return size;

        // Only the freeze: the movement and the buttons are zeroed while the menu is open and the option is on.
        if (self->m_SettingsStore.IsMenuVisible() && self->m_SettingsStore.IsMouseFreezeEnabled())
        {
            RAWMOUSE& mouse = raw->data.mouse;
            mouse.lLastX = 0;
            mouse.lLastY = 0;
            mouse.ulButtons = 0;
        }

        return size;
    }

    auto GetRawInputDataDetour::Install() -> void
    {
        if (m_IsHookInstalled.load()) return;
        s_Instance = this;

        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (!user32)
        {
            m_Log.Message("[GetRawInputDataDetour] ERROR:"
                " Could not get the handle of user32.dll.");
            return;
        }

        void* functionAddress = reinterpret_cast<void*>(
            GetProcAddress(user32, "GetRawInputData"));
        m_FunctionAddress.store(functionAddress);

        if (!Engine::Base::Hook::System::InstallDetour(functionAddress,
            reinterpret_cast<void*>(&HookedGetRawInputData),
            reinterpret_cast<void**>(&s_OriginalFunction),
            "[GetRawInputDataDetour]", m_Log))
        {
            return;
        }

        m_IsHookInstalled.store(true);
    }

    auto GetRawInputDataDetour::Uninstall() -> void
    {
        if (!m_IsHookInstalled.load()) return;

        Engine::Base::Hook::System::DisableDetour(m_FunctionAddress.load());
        Engine::Base::Hook::System::WaitForDrain(s_InFlight, k_DrainTimeout);
        Engine::Base::Hook::System::RemoveDetour(m_FunctionAddress.load(),
            "[GetRawInputDataDetour]", m_Log);

        m_IsHookInstalled.store(false);
        s_Instance = nullptr;
    }
}