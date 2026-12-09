module;

#include <d3d11_1.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.Hook;

import Engine.Base.Hook.System;
import Engine.Render.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::DrawCapture::Type::CloneCalls;
    using Engine::Render::DrawCapture::Type::CreateVertexShaderFunction;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::Type::k_DisableGrace;
    using Engine::Render::Type::k_IdleTimeout;

    using Engine::Render::DrawCapture::Type::k_CreateVertexShaderSlot;
    using Engine::Render::DrawCapture::Type::k_DrawIndexedInstancedSlot;
    using Engine::Render::DrawCapture::Type::k_DrawIndexedSlot;
    using Engine::Render::DrawCapture::Type::k_DrawInstancedSlot;
    using Engine::Render::DrawCapture::Type::k_DrawSlot;
    using Engine::Render::DrawCapture::Type::k_MapSlot;
    using Engine::Render::DrawCapture::Type::k_OMSetRenderTargetsAndUavsSlot;
    using Engine::Render::DrawCapture::Type::k_OMSetRenderTargetsSlot;
    using Engine::Render::DrawCapture::Type::k_RecipeAllHooks;
    using Engine::Render::DrawCapture::Type::k_RecipeHookTargets;
    using Engine::Render::DrawCapture::Type::k_RecipeHookTargetsAndUavs;
    using Engine::Render::DrawCapture::Type::k_RecipeHookViewports;
    using Engine::Render::DrawCapture::Type::k_RSSetViewportsSlot;
    using Engine::Render::DrawCapture::Type::k_UnmapSlot;
    using Engine::Render::DrawCapture::Type::k_UpdateSubresource1Slot;
    using Engine::Render::DrawCapture::Type::k_UpdateSubresourceSlot;
}

namespace Engine::Render::DrawCapture::Hook
{
    // note: In a capture frame the scope spans the call of the original, so WaitForIdle also covers the threads inside the trampoline. Outside one the draw
    // detours take no scope (the clone, when on, takes it after the original): Uninstall sets the modes to off first and waits a grace period for the draws
    // already past the check. The Map, Unmap and UpdateSubresource detours always take it (see below).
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

        if (self != nullptr && self->m_DrawRecipeStore.IsEmitting())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawRecipeService.OnBeforeDraw(context, self->MakeCalls());
        }

        if (s_OriginalDrawIndexed != nullptr) s_OriginalDrawIndexed(context, indexCount, startIndex, baseVertex);

        if (self != nullptr && self->m_DrawCloneStore.IsEnabled())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCloneService.OnIndexedDraw(context, self->MakeCalls(), DrawArguments{ .Kind = DrawKind::DrawIndexed, .Count = indexCount, .Start = startIndex, .BaseVertex = baseVertex });
        }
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

        if (self != nullptr && self->m_DrawRecipeStore.IsEmitting())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawRecipeService.OnBeforeDraw(context, self->MakeCalls());
        }

        if (s_OriginalDraw != nullptr) s_OriginalDraw(context, vertexCount, startVertex);

        if (self != nullptr && self->m_DrawCloneStore.IsEnabled())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCloneService.OnOtherDraw(context);
        }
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

        if (self != nullptr && self->m_DrawRecipeStore.IsEmitting())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawRecipeService.OnBeforeDraw(context, self->MakeCalls());
        }

        if (s_OriginalDrawIndexedInstanced != nullptr) s_OriginalDrawIndexedInstanced(context, indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance);

        if (self != nullptr && self->m_DrawCloneStore.IsEnabled())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCloneService.OnIndexedDraw(context, self->MakeCalls(), DrawArguments{ .Kind = DrawKind::DrawIndexedInstanced, .Count = indexCountPerInstance,
                .InstanceCount = instanceCount, .Start = startIndex, .BaseVertex = baseVertex, .StartInstance = startInstance });
        }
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

        if (self != nullptr && self->m_DrawRecipeStore.IsEmitting())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawRecipeService.OnBeforeDraw(context, self->MakeCalls());
        }

        if (s_OriginalDrawInstanced != nullptr) s_OriginalDrawInstanced(context, vertexCountPerInstance, instanceCount, startVertex, startInstance);

        if (self != nullptr && self->m_DrawCloneStore.IsEnabled())
        {
            RenderStore::HookScope scope{ self->m_RenderStore };
            self->m_DrawCloneService.OnOtherDraw(context);
        }
    }

    // note: The four write detours take the scope around the whole call, the original included, always (also with the clone off): WaitForIdle in Uninstall then
    // sees a thread inside the original, and the originals are only nulled after it, so a call that got past the check never finds a null one. The original is read
    // once at entry.
    auto __stdcall DrawContextDetour::HookedMap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource, D3D11_MAP mapType, UINT mapFlags,
        D3D11_MAPPED_SUBRESOURCE* mapped) -> HRESULT
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const MapFunction original{ s_OriginalMap };

        // Unreachable while hooked: the detour is only entered with the original saved, and it is nulled after the calls in flight drained.
        if (original == nullptr) return E_FAIL;
        if (self == nullptr) return original(context, resource, subresource, mapType, mapFlags, mapped);

        RenderStore::HookScope scope{ self->m_RenderStore };
        const HRESULT result{ original(context, resource, subresource, mapType, mapFlags, mapped) };
        if (self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None)
        {
            self->m_DrawCaptureService.OnMap(context, resource, subresource, mapType, result, mapped != nullptr ? mapped->pData : nullptr);
        }

        if (self->m_DrawCloneStore.IsEnabled()) self->m_DrawCloneService.OnMap(context, resource, subresource, mapType, result, mapped);
        return result;
    }

    auto __stdcall DrawContextDetour::HookedUnmap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const UnmapFunction original{ s_OriginalUnmap };
        if (original == nullptr) return;
        if (self == nullptr)
        {
            original(context, resource, subresource);
            return;
        }

        // note: The clone and the capture read the mapped memory, so they go before the original.
        RenderStore::HookScope scope{ self->m_RenderStore };
        if (self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None) self->m_DrawCaptureService.OnUnmap(context, resource, subresource);
        if (self->m_DrawCloneStore.IsEnabled()) self->m_DrawCloneService.OnUnmap(context, resource, subresource);
        original(context, resource, subresource);
    }

    auto __stdcall DrawContextDetour::HookedUpdateSubresource(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
        const void* srcData, UINT srcRowPitch, UINT srcDepthPitch) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const UpdateSubresourceFunction original{ s_OriginalUpdateSubresource };
        if (original == nullptr) return;
        if (self == nullptr)
        {
            original(context, resource, dstSubresource, dstBox, srcData, srcRowPitch, srcDepthPitch);
            return;
        }

        RenderStore::HookScope scope{ self->m_RenderStore };
        if (self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None) self->m_DrawCaptureService.OnUpdateSubresource(context, resource, dstSubresource, dstBox, srcData);
        if (self->m_DrawCloneStore.IsEnabled()) self->m_DrawCloneService.OnUpdateSubresource(context, resource, dstSubresource, dstBox, srcData);
        original(context, resource, dstSubresource, dstBox, srcData, srcRowPitch, srcDepthPitch);
    }

    auto __stdcall DrawContextDetour::HookedUpdateSubresource1(ID3D11DeviceContext1* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
        const void* srcData, UINT srcRowPitch, UINT srcDepthPitch, UINT copyFlags) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const UpdateSubresource1Function original{ s_OriginalUpdateSubresource1 };
        if (original == nullptr) return;
        if (self == nullptr)
        {
            original(context, resource, dstSubresource, dstBox, srcData, srcRowPitch, srcDepthPitch, copyFlags);
            return;
        }

        RenderStore::HookScope scope{ self->m_RenderStore };
        if (self->m_DrawCaptureStore.GetMode() != DrawCaptureMode::None)
        {
            self->m_DrawCaptureService.OnUpdateSubresource(context, resource, dstSubresource, dstBox, srcData, (copyFlags & D3D11_COPY_NO_OVERWRITE) != 0);
        }

        if (self->m_DrawCloneStore.IsEnabled()) self->m_DrawCloneService.OnUpdateSubresource(context, resource, dstSubresource, dstBox, srcData);
        original(context, resource, dstSubresource, dstBox, srcData, srcRowPitch, srcDepthPitch, copyFlags);
    }

    // note: The three hooks of the recipe take the scope around the whole call ALWAYS (also with the emission off), like Map and Unmap: WaitForIdle in Uninstall then
    // covers a thread inside the original, and the originals are only nulled after it. They only note what is bound while the emission is on (one atomic read).
    auto __stdcall DrawContextDetour::HookedOMSetRenderTargets(ID3D11DeviceContext* context, UINT numViews, ID3D11RenderTargetView* const* renderTargetViews,
        ID3D11DepthStencilView* depthStencilView) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const OMSetRenderTargetsFunction original{ s_OriginalOMSetRenderTargets };
        if (original == nullptr) return;
        if (self == nullptr)
        {
            original(context, numViews, renderTargetViews, depthStencilView);
            return;
        }

        RenderStore::HookScope scope{ self->m_RenderStore };
        if (self->m_DrawRecipeStore.IsEmitting()) self->m_DrawRecipeService.OnSetRenderTargets(context, numViews, renderTargetViews, depthStencilView);
        original(context, numViews, renderTargetViews, depthStencilView);
    }

    auto __stdcall DrawContextDetour::HookedOMSetRenderTargetsAndUavs(ID3D11DeviceContext* context, UINT numRenderTargetViews,
        ID3D11RenderTargetView* const* renderTargetViews, ID3D11DepthStencilView* depthStencilView, UINT uavStartSlot, UINT numUavs,
        ID3D11UnorderedAccessView* const* unorderedAccessViews, const UINT* uavInitialCounts) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const OMSetRenderTargetsAndUnorderedAccessViewsFunction original{ s_OriginalOMSetRenderTargetsAndUavs };
        if (original == nullptr) return;
        if (self == nullptr)
        {
            original(context, numRenderTargetViews, renderTargetViews, depthStencilView, uavStartSlot, numUavs, unorderedAccessViews, uavInitialCounts);
            return;
        }

        RenderStore::HookScope scope{ self->m_RenderStore };
        if (self->m_DrawRecipeStore.IsEmitting()) self->m_DrawRecipeService.OnSetRenderTargets(context, numRenderTargetViews, renderTargetViews, depthStencilView);
        original(context, numRenderTargetViews, renderTargetViews, depthStencilView, uavStartSlot, numUavs, unorderedAccessViews, uavInitialCounts);
    }

    auto __stdcall DrawContextDetour::HookedRSSetViewports(ID3D11DeviceContext* context, UINT numViewports, const D3D11_VIEWPORT* viewports) -> void
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const RSSetViewportsFunction original{ s_OriginalRSSetViewports };
        if (original == nullptr) return;
        if (self == nullptr)
        {
            original(context, numViewports, viewports);
            return;
        }

        RenderStore::HookScope scope{ self->m_RenderStore };
        if (self->m_DrawRecipeStore.IsEmitting()) self->m_DrawRecipeService.OnSetViewports(context, numViewports, viewports);
        original(context, numViewports, viewports);
    }

    auto __stdcall DrawContextDetour::HookedCreateVertexShader(ID3D11Device* device, const void* shaderBytecode, SIZE_T bytecodeLength, ID3D11ClassLinkage* classLinkage,
        ID3D11VertexShader** vertexShader) -> HRESULT
    {
        DrawContextDetour* self{ s_Instance.load(std::memory_order_relaxed) };
        const CreateVertexShaderFunction original{ s_OriginalCreateVertexShader };
        if (original == nullptr) return E_FAIL;
        if (self == nullptr) return original(device, shaderBytecode, bytecodeLength, classLinkage, vertexShader);

        // The game's call goes first and its result is never touched: what follows only copies the bytecode.
        RenderStore::HookScope scope{ self->m_RenderStore };
        const HRESULT result{ original(device, shaderBytecode, bytecodeLength, classLinkage, vertexShader) };
        if (SUCCEEDED(result) && vertexShader != nullptr && *vertexShader != nullptr && shaderBytecode != nullptr)
        {
            try
            {
                self->m_ShaderBytecodeStore.Add(*vertexShader, std::span<const std::byte>{ static_cast<const std::byte*>(shaderBytecode), static_cast<std::size_t>(bytecodeLength) });
            }
            catch (...)
            {
            }
        }

        return result;
    }

    auto DrawContextDetour::MakeCalls() -> CloneCalls
    {
        return CloneCalls{ .Map = s_OriginalMap, .Unmap = s_OriginalUnmap, .DrawIndexed = s_OriginalDrawIndexed, .DrawIndexedInstanced = s_OriginalDrawIndexedInstanced };
    }

    auto DrawContextDetour::InstallOne(const char* name, void* address, void* hooked, void** original) -> bool
    {
        if (address == nullptr) return false;

        if (std::ranges::find(m_Addresses, static_cast<void*>(nullptr)) == m_Addresses.end())
        {
            m_Log.Message("[DrawContextDetour] ERROR: {} cannot be hooked: the table of hooks is full.", name);
            return false;
        }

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

        const bool isMapHooked{ this->InstallOne("Map", vtable[k_MapSlot], reinterpret_cast<void*>(&HookedMap), reinterpret_cast<void**>(&s_OriginalMap)) };
        const bool isUnmapHooked{ this->InstallOne("Unmap", vtable[k_UnmapSlot], reinterpret_cast<void*>(&HookedUnmap), reinterpret_cast<void**>(&s_OriginalUnmap)) };
        const bool isUpdateHooked{ this->InstallOne("UpdateSubresource", vtable[k_UpdateSubresourceSlot], reinterpret_cast<void*>(&HookedUpdateSubresource),
            reinterpret_cast<void**>(&s_OriginalUpdateSubresource)) };

        // The render targets and the viewport of the recipe (RE-G2d.B): they only note what is bound.
        const bool isTargetsHooked{ this->InstallOne("OMSetRenderTargets", vtable[k_OMSetRenderTargetsSlot], reinterpret_cast<void*>(&HookedOMSetRenderTargets),
            reinterpret_cast<void**>(&s_OriginalOMSetRenderTargets)) };
        const bool isTargetsAndUavsHooked{ this->InstallOne("OMSetRenderTargetsAndUnorderedAccessViews", vtable[k_OMSetRenderTargetsAndUavsSlot],
            reinterpret_cast<void*>(&HookedOMSetRenderTargetsAndUavs), reinterpret_cast<void**>(&s_OriginalOMSetRenderTargetsAndUavs)) };
        const bool isViewportsHooked{ this->InstallOne("RSSetViewports", vtable[k_RSSetViewportsSlot], reinterpret_cast<void*>(&HookedRSSetViewports),
            reinterpret_cast<void**>(&s_OriginalRSSetViewports)) };

        // note: The method is in the vtable of ID3D11DeviceContext1. A context that does not give it keeps UpdateSubresource only.
        bool isUpdate1Hooked{ false };
        ComPtr<ID3D11DeviceContext1> context1{};
        if (SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()))) && context1 != nullptr)
        {
            void** vtable1{ *reinterpret_cast<void***>(context1.Get()) };
            isUpdate1Hooked = this->InstallOne("UpdateSubresource1", vtable1[k_UpdateSubresource1Slot], reinterpret_cast<void*>(&HookedUpdateSubresource1),
                reinterpret_cast<void**>(&s_OriginalUpdateSubresource1));
        }

        // The bytecode of the vertex shaders (IN.1 B): the method is in the vtable of the device of the context.
        bool isShaderHooked{ false };
        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device != nullptr)
        {
            void** deviceTable{ *reinterpret_cast<void***>(device.Get()) };
            isShaderHooked = this->InstallOne("CreateVertexShader", deviceTable[k_CreateVertexShaderSlot], reinterpret_cast<void*>(&HookedCreateVertexShader),
                reinterpret_cast<void**>(&s_OriginalCreateVertexShader));
        }

        m_ShaderBytecodeStore.SetHooked(isShaderHooked);

        // note: Without the three the emission would run on bindings it did not see, so the service refuses to emit and says which one is missing.
        std::uint32_t missing{ 0 };
        if (!isTargetsHooked) missing |= k_RecipeHookTargets;
        if (!isTargetsAndUavsHooked) missing |= k_RecipeHookTargetsAndUavs;
        if (!isViewportsHooked) missing |= k_RecipeHookViewports;
        m_DrawRecipeStore.SetMissingHooks(missing);

        m_IsInstalled = isDrawIndexedHooked || isDrawHooked || isDrawIndexedInstancedHooked || isDrawInstancedHooked || isMapHooked || isUnmapHooked || isUpdateHooked ||
            isUpdate1Hooked || isTargetsHooked || isTargetsAndUavsHooked || isViewportsHooked || isShaderHooked;
        if (!m_IsInstalled) s_Instance.store(nullptr);
        return m_IsInstalled;
    }

    auto DrawContextDetour::Uninstall() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (!m_IsInstalled) return;

        m_DrawCaptureService.Stop();
        m_DrawCloneService.Stop();
        m_DrawRecipeService.Stop();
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
        m_DrawRecipeStore.SetMissingHooks(k_RecipeAllHooks);
        m_ShaderBytecodeStore.SetHooked(false);
        s_OriginalDrawIndexed = nullptr;
        s_OriginalDraw = nullptr;
        s_OriginalDrawIndexedInstanced = nullptr;
        s_OriginalDrawInstanced = nullptr;
        s_OriginalMap = nullptr;
        s_OriginalUnmap = nullptr;
        s_OriginalUpdateSubresource = nullptr;
        s_OriginalUpdateSubresource1 = nullptr;
        s_OriginalOMSetRenderTargets = nullptr;
        s_OriginalOMSetRenderTargetsAndUavs = nullptr;
        s_OriginalRSSetViewports = nullptr;
        s_OriginalCreateVertexShader = nullptr;

        m_IsInstalled = false;
        s_Instance.store(nullptr);
    }
}