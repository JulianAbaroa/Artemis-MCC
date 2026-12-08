module;

#include <d3d11.h>

module Engine.Render.DrawCapture.Hook;

import Engine.Base.Hook.System;
import Engine.Render.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::Type::k_DisableGrace;
    using Engine::Render::Type::k_IdleTimeout;

    using Engine::Render::DrawCapture::Type::k_DrawIndexedInstancedSlot;
    using Engine::Render::DrawCapture::Type::k_DrawIndexedSlot;
    using Engine::Render::DrawCapture::Type::k_DrawInstancedSlot;
    using Engine::Render::DrawCapture::Type::k_DrawSlot;
}

namespace Engine::Render::DrawCapture::Hook
{
    // note: The scope spans the call of the original, so WaitForIdle also covers the threads inside the trampoline. Outside a capture frame no scope is taken:
    // Uninstall sets the mode to None first and waits a grace period for the draws already past the check.
    auto __stdcall DrawContextDetour::HookedDrawIndexed(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };

        if (self != nullptr && self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None)
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCaptureService.OnDraw(context, DrawArguments{ .Kind = DrawKind::DrawIndexed, .Count = indexCount, .Start = startIndex, .BaseVertex = baseVertex });
            if (s_OriginalDrawIndexed != nullptr) s_OriginalDrawIndexed(context, indexCount, startIndex, baseVertex);
            return;
        }

        if (s_OriginalDrawIndexed != nullptr) s_OriginalDrawIndexed(context, indexCount, startIndex, baseVertex);
    }

    auto __stdcall DrawContextDetour::HookedDraw(ID3D11DeviceContext* context, UINT vertexCount, UINT startVertex) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };

        if (self != nullptr && self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None)
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCaptureService.OnDraw(context, DrawArguments{ .Kind = DrawKind::Draw, .Count = vertexCount, .Start = startVertex });
            if (s_OriginalDraw != nullptr) s_OriginalDraw(context, vertexCount, startVertex);
            return;
        }

        if (s_OriginalDraw != nullptr) s_OriginalDraw(context, vertexCount, startVertex);
    }

    auto __stdcall DrawContextDetour::HookedDrawIndexedInstanced(ID3D11DeviceContext* context, UINT indexCountPerInstance, UINT instanceCount, UINT startIndex,
        INT baseVertex, UINT startInstance) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };

        if (self != nullptr && self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None)
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCaptureService.OnDraw(context, DrawArguments{ .Kind = DrawKind::DrawIndexedInstanced, .Count = indexCountPerInstance, .InstanceCount = instanceCount,
                .Start = startIndex, .BaseVertex = baseVertex, .StartInstance = startInstance });
            if (s_OriginalDrawIndexedInstanced != nullptr) s_OriginalDrawIndexedInstanced(context, indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance);
            return;
        }

        if (s_OriginalDrawIndexedInstanced != nullptr) s_OriginalDrawIndexedInstanced(context, indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance);
    }

    auto __stdcall DrawContextDetour::HookedDrawInstanced(ID3D11DeviceContext* context, UINT vertexCountPerInstance, UINT instanceCount, UINT startVertex,
        UINT startInstance) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };

        if (self != nullptr && self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None)
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCaptureService.OnDraw(context, DrawArguments{ .Kind = DrawKind::DrawInstanced, .Count = vertexCountPerInstance, .InstanceCount = instanceCount,
                .Start = startVertex, .StartInstance = startInstance });
            if (s_OriginalDrawInstanced != nullptr) s_OriginalDrawInstanced(context, vertexCountPerInstance, instanceCount, startVertex, startInstance);
            return;
        }

        if (s_OriginalDrawInstanced != nullptr) s_OriginalDrawInstanced(context, vertexCountPerInstance, instanceCount, startVertex, startInstance);
    }

    auto DrawContextDetour::InstallOne(const char* name, void* address, void* hooked, void** original) -> bool
    {
        if (address == nullptr) return false;

        if (std::ranges::find(m_Addresses, address) != m_Addresses.end())
        {
            m_Log.Message("[DrawContextDetour] WARNING: {} shares its address with another draw method, it is not hooked.", name);
            return false;
        }

        if (!Engine::Base::Hook::System::InstallDetour(address, hooked, original, "[DrawContextDetour]", m_Log)) return false;

        *std::ranges::find(m_Addresses, static_cast<void*>(nullptr)) = address;
        m_Log.Message("[DrawContextDetour] INFO: {} hooked.", name);
        return true;
    }

    auto DrawContextDetour::Install(ID3D11DeviceContext* context) -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (m_IsInstalled) return true;
        if (context == nullptr) return false;

        void** vtable{ *reinterpret_cast<void***>(context) };
        s_Instance.store(this);

        const bool isDrawIndexedHooked{ this->InstallOne("DrawIndexed", vtable[k_DrawIndexedSlot], reinterpret_cast<void*>(&HookedDrawIndexed),
            reinterpret_cast<void**>(&s_OriginalDrawIndexed)) };
        const bool isDrawHooked{ this->InstallOne("Draw", vtable[k_DrawSlot], reinterpret_cast<void*>(&HookedDraw), reinterpret_cast<void**>(&s_OriginalDraw)) };
        const bool isDrawIndexedInstancedHooked{ this->InstallOne("DrawIndexedInstanced", vtable[k_DrawIndexedInstancedSlot],
            reinterpret_cast<void*>(&HookedDrawIndexedInstanced), reinterpret_cast<void**>(&s_OriginalDrawIndexedInstanced)) };
        const bool isDrawInstancedHooked{ this->InstallOne("DrawInstanced", vtable[k_DrawInstancedSlot], reinterpret_cast<void*>(&HookedDrawInstanced),
            reinterpret_cast<void**>(&s_OriginalDrawInstanced)) };

        m_IsInstalled = isDrawIndexedHooked || isDrawHooked || isDrawIndexedInstancedHooked || isDrawInstancedHooked;
        if (!m_IsInstalled) s_Instance.store(nullptr);
        return m_IsInstalled;
    }

    auto DrawContextDetour::Uninstall() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (!m_IsInstalled) return;

        m_DrawCaptureService.Stop();
        for (void* address : m_Addresses) Engine::Base::Hook::System::DisableDetour(address);

        // note: A draw can be past the jump of the hook but not yet inside its HookScope, where WaitForIdle does not see it: the grace lets it get there.
        std::this_thread::sleep_for(k_DisableGrace);

        if (!m_RenderService.WaitForIdle(k_IdleTimeout))
        {
            m_Log.Message("[DrawContextDetour] WARNING: A draw was still running when the hooks were removed.");
        }

        for (void* address : m_Addresses)
        {
            if (address != nullptr) Engine::Base::Hook::System::RemoveDetour(address, "[DrawContextDetour]", m_Log);
        }

        m_Addresses = {};
        s_OriginalDrawIndexed = nullptr;
        s_OriginalDraw = nullptr;
        s_OriginalDrawIndexedInstanced = nullptr;
        s_OriginalDrawInstanced = nullptr;

        m_IsInstalled = false;
        s_Instance.store(nullptr);
    }
}