export module Engine.Match.System:HostLook;

import Engine.Base.Memory.System;
import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::FilmStall::k_LongestCall;
}

export namespace Engine::Match::System
{
    // Looks at MCC from outside of its threads when it stands still (BOT5): how its window is and what a thread is doing. It changes nothing.
    // note: Never call it from Present or from a thread of the game.
    class HostLookService
    {
    private:
        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;

        using WindowSight = Engine::Match::Type::FilmStall::WindowSight;

    public:
        explicit HostLookService(MemoryReaderService& memoryReaderService) : m_MemoryReaderService(memoryReaderService) {}
        ~HostLookService() = default;

        HostLookService(const HostLookService&) = delete;
        auto operator=(const HostLookService&) -> HostLookService& = delete;

        // return: How the main window of this process is.
        // note: It sends no message to the window, so one that does not answer does not stop the caller.
        auto LookAtWindow() const -> WindowSight;

        // Lists the calls a thread of this process is in, the innermost one first, as "module+rva".
        // return: Empty if the thread cannot be read, and for the thread that calls.
        // note: The thread is suspended while its registers and its stack are copied, some microseconds. The calls are found by the return addresses that are
        // in the stack, without unwinding, so a call that is already over may be in the list too.
        auto ReadCalls(std::uint32_t thread) -> std::vector<std::string>;

        // return: Whether the bytes end with a call instruction.
        static auto IsCall(std::span<const std::uint8_t, k_LongestCall> bytes) -> bool;

    private:
        MemoryReaderService& m_MemoryReaderService;

        // return: "module+rva" of an address of code, empty for any other.
        static auto NameCode(std::uint64_t address) -> std::string;
    };
}