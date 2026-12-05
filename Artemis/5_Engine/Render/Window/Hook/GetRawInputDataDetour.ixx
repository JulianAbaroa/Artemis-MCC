module;

#include <windows.h>

export module Engine.Render.Window.Hook:GetRawInputData;

import Common.Log.System;
import Services.Settings.State;
import Engine.Render.Window.Type;
import std;

export namespace Engine::Render::Window::Hook
{
    // Hooks GetRawInputData to implement the "Freeze mouse input" option: while the menu is open and the option is on, the mouse movement and
    // buttons are zeroed before the game reads them, so the camera of the game does not move behind the open UI.
    // note: This hook IS that option (SettingsStore::IsMouseFreezeEnabled). It is not dead code even though nothing else registers on it.
    class GetRawInputDataDetour
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;

        using GetRawInputDataFunction = Engine::Render::Window::Type::GetRawInputDataFunction;

    public:
        GetRawInputDataDetour(Log& log, SettingsStore& settingsStore) :
            m_Log(log), m_SettingsStore(settingsStore) {}
        ~GetRawInputDataDetour() = default;

        // Hooks GetRawInputData from user32. Does nothing if already installed.
        auto Install() -> void;

        // Waits for the calls in flight to drain, then removes the hook. Does nothing if not installed.
        auto Uninstall() -> void;

    private:
        Log& m_Log;
        SettingsStore& m_SettingsStore;

        static inline GetRawInputDataDetour* s_Instance{ nullptr };
        static inline GetRawInputDataFunction s_OriginalFunction{ nullptr };

        // Calls currently inside the hook. Uninstall waits for it to reach zero.
        static inline std::atomic<int> s_InFlight{ 0 };

        std::atomic<void*> m_FunctionAddress{ nullptr };
        std::atomic<bool> m_IsHookInstalled{ false };

        static auto WINAPI HookedGetRawInputData(HRAWINPUT hRawInput,
            UINT command, LPVOID data, PUINT dataSize, UINT headerSize) -> UINT;
    };
}