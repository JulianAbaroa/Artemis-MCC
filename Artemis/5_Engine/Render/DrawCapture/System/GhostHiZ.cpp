module;

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System;
import :GhostHiZ;
import :GhostOcclusion;

import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::Type::GhostHiZInfo;
    using Engine::Render::DrawCapture::Type::GhostOcclusionGrid;

    // The compute shader of one level: one thread per texel of the level to make, the smallest of the 2 by 2 texels of the level before. A texel past the real size
    // of that level is not read (it counts as the largest value), which is what BuildLevels does by repeating the last row and column.
    constexpr const char* k_ReduceShaderSource{ R"(
cbuffer Reduce : register(b0)
{
    uint4 g_Sizes;
};

Texture2D<float> g_From : register(t0);
RWTexture2D<float> g_To : register(u0);

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_Sizes.z || id.y >= g_Sizes.w) return;

    uint2 at = id.xy * 2;
    float farthest = 3.0e38f;
    [unroll]
    for (uint y = 0; y < 2; ++y)
    {
        [unroll]
        for (uint x = 0; x < 2; ++x)
        {
            uint2 texel = at + uint2(x, y);
            if (texel.x < g_Sizes.x && texel.y < g_Sizes.y) farthest = min(farthest, g_From.Load(int3(texel, 0)));
        }
    }
    g_To[id.xy] = farthest;
}
)" };

    // The constants of the shader: the real size of the level read and of the level written (x y z w).
    constexpr std::size_t k_ConstantBytes{ 16 };

    // The threads of a group along each side.
    constexpr std::uint32_t k_GroupSide{ 8 };

    // return: The smallest power of two that is at least value.
    auto CeilPowerOfTwo(std::uint32_t value) -> std::uint32_t
    {
        return std::bit_ceil((std::max)(value, 1u));
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto GhostHiZ::CountLevels(std::uint32_t width, std::uint32_t height) -> std::uint32_t
    {
        std::uint32_t levels{ 1 };
        while (width > 1 || height > 1)
        {
            width = (width + 1) / 2;
            height = (height + 1) / 2;
            ++levels;
        }
        return levels;
    }

    auto GhostHiZ::IsReady() const -> bool
    {
        return m_IsReady;
    }

    auto GhostHiZ::GetInfo() const -> const GhostHiZInfo&
    {
        return m_Info;
    }

    auto GhostHiZ::GetView() const -> ID3D11ShaderResourceView*
    {
        return m_IsReady ? m_View.Get() : nullptr;
    }

    auto GhostHiZ::GetReason() const -> const std::string&
    {
        return m_Reason;
    }

    auto GhostHiZ::Release() -> void
    {
        m_Device = nullptr;
        m_IsTested = false;
        m_IsUnavailable = false;
        m_IsReady = false;
        m_Reason.clear();
        m_Info = GhostHiZInfo{};
        m_Shader.Reset();
        m_Constants.Reset();
        m_Pyramid.Reset();
        m_View.Reset();
        m_LevelViews.clear();
        m_LevelUnordered.clear();
        m_Width = 0;
        m_Height = 0;
    }

    auto GhostHiZ::CreateShader(ID3D11Device* device) -> bool
    {
        if (m_Shader != nullptr && m_Constants != nullptr) return true;

        ComPtr<ID3DBlob> code{};
        ComPtr<ID3DBlob> errors{};
        const HRESULT compiled{ D3DCompile(k_ReduceShaderSource, std::strlen(k_ReduceShaderSource), nullptr, nullptr, nullptr, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, code.GetAddressOf(), errors.GetAddressOf()) };
        if (FAILED(compiled) || code == nullptr)
        {
            m_Reason = std::format("the compute shader of the pyramid did not compile: {}",
                errors != nullptr ? std::string{ static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize() } : std::string{ "no message" });
            return false;
        }

        D3D11_BUFFER_DESC constants{};
        constants.ByteWidth = static_cast<UINT>(k_ConstantBytes);
        constants.Usage = D3D11_USAGE_DEFAULT;
        constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_Shader.GetAddressOf()))
            || FAILED(device->CreateBuffer(&constants, nullptr, m_Constants.GetAddressOf())))
        {
            m_Shader.Reset();
            m_Constants.Reset();
            m_Reason = "the device refused the compute shader of the pyramid or its constants";
            return false;
        }

        return true;
    }

    auto GhostHiZ::EnsureTexture(ID3D11Device* device, std::uint32_t tilesWidth, std::uint32_t tilesHeight) -> bool
    {
        if (m_Pyramid != nullptr && m_Info.TilesWidth == tilesWidth && m_Info.TilesHeight == tilesHeight) return true;

        m_Pyramid.Reset();
        m_View.Reset();
        m_LevelViews.clear();
        m_LevelUnordered.clear();
        m_IsReady = false;
        m_Info.TilesWidth = 0;
        m_Info.TilesHeight = 0;
        m_Info.Levels = 0;

        const std::uint32_t width{ CeilPowerOfTwo(tilesWidth) };
        const std::uint32_t height{ CeilPowerOfTwo(tilesHeight) };
        const std::uint32_t levels{ GhostHiZ::CountLevels(tilesWidth, tilesHeight) };
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = levels;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, m_Pyramid.GetAddressOf())))
        {
            m_Pyramid.Reset();
            m_Reason = "the texture of the pyramid could not be made";
            return false;
        }

        // The mips of a texture of a power of two halve exactly, and the largest side gives the same count as the levels of the grid.
        D3D11_TEXTURE2D_DESC made{};
        m_Pyramid->GetDesc(&made);
        bool isMade{ made.MipLevels == levels && SUCCEEDED(device->CreateShaderResourceView(m_Pyramid.Get(), nullptr, m_View.GetAddressOf())) };
        for (std::uint32_t level{ 0 }; isMade && level < levels; ++level)
        {
            D3D11_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = DXGI_FORMAT_R32_FLOAT;
            view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            view.Texture2D.MostDetailedMip = level;
            view.Texture2D.MipLevels = 1;
            D3D11_UNORDERED_ACCESS_VIEW_DESC unordered{};
            unordered.Format = DXGI_FORMAT_R32_FLOAT;
            unordered.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
            unordered.Texture2D.MipSlice = level;
            ComPtr<ID3D11ShaderResourceView>& levelView{ m_LevelViews.emplace_back() };
            ComPtr<ID3D11UnorderedAccessView>& levelUnordered{ m_LevelUnordered.emplace_back() };
            isMade = SUCCEEDED(device->CreateShaderResourceView(m_Pyramid.Get(), &view, levelView.GetAddressOf()))
                && SUCCEEDED(device->CreateUnorderedAccessView(m_Pyramid.Get(), &unordered, levelUnordered.GetAddressOf()));
        }

        if (!isMade)
        {
            m_Pyramid.Reset();
            m_View.Reset();
            m_LevelViews.clear();
            m_LevelUnordered.clear();
            m_Reason = "the views of the pyramid could not be made";
            return false;
        }

        m_Info.TilesWidth = tilesWidth;
        m_Info.TilesHeight = tilesHeight;
        m_Info.Levels = levels;
        return true;
    }

    auto GhostHiZ::Reduce(ID3D11DeviceContext* context, ID3D11Texture2D* tiles, std::uint32_t tilesWidth, std::uint32_t tilesHeight) -> void
    {
        const D3D11_BOX box{ .left = 0, .top = 0, .front = 0, .right = tilesWidth, .bottom = tilesHeight, .back = 1 };
        context->CopySubresourceRegion(m_Pyramid.Get(), 0, 0, 0, 0, tiles, 0, &box);

        // The compute state of the game goes back after the dispatches.
        ComPtr<ID3D11ComputeShader> savedShader{};
        context->CSGetShader(savedShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> savedConstants{};
        context->CSGetConstantBuffers(0, 1, savedConstants.GetAddressOf());
        ComPtr<ID3D11ShaderResourceView> savedView{};
        context->CSGetShaderResources(0, 1, savedView.GetAddressOf());
        ComPtr<ID3D11UnorderedAccessView> savedUnordered{};
        context->CSGetUnorderedAccessViews(0, 1, savedUnordered.GetAddressOf());

        ID3D11Buffer* constants{ m_Constants.Get() };
        context->CSSetShader(m_Shader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &constants);

        ID3D11UnorderedAccessView* noUnordered{ nullptr };
        const UINT keepCount{ 0xFFFFFFFFu };
        std::uint32_t fromWidth{ tilesWidth };
        std::uint32_t fromHeight{ tilesHeight };
        for (std::uint32_t level{ 1 }; level < m_Info.Levels; ++level)
        {
            const std::uint32_t toWidth{ (fromWidth + 1) / 2 };
            const std::uint32_t toHeight{ (fromHeight + 1) / 2 };
            const std::array<std::uint32_t, 4> sizes{ fromWidth, fromHeight, toWidth, toHeight };
            context->UpdateSubresource(m_Constants.Get(), 0, nullptr, sizes.data(), 0, 0);

            // The level just written is not bound for writing when it is read.
            context->CSSetUnorderedAccessViews(0, 1, &noUnordered, nullptr);
            ID3D11ShaderResourceView* from{ m_LevelViews[level - 1].Get() };
            ID3D11UnorderedAccessView* to{ m_LevelUnordered[level].Get() };
            context->CSSetShaderResources(0, 1, &from);
            context->CSSetUnorderedAccessViews(0, 1, &to, &keepCount);
            context->Dispatch((toWidth + k_GroupSide - 1) / k_GroupSide, (toHeight + k_GroupSide - 1) / k_GroupSide, 1);
            fromWidth = toWidth;
            fromHeight = toHeight;
        }

        context->CSSetUnorderedAccessViews(0, 1, &noUnordered, nullptr);
        ID3D11UnorderedAccessView* restoredUnordered{ savedUnordered.Get() };
        context->CSSetUnorderedAccessViews(0, 1, &restoredUnordered, &keepCount);
        ID3D11ShaderResourceView* restoredView{ savedView.Get() };
        context->CSSetShaderResources(0, 1, &restoredView);
        ID3D11Buffer* restoredConstants{ savedConstants.Get() };
        context->CSSetConstantBuffers(0, 1, &restoredConstants);
        context->CSSetShader(savedShader.Get(), nullptr, 0);
    }

    auto GhostHiZ::Build(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* tiles, std::uint32_t tilesWidth, std::uint32_t tilesHeight, std::uint32_t frame,
        const std::array<float, 4>& viewport, const GameCamera& camera) -> bool
    {
        m_IsReady = false;
        if (device == nullptr || context == nullptr || tiles == nullptr || tilesWidth == 0 || tilesHeight == 0) return false;

        if (device != m_Device)
        {
            this->Release();
            m_Device = device;
        }

        if (m_IsUnavailable) return false;

        if (!m_IsTested)
        {
            const std::string failure{ GhostHiZ::SelfTest(device, context) };
            if (!failure.empty())
            {
                m_IsUnavailable = true;
                m_Reason = failure;
                return false;
            }
            m_IsTested = true;
        }

        if (!this->CreateShader(device) || !this->EnsureTexture(device, tilesWidth, tilesHeight))
        {
            m_IsUnavailable = true;
            return false;
        }

        this->Reduce(context, tiles, tilesWidth, tilesHeight);
        m_Info.Frame = frame;
        m_Info.Viewport = viewport;
        m_Info.Camera = camera;
        m_IsReady = true;
        return true;
    }

    auto GhostHiZ::SelfTest(ID3D11Device* device, ID3D11DeviceContext* context, std::uint32_t tilesWidth, std::uint32_t tilesHeight) -> std::string
    {
        // Known values: distinct per tile so a level that reads the wrong tiles shows, with some at 0 (a tile with no pixel).
        GhostOcclusionGrid grid{ .Widths = { tilesWidth }, .Heights = { tilesHeight }, .Levels = { std::vector<float>(static_cast<std::size_t>(tilesWidth) * tilesHeight) } };
        std::uint32_t seed{ 12345u };
        for (float& value : grid.Levels.front())
        {
            seed = seed * 1664525u + 1013904223u;
            value = (seed >> 24) < 8 ? 0.0f : static_cast<float>(seed >> 8) / 16777216.0f;
        }

        D3D11_TEXTURE2D_DESC tilesDesc{};
        tilesDesc.Width = tilesWidth;
        tilesDesc.Height = tilesHeight;
        tilesDesc.MipLevels = 1;
        tilesDesc.ArraySize = 1;
        tilesDesc.Format = DXGI_FORMAT_R32_FLOAT;
        tilesDesc.SampleDesc.Count = 1;
        tilesDesc.Usage = D3D11_USAGE_DEFAULT;
        tilesDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        const D3D11_SUBRESOURCE_DATA data{ .pSysMem = grid.Levels.front().data(), .SysMemPitch = tilesWidth * sizeof(float) };
        ComPtr<ID3D11Texture2D> tiles{};
        if (FAILED(device->CreateTexture2D(&tilesDesc, &data, tiles.GetAddressOf()))) return "the tiles of the self test of the pyramid could not be made";

        GhostHiZ probe{};
        if (!probe.CreateShader(device) || !probe.EnsureTexture(device, tilesWidth, tilesHeight)) return probe.m_Reason;

        probe.Reduce(context, tiles.Get(), tilesWidth, tilesHeight);

        D3D11_TEXTURE2D_DESC pyramidDesc{};
        probe.m_Pyramid->GetDesc(&pyramidDesc);
        D3D11_TEXTURE2D_DESC stagingDesc{ pyramidDesc };
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.BindFlags = 0;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging{};
        if (FAILED(device->CreateTexture2D(&stagingDesc, nullptr, staging.GetAddressOf()))) return "the copy to read the self test of the pyramid could not be made";

        context->CopyResource(staging.Get(), probe.m_Pyramid.Get());
        GhostOcclusion::BuildLevels(grid);
        for (std::uint32_t level{ 0 }; level < grid.Levels.size(); ++level)
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(context->Map(staging.Get(), level, D3D11_MAP_READ, 0, &mapped)) || mapped.pData == nullptr) return "the self test of the pyramid could not be read back";

            bool isEqual{ true };
            for (std::uint32_t y{ 0 }; y < grid.Heights[level]; ++y)
            {
                const auto* row{ reinterpret_cast<const float*>(static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch) };
                isEqual = isEqual && std::memcmp(row, grid.Levels[level].data() + static_cast<std::size_t>(y) * grid.Widths[level], grid.Widths[level] * sizeof(float)) == 0;
            }
            context->Unmap(staging.Get(), level);
            if (!isEqual) return std::format("the level {} of the pyramid on the GPU differs from the one built on the CPU", level);
        }

        return grid.Levels.size() == probe.m_Info.Levels ? std::string{} : std::string{ "the pyramid on the GPU has another number of levels than the one built on the CPU" };
    }
}