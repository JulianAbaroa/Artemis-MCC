module;

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System;
import :GhostPaletteSkin;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::DrawCapture::Type::GhostSkinConstants;
    using Engine::Render::DrawCapture::Type::GhostSkinJob;
    using Engine::Render::DrawCapture::Type::GhostSkinLayout;

    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteMatrixBytes;
    using Engine::Render::DrawCapture::Type::k_SkinJobBytes;
    using Engine::Render::DrawCapture::Type::k_SkinNodeBytes;

    static_assert(sizeof(GhostSkinJob) == k_SkinJobBytes, "the job of the build of the palettes is read by the shader as 48 bytes");
    static_assert(sizeof(GhostSkinConstants) == 16, "the constants of the build of the palettes are one float4");

    // The threads of a group and the most groups along one dimension of a dispatch.
    constexpr std::uint32_t k_SkinThreads{ 128 };
    constexpr std::uint32_t k_MaxSkinGroupsX{ 65535 };

    // The offsets in a node matrix (k_SkinNodeBytes): the scale, the rotation (forward, left, up, three floats each) and the translation.
    constexpr std::uint32_t k_NodeScale{ 0 };
    constexpr std::uint32_t k_NodeRotation{ 4 };
    constexpr std::uint32_t k_NodeTranslation{ 40 };

    // The shader of the build of the palettes (GhostPaletteSkin). The source (t0) holds the jobs (GhostSkinJob, 48 bytes each, from g_JobsOffset) and what they point at,
    // the palettes (u0) are written at the destination of each job. Rotated and Word are ReadWord: precise keeps every product and sum as the CPU does them.
    constexpr const char* k_ShaderSource{ R"(
cbuffer Skin : register(b0)
{
    uint g_Jobs;
    uint g_Threads;
    uint g_GroupsX;
    uint g_JobsOffset;
};

ByteAddressBuffer g_Source : register(t0);
RWByteAddressBuffer g_Palettes : register(u0);

float Value(uint at)
{
    return asfloat(g_Source.Load(at));
}

// The component row of v.x * forward + v.y * left + v.z * up, v the three floats at from and the axes those of the rotation of the node (vector is a word of HLSL).
float Rotated(uint node, uint from, uint row)
{
    precise float x = Value(from) * Value(node + 4 + row * 4);
    precise float y = Value(from + 4) * Value(node + 16 + row * 4);
    precise float z = Value(from + 8) * Value(node + 28 + row * 4);
    precise float sum = (x + y) + z;
    return sum;
}

// The job is a (ThreadStart, Destination, Bytes, Lead), b (Nodes, HeaderStart, Matrices, LayoutHeader) and c (LayoutNodes, LayoutInverses, NodeCount, Padding).
uint Word(uint4 a, uint4 b, uint4 c, uint at)
{
    if (at >= a.z) return 0;
    if (at < b.y) return g_Source.Load(a.w + at);

    uint inside = at - b.y;
    if (inside < 72) return g_Source.Load(b.w + inside);

    uint matrixBytes = inside - 72;
    uint matrixIndex = matrixBytes / 48;
    if (matrixIndex >= b.z) return g_Source.Load(a.w + at);

    uint element = (matrixBytes - matrixIndex * 48) >> 2;
    uint row = element >> 2;
    uint column = element & 3;
    uint nodeIndex = g_Source.Load(c.x + matrixIndex * 4);
    uint node = b.x + nodeIndex * 52;
    uint inverse = c.y + nodeIndex * 52;
    if (column < 3)
    {
        precise float scale = Value(node) * Value(inverse);
        precise float value = Rotated(node, inverse + 4 + column * 12, row) * scale;
        return asuint(value);
    }

    precise float moved = Value(node) * Rotated(node, inverse + 40, row);
    precise float position = moved + Value(node + 40 + row * 4);
    return asuint(position);
}

[numthreads(128, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    uint id = (group.y * g_GroupsX + group.x) * 128 + index;
    if (id >= g_Threads) return;

    uint low = 0;
    uint high = g_Jobs - 1;
    while (low < high)
    {
        uint middle = (low + high + 1) >> 1;
        if (g_Source.Load(g_JobsOffset + middle * 48) <= id) low = middle;
        else high = middle - 1;
    }

    uint at = g_JobsOffset + low * 48;
    uint4 a = g_Source.Load4(at);
    uint4 b = g_Source.Load4(at + 16);
    uint4 c = g_Source.Load4(at + 32);
    uint offset = (id - a.x) * 16;
    uint4 value = uint4(Word(a, b, c, offset), Word(a, b, c, offset + 4), Word(a, b, c, offset + 8), Word(a, b, c, offset + 12));
    g_Palettes.Store4(a.y + offset, value);
}
)" };

    auto LoadWord(std::span<const std::uint8_t> source, std::size_t at) -> std::uint32_t
    {
        std::uint32_t value{ 0 };
        if (at + sizeof(value) <= source.size()) std::memcpy(&value, source.data() + at, sizeof(value));
        return value;
    }

    auto LoadFloat(std::span<const std::uint8_t> source, std::size_t at) -> float
    {
        return std::bit_cast<float>(LoadWord(source, at));
    }

    // The shader's Rotated: each product and the sums in the order of ComposeSkin.
    auto Rotated(std::span<const std::uint8_t> source, std::uint32_t node, std::uint32_t vector, std::uint32_t row) -> float
    {
        const float x{ LoadFloat(source, vector) * LoadFloat(source, node + k_NodeRotation + (row * 4)) };
        const float y{ LoadFloat(source, vector + 4) * LoadFloat(source, node + k_NodeRotation + 12 + (row * 4)) };
        const float z{ LoadFloat(source, vector + 8) * LoadFloat(source, node + k_NodeRotation + 24 + (row * 4)) };
        const float sum{ x + y };
        return sum + z;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto GhostPaletteSkin::IsLayoutSkinnable(const GhostSkinLayout& layout) -> bool
    {
        if (!layout.IsValid || layout.Header.size() != k_PaletteMatricesOffset || layout.Inverses.size() != layout.NodeCount || layout.Nodes.size() != layout.Matrices)
        {
            return false;
        }
        return std::ranges::all_of(layout.Nodes, [&layout](std::uint8_t node) { return node < layout.NodeCount; });
    }

    auto GhostPaletteSkin::CanSkin(const GhostSkinLayout& layout, std::size_t nodes, std::size_t leadBytes, std::size_t headerOffset) -> bool
    {
        const std::size_t size{ k_PaletteMatricesOffset + (static_cast<std::size_t>(layout.Matrices) * k_PaletteMatrixBytes) };
        return nodes == layout.NodeCount && headerOffset % sizeof(std::uint32_t) == 0 && headerOffset <= leadBytes && leadBytes - headerOffset >= size;
    }

    auto GhostPaletteSkin::ReadWord(std::span<const std::uint8_t> source, const GhostSkinJob& job, std::uint32_t at) -> std::uint32_t
    {
        if (at >= job.Bytes) return 0;
        if (at < job.HeaderStart) return LoadWord(source, job.Lead + at);

        const std::uint32_t inside{ at - job.HeaderStart };
        if (inside < k_PaletteMatricesOffset) return LoadWord(source, job.LayoutHeader + inside);

        const std::uint32_t matrixBytes{ inside - k_PaletteMatricesOffset };
        const std::uint32_t matrix{ matrixBytes / k_PaletteMatrixBytes };
        if (matrix >= job.Matrices) return LoadWord(source, job.Lead + at);

        const std::uint32_t element{ (matrixBytes - (matrix * k_PaletteMatrixBytes)) / 4 };
        const std::uint32_t row{ element / 4 };
        const std::uint32_t column{ element % 4 };
        const std::uint32_t nodeIndex{ LoadWord(source, job.LayoutNodes + (matrix * 4)) };
        const std::uint32_t node{ job.Nodes + (nodeIndex * k_SkinNodeBytes) };
        const std::uint32_t inverse{ job.LayoutInverses + (nodeIndex * k_SkinNodeBytes) };
        if (column < 3)
        {
            const float scale{ LoadFloat(source, node + k_NodeScale) * LoadFloat(source, inverse + k_NodeScale) };
            const float value{ Rotated(source, node, inverse + k_NodeRotation + (column * 12), row) * scale };
            return std::bit_cast<std::uint32_t>(value);
        }

        const float moved{ LoadFloat(source, node + k_NodeScale) * Rotated(source, node, inverse + k_NodeTranslation, row) };
        const float position{ moved + LoadFloat(source, node + k_NodeTranslation + (row * 4)) };
        return std::bit_cast<std::uint32_t>(position);
    }

    auto GhostPaletteSkin::BuildReference(std::span<const std::uint8_t> source, std::span<const GhostSkinJob> jobs, std::span<std::uint8_t> out) -> void
    {
        for (const GhostSkinJob& job : jobs)
        {
            const std::uint32_t bytes{ (job.Bytes + 15) / 16 * 16 };
            for (std::uint32_t at{ 0 }; at < bytes && job.Destination + at + sizeof(std::uint32_t) <= out.size(); at += sizeof(std::uint32_t))
            {
                const std::uint32_t word{ GhostPaletteSkin::ReadWord(source, job, at) };
                std::memcpy(out.data() + job.Destination + at, &word, sizeof(word));
            }
        }
    }

    auto GhostPaletteSkin::Run(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11ShaderResourceView* source, ID3D11UnorderedAccessView* palettes, std::uint32_t jobs,
        std::uint32_t threads, std::uint32_t jobsOffset) -> bool
    {
        if (device == nullptr || context == nullptr || source == nullptr || palettes == nullptr || jobs == 0 || threads == 0)
        {
            m_Reason = std::format("nothing to run with (device {}, context {}, source {}, palettes {}, {} jobs, {} threads)", device != nullptr, context != nullptr,
                source != nullptr, palettes != nullptr, jobs, threads);
            return false;
        }
        if (!this->CreateResources(device)) return false;

        const std::uint32_t groups{ (threads + k_SkinThreads - 1) / k_SkinThreads };
        const std::uint32_t groupsX{ (std::min)(groups, k_MaxSkinGroupsX) };
        const GhostSkinConstants constants{ .Jobs = jobs, .Threads = threads, .GroupsX = groupsX, .JobsOffset = jobsOffset };
        context->UpdateSubresource(m_Constants.Get(), 0, nullptr, &constants, 0, 0);

        // The compute state of the engine goes back after the dispatch.
        ComPtr<ID3D11ComputeShader> savedShader{};
        context->CSGetShader(savedShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> savedConstants{};
        context->CSGetConstantBuffers(0, 1, savedConstants.GetAddressOf());
        ComPtr<ID3D11ShaderResourceView> savedView{};
        context->CSGetShaderResources(0, 1, savedView.GetAddressOf());
        ComPtr<ID3D11UnorderedAccessView> savedUnordered{};
        context->CSGetUnorderedAccessViews(0, 1, savedUnordered.GetAddressOf());

        ID3D11Buffer* skinConstants{ m_Constants.Get() };
        context->CSSetShader(m_Shader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &skinConstants);
        context->CSSetShaderResources(0, 1, &source);
        context->CSSetUnorderedAccessViews(0, 1, &palettes, nullptr);
        context->Dispatch(groupsX, (groups + groupsX - 1) / groupsX, 1);

        // The palettes are not left bound for writing: the rows read them next.
        ID3D11UnorderedAccessView* restoredUnordered{ savedUnordered.Get() };
        const UINT keepCount{ 0xFFFFFFFFu };
        context->CSSetUnorderedAccessViews(0, 1, &restoredUnordered, &keepCount);
        ID3D11ShaderResourceView* restoredView{ savedView.Get() };
        context->CSSetShaderResources(0, 1, &restoredView);
        ID3D11Buffer* restoredConstants{ savedConstants.Get() };
        context->CSSetConstantBuffers(0, 1, &restoredConstants);
        context->CSSetShader(savedShader.Get(), nullptr, 0);
        return true;
    }

    auto GhostPaletteSkin::GetReason() const -> const std::string&
    {
        return m_Reason;
    }

    auto GhostPaletteSkin::Release() -> void
    {
        m_Shader.Reset();
        m_Constants.Reset();
    }

    auto GhostPaletteSkin::CreateResources(ID3D11Device* device) -> bool
    {
        if (m_Shader != nullptr && m_Constants != nullptr) return true;

        ComPtr<ID3DBlob> code{};
        ComPtr<ID3DBlob> errors{};
        if (FAILED(D3DCompile(k_ShaderSource, std::strlen(k_ShaderSource), nullptr, nullptr, nullptr, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
            errors.GetAddressOf())) || code == nullptr)
        {
            const std::string text{ errors != nullptr ? std::string{ static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize() } : std::string{} };
            m_Reason = std::format("the shader did not compile: {}", text.substr(0, (std::min)(text.size(), std::size_t{ 300 })));
            this->Release();
            return false;
        }

        D3D11_BUFFER_DESC constants{};
        constants.ByteWidth = sizeof(GhostSkinConstants);
        constants.Usage = D3D11_USAGE_DEFAULT;
        constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_Shader.GetAddressOf()))
            || FAILED(device->CreateBuffer(&constants, nullptr, m_Constants.GetAddressOf())))
        {
            m_Reason = "the shader or its constants could not be made";
            this->Release();
            return false;
        }
        return true;
    }
}