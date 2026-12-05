module;

#include <windows.h>

export module Engine.Render.Window.Type;

import std;

export namespace Engine::Render::Window::Type
{
    // Signature of GetRawInputData from user32.
    using GetRawInputDataFunction = auto(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT) -> UINT;

    // Window message captured by the WndProc hook.
    struct WindowMessage
    {
        void* Window{ nullptr };
        std::uint32_t Message{ 0 };
        std::uintptr_t WParam{ 0 };
        std::intptr_t LParam{ 0 };

        // Value returned to the window when a handler consumes the message.
        std::intptr_t Result{ 0 };
    };

    // return: True when the key message is the auto repeat of a key that is already down.
    inline auto IsKeyRepeat(const WindowMessage& message) -> bool
    {
        return (HIWORD(message.LParam) & KF_REPEAT) != 0;
    }

    // Handler for window messages. Returns true to consume the message.
    using WindowMessageHandler = std::function<bool(WindowMessage&)>;
}