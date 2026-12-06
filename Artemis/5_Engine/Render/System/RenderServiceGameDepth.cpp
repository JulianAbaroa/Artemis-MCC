module;

#include <d3d11.h>
#include <wrl/client.h>

module Engine.Render.System;
import :RenderService;
import std;

// Q110 game depth test (temporary): the depth stencil of the game for the scene point, all in this file so it leaves with the experiment.

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::Type::ChooseSceneDepthMode;
    using Engine::Render::Type::FormatName;
    using Engine::Render::Type::IsReadOnlyDepth;
    using Engine::Render::Type::SceneDepthMode;
    using Engine::Render::Type::SceneDepthModeName;
}

namespace Engine::Render::System
{
    auto RenderService::ApplyGameDepth(ID3D11DeviceContext* context, FrameContext& frame, ComPtr<ID3D11DepthStencilView>& keep) -> void
    {
        SceneDepthMode mode{ SceneDepthMode::Own };
        HRESULT result{ S_OK };
        D3D11_DEPTH_STENCIL_VIEW_DESC desc{};

        if (m_RenderStore.IsSceneGameDepthRequested())
        {
            ComPtr<ID3D11RenderTargetView> target{};
            ComPtr<ID3D11DepthStencilView> bound{};
            context->OMGetRenderTargets(1, target.GetAddressOf(), bound.GetAddressOf());

            if (bound != nullptr) bound->GetDesc(&desc);

            mode = ChooseSceneDepthMode(bound != nullptr, bound != nullptr && IsReadOnlyDepth(desc.Flags));

            if (mode == SceneDepthMode::GameBound)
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

        m_RenderStore.SetSceneDepthMode(mode, static_cast<std::int32_t>(result));

        if (mode == m_LoggedDepthMode) return;

        m_LoggedDepthMode = mode;
        const char* format{ FormatName(desc.Format) };
        m_Log.Message("[RenderService] INFO: The scene depth is now {} (depth stencil format {}, read only {}, HRESULT {:X}).", SceneDepthModeName(mode),
            format != nullptr ? format : "unknown", IsReadOnlyDepth(desc.Flags) ? "yes" : "no", static_cast<std::uint32_t>(result));
    }
}