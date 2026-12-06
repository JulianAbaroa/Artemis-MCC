module;

#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>

module Engine.Render.System;
import :RenderService;
import :OverlayProbe;
import Engine.Base.Memory.Type;
import std;

// Q110 probe (temporary): the probe of the passes that draw after the opaque color pass, all in this file so it leaves with the probe.

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::State::OverlayProbeStore;
    using Engine::Render::System::OverlayProbe;
    using Engine::Render::Type::ChangedMap;
    using Engine::Render::Type::DepthMap;
    using Engine::Render::Type::DepthSplit;
    using Engine::Render::Type::FormatName;
    using Engine::Render::Type::IsSameTextureDesc;
    using Engine::Render::Type::ProbeBinding;
    using Engine::Render::Type::ProbeDescriptions;
    using Engine::Render::Type::ProbeFrameNotes;
    using Engine::Render::Type::ProbeOutputState;
    using Engine::Render::Type::ProbePassNote;
    using Engine::Render::Type::ProbePhase;
    using Engine::Render::Type::ProbeScenePoint;
    using Engine::Render::Type::ProbeTextures;
    using Engine::Render::Type::SceneDepthModeName;
    using Engine::Render::Type::TexelDiff;

    using Engine::Render::Type::k_ColorTexelLayout;
    using Engine::Render::Type::k_ProbePassCount;
    using Engine::Render::Type::ProbePassLetter;

    using Engine::Base::Memory::Type::Signature::k_ProbePassRvas;

    constexpr std::size_t k_TargetSlots{ 8 };

    // A STAGING texture kept between reads while the description does not change.
    struct StagingCache
    {
        ComPtr<ID3D11Texture2D> Texture{};
        D3D11_TEXTURE2D_DESC Desc{};
    };

    auto ResourceAddress(const ID3D11Resource* resource) -> std::uintptr_t
    {
        return reinterpret_cast<std::uintptr_t>(resource);
    }

    // return: False when the resource is null or not a 2D texture.
    auto DescribeTexture(ID3D11Resource* resource, D3D11_TEXTURE2D_DESC& desc) -> bool
    {
        if (resource == nullptr) return false;

        ComPtr<ID3D11Texture2D> texture{};
        if (FAILED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) return false;

        texture->GetDesc(&desc);
        return true;
    }

    auto FormatText(std::uint32_t format) -> std::string
    {
        const char* name{ FormatName(format) };
        return name != nullptr ? std::string{ name } : std::format("format {}", format);
    }

    auto SizeText(std::uint32_t width, std::uint32_t height) -> std::string
    {
        return std::format("{}x{}", width, height);
    }

    // Reads what is bound now. probeTarget and gameDepth are only compared, never used.
    auto QueryBinding(ID3D11DeviceContext* context, const ID3D11Resource* probeTarget, const ID3D11Resource* gameDepth) -> ProbeBinding
    {
        ProbeBinding binding{};

        std::array<ID3D11RenderTargetView*, k_TargetSlots> raw{};
        ComPtr<ID3D11DepthStencilView> depthView{};
        context->OMGetRenderTargets(static_cast<UINT>(raw.size()), raw.data(), depthView.GetAddressOf());

        ComPtr<ID3D11Resource> first{};

        for (std::size_t i{ 0 }; i < raw.size(); ++i)
        {
            ComPtr<ID3D11RenderTargetView> view{};
            view.Attach(raw[i]);

            if (view == nullptr) continue;

            ++binding.TargetCount;
            if (i == 0) view->GetResource(first.GetAddressOf());
        }

        D3D11_TEXTURE2D_DESC desc{};

        if (first != nullptr)
        {
            binding.HasTarget = true;
            binding.IsProbeTarget = probeTarget != nullptr && ResourceAddress(first.Get()) == ResourceAddress(probeTarget);

            if (DescribeTexture(first.Get(), desc))
            {
                binding.Format = desc.Format;
                binding.Width = desc.Width;
                binding.Height = desc.Height;
            }
        }

        ComPtr<ID3D11Resource> depth{};
        if (depthView != nullptr) depthView->GetResource(depth.GetAddressOf());

        if (depth != nullptr)
        {
            binding.HasDepth = true;
            binding.IsGameDepth = gameDepth != nullptr && ResourceAddress(depth.Get()) == ResourceAddress(gameDepth);

            if (DescribeTexture(depth.Get(), desc))
            {
                binding.DepthFormat = desc.Format;
                binding.DepthWidth = desc.Width;
                binding.DepthHeight = desc.Height;
            }
        }

        UINT viewportCount{ 1 };
        D3D11_VIEWPORT viewport{};
        context->RSGetViewports(&viewportCount, &viewport);

        if (viewportCount >= 1)
        {
            binding.ViewportWidth = static_cast<std::uint32_t>(viewport.Width);
            binding.ViewportHeight = static_cast<std::uint32_t>(viewport.Height);
        }

        return binding;
    }

    // Reads the depth stencil and blend state the last draw left. A null state keeps the defaults of ProbeOutputState.
    auto QueryOutputState(ID3D11DeviceContext* context) -> ProbeOutputState
    {
        ProbeOutputState state{};

        ComPtr<ID3D11DepthStencilState> depthState{};
        UINT stencilRef{ 0 };
        context->OMGetDepthStencilState(depthState.GetAddressOf(), &stencilRef);

        if (depthState != nullptr)
        {
            D3D11_DEPTH_STENCIL_DESC desc{};
            depthState->GetDesc(&desc);

            state.HasDepthState = true;
            state.DepthEnable = desc.DepthEnable != FALSE;
            state.DepthWriteMask = desc.DepthWriteMask;
            state.DepthFunc = desc.DepthFunc;
            state.StencilEnable = desc.StencilEnable != FALSE;
        }

        ComPtr<ID3D11BlendState> blendState{};
        std::array<FLOAT, 4> factor{};
        UINT sampleMask{ 0 };
        context->OMGetBlendState(blendState.GetAddressOf(), factor.data(), &sampleMask);

        if (blendState != nullptr)
        {
            D3D11_BLEND_DESC desc{};
            blendState->GetDesc(&desc);
            const D3D11_RENDER_TARGET_BLEND_DESC& target{ desc.RenderTarget[0] };

            state.HasBlendState = true;
            state.BlendEnable = target.BlendEnable != FALSE;
            state.SrcBlend = target.SrcBlend;
            state.DestBlend = target.DestBlend;
            state.BlendOp = target.BlendOp;
            state.WriteMask = target.RenderTargetWriteMask;
        }

        return state;
    }

    // Makes a DEFAULT texture with the description of the resource it will copy and no bind flags.
    auto CreateCopyTexture(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& desc, ComPtr<ID3D11Texture2D>& out) -> HRESULT
    {
        if (device == nullptr) return E_POINTER;

        D3D11_TEXTURE2D_DESC copyDesc{ desc };
        copyDesc.Usage = D3D11_USAGE_DEFAULT;
        copyDesc.BindFlags = 0;
        copyDesc.CPUAccessFlags = 0;
        copyDesc.MiscFlags = 0;

        return device->CreateTexture2D(&copyDesc, nullptr, out.GetAddressOf());
    }

    // Copies a texture to the CPU through a STAGING one, rows packed (width * texelBytes bytes). Blocks until the GPU finishes the copy.
    // return: S_OK, or the HRESULT of the creation or the Map (E_INVALIDARG when the pitch is smaller than a row).
    auto ReadTexture(ID3D11Device* device, ID3D11DeviceContext* context, StagingCache& cache, ID3D11Texture2D* source,
        const D3D11_TEXTURE2D_DESC& desc, std::uint32_t texelBytes, std::vector<std::uint8_t>& out) -> HRESULT
    {
        if (source == nullptr) return E_POINTER;

        if (cache.Texture == nullptr || !IsSameTextureDesc(cache.Desc, desc))
        {
            D3D11_TEXTURE2D_DESC stagingDesc{ desc };
            stagingDesc.Usage = D3D11_USAGE_STAGING;
            stagingDesc.BindFlags = 0;
            stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            stagingDesc.MiscFlags = 0;

            cache.Texture.Reset();
            const HRESULT created{ device->CreateTexture2D(&stagingDesc, nullptr, cache.Texture.GetAddressOf()) };
            if (FAILED(created)) return created;

            cache.Desc = desc;
        }

        context->CopyResource(cache.Texture.Get(), source);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT result{ context->Map(cache.Texture.Get(), 0, D3D11_MAP_READ, 0, &mapped) };
        if (FAILED(result)) return result;

        const std::size_t rowBytes{ static_cast<std::size_t>(desc.Width) * texelBytes };
        HRESULT copyResult{ S_OK };

        if (mapped.RowPitch < rowBytes)
        {
            copyResult = E_INVALIDARG;
        }
        else
        {
            out.resize(rowBytes * desc.Height);

            for (std::uint32_t y{ 0 }; y < desc.Height; ++y)
            {
                std::memcpy(out.data() + y * rowBytes, static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
                    rowBytes);
            }
        }

        context->Unmap(cache.Texture.Get(), 0);
        return copyResult;
    }

    // Reads the depth copy as floats. reason says why when there is none.
    auto ReadDepth(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* texture, const D3D11_TEXTURE2D_DESC& desc, bool isCopied,
        std::string& reason) -> std::optional<DepthMap>
    {
        if (texture == nullptr || !isCopied)
        {
            reason = "not copied";
            return std::nullopt;
        }

        const std::uint32_t texelBytes{ OverlayProbe::DepthTexelBytes(desc.Format) };

        if (texelBytes == 0 || desc.SampleDesc.Count != 1)
        {
            reason = std::format("{} with {} samples cannot be compared", FormatText(desc.Format), desc.SampleDesc.Count);
            return std::nullopt;
        }

        StagingCache staging{};
        std::vector<std::uint8_t> bytes{};
        const HRESULT result{ ReadTexture(device, context, staging, texture, desc, texelBytes, bytes) };

        if (FAILED(result))
        {
            reason = std::format("the read failed, HRESULT {:X}", static_cast<std::uint32_t>(result));
            return std::nullopt;
        }

        std::optional<DepthMap> depth{ OverlayProbe::ExtractDepth(bytes.data(), bytes.size(), desc.Width, desc.Height, texelBytes) };
        if (!depth) reason = "the copy is smaller than the texture";
        return depth;
    }

    auto DescribeBinding(const ProbeBinding& binding) -> std::string
    {
        const std::string target{ binding.HasTarget ? std::format("{} {} {}", binding.IsProbeTarget ? "target" : "other", FormatText(binding.Format),
            SizeText(binding.Width, binding.Height)) : std::string{ "none" } };

        const std::string depth{ binding.HasDepth ? std::format("{} {} {}", binding.IsGameDepth ? "game" : "other", FormatText(binding.DepthFormat),
            SizeText(binding.DepthWidth, binding.DepthHeight)) : std::string{ "none" } };

        return std::format("rtv0 {} rtvs {} | dsv {} | vp {}", target, binding.TargetCount, depth,
            SizeText(binding.ViewportWidth, binding.ViewportHeight));
    }

    auto DescribeOutput(const ProbeOutputState& state) -> std::string
    {
        return std::format("ds {}/{}/{}/st{} | blend {} {}/{}/{} {:X}", state.DepthEnable ? 1 : 0, state.DepthWriteMask != 0 ? 1 : 0,
            OverlayProbe::ComparisonName(state.DepthFunc), state.StencilEnable ? 1 : 0, state.BlendEnable ? 1 : 0, OverlayProbe::BlendName(state.SrcBlend),
            OverlayProbe::BlendName(state.DestBlend), OverlayProbe::BlendOpName(state.BlendOp), state.WriteMask);
    }

    // return: The folder %LOCALAPPDATA%\Artemis\Probe\q110_<time>, empty when the variable is not set. It is not created here.
    auto MakeProbeDirectory() -> std::filesystem::path
    {
        std::string base(MAX_PATH, '\0');
        const DWORD length{ GetEnvironmentVariableA("LOCALAPPDATA", base.data(), static_cast<DWORD>(base.size())) };
        if (length == 0 || length >= base.size()) return {};

        base.resize(length);

        SYSTEMTIME now{};
        GetLocalTime(&now);

        return std::filesystem::path{ base } / "Artemis" / "Probe" / std::format("q110_{:02}{:02}{:02}", now.wHour, now.wMinute, now.wSecond);
    }

    auto WriteImage(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) -> bool
    {
        if (bytes.empty()) return false;

        std::ofstream file{ path, std::ios::binary };
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return file.good();
    }
}

namespace Engine::Render::System
{
    auto RenderService::BeginProbePoint(std::size_t pass) -> bool
    {
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };

        if (pass >= k_ProbePassCount || probe.GetPhase() != ProbePhase::Copying || !probe.IsSceneTaken()) return false;

        probe.CountCall(pass);

        ID3D11DeviceContext* context{ this->GetPresentContext() };
        if (context == nullptr || !probe.TakePoint(pass)) return false;

        ProbeTextures& textures{ probe.GetTextures() };
        ProbeFrameNotes& notes{ probe.GetNotes() };
        ID3D11Texture2D* before{ textures.PassBefore[pass].Get() };
        if (textures.Target == nullptr || before == nullptr || notes.OrderCount >= notes.Order.size()) return false;

        ProbePassNote& note{ notes.Passes[pass] };
        note.Entry = QueryBinding(context, textures.Target.Get(), textures.GameDepthResource.Get());

        context->CopyResource(before, textures.Target.Get());
        note.IsCopied = true;

        notes.Order[notes.OrderCount++] = static_cast<std::uint8_t>(pass);
        return true;
    }

    auto RenderService::EndProbePoint(std::size_t pass) -> void
    {
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };

        if (pass >= k_ProbePassCount || probe.GetPhase() != ProbePhase::Copying) return;

        ID3D11DeviceContext* context{ this->GetPresentContext() };
        ProbeTextures& textures{ probe.GetTextures() };
        ProbePassNote& note{ probe.GetNotes().Passes[pass] };
        ID3D11Texture2D* after{ textures.PassAfter[pass].Get() };

        if (context == nullptr || !note.IsCopied || textures.Target == nullptr || after == nullptr) return;

        context->CopyResource(after, textures.Target.Get());
        note.Exit = QueryOutputState(context);
        note.IsClosed = true;
    }

    auto RenderService::BeginProbeScene(ID3D11DeviceContext* context) -> ProbeScenePoint
    {
        ProbeScenePoint point{};
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };
        const ProbePhase phase{ probe.GetPhase() };

        if (phase != ProbePhase::Noting && phase != ProbePhase::Copying) return point;

        ComPtr<ID3D11RenderTargetView> target{};
        ComPtr<ID3D11DepthStencilView> depthView{};
        context->OMGetRenderTargets(1, target.GetAddressOf(), depthView.GetAddressOf());
        if (target != nullptr) target->GetResource(point.Target.GetAddressOf());
        if (point.Target == nullptr) return point;

        ComPtr<ID3D11Resource> bound{};
        if (depthView != nullptr) depthView->GetResource(bound.GetAddressOf());

        // The game depth is the depth stencil bound at the exit of the opaque color pass. Without one, the depth that the mask kept in the frame.
        ID3D11Resource* depthB{ m_RenderStore.GetMaskFrameDepth() };
        point.IsBoundDepth = bound != nullptr;
        point.HasDepthB = depthB != nullptr;
        point.IsDepthB = bound != nullptr && depthB != nullptr && ResourceAddress(bound.Get()) == ResourceAddress(depthB);
        point.GameDepth = bound != nullptr ? bound : ComPtr<ID3D11Resource>{ depthB };

        ComPtr<ID3D11Resource> overlayDepth{};
        if (ID3D11DepthStencilView* view{ m_RenderStore.GetDepthStencil() }) view->GetResource(overlayDepth.GetAddressOf());

        if (phase == ProbePhase::Noting)
        {
            ProbeDescriptions& descriptions{ probe.GetDescriptions() };
            descriptions = {};
            descriptions.HasColor = DescribeTexture(point.Target.Get(), descriptions.Color);
            descriptions.HasGameDepth = DescribeTexture(point.GameDepth.Get(), descriptions.GameDepth);
            descriptions.HasOverlayDepth = DescribeTexture(overlayDepth.Get(), descriptions.OverlayDepth);
            return point;
        }

        probe.MarkSceneTaken();

        ProbeTextures& textures{ probe.GetTextures() };
        ProbeFrameNotes& notes{ probe.GetNotes() };
        notes.IsBoundDepth = point.IsBoundDepth;
        notes.HasDepthB = point.HasDepthB;
        notes.IsDepthB = point.IsDepthB;
        notes.Scene = QueryBinding(context, point.Target.Get(), point.GameDepth.Get());

        D3D11_TEXTURE2D_DESC desc{};

        if (textures.SceneBefore != nullptr && DescribeTexture(point.Target.Get(), desc) && IsSameTextureDesc(desc, probe.GetDescriptions().Color))
        {
            context->CopyResource(textures.SceneBefore.Get(), point.Target.Get());
            textures.Target = point.Target;
            textures.GameDepthResource = point.GameDepth;
            point.IsActive = true;
        }

        return point;
    }

    auto RenderService::EndProbeScene(ID3D11DeviceContext* context, const ProbeScenePoint& point) -> void
    {
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };
        ProbeTextures& textures{ probe.GetTextures() };
        ProbeFrameNotes& notes{ probe.GetNotes() };
        const ProbeDescriptions& descriptions{ probe.GetDescriptions() };

        if (textures.SceneAfter == nullptr) return;

        context->CopyResource(textures.SceneAfter.Get(), point.Target.Get());
        notes.IsSceneCopied = true;

        D3D11_TEXTURE2D_DESC desc{};

        if (textures.GameDepth != nullptr && DescribeTexture(point.GameDepth.Get(), desc) && IsSameTextureDesc(desc, descriptions.GameDepth))
        {
            context->CopyResource(textures.GameDepth.Get(), point.GameDepth.Get());
            notes.IsGameDepthCopied = true;
        }

        ComPtr<ID3D11Resource> overlayDepth{};
        if (ID3D11DepthStencilView* view{ m_RenderStore.GetDepthStencil() }) view->GetResource(overlayDepth.GetAddressOf());

        if (textures.OverlayDepth != nullptr && DescribeTexture(overlayDepth.Get(), desc) && IsSameTextureDesc(desc, descriptions.OverlayDepth))
        {
            context->CopyResource(textures.OverlayDepth.Get(), overlayDepth.Get());
            notes.IsOverlayDepthCopied = true;
        }
    }

    auto RenderService::StepProbe() -> void
    {
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };

        if (m_RenderStore.IsResizing() || !m_RenderStore.IsReady()) return;

        switch (probe.GetPhase())
        {
        case ProbePhase::Requested:
            probe.Release();
            probe.ResetFrame();
            probe.SetPhase(ProbePhase::Noting);
            break;

        case ProbePhase::Noting:
            this->PrepareProbe();
            break;

        case ProbePhase::Copying:
            this->ReportProbe();
            break;

        case ProbePhase::Idle:
            break;
        }
    }

    auto RenderService::PrepareProbe() -> void
    {
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };
        const ProbeDescriptions descriptions{ probe.GetDescriptions() };

        auto close = [&](const std::string& why)
        {
            m_Log.Message("[OverlayProbe] INFO: {} Nothing was measured.", why);
            probe.Release();
            probe.SetPhase(ProbePhase::Idle);
        };

        if (!descriptions.HasColor)
        {
            close("The frame that was noted had no scene point (the Viewer must be active and draw the scene).");
            return;
        }

        const D3D11_TEXTURE2D_DESC& color{ descriptions.Color };

        if (color.SampleDesc.Count != 1 || OverlayProbe::ColorTexelBytes(color.Format) == 0)
        {
            close(std::format("The probe target is {} {} with {} samples, and only one sample and 4 bytes per texel are compared.", FormatText(color.Format),
                SizeText(color.Width, color.Height), color.SampleDesc.Count));
            return;
        }

        ID3D11Device* device{ m_RenderStore.GetDevice() };
        ProbeTextures& textures{ probe.GetTextures() };
        HRESULT result{ S_OK };

        auto make = [&](const D3D11_TEXTURE2D_DESC& desc, ComPtr<ID3D11Texture2D>& out)
        {
            if (SUCCEEDED(result)) result = CreateCopyTexture(device, desc, out);
        };

        make(color, textures.SceneBefore);
        make(color, textures.SceneAfter);

        for (std::size_t i{ 0 }; i < k_ProbePassCount; ++i)
        {
            make(color, textures.PassBefore[i]);
            make(color, textures.PassAfter[i]);
        }

        if (descriptions.HasGameDepth && descriptions.GameDepth.SampleDesc.Count == 1) make(descriptions.GameDepth, textures.GameDepth);
        if (descriptions.HasOverlayDepth && descriptions.OverlayDepth.SampleDesc.Count == 1) make(descriptions.OverlayDepth, textures.OverlayDepth);

        if (FAILED(result))
        {
            m_Log.Message("[OverlayProbe] ERROR: Failed to create the copy textures, HRESULT {:X}.", static_cast<std::uint32_t>(result));
            probe.Release();
            probe.SetPhase(ProbePhase::Idle);
            return;
        }

        probe.ResetFrame();
        probe.SetPhase(ProbePhase::Copying);
        m_Log.Message("[OverlayProbe] INFO: Armed, the next frame is copied (target {} {}, game depth {}, overlay depth {}).", FormatText(color.Format),
            SizeText(color.Width, color.Height), descriptions.HasGameDepth ? FormatText(descriptions.GameDepth.Format) : std::string{ "none" },
            descriptions.HasOverlayDepth ? FormatText(descriptions.OverlayDepth.Format) : std::string{ "none" });
    }

    auto RenderService::ReportProbe() -> void
    {
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };

        try
        {
            ProbeTextures& textures{ probe.GetTextures() };
            const ProbeFrameNotes& notes{ probe.GetNotes() };
            const ProbeDescriptions& descriptions{ probe.GetDescriptions() };
            ID3D11Device* device{ m_RenderStore.GetDevice() };
            ID3D11DeviceContext* context{ m_RenderStore.GetContext() };

            if (!notes.IsSceneCopied || device == nullptr || context == nullptr)
            {
                m_Log.Message("[OverlayProbe] INFO: The frame that was copied had no scene point on the thread of Present. Nothing was measured.");
            }
            else
            {
                const std::uint32_t width{ descriptions.Color.Width };
                const std::uint32_t height{ descriptions.Color.Height };
                const std::uint32_t texelBytes{ k_ColorTexelLayout.TexelBytes };
                const std::uint32_t pitch{ width * texelBytes };

                StagingCache staging{};
                std::vector<std::uint8_t> before{};
                std::vector<std::uint8_t> after{};

                HRESULT result{ ReadTexture(device, context, staging, textures.SceneBefore.Get(), descriptions.Color, texelBytes, before) };
                if (SUCCEEDED(result)) result = ReadTexture(device, context, staging, textures.SceneAfter.Get(), descriptions.Color, texelBytes, after);

                ChangedMap mask{};
                const std::optional<TexelDiff> maskDiff{ SUCCEEDED(result) ? OverlayProbe::CompareTexels(before.data(), pitch, after.data(), pitch, width,
                    height, k_ColorTexelLayout, &mask) : std::nullopt };

                if (!maskDiff)
                {
                    m_Log.Message("[OverlayProbe] ERROR: Failed to read the copies of the scene point, HRESULT {:X}.", static_cast<std::uint32_t>(result));
                }
                else
                {
                    this->ReportProbePasses(mask, *maskDiff, after);
                }
            }
        }
        catch (const std::exception& error)
        {
            m_Log.Message("[OverlayProbe] ERROR: The report failed: {}.", error.what());
        }

        probe.Release();
        probe.SetPhase(ProbePhase::Idle);
    }

    auto RenderService::ReportProbePasses(const ChangedMap& mask, const TexelDiff& maskDiff, std::vector<std::uint8_t>& sceneAfter) -> void
    {
        OverlayProbeStore& probe{ m_RenderStore.GetProbe() };
        ProbeTextures& textures{ probe.GetTextures() };
        const ProbeFrameNotes& notes{ probe.GetNotes() };
        const ProbeDescriptions& descriptions{ probe.GetDescriptions() };
        ID3D11Device* device{ m_RenderStore.GetDevice() };
        ID3D11DeviceContext* context{ m_RenderStore.GetContext() };

        const std::uint32_t width{ descriptions.Color.Width };
        const std::uint32_t height{ descriptions.Color.Height };
        const std::uint32_t texelBytes{ k_ColorTexelLayout.TexelBytes };
        const std::uint32_t pitch{ width * texelBytes };

        std::string gameReason{};
        std::string overlayReason{};
        const std::optional<DepthMap> gameDepth{ ReadDepth(device, context, textures.GameDepth.Get(), descriptions.GameDepth, notes.IsGameDepthCopied,
            gameReason) };
        const std::optional<DepthMap> overlayDepth{ ReadDepth(device, context, textures.OverlayDepth.Get(), descriptions.OverlayDepth,
            notes.IsOverlayDepthCopied, overlayReason) };

        const std::string gameDepthText{ descriptions.HasGameDepth ? std::format("{} {}", FormatText(descriptions.GameDepth.Format),
            SizeText(descriptions.GameDepth.Width, descriptions.GameDepth.Height)) : std::string{ "none" } };
        const std::string overlayDepthText{ descriptions.HasOverlayDepth ? std::format("{} {}", FormatText(descriptions.OverlayDepth.Format),
            SizeText(descriptions.OverlayDepth.Width, descriptions.OverlayDepth.Height)) : std::string{ "none" } };
        const char* gameSource{ notes.IsBoundDepth ? "the bound depth stencil" : notes.HasDepthB ? "the depth of the mask" : "nothing" };
        const char* isDepthB{ notes.IsBoundDepth && notes.HasDepthB ? (notes.IsDepthB ? "yes" : "no") : "n/a" };

        m_Log.Message("[OverlayProbe] INFO: scene point target {} {}, game depth {} taken from {}, bound depth stencil is the depth of the mask: {}, "
            "overlay depth {}, scene point {}, scene depth {}, hooks {}/{}.", FormatText(descriptions.Color.Format), SizeText(width, height), gameDepthText,
            gameSource, isDepthB, overlayDepthText, DescribeBinding(notes.Scene), SceneDepthModeName(m_RenderStore.GetSceneDepthMode()),
            probe.GetHooksInstalled(), k_ProbePassCount);

        // The mask M: what the handlers of the overlay changed in the target.
        std::string underText{};

        if (!gameDepth)
        {
            underText = std::format("n/a ({})", gameReason);
        }
        else if (const std::optional<DepthSplit> split{ OverlayProbe::SplitByDepth(mask, *gameDepth) })
        {
            underText = std::format("zero {} (far / cleared), nonzero {}, range {}..{}", split->Zero, split->NonZero, split->Min, split->Max);
        }
        else
        {
            underText = "n/a (the size of the game depth differs from the target)";
        }

        std::string frontText{};

        if (!gameDepth || !overlayDepth)
        {
            frontText = std::format("n/a ({})", !gameDepth ? "game depth: " + gameReason : "overlay depth: " + overlayReason);
        }
        else if (const std::optional<std::uint32_t> inFront{ OverlayProbe::CountInFront(mask, *overlayDepth, *gameDepth) })
        {
            frontText = std::to_string(*inFront);
        }
        else
        {
            frontText = "n/a (the sizes of the depths differ from the target)";
        }

        m_Log.Message("[OverlayProbe] INFO: overlay mask n {} box {} | game depth under mask: {} | overlay in front of game depth {}", maskDiff.Changed,
            OverlayProbe::DescribeBox(maskDiff), underText, frontText);

        const std::filesystem::path directory{ MakeProbeDirectory() };
        bool canWrite{ false };

        if (!directory.empty())
        {
            std::error_code error{};
            std::filesystem::create_directories(directory, error);
            canWrite = !error;
        }

        if (canWrite && WriteImage(directory / "mask.bmp", OverlayProbe::BuildBmp8(width, height, OverlayProbe::MakeMaskImage(mask))))
        {
            m_Log.Message("[OverlayProbe] INFO: images in {}.", directory.string());
        }
        else
        {
            m_Log.Message("[OverlayProbe] WARNING: The images were not written.");
            canWrite = false;
        }

        StagingCache staging{};
        std::vector<std::uint8_t> previousOut{ std::move(sceneAfter) };
        std::vector<std::uint8_t> in{};
        std::vector<std::uint8_t> out{};
        std::string previousName{ "scene" };
        std::array<bool, k_ProbePassCount> isListed{};

        for (std::uint32_t k{ 0 }; k < notes.OrderCount; ++k)
        {
            const std::size_t id{ notes.Order[k] };
            const ProbePassNote& note{ notes.Passes[id] };
            const char letter{ ProbePassLetter(id) };
            const std::uint32_t rva{ k_ProbePassRvas[id] };
            const std::uint32_t calls{ probe.GetCalls(id) };
            isListed[id] = true;

            if (!note.IsClosed)
            {
                m_Log.Message("[OverlayProbe] INFO: pass {} {:X} calls {} | not closed, the call did not return in the frame | {}", letter, rva, calls,
                    DescribeBinding(note.Entry));
                continue;
            }

            HRESULT result{ ReadTexture(device, context, staging, textures.PassBefore[id].Get(), descriptions.Color, texelBytes, in) };
            if (SUCCEEDED(result)) result = ReadTexture(device, context, staging, textures.PassAfter[id].Get(), descriptions.Color, texelBytes, out);

            if (FAILED(result))
            {
                m_Log.Message("[OverlayProbe] ERROR: Failed to read the copies of the pass {}, HRESULT {:X}.", letter, static_cast<std::uint32_t>(result));
                continue;
            }

            // What the code between the previous call and this one drew (no hook in the middle).
            ChangedMap betweenMap{};
            const std::optional<TexelDiff> between{ OverlayProbe::CompareTexels(previousOut.data(), pitch, in.data(), pitch, width, height,
                k_ColorTexelLayout, &betweenMap) };
            const std::optional<ChangedMap> betweenInMask{ between ? OverlayProbe::Intersect(betweenMap, mask) : std::nullopt };

            m_Log.Message("[OverlayProbe] INFO: between {} and {} changed {} in mask {}", previousName, letter, between ? between->Changed : 0,
                betweenInMask ? OverlayProbe::Stats(*betweenInMask).Changed : 0);

            ChangedMap changedMap{};
            const std::optional<TexelDiff> changed{ OverlayProbe::CompareTexels(in.data(), pitch, out.data(), pitch, width, height, k_ColorTexelLayout,
                &changedMap) };
            const std::optional<ChangedMap> inMask{ changed ? OverlayProbe::Intersect(changedMap, mask) : std::nullopt };

            if (!changed || !inMask)
            {
                m_Log.Message("[OverlayProbe] ERROR: Failed to compare the copies of the pass {}.", letter);
                continue;
            }

            const TexelDiff inStats{ OverlayProbe::Stats(*inMask) };
            std::string behindText{};

            if (!gameDepth)
            {
                behindText = std::format("behind n/a ({})", gameReason);
            }
            else if (const std::optional<DepthSplit> split{ OverlayProbe::SplitByDepth(*inMask, *gameDepth) })
            {
                behindText = std::format("behind far {} / behind near {}", split->Zero, split->NonZero);
            }
            else
            {
                behindText = "behind n/a (size differs)";
            }

            m_Log.Message("[OverlayProbe] INFO: pass {} {:X} calls {} | changed total {} | in mask {} ({}) box {} | {} | {}", letter, rva, calls,
                changed->Changed, inStats.Changed, behindText, OverlayProbe::DescribeBox(inStats), DescribeBinding(note.Entry),
                DescribeOutput(note.Exit));

            if (canWrite && inStats.Changed > 0)
            {
                WriteImage(directory / std::format("{}_{:X}.bmp", letter, rva), OverlayProbe::BuildBmp8(width, height, OverlayProbe::MakePassImage(mask, *inMask)));
            }

            previousOut = std::move(out);
            previousName = std::string{ letter };
        }

        std::string notCalled{};

        for (std::size_t id{ 0 }; id < k_ProbePassCount; ++id)
        {
            if (isListed[id]) continue;

            const std::uint32_t calls{ probe.GetCalls(id) };

            if (calls == 0)
            {
                notCalled += notCalled.empty() ? std::string{ ProbePassLetter(id) } : std::format(", {}", ProbePassLetter(id));
                continue;
            }

            m_Log.Message("[OverlayProbe] INFO: pass {} {:X} calls {} | not copied, no call on the thread of Present", ProbePassLetter(id),
                k_ProbePassRvas[id], calls);
        }

        m_Log.Message("[OverlayProbe] INFO: passes not called after the scene point: {}.", notCalled.empty() ? "none" : notCalled);
        m_Log.Message("[OverlayProbe] INFO: flags: hide first person {} | {}.", m_RenderStore.IsFirstPersonHidden() ? "on" : "off",
            probe.GetContextText());
    }
}