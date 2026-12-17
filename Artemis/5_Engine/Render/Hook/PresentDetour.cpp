module;

#include <d3d11.h>
#include <dxgi.h>

module Engine.Render.Hook;
import :Present;

import Engine.Base.Hook.System;
import Engine.Render.Type;
import std;

namespace
{
    using std::chrono::milliseconds;
    using std::chrono::steady_clock;
    using std::chrono::duration;
    using std::micro;

    using Engine::Render::Type::PresentTimes;

    using Engine::Render::Type::k_IdleTimeout;
}

namespace Engine::Render::Hook
{
    auto __stdcall PresentDetour::HookedPresent(IDXGISwapChain* swapChain,
        UINT syncInterval, UINT flags) -> HRESULT
    {
        auto* self = s_Instance;
        if (!self) return s_OriginalFunction(swapChain, syncInterval, flags);

        const steady_clock::time_point start{ steady_clock::now() };
        {
            RenderStore::HookScope scope{ self->m_RenderStore };

            self->m_TelemetryStore.RecordPresent();
            self->m_RenderStore.SetPresentThread(GetCurrentThreadId());

            // The frame boundary of the draw capture (RE-G2a), before the overlay draws of this Present.
            self->m_DrawCaptureService.OnPresent();

            self->m_RenderStore.EndFrame();
            self->m_RenderService.PresentFrame(swapChain);
            self->m_RenderStore.NextPresentFrame();
        }

        // The call of the game is timed apart: a long one is the wait for the GPU or for the vertical sync, not work of the frame.
        // note: The store outlives the hook (Layer), so it is written after the call, outside the scope that Uninstall drains.
        RenderStore& store{ self->m_RenderStore };
        const steady_clock::time_point call{ steady_clock::now() };
        const HRESULT result{ s_OriginalFunction(swapChain, syncInterval, flags) };
        store.SetPresentTimes(PresentTimes{ .ArtemisMicroseconds = duration<float, micro>(call - start).count(),
            .PresentMicroseconds = duration<float, micro>(steady_clock::now() - call).count() });
        return result;
    }

    auto PresentDetour::Install() -> bool
    {
        if (m_IsHookInstalled.load()) return true;
        s_Instance = this;

        void* functionAddress = m_SwapChainLocator.Locate().Present;
        m_FunctionAddress.store(functionAddress);

        if (!Engine::Base::Hook::System::InstallDetour(functionAddress,
            reinterpret_cast<void*>(&HookedPresent),
            reinterpret_cast<void**>(&s_OriginalFunction),
            "[PresentDetour]", m_Log))
        {
            return false;
        }

        m_IsHookInstalled.store(true);
        return true;
    }

    auto PresentDetour::Uninstall() -> void
    {
        if (!m_IsHookInstalled.load()) return;

        Engine::Base::Hook::System::DisableDetour(m_FunctionAddress.load());

        if (!m_RenderService.WaitForIdle(k_IdleTimeout))
        {
            m_Log.Message("[PresentDetour] WARNING:"
                " A call was still running when the hook was removed.");
        }

        Engine::Base::Hook::System::RemoveDetour(m_FunctionAddress.load(),
            "[PresentDetour]", m_Log);

        m_IsHookInstalled.store(false);
        s_Instance = nullptr;
    }
}