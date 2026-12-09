module;

#include <d3d11_1.h>

export module Engine.Render.DrawCapture.Hook;

import Common.Log.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Engine.Render.State;
import Engine.Render.System;
import std;

export namespace Engine::Render::DrawCapture::Hook
{
    // TEMPORAL RE-G2a (D422): hooks the four draw methods of the immediate context of the device (DrawIndexed, Draw, DrawIndexedInstanced and DrawInstanced, by
    // the vtable of the context) so the draw capture sees every draw call the game issues. RE-G2b (D423): also hooks Map, Unmap, UpdateSubresource and, when the
    // context gives ID3D11DeviceContext1, UpdateSubresource1, and after each draw it lets the clone issue it again. Outside a capture frame a draw detour reads
    // the atomics of the capture mode and of the clone and calls the original. Inside a capture frame it hands the draw to DrawCaptureService before the
    // original runs, which only reads state.
    // IN.1 B (D427): also hooks CreateVertexShader of the device, which keeps a copy of the bytecode of each vertex shader (ShaderBytecodeStore).
    // note: The capture never changes the state of the pipeline. The clone does, inside the draw detour only: it rebinds the VS constant buffer of slot 12 to its
    // own buffer, issues extra draws with the originals, and puts the binding back exactly before the detour returns. The methods are found by their vtable index, so there is no signature to check. Methods that
    // share an address are hooked once (a WARNING). Install after the context is known (the render service is initialized) and remove at shutdown.
    class DrawContextDetour
    {
    private:
        using Log = Common::Log::System::Log;

        using DrawArguments = Engine::Render::DrawCapture::Type::DrawArguments;
        using DrawFunction = Engine::Render::DrawCapture::Type::DrawFunction;
        using DrawIndexedFunction = Engine::Render::DrawCapture::Type::DrawIndexedFunction;
        using DrawIndexedInstancedFunction = Engine::Render::DrawCapture::Type::DrawIndexedInstancedFunction;
        using DrawInstancedFunction = Engine::Render::DrawCapture::Type::DrawInstancedFunction;
        using CloneCalls = Engine::Render::DrawCapture::Type::CloneCalls;
        using CreateVertexShaderFunction = Engine::Render::DrawCapture::Type::CreateVertexShaderFunction;
        using MapFunction = Engine::Render::DrawCapture::Type::MapFunction;
        using UnmapFunction = Engine::Render::DrawCapture::Type::UnmapFunction;
        using UpdateSubresourceFunction = Engine::Render::DrawCapture::Type::UpdateSubresourceFunction;
        using UpdateSubresource1Function = Engine::Render::DrawCapture::Type::UpdateSubresource1Function;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawCaptureService = Engine::Render::DrawCapture::System::DrawCaptureService;
        using DrawCloneStore = Engine::Render::DrawCapture::State::DrawCloneStore;
        using DrawCloneService = Engine::Render::DrawCapture::System::DrawCloneService;
        using DrawRecipeStore = Engine::Render::DrawCapture::State::DrawRecipeStore;
        using ShaderBytecodeStore = Engine::Render::DrawCapture::State::ShaderBytecodeStore;
        using DrawRecipeService = Engine::Render::DrawCapture::System::DrawRecipeService;
        using OMSetRenderTargetsFunction = Engine::Render::DrawCapture::Type::OMSetRenderTargetsFunction;
        using OMSetRenderTargetsAndUnorderedAccessViewsFunction = Engine::Render::DrawCapture::Type::OMSetRenderTargetsAndUnorderedAccessViewsFunction;
        using RSSetViewportsFunction = Engine::Render::DrawCapture::Type::RSSetViewportsFunction;
        using RenderStore = Engine::Render::State::RenderStore;
        using RenderService = Engine::Render::System::RenderService;

    public:
        DrawContextDetour(Log& log, RenderStore& renderStore, RenderService& renderService, DrawCaptureStore& drawCaptureStore,
            DrawCaptureService& drawCaptureService, DrawCloneStore& drawCloneStore, DrawCloneService& drawCloneService, DrawRecipeStore& drawRecipeStore,
            DrawRecipeService& drawRecipeService, ShaderBytecodeStore& shaderBytecodeStore) :
            m_Log(log), m_RenderStore(renderStore), m_RenderService(renderService), m_DrawCaptureStore(drawCaptureStore),
            m_DrawCaptureService(drawCaptureService), m_DrawCloneStore(drawCloneStore), m_DrawCloneService(drawCloneService), m_DrawRecipeStore(drawRecipeStore),
            m_DrawRecipeService(drawRecipeService), m_ShaderBytecodeStore(shaderBytecodeStore) {}
        ~DrawContextDetour() = default;

        DrawContextDetour(const DrawContextDetour&) = delete;
        auto operator=(const DrawContextDetour&) -> DrawContextDetour& = delete;

        // Hooks the draw methods and the write methods of the vtable of the context (UpdateSubresource1 only if the context gives ID3D11DeviceContext1) and
    // CreateVertexShader of the vtable of its device.
        // Does nothing if already installed.
        // return: True if at least one is hooked.
        auto Install(ID3D11DeviceContext* context) -> bool;

        // Stops the capture, waits for the calls in flight to drain, then removes the hooks. Does nothing if not installed.
        // note: Can be called from two threads, serialized by a mutex.
        auto Uninstall() -> void;

    private:
        Log& m_Log;
        RenderStore& m_RenderStore;
        RenderService& m_RenderService;
        DrawCaptureStore& m_DrawCaptureStore;
        DrawCaptureService& m_DrawCaptureService;
        DrawCloneStore& m_DrawCloneStore;
        DrawCloneService& m_DrawCloneService;
        DrawRecipeStore& m_DrawRecipeStore;
        DrawRecipeService& m_DrawRecipeService;
        ShaderBytecodeStore& m_ShaderBytecodeStore;

        static inline std::atomic<DrawContextDetour*> s_Instance{ nullptr };
        static inline DrawIndexedFunction s_OriginalDrawIndexed{ nullptr };
        static inline DrawFunction s_OriginalDraw{ nullptr };
        static inline DrawIndexedInstancedFunction s_OriginalDrawIndexedInstanced{ nullptr };
        static inline DrawInstancedFunction s_OriginalDrawInstanced{ nullptr };
        static inline MapFunction s_OriginalMap{ nullptr };
        static inline UnmapFunction s_OriginalUnmap{ nullptr };
        static inline UpdateSubresourceFunction s_OriginalUpdateSubresource{ nullptr };
        static inline UpdateSubresource1Function s_OriginalUpdateSubresource1{ nullptr };
        static inline OMSetRenderTargetsFunction s_OriginalOMSetRenderTargets{ nullptr };
        static inline OMSetRenderTargetsAndUnorderedAccessViewsFunction s_OriginalOMSetRenderTargetsAndUavs{ nullptr };
        static inline RSSetViewportsFunction s_OriginalRSSetViewports{ nullptr };
        static inline CreateVertexShaderFunction s_OriginalCreateVertexShader{ nullptr };

        // One entry per hooked method: the four draw methods, Map, Unmap, UpdateSubresource, UpdateSubresource1, and the two render target methods and the viewports
        // of the recipe, and CreateVertexShader of the device (IN.1 B). InstallOne refuses a thirteenth.
        static constexpr std::size_t k_HookCount{ 12 };
        std::array<void*, k_HookCount> m_Addresses{};
        bool m_IsInstalled{ false };
        std::mutex m_Mutex{};

        // return: True if the method was hooked. A null or repeated address is not.
        auto InstallOne(const char* name, void* address, void* hooked, void** original) -> bool;

        static auto __stdcall HookedDrawIndexed(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> void;
        static auto __stdcall HookedDraw(ID3D11DeviceContext* context, UINT vertexCount, UINT startVertex) -> void;
        static auto __stdcall HookedDrawIndexedInstanced(ID3D11DeviceContext* context, UINT indexCountPerInstance, UINT instanceCount, UINT startIndex,
            INT baseVertex, UINT startInstance) -> void;
        static auto __stdcall HookedDrawInstanced(ID3D11DeviceContext* context, UINT vertexCountPerInstance, UINT instanceCount, UINT startVertex,
            UINT startInstance) -> void;
        static auto __stdcall HookedMap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource, D3D11_MAP mapType, UINT mapFlags,
            D3D11_MAPPED_SUBRESOURCE* mapped) -> HRESULT;
        static auto __stdcall HookedUnmap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource) -> void;
        static auto __stdcall HookedUpdateSubresource(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
            const void* srcData, UINT srcRowPitch, UINT srcDepthPitch) -> void;
        static auto __stdcall HookedOMSetRenderTargets(ID3D11DeviceContext* context, UINT numViews, ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthStencilView) -> void;
        static auto __stdcall HookedOMSetRenderTargetsAndUavs(ID3D11DeviceContext* context, UINT numRenderTargetViews, ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthStencilView, UINT uavStartSlot, UINT numUavs, ID3D11UnorderedAccessView* const* unorderedAccessViews,
            const UINT* uavInitialCounts) -> void;
        static auto __stdcall HookedRSSetViewports(ID3D11DeviceContext* context, UINT numViewports, const D3D11_VIEWPORT* viewports) -> void;
        static auto __stdcall HookedCreateVertexShader(ID3D11Device* device, const void* shaderBytecode, SIZE_T bytecodeLength, ID3D11ClassLinkage* classLinkage,
            ID3D11VertexShader** vertexShader) -> HRESULT;
        static auto __stdcall HookedUpdateSubresource1(ID3D11DeviceContext1* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
            const void* srcData, UINT srcRowPitch, UINT srcDepthPitch, UINT copyFlags) -> void;

        // return: The originals the clone calls.
        static auto MakeCalls() -> CloneCalls;
    };
}