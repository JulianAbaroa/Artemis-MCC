module;

#include <d3d11.h>
#include <wrl/client.h>

module Engine.Render.System;
import :RenderService;
import std;

// The depth stencil of the game for the scene point (DA0414): the overlay draws in the depth of the game, so the world, the real bipeds and the sky
// order it. The depth of the overlay itself is only the fallback.

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::Type::ChooseSceneDepthMode;
    using Engine::Render::Type::FormatName;
    using Engine::Render::Type::IsReadOnlyDepth;
    using Engine::Render::Type::SceneDepthMode;
    using Engine::Render::Type::SceneStage;
    using Engine::Render::Type::SceneDepthModeName;
}

namespace Engine::Render::System
{
    auto RenderService::ApplyGameDepth(ID3D11DeviceContext* context, FrameContext& frame, ComPtr<ID3D11DepthStencilView>& keep) -> void
    {
        SceneDepthMode mode{ SceneDepthMode::Own };
        HRESULT result{ S_OK };
        D3D11_DEPTH_STENCIL_VIEW_DESC desc{};

        {
            ComPtr<ID3D11RenderTargetView> target{};
            ComPtr<ID3D11DepthStencilView> bound{};
            context->OMGetRenderTargets(1, target.GetAddressOf(), bound.GetAddressOf());

            if (bound != nullptr) bound->GetDesc(&desc);

            mode = ChooseSceneDepthMode(bound != nullptr, bound != nullptr && IsReadOnlyDepth(desc.Flags), frame.Stage);

            if (mode == SceneDepthMode::GameBound || mode == SceneDepthMode::GameReadOnly)
            {
                keep = bound;
            }
            else if (mode == SceneDepthMode::GameWritableView)
            {
                ComPtr<ID3D11Resource> resource{};
                bound->GetResource(resource.GetAddressOf());

                keep = m_RenderStore.GetGameDepthView(resource.Get());

                if (keep == nullptr)
                {
                    D3D11_DEPTH_STENCIL_VIEW_DESC writable{ desc };
                    writable.Flags = 0;

                    ComPtr<ID3D11DepthStencilView> view{};
                    ID3D11Device* device{ m_RenderStore.GetDevice() };
                    result = device != nullptr ? device->CreateDepthStencilView(resource.Get(), &writable, view.GetAddressOf()) : E_POINTER;

                    if (SUCCEEDED(result))
                    {
                        m_RenderStore.SetGameDepthView(resource, view);
                        keep = view;
                    }
                    else
                    {
                        m_RenderStore.SetGameDepthView(nullptr, nullptr);
                        mode = SceneDepthMode::Failed;
                    }
                }
            }
        }

        if (keep != nullptr)
        {
            frame.DepthStencil = keep.Get();
            frame.IsGameDepth = true;
        }

        // note: The telemetry and the log follow the Opaque stage, the one that chooses the depth of the frame.
        if (frame.Stage != SceneStage::Opaque) return;

        m_RenderStore.SetSceneDepthMode(mode, static_cast<std::int32_t>(result));

        if (mode == m_LoggedDepthMode) return;

        m_LoggedDepthMode = mode;
        const char* format{ FormatName(desc.Format) };
        const char* readOnly{ IsReadOnlyDepth(desc.Flags) ? "yes" : "no" };
        const std::uint32_t code{ static_cast<std::uint32_t>(result) };

        if (mode == SceneDepthMode::Own || mode == SceneDepthMode::Failed)
        {
            m_Log.Message("[RenderService] WARNING: The scene depth is now {}, the overlay keeps its own depth (depth stencil format {}, read only {}, HRESULT {:X}).",
                SceneDepthModeName(mode), format != nullptr ? format : "unknown", readOnly, code);
            return;
        }

        m_Log.Message("[RenderService] INFO: The scene depth is now {} (depth stencil format {}, read only {}, HRESULT {:X}).", SceneDepthModeName(mode),
            format != nullptr ? format : "unknown", readOnly, code);
    }
}