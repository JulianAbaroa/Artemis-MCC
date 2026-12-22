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
    // TEMPORAL RE-G2a (DA0422): hooks the four draw methods of the immediate context of the device (DrawIndexed, Draw, DrawIndexedInstanced and DrawInstanced, by
    // the vtable of the context) so the draw capture sees every draw call the game issues. RE-G2b (DA0423): also hooks Map, Unmap, UpdateSubresource and, when the
    // context gives ID3D11DeviceContext1, UpdateSubresource1 (the clone they were made for was removed on 2026-12-12, the capture still reads them). Outside a
    // capture frame a draw detour reads the atomic of the capture mode and calls the original. Inside a capture frame it hands the draw to DrawCaptureService
    // before the original runs, which only reads state. The hooks of the draw recipe (render targets, viewports, CreateVertexShader) were removed on 2026-12-14.
    // R2a (GR0): CreateVertexShader of the device is hooked again (it was until 2026-12-14) to keep the bytecode of the shaders of the game, DrawIndexed first asks
    // GhostInstancing (which inside the group of the first ghost object of a group draws the whole group instanced) and Map and Unmap hand it the writes of the
    // constant buffers while a group is open.
    // GR0 (own LOD): DrawIndexed first asks GhostLod, which inside the scope of a far ghost object draws a simplified mesh instead of the original (it sets its
    // own index buffer and topology and puts the ones of the engine back).
    // note: The capture never changes the state of the pipeline. The methods are found by their vtable index, so there is no signature to check. Methods that
    // share an address are hooked once (a WARNING). Install after the context is known (the render service is initialized) and remove at shutdown.
    class DrawContextDetour
    {
    private:
        using Log = Common::Log::System::Log;

        using CreateVertexShaderFunction = Engine::Render::DrawCapture::Type::CreateVertexShaderFunction;
        using CreateInputLayoutFunction = Engine::Render::DrawCapture::Type::CreateInputLayoutFunction;
        using DrawArguments = Engine::Render::DrawCapture::Type::DrawArguments;
        using DrawFunction = Engine::Render::DrawCapture::Type::DrawFunction;
        using DrawIndexedFunction = Engine::Render::DrawCapture::Type::DrawIndexedFunction;
        using DrawIndexedInstancedFunction = Engine::Render::DrawCapture::Type::DrawIndexedInstancedFunction;
        using DrawInstancedFunction = Engine::Render::DrawCapture::Type::DrawInstancedFunction;
        using MapFunction = Engine::Render::DrawCapture::Type::MapFunction;
        using UnmapFunction = Engine::Render::DrawCapture::Type::UnmapFunction;
        using UpdateSubresourceFunction = Engine::Render::DrawCapture::Type::UpdateSubresourceFunction;
        using UpdateSubresource1Function = Engine::Render::DrawCapture::Type::UpdateSubresource1Function;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawCaptureService = Engine::Render::DrawCapture::System::DrawCaptureService;
        using RenderStore = Engine::Render::State::RenderStore;
        using RenderService = Engine::Render::System::RenderService;

    public:
        DrawContextDetour(Log& log, RenderStore& renderStore, RenderService& renderService, DrawCaptureStore& drawCaptureStore,
            DrawCaptureService& drawCaptureService) :
            m_Log(log), m_RenderStore(renderStore), m_RenderService(renderService), m_DrawCaptureStore(drawCaptureStore),
            m_DrawCaptureService(drawCaptureService) {}
        ~DrawContextDetour() = default;

        DrawContextDetour(const DrawContextDetour&) = delete;
        auto operator=(const DrawContextDetour&) -> DrawContextDetour& = delete;

        // Hooks the draw methods and the write methods of the vtable of the context (UpdateSubresource1 only if the context gives ID3D11DeviceContext1) and
        // CreateVertexShader and CreateInputLayout of the vtable of its device.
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

        static inline std::atomic<DrawContextDetour*> s_Instance{ nullptr };
        static inline DrawIndexedFunction s_OriginalDrawIndexed{ nullptr };
        static inline DrawFunction s_OriginalDraw{ nullptr };
        static inline DrawIndexedInstancedFunction s_OriginalDrawIndexedInstanced{ nullptr };
        static inline DrawInstancedFunction s_OriginalDrawInstanced{ nullptr };
        static inline MapFunction s_OriginalMap{ nullptr };
        static inline UnmapFunction s_OriginalUnmap{ nullptr };
        static inline UpdateSubresourceFunction s_OriginalUpdateSubresource{ nullptr };
        static inline UpdateSubresource1Function s_OriginalUpdateSubresource1{ nullptr };
        static inline CreateVertexShaderFunction s_OriginalCreateVertexShader{ nullptr };
        static inline CreateInputLayoutFunction s_OriginalCreateInputLayout{ nullptr };

        // One entry per hooked method: the four draw methods, Map, Unmap, UpdateSubresource, UpdateSubresource1, and CreateVertexShader and CreateInputLayout of the
        // device. InstallOne refuses an eleventh.
        static constexpr std::size_t k_HookCount{ 10 };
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
        static auto __stdcall HookedUpdateSubresource1(ID3D11DeviceContext1* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
            const void* srcData, UINT srcRowPitch, UINT srcDepthPitch, UINT copyFlags) -> void;
        static auto __stdcall HookedCreateVertexShader(ID3D11Device* device, const void* shaderBytecode, SIZE_T bytecodeLength, ID3D11ClassLinkage* classLinkage,
            ID3D11VertexShader** vertexShader) -> HRESULT;
        static auto __stdcall HookedCreateInputLayout(ID3D11Device* device, const D3D11_INPUT_ELEMENT_DESC* elements, UINT elementCount, const void* shaderBytecode,
            SIZE_T bytecodeLength, ID3D11InputLayout** layout) -> HRESULT;
    };
}