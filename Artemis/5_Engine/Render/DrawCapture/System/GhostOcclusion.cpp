module;

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System;
import :GhostOcclusion;
import :GhostHiZ;

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::Type::GhostOcclusionCounts;
    using Engine::Render::DrawCapture::Type::GhostOcclusionGrid;
    using Engine::Render::DrawCapture::Type::GhostOcclusionSlot;

    using Engine::Render::DrawCapture::Type::k_GhostOcclusionMaxAge;
    using Engine::Render::DrawCapture::Type::k_GhostOcclusionMaxMove;
    using Engine::Render::DrawCapture::Type::k_GhostOcclusionMinTurnDot;
    using Engine::Render::DrawCapture::Type::k_GhostOcclusionRingFrames;
    using Engine::Render::DrawCapture::Type::k_GhostOcclusionTile;

    // The compute shader of the tiles: one group per tile, one thread per pixel. A pixel outside the viewport or the depth counts as nothing, and a tile with
    // no pixel gets 0 (the far plane), so it hides nothing.
    constexpr const char* k_TileShaderSource{ R"(
cbuffer Tiles : register(b0)
{
    uint4 g_Rect;
};

Texture2D<float> g_Depth : register(t0);
RWTexture2D<float> g_Tiles : register(u0);
groupshared float s_Farthest[256];

[numthreads(16, 16, 1)]
void CSMain(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    uint2 pixel = g_Rect.xy + group.xy * 16 + local.xy;
    bool isInside = pixel.x < g_Rect.x + g_Rect.z && pixel.y < g_Rect.y + g_Rect.w;
    s_Farthest[index] = isInside ? g_Depth.Load(int3(pixel, 0)) : 1e30f;
    GroupMemoryBarrierWithGroupSync();

    [unroll]
    for (uint step = 128; step > 0; step >>= 1)
    {
        if (index < step) s_Farthest[index] = min(s_Farthest[index], s_Farthest[index + step]);
        GroupMemoryBarrierWithGroupSync();
    }

    if (index == 0) g_Tiles[group.xy] = s_Farthest[0] >= 1e29f ? 0.0f : s_Farthest[0];
}
)" };

    // The constants of the shader: the pixels of the depth read (x, y, width, height).
    constexpr std::size_t k_TileConstantBytes{ 16 };

    // The nearest a sphere may come to the camera, in wu, to be tested at all.
    constexpr float k_NearestTested{ 0.05f };

    // return: The typeless format of a copy of a depth of that format, and the format of a view of its depth, or none for a depth the shader cannot read.
    auto ToCopyFormats(DXGI_FORMAT format) -> std::optional<std::array<DXGI_FORMAT, 2>>
    {
        switch (format)
        {
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
            return std::array<DXGI_FORMAT, 2>{ DXGI_FORMAT_R32G8X24_TYPELESS, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS };
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
            return std::array<DXGI_FORMAT, 2>{ DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT };
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
            return std::array<DXGI_FORMAT, 2>{ DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS };
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_D16_UNORM:
        case DXGI_FORMAT_R16_UNORM:
            return std::array<DXGI_FORMAT, 2>{ DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R16_UNORM };
        default:
            return std::nullopt;
        }
    }

    auto Dot(const Vec3& a, const Vec3& b) -> float
    {
        return (a.X * b.X) + (a.Y * b.Y) + (a.Z * b.Z);
    }

    // The tangents of the two lines from the camera that touch a circle of the radius at (across, depth), as across over depth. The circle is in front of the
    // camera (depth > radius), so both lines are too.
    auto TangentRange(float across, float depth, float radius) -> std::array<float, 2>
    {
        const float length{ std::sqrt((across * across) + (depth * depth)) };
        const float sine{ radius / length };
        const float half{ sine / std::sqrt((std::max)(1.0f - (sine * sine), 1e-6f)) };
        const float center{ across / depth };
        return { (center - half) / (1.0f + (center * half)), (center + half) / (1.0f - (center * half)) };
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto GhostOcclusion::OnFrame(ID3D11Device* device, ID3D11DeviceContext* context) -> void
    {
        if (device != m_Device)
        {
            this->Release();
            m_Device = device;
        }

        if (device == nullptr || context == nullptr) return;

        for (std::size_t taken{ 0 }; taken < k_GhostOcclusionRingFrames; ++taken)
        {
            if (!this->TakeReadback(context)) break;
        }
    }

    auto GhostOcclusion::Capture(ID3D11Device* device, ID3D11DeviceContext* context, std::uint32_t frame, const GameCamera& camera) -> void
    {
        if (device == nullptr || context == nullptr || device != m_Device || m_IsUnavailable) return;

        ComPtr<ID3D11DepthStencilView> bound{};
        context->OMGetRenderTargets(0, nullptr, bound.GetAddressOf());
        UINT viewports{ 1 };
        D3D11_VIEWPORT viewport{};
        context->RSGetViewports(&viewports, &viewport);
        if (bound == nullptr || viewports == 0 || viewport.Width < 1.0f || viewport.Height < 1.0f)
        {
            ++m_Counts.NoDepth;
            return;
        }

        GhostOcclusionSlot& slot{ m_Slots[m_Next] };
        if (slot.IsPending)
        {
            ++m_Counts.Busy;
            return;
        }

        ComPtr<ID3D11Resource> resource{};
        bound->GetResource(resource.GetAddressOf());
        ComPtr<ID3D11Texture2D> depth{};
        if (resource == nullptr || FAILED(resource.As(&depth)) || depth == nullptr)
        {
            ++m_Counts.NoDepth;
            return;
        }

        D3D11_TEXTURE2D_DESC desc{};
        depth->GetDesc(&desc);
        if (desc.SampleDesc.Count != 1 || desc.ArraySize != 1 || !ToCopyFormats(desc.Format))
        {
            m_IsUnavailable = true;
            m_Reason = std::format("the depth of the game cannot be read (format {}, {} samples, {} slices)", static_cast<std::uint32_t>(desc.Format),
                desc.SampleDesc.Count, desc.ArraySize);
            return;
        }

        // The tiles cover the viewport from its corner, and the shader reads only the pixels of it that the depth has.
        const auto left{ static_cast<std::uint32_t>((std::max)(viewport.TopLeftX, 0.0f)) };
        const auto top{ static_cast<std::uint32_t>((std::max)(viewport.TopLeftY, 0.0f)) };
        const auto tilesWidth{ static_cast<std::uint32_t>(std::ceil(viewport.Width / static_cast<float>(k_GhostOcclusionTile))) };
        const auto tilesHeight{ static_cast<std::uint32_t>(std::ceil(viewport.Height / static_cast<float>(k_GhostOcclusionTile))) };
        const std::uint32_t readWidth{ left < desc.Width ? (std::min)(desc.Width - left, static_cast<std::uint32_t>(viewport.Width)) : 0u };
        const std::uint32_t readHeight{ top < desc.Height ? (std::min)(desc.Height - top, static_cast<std::uint32_t>(viewport.Height)) : 0u };
        if (readWidth == 0 || readHeight == 0 || !this->CreateShader(device) || !this->EnsureTextures(device, desc, tilesWidth, tilesHeight))
        {
            ++m_Counts.Failures;
            return;
        }

        context->CopyResource(m_DepthCopy.Get(), depth.Get());
        const std::array<std::uint32_t, 4> rect{ left, top, readWidth, readHeight };
        context->UpdateSubresource(m_Constants.Get(), 0, nullptr, rect.data(), 0, 0);

        // The compute state of the game goes back after the dispatch.
        ComPtr<ID3D11ComputeShader> savedShader{};
        context->CSGetShader(savedShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> savedConstants{};
        context->CSGetConstantBuffers(0, 1, savedConstants.GetAddressOf());
        ComPtr<ID3D11ShaderResourceView> savedView{};
        context->CSGetShaderResources(0, 1, savedView.GetAddressOf());
        ComPtr<ID3D11UnorderedAccessView> savedUnordered{};
        context->CSGetUnorderedAccessViews(0, 1, savedUnordered.GetAddressOf());

        ID3D11Buffer* constants{ m_Constants.Get() };
        ID3D11ShaderResourceView* view{ m_DepthView.Get() };
        ID3D11UnorderedAccessView* unordered{ m_TilesView.Get() };
        context->CSSetShader(m_Shader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &constants);
        context->CSSetShaderResources(0, 1, &view);
        context->CSSetUnorderedAccessViews(0, 1, &unordered, nullptr);
        context->Dispatch(tilesWidth, tilesHeight, 1);

        // The tiles are not bound for writing when they are copied.
        ID3D11UnorderedAccessView* noUnordered{ nullptr };
        context->CSSetUnorderedAccessViews(0, 1, &noUnordered, nullptr);
        const UINT keepCount{ 0xFFFFFFFFu };
        ID3D11UnorderedAccessView* restoredUnordered{ savedUnordered.Get() };
        context->CSSetUnorderedAccessViews(0, 1, &restoredUnordered, &keepCount);
        ID3D11ShaderResourceView* restoredView{ savedView.Get() };
        context->CSSetShaderResources(0, 1, &restoredView);
        ID3D11Buffer* restoredConstants{ savedConstants.Get() };
        context->CSSetConstantBuffers(0, 1, &restoredConstants);
        context->CSSetShader(savedShader.Get(), nullptr, 0);

        // The pyramid is made from the tiles of this frame with the camera of this frame, on the GPU only (no readback).
        if (m_IsBuildingPyramid)
        {
            const std::array<float, 4> area{ viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height };
            if (!m_HiZ.Build(device, context, m_Tiles.Get(), m_TilesWidth, m_TilesHeight, frame, area, camera)) ++m_Counts.Failures;
        }

        context->CopyResource(slot.Staging.Get(), m_Tiles.Get());
        slot.IsPending = true;
        slot.Frame = frame;
        slot.Viewport = { viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height };
        m_SlotCameras[m_Next] = camera;
        m_Next = (m_Next + 1) % k_GhostOcclusionRingFrames;
        ++m_Counts.Captures;
    }

    auto GhostOcclusion::UseGrid(std::uint32_t frame, const std::optional<GameCamera>& camera) -> const GhostOcclusionGrid*
    {
        if (!m_IsGridReady || !camera) return nullptr;

        if (frame - m_Grid.Frame > k_GhostOcclusionMaxAge)
        {
            ++m_Counts.StaleFrames;
            return nullptr;
        }

        const Vec3 moved{ .X = camera->Position.X - m_GridCamera.Position.X, .Y = camera->Position.Y - m_GridCamera.Position.Y,
            .Z = camera->Position.Z - m_GridCamera.Position.Z };
        const bool isZoomed{ std::abs(camera->M11 - m_GridCamera.M11) > 0.01f * std::abs(m_GridCamera.M11) };
        if (Dot(moved, moved) > k_GhostOcclusionMaxMove * k_GhostOcclusionMaxMove || Dot(camera->Forward, m_GridCamera.Forward) < k_GhostOcclusionMinTurnDot || isZoomed)
        {
            ++m_Counts.MovedFrames;
            return nullptr;
        }

        ++m_Counts.TestedFrames;
        return &m_Grid;
    }

    auto GhostOcclusion::SetBuildingPyramid(bool isBuilding) -> void
    {
        m_IsBuildingPyramid = isBuilding;
    }

    auto GhostOcclusion::GetPyramid() const -> const GhostHiZ&
    {
        return m_HiZ;
    }

    auto GhostOcclusion::GetGridCamera() const -> const GameCamera&
    {
        return m_GridCamera;
    }

    auto GhostOcclusion::CountTest(bool isOccluded) -> void
    {
        ++m_Counts.TestedObjects;
        if (isOccluded) ++m_Counts.OccludedObjects;
    }

    auto GhostOcclusion::TakeCounts() -> GhostOcclusionCounts
    {
        return std::exchange(m_Counts, GhostOcclusionCounts{});
    }

    auto GhostOcclusion::Describe() const -> std::string
    {
        if (m_IsUnavailable) return m_Reason;
        if (m_DepthCopy == nullptr) return "no depth taken yet";

        std::string pyramid{};
        if (m_IsBuildingPyramid) pyramid = m_HiZ.IsReady() ? std::format(", pyramid on the GPU of {} levels", m_HiZ.GetInfo().Levels) : std::format(", no pyramid on the GPU ({})", m_HiZ.GetReason());
        return std::format("depth of the game {} by {} (format {}), viewport {:.0f} by {:.0f} at {:.0f} {:.0f}, {} by {} tiles of {} pixels in {} levels{}",
            m_DepthDesc.Width, m_DepthDesc.Height, static_cast<std::uint32_t>(m_DepthDesc.Format), m_Grid.ViewportWidth, m_Grid.ViewportHeight, m_Grid.ViewportX,
            m_Grid.ViewportY, m_TilesWidth, m_TilesHeight, k_GhostOcclusionTile, m_Grid.Levels.size(), pyramid);
    }

    auto GhostOcclusion::Release() -> void
    {
        for (GhostOcclusionSlot& slot : m_Slots) slot = GhostOcclusionSlot{};
        m_Device = nullptr;
        m_IsUnavailable = false;
        m_Reason.clear();
        m_HiZ.Release();
        m_Shader.Reset();
        m_Constants.Reset();
        m_DepthCopy.Reset();
        m_DepthView.Reset();
        m_Tiles.Reset();
        m_TilesView.Reset();
        m_DepthDesc = D3D11_TEXTURE2D_DESC{};
        m_TilesWidth = 0;
        m_TilesHeight = 0;
        m_Next = 0;
        m_IsGridReady = false;
        m_Grid = GhostOcclusionGrid{};
    }

    auto GhostOcclusion::BuildLevels(GhostOcclusionGrid& grid) -> void
    {
        if (grid.Levels.empty() || grid.Widths.empty() || grid.Heights.empty()) return;

        std::size_t level{ 0 };
        while (grid.Widths[level] > 1 || grid.Heights[level] > 1)
        {
            const std::uint32_t width{ grid.Widths[level] };
            const std::uint32_t height{ grid.Heights[level] };
            const std::uint32_t nextWidth{ (width + 1) / 2 };
            const std::uint32_t nextHeight{ (height + 1) / 2 };
            if (grid.Levels.size() <= level + 1) grid.Levels.emplace_back();
            if (grid.Widths.size() <= level + 1) grid.Widths.push_back(0);
            if (grid.Heights.size() <= level + 1) grid.Heights.push_back(0);
            grid.Widths[level + 1] = nextWidth;
            grid.Heights[level + 1] = nextHeight;

            const std::vector<float>& from{ grid.Levels[level] };
            std::vector<float>& to{ grid.Levels[level + 1] };
            to.resize(static_cast<std::size_t>(nextWidth) * nextHeight);
            for (std::uint32_t y{ 0 }; y < nextHeight; ++y)
            {
                for (std::uint32_t x{ 0 }; x < nextWidth; ++x)
                {
                    const std::uint32_t right{ (std::min)(x * 2 + 1, width - 1) };
                    const std::uint32_t below{ (std::min)(y * 2 + 1, height - 1) };
                    const float top{ (std::min)(from[static_cast<std::size_t>(y * 2) * width + x * 2], from[static_cast<std::size_t>(y * 2) * width + right]) };
                    const float bottom{ (std::min)(from[static_cast<std::size_t>(below) * width + x * 2], from[static_cast<std::size_t>(below) * width + right]) };
                    to[static_cast<std::size_t>(y) * nextWidth + x] = (std::min)(top, bottom);
                }
            }
            ++level;
        }

        grid.Levels.resize(level + 1);
        grid.Widths.resize(level + 1);
        grid.Heights.resize(level + 1);
    }

    auto GhostOcclusion::IsOccluded(const GhostOcclusionGrid& grid, const GameCamera& camera, const Vec3& center, float radius) -> bool
    {
        if (radius <= 0.0f || grid.Levels.empty() || grid.Widths.empty() || grid.Widths.front() == 0 || grid.Heights.front() == 0) return false;
        if (camera.M00 <= 0.0f || camera.M11 <= 0.0f || camera.M32 <= 0.0f || grid.ViewportWidth <= 0.0f || grid.ViewportHeight <= 0.0f) return false;

        const Vec3 toCenter{ .X = center.X - camera.Position.X, .Y = center.Y - camera.Position.Y, .Z = center.Z - camera.Position.Z };
        const float depth{ Dot(toCenter, camera.Forward) };
        const float nearest{ depth - radius };
        if (nearest <= k_NearestTested) return false;

        const std::array<float, 2> across{ TangentRange(Dot(toCenter, camera.Right), depth, radius) };
        const std::array<float, 2> upward{ TangentRange(Dot(toCenter, camera.Up), depth, radius) };

        // The tiles under the rectangle, grown by one: x grows to the right with the projection, y grows down while the projection grows up.
        const float tileWidth{ static_cast<float>(k_GhostOcclusionTile) / grid.ViewportWidth };
        const float tileHeight{ static_cast<float>(k_GhostOcclusionTile) / grid.ViewportHeight };
        const auto toTileX = [&](float tangent) { return std::floor((((camera.M00 * tangent) - camera.M20) * 0.5f + 0.5f) / tileWidth); };
        const auto toTileY = [&](float tangent) { return std::floor((0.5f - (((camera.M11 * tangent) - camera.M21) * 0.5f)) / tileHeight); };
        const float firstX{ toTileX(across[0]) - 1.0f };
        const float lastX{ toTileX(across[1]) + 1.0f };
        const float firstY{ toTileY(upward[1]) - 1.0f };
        const float lastY{ toTileY(upward[0]) + 1.0f };

        const auto width{ static_cast<float>(grid.Widths.front()) };
        const auto height{ static_cast<float>(grid.Heights.front()) };
        if (lastX < 0.0f || lastY < 0.0f || firstX >= width || firstY >= height) return false;

        const auto x0{ static_cast<std::uint32_t>((std::max)(firstX, 0.0f)) };
        const auto y0{ static_cast<std::uint32_t>((std::max)(firstY, 0.0f)) };
        const auto x1{ static_cast<std::uint32_t>((std::min)(lastX, width - 1.0f)) };
        const auto y1{ static_cast<std::uint32_t>((std::min)(lastY, height - 1.0f)) };

        // The level where the rectangle covers at most 2 by 2 values: the smallest of them is at most the smallest of its tiles.
        const std::size_t level{ GhostOcclusion::ChooseLevel(x0, y0, x1, y1, grid.Levels.size()) };

        const std::uint32_t levelWidth{ grid.Widths[level] };
        const std::vector<float>& values{ grid.Levels[level] };
        float farthest{ (std::numeric_limits<float>::max)() };
        for (std::uint32_t y{ y0 >> level }; y <= (y1 >> level); ++y)
        {
            for (std::uint32_t x{ x0 >> level }; x <= (x1 >> level); ++x) farthest = (std::min)(farthest, values[static_cast<std::size_t>(y) * levelWidth + x]);
        }

        return GhostOcclusion::ToGameDepth(camera, nearest) < farthest;
    }

    auto GhostOcclusion::ChooseLevel(std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1, std::size_t levelCount) -> std::size_t
    {
        std::size_t level{ 0 };
        while (level + 1 < levelCount && (((x1 >> level) - (x0 >> level)) > 1 || ((y1 >> level) - (y0 >> level)) > 1)) ++level;
        return level;
    }

    auto GhostOcclusion::ToGameDepth(const GameCamera& camera, float distance) -> float
    {
        return ((camera.M22 * -distance) + camera.M32) / distance;
    }

    auto GhostOcclusion::CreateShader(ID3D11Device* device) -> bool
    {
        if (m_Shader != nullptr && m_Constants != nullptr) return true;

        ComPtr<ID3DBlob> code{};
        ComPtr<ID3DBlob> errors{};
        const HRESULT compiled{ D3DCompile(k_TileShaderSource, std::strlen(k_TileShaderSource), nullptr, nullptr, nullptr, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, code.GetAddressOf(), errors.GetAddressOf()) };
        if (FAILED(compiled) || code == nullptr)
        {
            m_IsUnavailable = true;
            m_Reason = std::format("the compute shader of the tiles did not compile: {}",
                errors != nullptr ? std::string{ static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize() } : std::string{ "no message" });
            return false;
        }

        D3D11_BUFFER_DESC constants{};
        constants.ByteWidth = static_cast<UINT>(k_TileConstantBytes);
        constants.Usage = D3D11_USAGE_DEFAULT;
        constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_Shader.GetAddressOf()))
            || FAILED(device->CreateBuffer(&constants, nullptr, m_Constants.GetAddressOf())))
        {
            m_IsUnavailable = true;
            m_Reason = "the device refused the compute shader of the tiles or its constants";
            return false;
        }

        return true;
    }

    auto GhostOcclusion::EnsureTextures(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& depth, std::uint32_t tilesWidth, std::uint32_t tilesHeight) -> bool
    {
        const bool isSameDepth{ m_DepthCopy != nullptr && m_DepthDesc.Width == depth.Width && m_DepthDesc.Height == depth.Height && m_DepthDesc.Format == depth.Format
            && m_DepthDesc.MipLevels == depth.MipLevels };
        if (!isSameDepth)
        {
            m_DepthCopy.Reset();
            m_DepthView.Reset();
            const std::optional<std::array<DXGI_FORMAT, 2>> formats{ ToCopyFormats(depth.Format) };
            if (!formats) return false;

            D3D11_TEXTURE2D_DESC copy{ depth };
            copy.Format = (*formats)[0];
            copy.Usage = D3D11_USAGE_DEFAULT;
            copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            copy.CPUAccessFlags = 0;
            copy.MiscFlags = 0;
            D3D11_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = (*formats)[1];
            view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            view.Texture2D.MostDetailedMip = 0;
            view.Texture2D.MipLevels = 1;
            if (FAILED(device->CreateTexture2D(&copy, nullptr, m_DepthCopy.GetAddressOf()))
                || FAILED(device->CreateShaderResourceView(m_DepthCopy.Get(), &view, m_DepthView.GetAddressOf())))
            {
                m_DepthCopy.Reset();
                m_DepthView.Reset();
                return false;
            }
            m_DepthDesc = depth;
        }

        if (m_Tiles != nullptr && m_TilesWidth == tilesWidth && m_TilesHeight == tilesHeight) return true;

        // New tiles: the readbacks of the old size are dropped.
        m_Tiles.Reset();
        m_TilesView.Reset();
        for (GhostOcclusionSlot& slot : m_Slots) slot = GhostOcclusionSlot{};
        m_TilesWidth = 0;
        m_TilesHeight = 0;

        D3D11_TEXTURE2D_DESC tiles{};
        tiles.Width = tilesWidth;
        tiles.Height = tilesHeight;
        tiles.MipLevels = 1;
        tiles.ArraySize = 1;
        tiles.Format = DXGI_FORMAT_R32_FLOAT;
        tiles.SampleDesc.Count = 1;
        tiles.Usage = D3D11_USAGE_DEFAULT;
        tiles.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        if (FAILED(device->CreateTexture2D(&tiles, nullptr, m_Tiles.GetAddressOf())) || FAILED(device->CreateUnorderedAccessView(m_Tiles.Get(), nullptr, m_TilesView.GetAddressOf())))
        {
            m_Tiles.Reset();
            m_TilesView.Reset();
            return false;
        }

        D3D11_TEXTURE2D_DESC staging{ tiles };
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        for (GhostOcclusionSlot& slot : m_Slots)
        {
            if (FAILED(device->CreateTexture2D(&staging, nullptr, slot.Staging.GetAddressOf())))
            {
                m_Tiles.Reset();
                m_TilesView.Reset();
                for (GhostOcclusionSlot& made : m_Slots) made = GhostOcclusionSlot{};
                return false;
            }
        }

        m_TilesWidth = tilesWidth;
        m_TilesHeight = tilesHeight;
        return true;
    }

    auto GhostOcclusion::TakeReadback(ID3D11DeviceContext* context) -> bool
    {
        std::optional<std::size_t> oldest{};
        for (std::size_t index{ 0 }; index < m_Slots.size(); ++index)
        {
            if (!m_Slots[index].IsPending) continue;
            if (!oldest || m_Slots[index].Frame - m_Slots[*oldest].Frame > 0x80000000u) oldest = index;
        }
        if (!oldest) return false;

        GhostOcclusionSlot& slot{ m_Slots[*oldest] };
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT result{ context->Map(slot.Staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped) };
        if (result == DXGI_ERROR_WAS_STILL_DRAWING) return false;
        if (FAILED(result) || mapped.pData == nullptr)
        {
            slot.IsPending = false;
            ++m_Counts.Failures;
            return true;
        }

        D3D11_TEXTURE2D_DESC desc{};
        slot.Staging->GetDesc(&desc);
        m_Grid.Frame = slot.Frame;
        m_Grid.ViewportX = slot.Viewport[0];
        m_Grid.ViewportY = slot.Viewport[1];
        m_Grid.ViewportWidth = slot.Viewport[2];
        m_Grid.ViewportHeight = slot.Viewport[3];
        m_Grid.Widths.assign(1, desc.Width);
        m_Grid.Heights.assign(1, desc.Height);
        m_Grid.Levels.resize(1);
        std::vector<float>& tiles{ m_Grid.Levels.front() };
        tiles.resize(static_cast<std::size_t>(desc.Width) * desc.Height);
        for (UINT row{ 0 }; row < desc.Height; ++row)
        {
            std::memcpy(tiles.data() + static_cast<std::size_t>(row) * desc.Width, static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(row) * mapped.RowPitch,
                desc.Width * sizeof(float));
        }
        context->Unmap(slot.Staging.Get(), 0);

        GhostOcclusion::BuildLevels(m_Grid);
        m_GridCamera = m_SlotCameras[*oldest];
        m_IsGridReady = true;
        slot.IsPending = false;
        ++m_Counts.Readbacks;
        return true;
    }
}