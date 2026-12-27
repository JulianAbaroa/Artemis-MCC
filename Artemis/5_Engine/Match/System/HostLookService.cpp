module;

#include <windows.h>
#include <psapi.h>

module Engine.Match.System;
import :HostLook;

import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::FilmStall::WindowSight;

    using Engine::Match::Type::FilmStall::k_CallIndirectExtension;
    using Engine::Match::Type::FilmStall::k_CallIndirectOpcode;
    using Engine::Match::Type::FilmStall::k_CallRelativeOpcode;
    using Engine::Match::Type::FilmStall::k_CallRelativeSize;
    using Engine::Match::Type::FilmStall::k_LongestCall;
    using Engine::Match::Type::FilmStall::k_ModRmDisplacementOnly;
    using Engine::Match::Type::FilmStall::k_ModRmFieldMask;
    using Engine::Match::Type::FilmStall::k_ModRmSib;
    using Engine::Match::Type::FilmStall::k_StackCalls;
    using Engine::Match::Type::FilmStall::k_StackWords;

    constexpr DWORD k_CodeProtections{ PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY };

    // The registers and the stack of a thread, copied while it is suspended.
    struct StackCopy
    {
        std::uint64_t Instruction{ 0 };
        std::size_t Count{ 0 };
        std::array<std::uint64_t, k_StackWords> Words{};
    };

    // Closes the handle of a thread.
    struct HandleCloser
    {
        auto operator()(HANDLE handle) const -> void { CloseHandle(handle); }
    };

    // Keeps the largest visible window without an owner of this process.
    auto CALLBACK KeepMainWindow(HWND window, LPARAM parameter) -> BOOL
    {
        DWORD process{ 0 };
        GetWindowThreadProcessId(window, &process);
        if (process != GetCurrentProcessId() || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr) return TRUE;

        const auto area{ [](HWND item)
        {
            // The one of a minimized window is the one it goes back to.
            WINDOWPLACEMENT placement{ .length = sizeof(WINDOWPLACEMENT) };
            if (item == nullptr || !GetWindowPlacement(item, &placement)) return 0LL;
            const RECT& rect{ placement.rcNormalPosition };
            return static_cast<long long>(rect.right - rect.left) * (rect.bottom - rect.top);
        } };

        auto* found{ reinterpret_cast<HWND*>(parameter) };
        if (*found == nullptr || area(window) > area(*found)) *found = window;
        return TRUE;
    }

    // return: False if nothing was copied.
    // note: Between the suspend and the resume there are only calls of the system: the thread may hold the lock of the memory, of the log or of the loader, and
    // taking any of them here would stop both for good.
    auto CopyStack(HANDLE thread, StackCopy& copy) -> bool
    {
        CONTEXT context{};
        context.ContextFlags = CONTEXT_CONTROL;
        MEMORY_BASIC_INFORMATION region{};
        SIZE_T read{ 0 };

        if (SuspendThread(thread) == static_cast<DWORD>(-1)) return false;

        if (GetThreadContext(thread, &context) && VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &region, sizeof(region)) != 0)
        {
            const std::uint64_t end{ reinterpret_cast<std::uint64_t>(region.BaseAddress) + region.RegionSize };
            const std::size_t bytes{ (std::min)(static_cast<std::size_t>(end - context.Rsp), sizeof(copy.Words)) };
            ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(context.Rsp), copy.Words.data(), bytes, &read);
        }

        ResumeThread(thread);

        copy.Instruction = context.Rip;
        copy.Count = read / sizeof(std::uint64_t);
        return copy.Instruction != 0;
    }
}

namespace Engine::Match::System
{
    auto HostLookService::LookAtWindow() const -> WindowSight
    {
        HWND window{ nullptr };
        EnumWindows(&KeepMainWindow, reinterpret_cast<LPARAM>(&window));
        if (window == nullptr) return {};

        return WindowSight{ .Thread = GetWindowThreadProcessId(window, nullptr), .IsForeground = GetForegroundWindow() == window,
            .IsMinimized = IsIconic(window) != FALSE, .IsHung = IsHungAppWindow(window) != FALSE };
    }

    auto HostLookService::ReadCalls(std::uint32_t thread) -> std::vector<std::string>
    {
        if (thread == 0 || thread == GetCurrentThreadId()) return {};

        const std::unique_ptr<void, HandleCloser> handle{ OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread) };

        // The number of a thread that ended may be of another process by now.
        if (!handle || GetProcessIdOfThread(handle.get()) != GetCurrentProcessId()) return {};

        const auto copy{ std::make_unique<StackCopy>() };
        if (!CopyStack(handle.get(), *copy)) return {};

        std::vector<std::string> calls{ HostLookService::NameCode(copy->Instruction) };
        for (const std::uint64_t word : std::span{ copy->Words }.first(copy->Count))
        {
            if (calls.size() >= k_StackCalls) break;

            const std::string name{ HostLookService::NameCode(word) };
            if (name.empty()) continue;

            std::array<std::uint8_t, k_LongestCall> bytes{};
            if (m_MemoryReaderService.ReadRaw(word - k_LongestCall, bytes.data(), bytes.size()) && HostLookService::IsCall(bytes)) calls.push_back(name);
        }
        return calls;
    }

    auto HostLookService::IsCall(std::span<const std::uint8_t, k_LongestCall> bytes) -> bool
    {
        if (bytes[k_LongestCall - k_CallRelativeSize] == k_CallRelativeOpcode) return true;

        for (std::size_t start{ 0 }; start + 1 < k_LongestCall; ++start)
        {
            const std::uint8_t modRm{ bytes[start + 1] };
            if (bytes[start] != k_CallIndirectOpcode || ((modRm >> 3) & k_ModRmFieldMask) != k_CallIndirectExtension) continue;

            const int mode{ modRm >> 6 };
            const int base{ modRm & k_ModRmFieldMask };
            const bool hasSib{ mode != 3 && base == k_ModRmSib };

            // A SIB byte without a base has a displacement too.
            const bool isSibAlone{ hasSib && start + 2 < k_LongestCall && (bytes[start + 2] & k_ModRmFieldMask) == k_ModRmDisplacementOnly };

            std::size_t size{ hasSib ? 3u : 2u };
            if (mode == 1) size += sizeof(std::int8_t);
            else if (mode == 2 || (mode == 0 && (base == k_ModRmDisplacementOnly || isSibAlone))) size += sizeof(std::int32_t);

            if (start + size == k_LongestCall) return true;
        }
        return false;
    }

    auto HostLookService::NameCode(std::uint64_t address) -> std::string
    {
        MEMORY_BASIC_INFORMATION region{};
        if (VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) == 0) return {};
        if (region.State != MEM_COMMIT || region.Type != MEM_IMAGE || (region.Protect & k_CodeProtections) == 0) return {};

        // Not GetModuleFileName: it takes the lock of the loader, which the thread that stands still may hold.
        std::array<wchar_t, MAX_PATH> file{};
        const DWORD length{ GetMappedFileNameW(GetCurrentProcess(), region.AllocationBase, file.data(), static_cast<DWORD>(file.size())) };
        const std::u8string name{ std::filesystem::path{ std::wstring_view{ file.data(), length } }.filename().u8string() };

        return std::format("{}+0x{:X}", length == 0 ? std::string{ "?" } : std::string{ name.begin(), name.end() },
            address - reinterpret_cast<std::uint64_t>(region.AllocationBase));
    }
}