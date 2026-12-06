export module Engine.Render.Hook:OverlayProbe;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.System;
import Engine.Render.Type;
import Engine.Render.State;
import Engine.Render.System;
import std;

namespace
{
    using Engine::Render::Type::k_ProbePassCount;
}

export namespace Engine::Render::Hook
{
    // Q110 probe (temporary): hooks the 11 passes of the game that draw after the opaque color pass 0x26E500 only to measure them. Each detour calls the
    // original once with its arguments as they are and around it asks the render service to copy the probe target (BeginProbePoint, EndProbePoint).
    // Without a probe in its filling frame a detour reads one atomic and calls the original: no D3D call, no log, no allocation.
    // note: The passes can run on other threads than Present's: the detours assume no thread, the service copies only on the thread of Present.
    class OverlayProbeDetour
    {
    private:
        using Log = Common::Log::System::Log;

        using Signature = Engine::Base::Memory::Type::Signature::Signature;

        using AOBService = Engine::Base::Memory::System::AOBService;

        using RenderStore = Engine::Render::State::RenderStore;

        using RenderService = Engine::Render::System::RenderService;

    public:
        OverlayProbeDetour(Log& log, AOBService& aobService, RenderStore& renderStore, RenderService& renderService) :
            m_Log(log), m_AOBService(aobService), m_RenderStore(renderStore), m_RenderService(renderService) {}
        ~OverlayProbeDetour() = default;

        // Finds each pass by its RVA and prologue and hooks it. One whose prologue does not match is logged as an ERROR and left alone, the others are
        // still hooked. Does nothing if already installed. Can be called again after Uninstall.
        // return: True if at least one is hooked. The store keeps how many.
        auto Install() -> bool;

        // Waits for the calls in flight to drain, then removes the hooks that were installed. Does nothing if not installed.
        // note: Can be called from two threads (the unhook of the game thread and the shutdown of the main thread), serialized by a mutex.
        auto Uninstall() -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        RenderStore& m_RenderStore;
        RenderService& m_RenderService;

        static inline std::atomic<OverlayProbeDetour*> s_Instance{ nullptr };
        static inline std::array<void*, k_ProbePassCount> s_Originals{};

        std::array<std::atomic<void*>, k_ProbePassCount> m_Addresses{};
        std::atomic<bool> m_IsInstalled{ false };
        std::mutex m_Mutex{};

        // return: True if the pass was hooked.
        auto InstallOne(std::size_t pass, void* hooked) -> bool;

        // The detour of pass number Pass, whose arguments are Args: the same types as the game function, so the registers pass through intact
        // (pass d takes two floats in xmm0 and xmm1).
        template <std::size_t Pass, typename... Args>
        static auto __fastcall Hooked(Args... args) -> void;

        // return: Whether this call of the pass is a candidate for the copy. Pass g is copied only with phase 1.
        template <std::size_t Pass, typename... Args>
        static auto IsCandidate(const Args&... args) -> bool;
    };
}