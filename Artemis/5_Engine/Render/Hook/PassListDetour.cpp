module Engine.Render.Hook;
import :PassList;

import Engine.Base.Hook.System;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::State::RenderStore;
    using Engine::Render::DrawCapture::System::DecodePassKind;

    using Engine::Base::Memory::Type::Signature::k_EntryInjectionWindow;
    using Engine::Base::Memory::Type::Signature::k_PassListPrologue;
    using Engine::Base::Memory::Type::Signature::k_PassListRva;
    using Engine::Render::Type::k_DisableGrace;
    using Engine::Render::Type::k_IdleTimeout;
    using Engine::Render::DrawCapture::Type::k_LoggedPrologueBytes;
}

namespace Engine::Render::Hook
{
    // note: The scope spans the original, so WaitForIdle also covers the threads inside the trampoline.
    auto __fastcall PassListDetour::HookedPassList(std::uint32_t pass, std::uint8_t defer, std::uint8_t mask, std::uint32_t flags) -> void
    {
        PassListDetour* self{ s_Instance.load() };

        if (self == nullptr)
        {
            if (s_OriginalFunction != nullptr) s_OriginalFunction(pass, defer, mask, flags);
            return;
        }

        RenderStore::HookScope scope{ self->m_RenderStore };

        if (s_OriginalFunction != nullptr) s_OriginalFunction(pass, defer, mask, flags);

        self->m_InjectionService.OnPassList(pass, flags, DecodePassKind(self->m_CaptureStore.GetPass()));
    }

    auto PassListDetour::Install() -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (m_Address.load() != nullptr) return true;

        // The window is 0: the function must begin exactly at the RVA (the unwind table proves it, the prologue is not pinned yet).
        void* address{ reinterpret_cast<void*>(m_AOBService.FindFunctionAtRva(k_PassListPrologue, k_PassListRva, k_EntryInjectionWindow)) };

        if (address == nullptr)
        {
            m_Log.Message("[PassListDetour] ERROR: The pass list was not found at rva {:X}, its hook is not installed.", k_PassListRva);
            return false;
        }

        m_Log.Message("[PassListDetour] INFO: The pass list is at rva {:X}, first bytes: {}.", k_PassListRva,
            EntryInjectionService::FormatCodeBytes(reinterpret_cast<std::uintptr_t>(address), k_LoggedPrologueBytes));

        s_Instance.store(this);

        if (!Engine::Base::Hook::System::InstallDetour(address, reinterpret_cast<void*>(&HookedPassList), reinterpret_cast<void**>(&s_OriginalFunction),
            "[PassListDetour]", m_Log))
        {
            s_Instance.store(nullptr);
            return false;
        }

        m_Address.store(address);
        m_InjectionService.SetHooked(true);
        m_Log.Message("[PassListDetour] INFO: The pass list is hooked.");
        return true;
    }

    auto PassListDetour::Uninstall() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        void* address{ m_Address.load() };
        if (address == nullptr) return;

        m_InjectionService.SetHooked(false);
        Engine::Base::Hook::System::DisableDetour(address);

        // note: A thread can be past the jump of the hook but not yet inside its HookScope, where WaitForIdle does not see it.
        std::this_thread::sleep_for(k_DisableGrace);

        if (!m_RenderService.WaitForIdle(k_IdleTimeout))
        {
            m_Log.Message("[PassListDetour] WARNING: A call was still running when the hook was removed.");
        }

        m_Address.store(nullptr);
        Engine::Base::Hook::System::RemoveDetour(address, "[PassListDetour]", m_Log);

        s_OriginalFunction = nullptr;
        s_Instance.store(nullptr);
    }
}