module;

#include <d3d11.h>
#include <d3dcompiler.h>
#include <emmintrin.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System;
import :GhostPaletteSkin;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::DrawCapture::Type::GhostSkinConstants;
    using Engine::Render::DrawCapture::Type::GhostSkinJob;
    using Engine::Render::DrawCapture::Type::GhostSkinLayout;

    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteMatrixBytes;
    using Engine::Render::DrawCapture::Type::k_SkinAxisUnit;
    using Engine::Render::DrawCapture::Type::k_SkinGroupThreads;
    using Engine::Render::DrawCapture::Type::k_SkinJobBytes;
    using Engine::Render::DrawCapture::Type::k_SkinNodeBytes;
    using Engine::Render::DrawCapture::Type::k_SkinPackedNodeBytes;

    static_assert(sizeof(GhostSkinJob) == k_SkinJobBytes, "the job of the build of the palettes is read by the shader as 48 bytes");
    static_assert(sizeof(GhostSkinConstants) == 32, "the constants of the build of the palettes are two float4");
    static_assert(k_SkinGroupThreads == 128, "the shader of the palettes has groups of 128 threads");

    // The most groups along one dimension of a dispatch.
    constexpr std::uint32_t k_MaxSkinGroupsX{ 65535 };

    // The offsets in an inverse of a layout (k_SkinNodeBytes): the scale, the rotation (forward, left, up, three floats each) and the translation.
    constexpr std::uint32_t k_NodeScale{ 0 };
    constexpr std::uint32_t k_NodeRotation{ 4 };
    constexpr std::uint32_t k_NodeTranslation{ 40 };

    // The offsets in a packed node (k_SkinPackedNodeBytes): the scale, the translation and the forward and left axes (two words each, the third number alone in the second).
    constexpr std::uint32_t k_PackedTranslation{ 4 };
    constexpr std::uint32_t k_PackedAxes{ 16 };
    constexpr std::uint32_t k_PackedAxisBytes{ 8 };

    // The shader of the build of the palettes (GhostPaletteSkin). The source (t0) holds the jobs (GhostSkinJob, 48 bytes each, from g_JobsOffset), the job of the first
    // thread of each group (from g_GroupsOffset) and what the jobs point at, the palettes (u0) are written at the destination of each job. The nodes of the members are
    // packed (PackNode, 32 bytes): the scale, the position, then the forward and left axes as signed 16 bit numbers, the up axis made again as forward x left.
    // Axis, Up, Rotated and Word are ReadWord: precise keeps every product and sum as the CPU does them (0x38000100 is the float of 1 / 32767).
    constexpr const char* k_ShaderSource{ R"(
cbuffer Skin : register(b0)
{
    uint g_Jobs;
    uint g_Threads;
    uint g_GroupsX;
    uint g_JobsOffset;
    uint g_GroupsOffset;
    uint3 g_Padding;
};

ByteAddressBuffer g_Source : register(t0);
RWByteAddressBuffer g_Palettes : register(u0);

float Value(uint at)
{
    return asfloat(g_Source.Load(at));
}

// The component of the forward (axis 0) or left (axis 1) axis of a packed node.
float Axis(uint node, uint axis, uint component)
{
    uint word = g_Source.Load(node + 16 + axis * 8 + (component >> 1) * 4);
    int number = (component & 1) != 0 ? ((int)word >> 16) : ((int)(word << 16) >> 16);
    precise float value = (float)number * asfloat(0x38000100u);
    return value;
}

// The component row of the up axis: forward x left.
float Up(uint node, uint row)
{
    uint next = (row + 1) % 3;
    uint after = (row + 2) % 3;
    precise float first = Axis(node, 0, next) * Axis(node, 1, after);
    precise float second = Axis(node, 0, after) * Axis(node, 1, next);
    precise float up = first - second;
    return up;
}

// The component row of v.x * forward + v.y * left + v.z * up, v the three floats at from.
float Rotated(uint node, uint from, uint row)
{
    precise float x = Value(from) * Axis(node, 0, row);
    precise float y = Value(from + 4) * Axis(node, 1, row);
    precise float z = Value(from + 8) * Up(node, row);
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
    uint node = b.x + nodeIndex * 32;
    uint inverse = c.y + nodeIndex * 52;
    if (column < 3)
    {
        precise float scale = Value(node) * Value(inverse);
        precise float value = Rotated(node, inverse + 4 + column * 12, row) * scale;
        return asuint(value);
    }

    precise float moved = Value(node) * Rotated(node, inverse + 40, row);
    precise float position = moved + Value(node + 4 + row * 4);
    return asuint(position);
}

[numthreads(128, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    uint groupIndex = group.y * g_GroupsX + group.x;
    uint id = groupIndex * 128 + index;
    if (id >= g_Threads) return;

    // The jobs of a group are between the one of its first thread and the one of the first thread of the next group.
    uint groups = (g_Threads + 127) / 128;
    uint low = g_Source.Load(g_GroupsOffset + groupIndex * 4);
    uint high = groupIndex + 1 < groups ? g_Source.Load(g_GroupsOffset + groupIndex * 4 + 4) : g_Jobs - 1;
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

    // The shader's Axis: the component of the forward (axis 0) or left (axis 1) axis of a packed node.
    auto Axis(std::span<const std::uint8_t> source, std::uint32_t node, std::uint32_t axis, std::uint32_t component) -> float
    {
        const std::uint32_t word{ LoadWord(source, node + k_PackedAxes + (axis * k_PackedAxisBytes) + ((component / 2) * 4)) };
        const auto number{ static_cast<std::int16_t>(component % 2 != 0 ? word >> 16 : word & 0xFFFFu) };
        return static_cast<float>(number) * (1.0f / k_SkinAxisUnit);
    }

    // The shader's Up: the component row of forward x left.
    auto Up(std::span<const std::uint8_t> source, std::uint32_t node, std::uint32_t row) -> float
    {
        const std::uint32_t next{ (row + 1) % 3 };
        const std::uint32_t after{ (row + 2) % 3 };
        const float first{ Axis(source, node, 0, next) * Axis(source, node, 1, after) };
        const float second{ Axis(source, node, 0, after) * Axis(source, node, 1, next) };
        return first - second;
    }

    // The shader's Rotated: each product and the sums in the order of ComposeSkin.
    auto Rotated(std::span<const std::uint8_t> source, std::uint32_t node, std::uint32_t from, std::uint32_t row) -> float
    {
        const float x{ LoadFloat(source, from) * Axis(source, node, 0, row) };
        const float y{ LoadFloat(source, from + 4) * Axis(source, node, 1, row) };
        const float z{ LoadFloat(source, from + 8) * Up(source, node, row) };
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
        const std::uint32_t node{ job.Nodes + (nodeIndex * k_SkinPackedNodeBytes) };
        const std::uint32_t inverse{ job.LayoutInverses + (nodeIndex * k_SkinNodeBytes) };
        if (column < 3)
        {
            const float scale{ LoadFloat(source, node) * LoadFloat(source, inverse + k_NodeScale) };
            const float value{ Rotated(source, node, inverse + k_NodeRotation + (column * 12), row) * scale };
            return std::bit_cast<std::uint32_t>(value);
        }

        const float moved{ LoadFloat(source, node) * Rotated(source, node, inverse + k_NodeTranslation, row) };
        const float position{ moved + LoadFloat(source, node + k_PackedTranslation + (row * 4)) };
        return std::bit_cast<std::uint32_t>(position);
    }

    auto GhostPaletteSkin::PackNode(const BoneMatrix& node, std::uint8_t* out) -> void
    {
        // The forward and left axes without the fourth float each load brings in, and up with it.
        const __m128 xyz{ _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)) };
        __m128 forward{ _mm_and_ps(_mm_loadu_ps(node.Rotation.data()), xyz) };
        __m128 left{ _mm_and_ps(_mm_loadu_ps(node.Rotation.data() + 3), xyz) };
        const __m128 up{ _mm_and_ps(_mm_loadu_ps(node.Rotation.data() + 6), xyz) };

        // forward x left in the order z, x, y against up in the same order: a mirrored rotation (up against forward x left) is the turned one with the scale negated.
        const __m128 crossed{ _mm_sub_ps(_mm_mul_ps(forward, _mm_shuffle_ps(left, left, _MM_SHUFFLE(3, 0, 2, 1))),
            _mm_mul_ps(_mm_shuffle_ps(forward, forward, _MM_SHUFFLE(3, 0, 2, 1)), left)) };
        const __m128 products{ _mm_mul_ps(crossed, _mm_shuffle_ps(up, up, _MM_SHUFFLE(3, 1, 0, 2))) };
        const __m128 pairs{ _mm_add_ps(products, _mm_movehl_ps(products, products)) };
        const float facing{ _mm_cvtss_f32(_mm_add_ss(pairs, _mm_shuffle_ps(pairs, pairs, _MM_SHUFFLE(1, 1, 1, 1)))) };
        float scale{ node.Scale };
        if (facing < 0.0f)
        {
            const __m128 negative{ _mm_set1_ps(-0.0f) };
            forward = _mm_xor_ps(forward, negative);
            left = _mm_xor_ps(left, negative);
            scale = -scale;
        }

        const __m128 unit{ _mm_set1_ps(k_SkinAxisUnit) };
        const __m128i axes{ _mm_packs_epi32(_mm_cvtps_epi32(_mm_mul_ps(forward, unit)), _mm_cvtps_epi32(_mm_mul_ps(left, unit))) };
        _mm_storeu_ps(reinterpret_cast<float*>(out), _mm_set_ps(node.Translation[2], node.Translation[1], node.Translation[0], scale));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out + k_PackedAxes), axes);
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
        std::uint32_t threads, std::uint32_t jobsOffset, std::uint32_t groupsOffset) -> bool
    {
        if (device == nullptr || context == nullptr || source == nullptr || palettes == nullptr || jobs == 0 || threads == 0)
        {
            m_Reason = std::format("nothing to run with (device {}, context {}, source {}, palettes {}, {} jobs, {} threads)", device != nullptr, context != nullptr,
                source != nullptr, palettes != nullptr, jobs, threads);
            return false;
        }
        if (!this->CreateResources(device)) return false;

        const std::uint32_t groups{ (threads + k_SkinGroupThreads - 1) / k_SkinGroupThreads };
        const std::uint32_t groupsX{ (std::min)(groups, k_MaxSkinGroupsX) };
        const GhostSkinConstants constants{ .Jobs = jobs, .Threads = threads, .GroupsX = groupsX, .JobsOffset = jobsOffset, .GroupsOffset = groupsOffset };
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