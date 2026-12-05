export module Engine.Render.Window.System:Input;

import Common.Log.System;
import Engine.Render.Window.Type;
import std;

export namespace Engine::Render::Window::System
{
    // Entry point for input. Dispatches window messages to handlers.
    class InputService
    {
    private:
        using Log = Common::Log::System::Log;

        using WindowMessage = Engine::Render::Window::Type::WindowMessage;
        using WindowMessageHandler = Engine::Render::Window::Type::WindowMessageHandler;

    public:
        explicit InputService(Log& log) : m_Log(log) {}
        ~InputService() = default;

        // Registers a handler for window messages.
        // param runFirst: True to call it before the handlers registered earlier, so they cannot swallow its messages.
        auto OnWindowMessage(WindowMessageHandler handler, bool runFirst = false) -> void;

        // Calls the handlers in registration order until one consumes the message.
        // return: True if a handler consumed it.
        // note: A handler that throws is skipped and reported.
        auto RaiseWindowMessage(WindowMessage& message) -> bool;

    private:
        Log& m_Log;

        std::vector<WindowMessageHandler> m_OnWindowMessage{};
        std::atomic<int> m_HandlerErrors{ 0 };

        // Logs a handler exception. Only the first 5 are logged.
        auto ReportHandlerError(const char* stage) -> void;
    };
}