module;

#include <d3d11.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :Reader;

import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::DrawCapture::Type::ConstantBufferBinding;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSignature;
    using Engine::Render::DrawCapture::Type::ResourceBinding;
    using Engine::Render::DrawCapture::Type::StagedBuffer;
    using Engine::Render::DrawCapture::Type::StagedKind;
    using Engine::Render::DrawCapture::Type::StagedMemo;
    using Engine::Render::DrawCapture::Type::StagingLedger;
    using Engine::Render::DrawCapture::Type::StateDescriptions;

    using Engine::Render::DrawCapture::Type::k_ConstantBufferSlots;
    using Engine::Render::DrawCapture::Type::k_ResourceSlots;
    using Engine::Render::DrawCapture::Type::k_StagedConstantBytes;
    using Engine::Render::DrawCapture::Type::k_StagedResourceBytes;
    using Engine::Render::DrawCapture::Type::k_TargetSlots;
    using Engine::Render::DrawCapture::Type::k_VertexBufferSlots;

    auto ToAddress(const void* pointer) -> std::uint64_t
    {
        return reinterpret_cast<std::uint64_t>(pointer);
    }

    auto GetByteWidth(ID3D11Buffer* buffer) -> std::uint32_t
    {
        if (buffer == nullptr) return 0;

        D3D11_BUFFER_DESC desc{};
        buffer->GetDesc(&desc);
        return desc.ByteWidth;
    }

    // return: The buffer behind a view resource, or null if it is another kind of resource.
    auto GetBuffer(ID3D11View* view) -> ComPtr<ID3D11Buffer>
    {
        ComPtr<ID3D11Resource> resource{};
        view->GetResource(resource.GetAddressOf());

        ComPtr<ID3D11Buffer> buffer{};
        if (resource == nullptr || FAILED(resource.As(&buffer))) return nullptr;
        return buffer;
    }

    auto DescribeView(ID3D11ShaderResourceView* view) -> ResourceBinding
    {
        ResourceBinding binding{};
        if (view == nullptr) return binding;

        D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
        view->GetDesc(&desc);

        ComPtr<ID3D11Resource> resource{};
        view->GetResource(resource.GetAddressOf());

        binding.Resource = ToAddress(resource.Get());
        binding.Dimension = desc.ViewDimension;
        binding.Format = static_cast<std::uint32_t>(desc.Format);

        const bool isBuffer{ desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFER || desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX };
        if (!isBuffer) return binding;

        binding.IsBuffer = true;
        binding.ByteWidth = GetByteWidth(GetBuffer(view).Get());
        binding.FirstElement = desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFER ? desc.Buffer.FirstElement : desc.BufferEx.FirstElement;
        binding.NumElements = desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFER ? desc.Buffer.NumElements : desc.BufferEx.NumElements;
        return binding;
    }

    template <std::size_t Count>
    auto DescribeViews(ID3D11ShaderResourceView* (&views)[Count], std::array<ResourceBinding, Count>& bindings) -> void
    {
        for (std::size_t i{ 0 }; i < Count; ++i)
        {
            ComPtr<ID3D11ShaderResourceView> view{};
            view.Attach(views[i]);
            bindings[i] = DescribeView(view.Get());
        }
    }

    template <std::size_t Count>
    auto DescribeConstants(ID3D11Buffer* (&buffers)[Count], std::array<ConstantBufferBinding, Count>& bindings) -> void
    {
        for (std::size_t i{ 0 }; i < Count; ++i)
        {
            ComPtr<ID3D11Buffer> buffer{};
            buffer.Attach(buffers[i]);
            bindings[i] = ConstantBufferBinding{ .Buffer = ToAddress(buffer.Get()), .ByteWidth = GetByteWidth(buffer.Get()) };
        }
    }

    auto DescribeBlend(ID3D11BlendState* state) -> std::string
    {
        D3D11_BLEND_DESC desc{};
        state->GetDesc(&desc);

        std::string text{ std::format("blend: alpha to coverage {}, independent {}", desc.AlphaToCoverageEnable != FALSE, desc.IndependentBlendEnable != FALSE) };
        const std::size_t targets{ desc.IndependentBlendEnable != FALSE ? std::size(desc.RenderTarget) : 1 };
        for (std::size_t i{ 0 }; i < targets; ++i)
        {
            const D3D11_RENDER_TARGET_BLEND_DESC& target{ desc.RenderTarget[i] };
            text += std::format("; rt{} enable {} src {} dest {} op {} srcAlpha {} destAlpha {} opAlpha {} mask {:#x}", i, target.BlendEnable != FALSE,
                static_cast<int>(target.SrcBlend), static_cast<int>(target.DestBlend), static_cast<int>(target.BlendOp), static_cast<int>(target.SrcBlendAlpha),
                static_cast<int>(target.DestBlendAlpha), static_cast<int>(target.BlendOpAlpha), target.RenderTargetWriteMask);
        }

        return text;
    }

    auto DescribeStencilFace(const D3D11_DEPTH_STENCILOP_DESC& face) -> std::string
    {
        return std::format("fail {} depthFail {} pass {} func {}", static_cast<int>(face.StencilFailOp), static_cast<int>(face.StencilDepthFailOp),
            static_cast<int>(face.StencilPassOp), static_cast<int>(face.StencilFunc));
    }

    auto DescribeDepthStencil(ID3D11DepthStencilState* state) -> std::string
    {
        D3D11_DEPTH_STENCIL_DESC desc{};
        state->GetDesc(&desc);

        return std::format("depth stencil: depth {} write {} func {}, stencil {} read {:#x} write {:#x}, front [{}], back [{}]", desc.DepthEnable != FALSE,
            static_cast<int>(desc.DepthWriteMask), static_cast<int>(desc.DepthFunc), desc.StencilEnable != FALSE, desc.StencilReadMask, desc.StencilWriteMask,
            DescribeStencilFace(desc.FrontFace), DescribeStencilFace(desc.BackFace));
    }

    auto DescribeRasterizer(ID3D11RasterizerState* state) -> std::string
    {
        D3D11_RASTERIZER_DESC desc{};
        state->GetDesc(&desc);

        return std::format("rasterizer: fill {} cull {} front ccw {} depth bias {} clamp {} slope {} depth clip {} scissor {} multisample {} antialiased line {}",
            static_cast<int>(desc.FillMode), static_cast<int>(desc.CullMode), desc.FrontCounterClockwise != FALSE, desc.DepthBias, desc.DepthBiasClamp,
            desc.SlopeScaledDepthBias, desc.DepthClipEnable != FALSE, desc.ScissorEnable != FALSE, desc.MultisampleEnable != FALSE,
            desc.AntialiasedLineEnable != FALSE);
    }

    // Adds the text of a state object unless its pointer is already there.
    template <typename State, typename Describe>
    auto AddState(StateDescriptions& states, State* state, Describe describe) -> void
    {
        if (state != nullptr) states.try_emplace(ToAddress(state), describe(state));
    }

    auto ReadTargets(ID3D11DeviceContext* context, DrawRecord& record) -> void
    {
        ID3D11RenderTargetView* views[k_TargetSlots]{};
        ID3D11DepthStencilView* depthView{ nullptr };
        context->OMGetRenderTargets(static_cast<UINT>(k_TargetSlots), views, &depthView);

        ComPtr<ID3D11DepthStencilView> depth{};
        depth.Attach(depthView);
        if (depth != nullptr)
        {
            D3D11_DEPTH_STENCIL_VIEW_DESC desc{};
            depth->GetDesc(&desc);
            record.Depth = { .Format = static_cast<std::uint32_t>(desc.Format), .Flags = desc.Flags };
        }

        for (std::size_t i{ 0 }; i < k_TargetSlots; ++i)
        {
            ComPtr<ID3D11RenderTargetView> view{};
            view.Attach(views[i]);
            if (view == nullptr) continue;

            D3D11_RENDER_TARGET_VIEW_DESC desc{};
            view->GetDesc(&desc);
            record.Targets[i].Format = static_cast<std::uint32_t>(desc.Format);

            ComPtr<ID3D11Resource> resource{};
            view->GetResource(resource.GetAddressOf());
            ComPtr<ID3D11Texture2D> texture{};
            if (resource == nullptr || FAILED(resource.As(&texture))) continue;

            D3D11_TEXTURE2D_DESC textureDesc{};
            texture->GetDesc(&textureDesc);
            record.Targets[i].Width = textureDesc.Width;
            record.Targets[i].Height = textureDesc.Height;
            if (desc.Format == DXGI_FORMAT_UNKNOWN) record.Targets[i].Format = static_cast<std::uint32_t>(textureDesc.Format);
        }
    }

    // A buffer to copy at the draw, and the staging buffer that receives it.
    struct PendingCopy
    {
        StagedBuffer Meta{};
        ComPtr<ID3D11Buffer> Staging{};
    };

    // Starts the copy of the first bytes of the buffer to a new staging buffer.
    auto BeginCopy(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Buffer* buffer, StagedKind kind, std::uint32_t slot, std::uint32_t limit,
        std::vector<PendingCopy>& pending) -> void
    {
        if (buffer == nullptr) return;

        D3D11_BUFFER_DESC source{};
        buffer->GetDesc(&source);

        const bool isStructured{ (source.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) != 0 && source.StructureByteStride != 0 };
        std::uint32_t bytes{ (std::min)(source.ByteWidth, limit) };
        if (isStructured) bytes -= bytes % source.StructureByteStride;
        if (bytes == 0) return;

        D3D11_BUFFER_DESC desc{ .ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .BindFlags = 0, .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
            .MiscFlags = isStructured ? static_cast<UINT>(D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) : 0u, .StructureByteStride = isStructured ? source.StructureByteStride : 0u };

        ComPtr<ID3D11Buffer> staging{};
        if (FAILED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) return;

        const D3D11_BOX box{ .left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1 };
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &box);

        pending.push_back(PendingCopy{ .Meta = { .Kind = kind, .Slot = slot, .Buffer = ToAddress(buffer), .Size = source.ByteWidth, .Bytes = std::vector<std::uint8_t>(bytes) },
            .Staging = std::move(staging) });
    }

    // Reads the staging buffers back, which waits for the GPU. A buffer that cannot be mapped is left out.
    auto FinishCopies(ID3D11DeviceContext* context, std::vector<PendingCopy>& pending, DrawRecord& record, StagingLedger& ledger) -> void
    {
        for (PendingCopy& copy : pending)
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(context->Map(copy.Staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) continue;

            std::memcpy(copy.Meta.Bytes.data(), mapped.pData, copy.Meta.Bytes.size());
            context->Unmap(copy.Staging.Get(), 0);

            const std::size_t hash{ std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(copy.Meta.Bytes.data()), copy.Meta.Bytes.size())) };
            const auto last{ ledger.Last.find(copy.Meta.Buffer) };
            if (last != ledger.Last.end() && last->second.Hash == hash)
            {
                copy.Meta.IsRepeat = true;
                copy.Meta.RepeatOf = last->second.Position;
                copy.Meta.Bytes.clear();
            }
            else
            {
                ledger.Last[copy.Meta.Buffer] = StagedMemo{ .Hash = hash, .Position = record.Position };
                ledger.Bytes += copy.Meta.Bytes.size();
            }

            record.Staged.push_back(std::move(copy.Meta));
        }
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto ReadDrawSignature(ID3D11DeviceContext* context, const DrawArguments& arguments) -> DrawSignature
    {
        DrawSignature signature{ .Kind = arguments.Kind, .Count = arguments.Count, .InstanceCount = arguments.InstanceCount, .Start = arguments.Start,
            .BaseVertex = arguments.BaseVertex };

        ComPtr<ID3D11VertexShader> vertexShader{};
        context->VSGetShader(vertexShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11PixelShader> pixelShader{};
        context->PSGetShader(pixelShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11InputLayout> inputLayout{};
        context->IAGetInputLayout(inputLayout.GetAddressOf());

        ID3D11Buffer* vertexBuffers[1]{};
        UINT stride{ 0 };
        UINT offset{ 0 };
        context->IAGetVertexBuffers(0, 1, vertexBuffers, &stride, &offset);
        ComPtr<ID3D11Buffer> vertexBuffer{};
        vertexBuffer.Attach(vertexBuffers[0]);

        ComPtr<ID3D11Buffer> indexBuffer{};
        DXGI_FORMAT indexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT indexOffset{ 0 };
        context->IAGetIndexBuffer(indexBuffer.GetAddressOf(), &indexFormat, &indexOffset);

        signature.VertexShader = ToAddress(vertexShader.Get());
        signature.PixelShader = ToAddress(pixelShader.Get());
        signature.InputLayout = ToAddress(inputLayout.Get());
        signature.VertexBuffer = ToAddress(vertexBuffer.Get());
        signature.IndexBuffer = ToAddress(indexBuffer.Get());
        signature.IndexFormat = indexBuffer != nullptr ? static_cast<std::uint32_t>(indexFormat) : 0u;
        return signature;
    }

    auto ReadDrawState(ID3D11DeviceContext* context, const DrawArguments& arguments, std::int32_t pass, DrawRecord& record, StateDescriptions& states) -> void
    {
        record.Brief = { .Signature = ReadDrawSignature(context, arguments), .Pass = pass };

        ComPtr<ID3D11Predicate> predicate{};
        BOOL predicateValue{ FALSE };
        context->GetPredication(predicate.GetAddressOf(), &predicateValue);
        record.IsPredicated = predicate != nullptr;

        D3D11_PRIMITIVE_TOPOLOGY topology{ D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED };
        context->IAGetPrimitiveTopology(&topology);
        record.Topology = topology;

        ComPtr<ID3D11GeometryShader> geometryShader{};
        context->GSGetShader(geometryShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11HullShader> hullShader{};
        context->HSGetShader(hullShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11DomainShader> domainShader{};
        context->DSGetShader(domainShader.GetAddressOf(), nullptr, nullptr);
        record.GeometryShader = ToAddress(geometryShader.Get());
        record.HullShader = ToAddress(hullShader.Get());
        record.DomainShader = ToAddress(domainShader.Get());

        ID3D11Buffer* vertexBuffers[k_VertexBufferSlots]{};
        UINT strides[k_VertexBufferSlots]{};
        UINT offsets[k_VertexBufferSlots]{};
        context->IAGetVertexBuffers(0, static_cast<UINT>(k_VertexBufferSlots), vertexBuffers, strides, offsets);
        for (std::size_t i{ 0 }; i < k_VertexBufferSlots; ++i)
        {
            ComPtr<ID3D11Buffer> buffer{};
            buffer.Attach(vertexBuffers[i]);
            record.VertexBuffers[i] = { .Buffer = ToAddress(buffer.Get()), .Stride = strides[i], .Offset = offsets[i], .ByteWidth = GetByteWidth(buffer.Get()) };
        }

        ComPtr<ID3D11Buffer> indexBuffer{};
        DXGI_FORMAT indexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT indexOffset{ 0 };
        context->IAGetIndexBuffer(indexBuffer.GetAddressOf(), &indexFormat, &indexOffset);
        record.IndexBuffer = { .Buffer = ToAddress(indexBuffer.Get()), .Format = static_cast<std::uint32_t>(indexFormat), .Offset = indexOffset, .ByteWidth = GetByteWidth(indexBuffer.Get()) };

        ID3D11Buffer* constants[k_ConstantBufferSlots]{};
        context->VSGetConstantBuffers(0, static_cast<UINT>(k_ConstantBufferSlots), constants);
        DescribeConstants(constants, record.VertexConstants);
        context->PSGetConstantBuffers(0, static_cast<UINT>(k_ConstantBufferSlots), constants);
        DescribeConstants(constants, record.PixelConstants);

        ID3D11ShaderResourceView* views[k_ResourceSlots]{};
        context->VSGetShaderResources(0, static_cast<UINT>(k_ResourceSlots), views);
        DescribeViews(views, record.VertexResources);
        context->PSGetShaderResources(0, static_cast<UINT>(k_ResourceSlots), views);
        DescribeViews(views, record.PixelResources);

        ReadTargets(context, record);

        ComPtr<ID3D11BlendState> blend{};
        FLOAT blendFactor[4]{};
        UINT sampleMask{ 0 };
        context->OMGetBlendState(blend.GetAddressOf(), blendFactor, &sampleMask);
        ComPtr<ID3D11DepthStencilState> depthStencil{};
        UINT stencilRef{ 0 };
        context->OMGetDepthStencilState(depthStencil.GetAddressOf(), &stencilRef);
        ComPtr<ID3D11RasterizerState> rasterizer{};
        context->RSGetState(rasterizer.GetAddressOf());

        record.BlendState = ToAddress(blend.Get());
        record.DepthStencilState = ToAddress(depthStencil.Get());
        record.RasterizerState = ToAddress(rasterizer.Get());
        AddState(states, blend.Get(), DescribeBlend);
        AddState(states, depthStencil.Get(), DescribeDepthStencil);
        AddState(states, rasterizer.Get(), DescribeRasterizer);
    }

    auto StageDrawBuffers(ID3D11DeviceContext* context, DrawRecord& record, StagingLedger& ledger) -> void
    {
        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device == nullptr) return;

        // A predicated copy may be skipped by the GPU, so predication is off while the copies are made.
        ComPtr<ID3D11Predicate> predicate{};
        BOOL predicateValue{ FALSE };
        context->GetPredication(predicate.GetAddressOf(), &predicateValue);
        if (predicate != nullptr) context->SetPredication(nullptr, FALSE);

        std::vector<PendingCopy> pending{};

        ID3D11Buffer* constants[k_ConstantBufferSlots]{};
        context->VSGetConstantBuffers(0, static_cast<UINT>(k_ConstantBufferSlots), constants);
        for (std::size_t i{ 0 }; i < k_ConstantBufferSlots; ++i)
        {
            ComPtr<ID3D11Buffer> buffer{};
            buffer.Attach(constants[i]);
            BeginCopy(device.Get(), context, buffer.Get(), StagedKind::VertexConstant, static_cast<std::uint32_t>(i), k_StagedConstantBytes, pending);
        }

        context->PSGetConstantBuffers(0, static_cast<UINT>(k_ConstantBufferSlots), constants);
        for (std::size_t i{ 0 }; i < k_ConstantBufferSlots; ++i)
        {
            ComPtr<ID3D11Buffer> buffer{};
            buffer.Attach(constants[i]);
            BeginCopy(device.Get(), context, buffer.Get(), StagedKind::PixelConstant, static_cast<std::uint32_t>(i), k_StagedConstantBytes, pending);
        }

        ID3D11ShaderResourceView* views[k_ResourceSlots]{};
        context->VSGetShaderResources(0, static_cast<UINT>(k_ResourceSlots), views);
        for (std::size_t i{ 0 }; i < k_ResourceSlots; ++i)
        {
            ComPtr<ID3D11ShaderResourceView> view{};
            view.Attach(views[i]);
            if (view == nullptr) continue;

            D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
            view->GetDesc(&desc);
            if (desc.ViewDimension != D3D11_SRV_DIMENSION_BUFFER && desc.ViewDimension != D3D11_SRV_DIMENSION_BUFFEREX) continue;

            BeginCopy(device.Get(), context, GetBuffer(view.Get()).Get(), StagedKind::VertexResource, static_cast<std::uint32_t>(i), k_StagedResourceBytes, pending);
        }

        FinishCopies(context, pending, record, ledger);
        if (predicate != nullptr) context->SetPredication(predicate.Get(), predicateValue);
    }
}