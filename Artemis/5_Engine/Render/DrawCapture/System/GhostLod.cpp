module;

#include <d3d11.h>
#include <wrl/client.h>
#include "meshoptimizer.h"

module Engine.Render.DrawCapture.System:GhostLod;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::DrawCapture::Type::GhostLodCounts;
    using Engine::Render::DrawCapture::Type::GhostLodDraw;
    using Engine::Render::DrawCapture::Type::GhostLodKey;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;
    using Engine::Render::DrawCapture::Type::GhostLodMesh;
    using Engine::Render::DrawCapture::Type::GhostLodPartInfo;
    using Engine::Render::DrawCapture::Type::GhostLodMeshNote;

    using Engine::Render::DrawCapture::Type::k_GhostLodErrors;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
    using Engine::Render::DrawCapture::Type::k_GhostLodMaxMeshes;
    using Engine::Render::DrawCapture::Type::k_GhostLodMaxVertexBytes;
    using Engine::Render::DrawCapture::Type::k_GhostLodReferenceFocalPixels;
    using Engine::Render::DrawCapture::Type::k_GhostLodReferenceSize;

    using std::chrono::duration;
    using std::chrono::steady_clock;
    using std::milli;

    // The open scope of a ghost object on this thread: the meshes it draws with and its level.
    thread_local Engine::Render::DrawCapture::System::GhostLod* t_Active{ nullptr };
    thread_local std::uint8_t t_Level{ 0 };

    // The most notes kept while nobody takes them.
    constexpr std::size_t k_MaxNotes{ 256 };

    constexpr std::uint32_t k_IndexBytes{ sizeof(std::uint16_t) };
    constexpr std::size_t k_PositionBytes{ 3 * sizeof(float) };

    // The largest vertex meshoptimizer takes.
    constexpr UINT k_MaxStride{ 256 };

    // The largest coordinate taken as a position (a bigger or non finite one means the vertex does not start with its position).
    constexpr float k_MaxCoordinate{ 1.0e5f };
}

namespace Engine::Render::DrawCapture::System
{
    auto GhostLod::Begin(std::uint8_t level) -> void
    {
        t_Active = this;
        t_Level = level;
    }

    auto GhostLod::End() -> void
    {
        t_Active = nullptr;
        t_Level = 0;
    }

    auto GhostLod::TryDraw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex, DrawIndexedFunction original) -> bool
    {
        GhostLod* self{ t_Active };
        if (self == nullptr) return false;

        const std::uint8_t level{ (std::min)(t_Level, static_cast<std::uint8_t>(k_GhostLodLevels)) };
        ++self->m_Counts.Asked[level];
        if (context == nullptr || original == nullptr) return false;

        if (level == 0) return false;

        // The scope is closed while the mesh is made and drawn, so the reads and the draw of its own never come back here.
        t_Active = nullptr;
        const bool isDrawn{ self->Draw(context, level, indexCount, startIndex, baseVertex, original) };
        t_Active = self;
        if (isDrawn) ++self->m_Counts.Swapped[level];
        return isDrawn;
    }

    auto GhostLod::Draw(ID3D11DeviceContext* context, std::uint8_t level, UINT indexCount, UINT startIndex, INT baseVertex, DrawIndexedFunction original) -> bool
    {
        const std::optional<GhostLodDraw> draw{ this->ResolveLevel(context, level, indexCount, startIndex, baseVertex) };
        if (!draw) return false;

        // A level simplified to nothing draws nothing.
        if (draw->Count == 0) return true;

        GhostLod::DrawWith(context, *draw, [&](UINT count) { original(context, count, 0, baseVertex); });
        return true;
    }

    auto GhostLod::ResolveLevel(ID3D11DeviceContext* context, std::uint8_t level, UINT indexCount, UINT startIndex, INT baseVertex) -> std::optional<GhostLodDraw>
    {
        if (context == nullptr || level == 0 || level > k_GhostLodLevels) return std::nullopt;

        ComPtr<ID3D11Buffer> indexBuffer{};
        DXGI_FORMAT indexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT indexOffset{ 0 };
        context->IAGetIndexBuffer(indexBuffer.GetAddressOf(), &indexFormat, &indexOffset);
        if (indexBuffer == nullptr || indexFormat != DXGI_FORMAT_R16_UINT) return std::nullopt;

        const GhostLodKey key{ .IndexBuffer = reinterpret_cast<std::uintptr_t>(indexBuffer.Get()), .IndexOffset = indexOffset, .Start = startIndex,
            .Count = indexCount, .BaseVertex = baseVertex };

        auto found{ m_Meshes.find(key) };
        if (found == m_Meshes.end())
        {
            if (m_Meshes.size() >= k_GhostLodMaxMeshes) return std::nullopt;

            GhostLodMeshNote note{};
            GhostLodMesh mesh{ this->Build(context, indexBuffer.Get(), indexOffset, indexCount, startIndex, baseVertex, note) };
            if (mesh.SourceIndices == nullptr) ++m_Failures;
            mesh.Triangles = note.Triangles;
            mesh.Scale = note.Scale;
            if (m_Notes.size() < k_MaxNotes) m_Notes.push_back(std::move(note));
            found = m_Meshes.emplace(key, std::move(mesh)).first;
        }

        const GhostLodMesh& mesh{ found->second };
        const std::size_t index{ static_cast<std::size_t>(level) - 1 };
        if (mesh.SourceIndices == nullptr) return std::nullopt;

        if (mesh.Counts[index] == 0) return GhostLodDraw{};

        D3D11_PRIMITIVE_TOPOLOGY topology{ D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED };
        context->IAGetPrimitiveTopology(&topology);
        if (topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP) return std::nullopt;

        return GhostLodDraw{ .Indices = mesh.Levels[index].Get(), .Count = mesh.Counts[index] };
    }

    auto GhostLod::DrawWith(ID3D11DeviceContext* context, const GhostLodDraw& draw, const std::function<void(UINT)>& drawIt) -> void
    {
        ComPtr<ID3D11Buffer> indexBuffer{};
        DXGI_FORMAT indexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT indexOffset{ 0 };
        context->IAGetIndexBuffer(indexBuffer.GetAddressOf(), &indexFormat, &indexOffset);
        D3D11_PRIMITIVE_TOPOLOGY topology{ D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED };
        context->IAGetPrimitiveTopology(&topology);

        context->IASetIndexBuffer(draw.Indices, DXGI_FORMAT_R16_UINT, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        drawIt(draw.Count);
        context->IASetPrimitiveTopology(topology);
        context->IASetIndexBuffer(indexBuffer.Get(), indexFormat, indexOffset);
    }

    auto GhostLod::FindPart(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) const -> std::optional<GhostLodPartInfo>
    {
        if (context == nullptr) return std::nullopt;

        ComPtr<ID3D11Buffer> indexBuffer{};
        DXGI_FORMAT indexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT indexOffset{ 0 };
        context->IAGetIndexBuffer(indexBuffer.GetAddressOf(), &indexFormat, &indexOffset);
        if (indexBuffer == nullptr) return std::nullopt;

        const GhostLodKey key{ .IndexBuffer = reinterpret_cast<std::uintptr_t>(indexBuffer.Get()), .IndexOffset = indexOffset, .Start = startIndex,
            .Count = indexCount, .BaseVertex = baseVertex };
        const auto found{ m_Meshes.find(key) };
        if (found == m_Meshes.end() || found->second.SourceIndices == nullptr) return std::nullopt;

        return GhostLodPartInfo{ .Triangles = found->second.Triangles, .Scale = found->second.Scale };
    }

    auto GhostLod::CountInstanced(std::uint8_t level) -> void
    {
        ++m_Counts.Instanced[(std::min)(level, static_cast<std::uint8_t>(k_GhostLodLevels))];
    }

    auto GhostLod::Build(ID3D11DeviceContext* context, ID3D11Buffer* indexBuffer, UINT indexOffset, UINT indexCount, UINT startIndex, INT baseVertex,
        GhostLodMeshNote& note) -> GhostLodMesh
    {
        const steady_clock::time_point start{ steady_clock::now() };
        GhostLodMesh mesh{};
        const auto finish{ [&note, &start](std::string_view reason) {
            note.Note = reason;
            note.Milliseconds = duration<float, milli>(steady_clock::now() - start).count();
        } };

        D3D11_PRIMITIVE_TOPOLOGY topology{ D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED };
        context->IAGetPrimitiveTopology(&topology);
        if (topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP)
        {
            finish(std::format("topology {} is not a triangle strip", static_cast<int>(topology)));
            return mesh;
        }

        if (baseVertex < 0 || indexCount < 3)
        {
            finish("negative base vertex or fewer than 3 indices");
            return mesh;
        }

        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device == nullptr)
        {
            finish("no device");
            return mesh;
        }

        if (m_Device != device.Get())
        {
            m_Meshes.clear();
            m_Device = device.Get();
        }

        const std::vector<std::uint8_t> indexBytes{ GhostLod::ReadBack(device.Get(), context, indexBuffer, indexOffset + startIndex * k_IndexBytes,
            indexCount * k_IndexBytes) };
        if (indexBytes.empty())
        {
            finish("the indices could not be read");
            return mesh;
        }

        std::vector<std::uint16_t> strip(indexCount);
        std::memcpy(strip.data(), indexBytes.data(), indexBytes.size());
        const std::vector<std::uint32_t> list{ GhostLod::Unstrip(strip) };
        note.Triangles = static_cast<std::uint32_t>(list.size() / 3);
        if (list.empty())
        {
            finish("no triangle in the strip");
            return mesh;
        }

        ComPtr<ID3D11Buffer> vertexBuffer{};
        UINT stride{ 0 };
        UINT vertexOffset{ 0 };
        context->IAGetVertexBuffers(0, 1, vertexBuffer.GetAddressOf(), &stride, &vertexOffset);
        const std::uint32_t vertexCount{ *std::ranges::max_element(list) + 1 };
        note.Vertices = vertexCount;
        if (vertexBuffer == nullptr || stride < k_PositionBytes || stride % sizeof(float) != 0 || stride > k_MaxStride ||
            static_cast<std::size_t>(vertexCount) * stride > k_GhostLodMaxVertexBytes)
        {
            finish(std::format("vertex buffer missing, stride {} or {} vertices too many", stride, vertexCount));
            return mesh;
        }

        const std::vector<std::uint8_t> vertices{ GhostLod::ReadBack(device.Get(), context, vertexBuffer.Get(),
            vertexOffset + static_cast<std::uint32_t>(baseVertex) * stride, vertexCount * stride) };
        if (vertices.empty())
        {
            finish("the vertices could not be read");
            return mesh;
        }

        for (std::uint32_t vertex{ 0 }; vertex < vertexCount; ++vertex)
        {
            std::array<float, 3> position{};
            std::memcpy(position.data(), vertices.data() + static_cast<std::size_t>(vertex) * stride, k_PositionBytes);
            if (std::ranges::any_of(position, [](float value) { return !std::isfinite(value) || std::fabs(value) > k_MaxCoordinate; }))
            {
                finish(std::format("vertex {} does not start with a position (stride {})", vertex, stride));
                return mesh;
            }
        }

        const std::array<std::vector<std::uint16_t>, k_GhostLodLevels> levels{ GhostLod::SimplifyLevels(list, vertices.data(), vertexCount, stride, note) };
        for (std::size_t level{ 0 }; level < k_GhostLodLevels; ++level)
        {
            if (levels[level].empty()) continue;

            const D3D11_BUFFER_DESC desc{ .ByteWidth = static_cast<UINT>(levels[level].size() * k_IndexBytes), .Usage = D3D11_USAGE_IMMUTABLE,
                .BindFlags = D3D11_BIND_INDEX_BUFFER };
            const D3D11_SUBRESOURCE_DATA data{ .pSysMem = levels[level].data() };
            if (FAILED(device->CreateBuffer(&desc, &data, mesh.Levels[level].GetAddressOf())))
            {
                finish(std::format("the index buffer of level {} could not be made", level + 1));
                return GhostLodMesh{};
            }

            mesh.Counts[level] = static_cast<std::uint32_t>(levels[level].size());
        }

        mesh.SourceIndices = indexBuffer;
        mesh.SourceVertices = vertexBuffer;
        finish("");
        return mesh;
    }

    auto GhostLod::ReadBack(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Buffer* buffer, std::uint32_t offset, std::uint32_t bytes)
        -> std::vector<std::uint8_t>
    {
        D3D11_BUFFER_DESC source{};
        buffer->GetDesc(&source);
        if (bytes == 0 || static_cast<std::uint64_t>(offset) + bytes > source.ByteWidth) return {};

        const D3D11_BUFFER_DESC desc{ .ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ };
        ComPtr<ID3D11Buffer> staging{};
        if (FAILED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) return {};

        const D3D11_BOX box{ .left = offset, .top = 0, .front = 0, .right = offset + bytes, .bottom = 1, .back = 1 };
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &box);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)) || mapped.pData == nullptr) return {};

        std::vector<std::uint8_t> result(bytes);
        std::memcpy(result.data(), mapped.pData, bytes);
        context->Unmap(staging.Get(), 0);
        return result;
    }

    auto GhostLod::OnDevice(ID3D11Device* device) -> void
    {
        if (m_Device != nullptr && device != m_Device) this->Release();
    }

    auto GhostLod::TakeCounts() -> GhostLodCounts
    {
        GhostLodCounts counts{ m_Counts };
        counts.Meshes = static_cast<std::uint32_t>(m_Meshes.size());
        counts.Failures = m_Failures;
        m_Counts = GhostLodCounts{};
        return counts;
    }

    auto GhostLod::TakeNotes() -> std::vector<GhostLodMeshNote>
    {
        return std::exchange(m_Notes, {});
    }

    auto GhostLod::GetMeshCount() const -> std::uint32_t
    {
        return static_cast<std::uint32_t>(m_Meshes.size());
    }

    auto GhostLod::GetFailureCount() const -> std::uint32_t
    {
        return m_Failures;
    }

    auto GhostLod::Release() -> void
    {
        m_Meshes.clear();
        m_Notes.clear();
        m_Counts = GhostLodCounts{};
        m_Failures = 0;
        m_Device = nullptr;
    }

    auto GhostLod::GetLevelDistance(std::size_t level, const GhostLodLimits& limits) -> float
    {
        if (level == 0 || level > k_GhostLodLevels || !(limits.MaxPixels > 0.0f)) return std::numeric_limits<float>::infinity();
        return k_GhostLodErrors[level - 1] * k_GhostLodReferenceSize * k_GhostLodReferenceFocalPixels / limits.MaxPixels;
    }

    auto GhostLod::ChooseLevel(float distance, const GhostLodLimits& limits) -> std::uint8_t
    {
        for (std::size_t level{ k_GhostLodLevels }; level > 0; --level)
        {
            if (distance >= GhostLod::GetLevelDistance(level, limits)) return static_cast<std::uint8_t>(level);
        }

        return 0;
    }

    auto GhostLod::Unstrip(std::span<const std::uint16_t> strip) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> list{};
        if (strip.size() < 3) return list;

        list.reserve((strip.size() - 2) * 3);
        for (std::size_t index{ 0 }; index + 2 < strip.size(); ++index)
        {
            const std::uint32_t a{ strip[index] };
            const std::uint32_t b{ strip[index + 1] };
            const std::uint32_t c{ strip[index + 2] };
            if (a == b || a == c || b == c) continue;

            // In a strip the odd triangles have the other winding: (b, a, c) keeps the one of the strip.
            if ((index & 1) == 0) list.insert(list.end(), { a, b, c });
            else list.insert(list.end(), { b, a, c });
        }

        return list;
    }

    auto GhostLod::SimplifyLevels(std::span<const std::uint32_t> list, const std::uint8_t* vertices, std::size_t vertexCount, std::size_t stride,
        GhostLodMeshNote& note) -> std::array<std::vector<std::uint16_t>, k_GhostLodLevels>
    {
        std::array<std::vector<std::uint16_t>, k_GhostLodLevels> levels{};
        if (list.empty() || vertices == nullptr || vertexCount == 0) return levels;

        const float* positions{ reinterpret_cast<const float*>(vertices) };
        note.Scale = meshopt_simplifyScale(positions, vertexCount, stride);

        // Each level takes as many triangles away as its error allows (no triangle target), with the borders and the seams free and the small loose pieces
        // dropped. Then its triangles are ordered for the vertex cache of the GPU, so a vertex is
        // shaded about once as in the strip of the engine (a list in the order of the simplifier shades it about twice).
        std::vector<std::uint32_t> simplified(list.size());
        for (std::size_t level{ 0 }; level < k_GhostLodLevels; ++level)
        {
            const unsigned int options{ static_cast<unsigned int>(meshopt_SimplifyPermissive | meshopt_SimplifyPrune) };
            float error{ 0.0f };
            const std::size_t count{ meshopt_simplify(simplified.data(), list.data(), list.size(), positions, vertexCount, stride, 0, k_GhostLodErrors[level],
                options, &error) };
            meshopt_optimizeVertexCache(simplified.data(), simplified.data(), count, vertexCount);

            levels[level].resize(count);
            std::ranges::transform(std::span{ simplified }.first(count), levels[level].begin(), [](std::uint32_t index) { return static_cast<std::uint16_t>(index); });
            note.LevelTriangles[level] = static_cast<std::uint32_t>(count / 3);
            note.LevelErrors[level] = error;
        }

        return levels;
    }
}