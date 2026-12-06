module;

#include <windows.h>

module Engine.Render.Hook;
import :OverlayProbe;

import Engine.Base.Hook.System;
import std;

namespace
{
    using Engine::Render::State::RenderStore;
    using Engine::Render::Type::ProbePassFunction;
    using Engine::Render::Type::ProbePassLetter;
    using Engine::Render::Type::k_DisableGrace;
    using Engine::Render::Type::k_IdleTimeout;
    using Engine::Render::Type::k_ProbePassCount;

    using Engine::Base::Memory::Type::Signature::k_ProbePassPrologues;
    using Engine::Base::Memory::Type::Signature::k_ProbePassRvas;
    using Engine::Base::Memory::Type::Signature::k_ProbePassWindow;

    // The index of pass g, the forward pass of the first person: void(void* view, uint8 phase).
    constexpr std::size_t k_ForwardPass{ 6 };

    // The only phase of the forward pass that is drawn after the opaque color pass (phase 0 goes before it).
    constexpr std::uint8_t k_ForwardPhase{ 1 };
}

namespace Engine::Render::Hook
{
    template <std::size_t Pass, typename... Args>
    auto OverlayProbeDetour::IsCandidate(const Args&... args) -> bool
    {
        if constexpr (Pass == k_ForwardPass)
        {
            return std::get<1>(std::tie(args...)) == k_ForwardPhase;
        }
        else
        {
            return true;
        }
    }

    // note: The scope spans the call of the original, so WaitForIdle also covers the threads inside the trampoline.
    template <std::size_t Pass, typename... Args>
    auto __fastcall OverlayProbeDetour::Hooked(Args... args) -> void
    {
        const ProbePassFunction<Args...> original{ reinterpret_cast<ProbePassFunction<Args...>>(s_Originals[Pass]) };
        OverlayProbeDetour* self{ s_Instance.load() };

        if (self == nullptr)
        {
            if (original != nullptr) original(args...);
            return;
        }

        RenderStore::HookScope scope{ self->m_RenderStore };

        const bool isCopied{ OverlayProbeDetour::IsCandidate<Pass>(args...) && self->m_RenderService.BeginProbePoint(Pass) };

        if (original != nullptr) original(args...);

        if (isCopied) self->m_RenderService.EndProbePoint(Pass);
    }

    auto OverlayProbeDetour::InstallOne(std::size_t pass, void* hooked) -> bool
    {
        const char letter{ ProbePassLetter(pass) };
        const std::uint32_t rva{ k_ProbePassRvas[pass] };

        // The window is 0: the prologue must begin exactly at the RVA.
        void* functionAddress{ reinterpret_cast<void*>(m_AOBService.FindFunctionAtRva(k_ProbePassPrologues[pass], rva, k_ProbePassWindow)) };

        if (functionAddress == nullptr)
        {
            m_Log.Message("[OverlayProbeDetour] ERROR: Pass {} not found at rva {:X}, its hook is not installed.", letter, rva);
            return false;
        }

        if (!Engine::Base::Hook::System::InstallDetour(functionAddress, hooked, &s_Originals[pass], "[OverlayProbeDetour]", m_Log))
        {
            return false;
        }

        m_Addresses[pass].store(functionAddress);
        m_Log.Message("[OverlayProbeDetour] INFO: Pass {} hooked at rva {:X}.", letter, rva);
        return true;
    }

    auto OverlayProbeDetour::Install() -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (m_IsInstalled.load()) return m_RenderStore.GetProbe().GetHooksInstalled() != 0;
        s_Instance.store(this);

        // One detour per pass, with the argument types of the game function.
        const std::array<void*, k_ProbePassCount> hooked
        {
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<0, void*>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<1, void*>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<2, void*>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<3, float, float>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<4, void*>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<5, void*, std::uint32_t, void*>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<6, void*, std::uint8_t>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<7, std::uint32_t>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<8, void*, std::uint8_t, std::uint8_t>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<9, void*, std::uint8_t>),
            reinterpret_cast<void*>(&OverlayProbeDetour::Hooked<10, void*, void*>)
        };

        std::uint32_t count{ 0 };

        for (std::size_t pass{ 0 }; pass < hooked.size(); ++pass)
        {
            if (this->InstallOne(pass, hooked[pass])) ++count;
        }

        if (count == 0)
        {
            s_Instance.store(nullptr);
            return false;
        }

        m_IsInstalled.store(true);
        m_RenderStore.GetProbe().SetHooksInstalled(count);
        m_Log.Message("[OverlayProbeDetour] INFO: {}/{} pass hooks installed.", count, k_ProbePassCount);
        return true;
    }

    auto OverlayProbeDetour::Uninstall() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (!m_IsInstalled.load()) return;

        m_RenderStore.GetProbe().SetHooksInstalled(0);

        for (const auto& address : m_Addresses)
        {
            void* functionAddress{ address.load() };
            if (functionAddress != nullptr) Engine::Base::Hook::System::DisableDetour(functionAddress);
        }

        // note: A thread can be past the jump of the hook but not yet inside its HookScope, where WaitForIdle does not see it: the grace lets it
        // reach the scope before the drain. Uninstall only runs at unhook and shutdown.
        std::this_thread::sleep_for(k_DisableGrace);

        if (!m_RenderService.WaitForIdle(k_IdleTimeout))
        {
            m_Log.Message("[OverlayProbeDetour] WARNING: A call was still running when the hooks were removed.");
        }

        for (std::size_t pass{ 0 }; pass < m_Addresses.size(); ++pass)
        {
            void* functionAddress{ m_Addresses[pass].exchange(nullptr) };
            if (functionAddress == nullptr) continue;

            m_Log.Message("[OverlayProbeDetour] INFO: Removing the hook of pass {}.", ProbePassLetter(pass));
            Engine::Base::Hook::System::RemoveDetour(functionAddress, "[OverlayProbeDetour]", m_Log);
        }

        s_Originals.fill(nullptr);

        m_IsInstalled.store(false);
        s_Instance.store(nullptr);
    }
}