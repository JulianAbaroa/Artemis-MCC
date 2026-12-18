module;

#include <d3d11_1.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System:GhostPartBox;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::GhostBox;
    using Engine::Render::DrawCapture::Type::GhostBoxChecks;
    using Engine::Render::DrawCapture::Type::GhostBoxFormat;
    using Engine::Render::DrawCapture::Type::GhostBoxMatrix;
    using Engine::Render::DrawCapture::Type::GhostBoxVertex;
    using Engine::Render::DrawCapture::Type::InputElement;
    using Engine::Render::DrawCapture::Type::PartBoxRefusal;

    using Engine::Render::DrawCapture::Type::k_AlbedoPass;
    using Engine::Render::DrawCapture::Type::k_BoxCheckMembers;
    using Engine::Render::DrawCapture::Type::k_BoxCheckParts;
    using Engine::Render::DrawCapture::Type::k_BoxCheckTolerance;
    using Engine::Render::DrawCapture::Type::k_MaxPartBoxes;
    using Engine::Render::DrawCapture::Type::k_MaxShownBoxes;
    using Engine::Render::DrawCapture::Type::k_PartBoxCompressionBytes;
    using Engine::Render::DrawCapture::Type::k_PartBoxCompressionSlot;
    using Engine::Render::DrawCapture::Type::k_PartBoxKeptBytes;
    using Engine::Render::DrawCapture::Type::k_PartBoxReadBytes;
    using Engine::Render::DrawCapture::Type::k_ShownBoxObjects;

    // A matrix of the palette is float3x4 by rows: 12 floats, three rows of one float4.
    constexpr std::size_t k_MatrixFloats{ 12 };
    constexpr std::size_t k_MatrixBytes{ k_MatrixFloats * sizeof(float) };
    constexpr std::size_t k_MaxMatrices{ 256 };

    // return: The 12 floats of the matrix of a bone index in the palette, or nothing when the palette is too short.
    auto ReadMatrix(std::span<const std::uint8_t> palette, std::uint32_t index) -> std::optional<std::array<float, k_MatrixFloats>>
    {
        const std::size_t at{ static_cast<std::size_t>(index) * k_MatrixBytes };
        if (at + k_MatrixBytes > palette.size()) return std::nullopt;

        std::array<float, k_MatrixFloats> matrix{};
        std::memcpy(matrix.data(), palette.data() + at, k_MatrixBytes);
        return matrix;
    }

    // return: The point through the matrix: dp4 of each row with [x, y, z, 1].
    auto Transform(const std::array<float, k_MatrixFloats>& matrix, float x, float y, float z) -> std::array<float, 3>
    {
        return { matrix[0] * x + matrix[1] * y + matrix[2] * z + matrix[3], matrix[4] * x + matrix[5] * y + matrix[6] * z + matrix[7],
            matrix[8] * x + matrix[9] * y + matrix[10] * z + matrix[11] };
    }

    auto FindElement(std::span<const InputElement> elements, std::string_view semantic, std::uint32_t index) -> const InputElement*
    {
        const auto found{ std::ranges::find_if(elements, [&](const InputElement& element) { return element.Semantic == semantic && element.Index == index; }) };
        return found == elements.end() ? nullptr : &*found;
    }

    auto Finite(const std::array<float, 3>& values) -> bool
    {
        return std::isfinite(values[0]) && std::isfinite(values[1]) && std::isfinite(values[2]);
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto GhostPartBoxes::FindFormat(std::span<const InputElement> elements, std::uint32_t stride, PartBoxRefusal& refusal) -> std::optional<GhostBoxFormat>
    {
        refusal = PartBoxRefusal::LayoutFormat;
        const InputElement* position{ FindElement(elements, "POSITION", 0) };
        if (position == nullptr)
        {
            refusal = PartBoxRefusal::NoLayout;
            return std::nullopt;
        }

        const bool isFloat4{ position->Format == DXGI_FORMAT_R32G32B32A32_FLOAT };
        const std::uint32_t positionBytes{ isFloat4 ? 16u : 12u };
        if ((!isFloat4 && position->Format != DXGI_FORMAT_R32G32B32_FLOAT) || position->Slot != 0 || position->IsPerInstance || position->Offset + positionBytes > stride)
        {
            return std::nullopt;
        }

        GhostBoxFormat format{ .Stride = stride, .Position = position->Offset, .IsFloat4Position = isFloat4 };
        const InputElement* indices{ FindElement(elements, "BLENDINDICES", 0) };
        const InputElement* weights{ FindElement(elements, "BLENDWEIGHT", 0) };
        if ((indices == nullptr) != (weights == nullptr)) return std::nullopt;

        if (indices != nullptr)
        {
            if (indices->Format != DXGI_FORMAT_R8G8B8A8_UINT || weights->Format != DXGI_FORMAT_R8G8B8A8_UNORM) return std::nullopt;
            if (indices->Slot != 0 || weights->Slot != 0 || indices->IsPerInstance || weights->IsPerInstance) return std::nullopt;
            if (indices->Offset + 4 > stride || weights->Offset + 4 > stride) return std::nullopt;

            format.IsSkinned = true;
            format.Indices = indices->Offset;
            format.Weights = weights->Offset;
        }

        refusal = PartBoxRefusal::None;
        return format;
    }

    auto GhostPartBoxes::Build(const GhostBoxFormat& format, std::span<const std::uint8_t> vertices, std::span<const std::uint32_t> indices,
        const std::array<float, 3>& scale, const std::array<float, 3>& offset, bool isKeepingVertices) -> GhostPartBoxEntry
    {
        GhostPartBoxEntry entry{ .IsSkinned = format.IsSkinned };
        if (format.Stride == 0)
        {
            entry.Refusal = PartBoxRefusal::NoVertexBuffer;
            return entry;
        }

        const std::size_t count{ vertices.size() / format.Stride };
        std::vector<std::uint8_t> isUsed(count, 0);
        for (const std::uint32_t index : indices)
        {
            if (index >= count)
            {
                entry.Refusal = PartBoxRefusal::IndexOutside;
                return entry;
            }
            isUsed[index] = 1;
        }

        std::array<GhostBoxMatrix, k_MaxMatrices> matrices{};
        std::array<bool, k_MaxMatrices> hasMatrix{};
        const auto extend = [&](std::uint8_t index, const std::array<float, 3>& point)
        {
            GhostBoxMatrix& matrix{ matrices[index] };
            if (!hasMatrix[index])
            {
                hasMatrix[index] = true;
                matrix.Index = index;
                matrix.Min = point;
                matrix.Max = point;
                return;
            }

            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                matrix.Min[axis] = (std::min)(matrix.Min[axis], point[axis]);
                matrix.Max[axis] = (std::max)(matrix.Max[axis], point[axis]);
            }
        };

        for (std::size_t vertex{ 0 }; vertex < count; ++vertex)
        {
            if (isUsed[vertex] == 0) continue;

            const std::uint8_t* bytes{ vertices.data() + (vertex * format.Stride) };
            GhostBoxVertex kept{};
            std::array<float, 3> raw{};
            std::memcpy(raw.data(), bytes + format.Position, sizeof(raw));
            for (std::size_t axis{ 0 }; axis < 3; ++axis) kept.Position[axis] = (raw[axis] * scale[axis]) + offset[axis];
            if (!Finite(kept.Position))
            {
                entry.Refusal = PartBoxRefusal::Unreadable;
                return entry;
            }

            if (format.IsSkinned)
            {
                std::memcpy(kept.Indices.data(), bytes + format.Indices, kept.Indices.size());
                std::memcpy(kept.Weights.data(), bytes + format.Weights, kept.Weights.size());
                if (kept.Weights[0] + kept.Weights[1] + kept.Weights[2] + kept.Weights[3] == 0)
                {
                    ++entry.Box.ZeroWeights;
                    continue;
                }

                for (std::size_t slot{ 0 }; slot < 4; ++slot)
                {
                    if (kept.Weights[slot] > 0) extend(kept.Indices[slot], kept.Position);
                }
            }
            else
            {
                extend(0, kept.Position);
            }

            ++entry.Box.Vertices;
            if (isKeepingVertices) entry.Vertices.push_back(kept);
        }

        if (entry.Box.Vertices == 0)
        {
            entry.Refusal = PartBoxRefusal::NoVertices;
            return entry;
        }

        for (std::size_t index{ 0 }; index < k_MaxMatrices; ++index)
        {
            if (hasMatrix[index]) entry.Box.Matrices.push_back(matrices[index]);
        }
        entry.AreVerticesKept = isKeepingVertices;
        return entry;
    }

    auto GhostPartBoxes::WorldBox(const GhostPartBox& box, std::span<const std::uint8_t> palette) -> std::optional<GhostBox>
    {
        if (box.Matrices.empty()) return std::nullopt;

        constexpr float k_Infinity{ (std::numeric_limits<float>::max)() };
        GhostBox world{ .Min = { k_Infinity, k_Infinity, k_Infinity }, .Max = { -k_Infinity, -k_Infinity, -k_Infinity } };
        for (const GhostBoxMatrix& entry : box.Matrices)
        {
            const std::optional<std::array<float, k_MatrixFloats>> matrix{ ReadMatrix(palette, entry.Index) };
            if (!matrix) return std::nullopt;

            for (std::size_t corner{ 0 }; corner < 8; ++corner)
            {
                const std::array<float, 3> point{ Transform(*matrix, (corner & 1) != 0 ? entry.Max[0] : entry.Min[0], (corner & 2) != 0 ? entry.Max[1] : entry.Min[1],
                    (corner & 4) != 0 ? entry.Max[2] : entry.Min[2]) };
                world.Min = { (std::min)(world.Min.X, point[0]), (std::min)(world.Min.Y, point[1]), (std::min)(world.Min.Z, point[2]) };
                world.Max = { (std::max)(world.Max.X, point[0]), (std::max)(world.Max.Y, point[1]), (std::max)(world.Max.Z, point[2]) };
            }
        }
        return world;
    }

    auto GhostPartBoxes::Skin(const GhostBoxVertex& vertex, bool isSkinned, std::span<const std::uint8_t> palette) -> std::optional<std::array<float, 3>>
    {
        const float x{ vertex.Position[0] };
        const float y{ vertex.Position[1] };
        const float z{ vertex.Position[2] };
        if (!isSkinned)
        {
            const std::optional<std::array<float, k_MatrixFloats>> matrix{ ReadMatrix(palette, 0) };
            if (!matrix) return std::nullopt;
            return Transform(*matrix, x, y, z);
        }

        // The shader divides the four weights by their sum and adds the matrices times the weights, then each row against [p, 1].
        const float sum{ static_cast<float>(vertex.Weights[0] + vertex.Weights[1] + vertex.Weights[2] + vertex.Weights[3]) };
        if (sum <= 0.0f) return std::nullopt;

        std::array<float, k_MatrixFloats> blended{};
        for (std::size_t slot{ 0 }; slot < 4; ++slot)
        {
            if (vertex.Weights[slot] == 0) continue;

            const std::optional<std::array<float, k_MatrixFloats>> matrix{ ReadMatrix(palette, vertex.Indices[slot]) };
            if (!matrix) return std::nullopt;

            const float weight{ static_cast<float>(vertex.Weights[slot]) / sum };
            for (std::size_t value{ 0 }; value < k_MatrixFloats; ++value) blended[value] += weight * (*matrix)[value];
        }
        return Transform(blended, x, y, z);
    }

    auto GhostPartBoxes::Check(const GhostPartBoxEntry& entry, std::span<const std::uint8_t> palette, GhostBoxChecks& checks) -> void
    {
        const std::optional<GhostBox> box{ GhostPartBoxes::WorldBox(entry.Box, palette) };
        if (!box)
        {
            ++checks.ShortPalettes;
            return;
        }

        constexpr float k_Infinity{ (std::numeric_limits<float>::max)() };
        std::array<float, 3> low{ k_Infinity, k_Infinity, k_Infinity };
        std::array<float, 3> high{ -k_Infinity, -k_Infinity, -k_Infinity };
        const std::array<float, 3> boxLow{ box->Min.X, box->Min.Y, box->Min.Z };
        const std::array<float, 3> boxHigh{ box->Max.X, box->Max.Y, box->Max.Z };
        std::uint64_t skinned{ 0 };
        for (const GhostBoxVertex& vertex : entry.Vertices)
        {
            const std::optional<std::array<float, 3>> point{ GhostPartBoxes::Skin(vertex, entry.IsSkinned, palette) };
            if (!point) continue;

            ++skinned;
            float outside{ 0.0f };
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                low[axis] = (std::min)(low[axis], (*point)[axis]);
                high[axis] = (std::max)(high[axis], (*point)[axis]);
                outside = (std::max)({ outside, boxLow[axis] - (*point)[axis], (*point)[axis] - boxHigh[axis] });
            }

            if (outside > k_BoxCheckTolerance) ++checks.VerticesOutside;
            checks.WorstOutside = (std::max)(checks.WorstOutside, outside);
        }

        checks.VerticesChecked += skinned;
        ++checks.MembersChecked;
        if (skinned == 0) return;

        // The slack of the box: the volume of the box of the skinned vertices over the one of the box of the part (a flat part has none).
        double boxVolume{ 1.0 };
        double vertexVolume{ 1.0 };
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            boxVolume *= static_cast<double>(boxHigh[axis]) - boxLow[axis];
            vertexVolume *= static_cast<double>(high[axis]) - low[axis];
        }

        if (boxVolume > 1e-12)
        {
            checks.SlackSum += vertexVolume / boxVolume;
            ++checks.SlackCount;
        }
    }

    auto GhostPartBoxes::DescribeRefusal(PartBoxRefusal refusal) -> std::string_view
    {
        switch (refusal)
        {
        case PartBoxRefusal::NoLayout:      return "layout is not known";
        case PartBoxRefusal::LayoutFormat:  return "layout has other formats";
        case PartBoxRefusal::NoIndexBuffer: return "no 16 or 32 bit index buffer";
        case PartBoxRefusal::NoVertexBuffer: return "no vertex buffer";
        case PartBoxRefusal::NoCompression: return "no position compression constants";
        case PartBoxRefusal::Unreadable:    return "the GPU read gave nothing usable";
        case PartBoxRefusal::IndexOutside:  return "index outside the vertex buffer";
        case PartBoxRefusal::NoVertices:    return "no vertices";
        case PartBoxRefusal::TooLarge:      return "too many vertex bytes";
        case PartBoxRefusal::Capped:        return "cache of parts full";
        default:                            return "none";
        }
    }

    auto GhostPartBoxes::DescribeChecks(const GhostBoxChecks& checks) -> std::string
    {
        if (checks.PartsWithBox == 0 && checks.PartsWithoutBox == 0) return {};

        std::string reasons{};
        for (std::size_t reason{ 1 }; reason < checks.Refusals.size(); ++reason)
        {
            if (checks.Refusals[reason] == 0) continue;
            reasons += std::format("{}{} x {}", reasons.empty() ? "" : "; ", GhostPartBoxes::DescribeRefusal(static_cast<PartBoxRefusal>(reason)), checks.Refusals[reason]);
        }

        std::string text{ std::format("Ghost part boxes in this window: {} parts with box, {} without box ({}), {} checked with {} objects, {} vertices checked, {} outside "
            "(beyond {:g} wu), worst distance outside {:.6f} wu, ", checks.PartsWithBox, checks.PartsWithoutBox, reasons.empty() ? "none" : reasons, checks.PartsChecked,
            checks.MembersChecked, checks.VerticesChecked, checks.VerticesOutside, k_BoxCheckTolerance, checks.WorstOutside) };
        if (checks.SlackCount > 0) text += std::format("mean slack {:.3f} (volume of the skinned vertices over the volume of the box)", checks.SlackSum / checks.SlackCount);
        else text += "mean slack none";

        if (checks.PartsNotKept > 0) text += std::format("; {} parts with the vertices not kept (over the cap)", checks.PartsNotKept);
        if (checks.ShortPalettes > 0) text += std::format("; {} palettes too short for the part", checks.ShortPalettes);
        if (checks.ZeroWeights > 0) text += std::format("; {} vertices with all four weights 0 left out", checks.ZeroWeights);
        return text;
    }

    auto GhostPartBoxes::Configure(bool isChecking, bool isShowing, const Vec3& eye) -> void
    {
        m_IsChecking = isChecking;
        m_IsShowing = isShowing;
        m_Eye = eye;
        if (!isShowing) m_Shown.clear();
    }

    auto GhostPartBoxes::IsActive() const -> bool
    {
        return m_IsChecking || m_IsShowing;
    }

    auto GhostPartBoxes::Pick(std::uint32_t count) -> std::uint32_t
    {
        m_Random ^= m_Random << 13;
        m_Random ^= m_Random >> 17;
        m_Random ^= m_Random << 5;
        return count == 0 ? 0 : m_Random % count;
    }

    auto GhostPartBoxes::Read(ID3D11DeviceContext* context, const GhostBoxDraw& draw, ID3D11Buffer* vertexBuffer, std::uint32_t stride, std::uint32_t vertexOffset)
        -> GhostPartBoxEntry
    {
        const auto refuse = [](PartBoxRefusal reason) { return GhostPartBoxEntry{ .Refusal = reason }; };

        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device == nullptr) return refuse(PartBoxRefusal::Unreadable);
        if (vertexBuffer == nullptr || stride == 0) return refuse(PartBoxRefusal::NoVertexBuffer);

        ComPtr<ID3D11InputLayout> layout{};
        context->IAGetInputLayout(layout.GetAddressOf());
        const auto elements{ layout != nullptr ? GhostVertexDump::GetLayoutStore().Find(layout.Get()) : std::nullopt };
        if (!elements) return refuse(PartBoxRefusal::NoLayout);

        PartBoxRefusal refusal{ PartBoxRefusal::None };
        const std::optional<GhostBoxFormat> format{ GhostPartBoxes::FindFormat(*elements, stride, refusal) };
        if (!format) return refuse(refusal);

        // The indices of the range.
        ComPtr<ID3D11Buffer> indexBuffer{};
        DXGI_FORMAT indexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT indexOffset{ 0 };
        context->IAGetIndexBuffer(indexBuffer.GetAddressOf(), &indexFormat, &indexOffset);
        if (indexBuffer == nullptr || (indexFormat != DXGI_FORMAT_R16_UINT && indexFormat != DXGI_FORMAT_R32_UINT)) return refuse(PartBoxRefusal::NoIndexBuffer);

        const std::uint32_t indexBytes{ indexFormat == DXGI_FORMAT_R32_UINT ? 4u : 2u };
        const std::vector<std::uint8_t> raw{ GhostLod::ReadBack(device.Get(), context, indexBuffer.Get(), indexOffset + (draw.StartIndex * indexBytes), draw.IndexCount * indexBytes) };
        if (raw.size() != static_cast<std::size_t>(draw.IndexCount) * indexBytes || raw.empty()) return refuse(PartBoxRefusal::Unreadable);

        // The restart index of a strip (all ones) cuts it and is no vertex.
        const std::uint32_t restart{ indexBytes == 4 ? (std::numeric_limits<std::uint32_t>::max)() : 0xFFFFu };
        std::vector<std::int64_t> vertices{};
        std::int64_t first{ (std::numeric_limits<std::int64_t>::max)() };
        std::int64_t last{ -1 };
        for (std::size_t at{ 0 }; at < raw.size(); at += indexBytes)
        {
            std::uint32_t value{ 0 };
            std::memcpy(&value, raw.data() + at, indexBytes);
            if (value == restart) continue;

            const std::int64_t vertex{ static_cast<std::int64_t>(value) + draw.BaseVertex };
            if (vertex < 0) return refuse(PartBoxRefusal::IndexOutside);

            vertices.push_back(vertex);
            first = (std::min)(first, vertex);
            last = (std::max)(last, vertex);
        }
        if (vertices.empty()) return refuse(PartBoxRefusal::NoVertices);

        D3D11_BUFFER_DESC desc{};
        vertexBuffer->GetDesc(&desc);
        if (static_cast<std::uint64_t>(vertexOffset) + ((static_cast<std::uint64_t>(last) + 1) * stride) > desc.ByteWidth) return refuse(PartBoxRefusal::IndexOutside);

        const std::uint64_t readBytes{ (static_cast<std::uint64_t>(last - first) + 1) * stride };
        if (readBytes > k_PartBoxReadBytes) return refuse(PartBoxRefusal::TooLarge);

        const std::vector<std::uint8_t> data{ GhostLod::ReadBack(device.Get(), context, vertexBuffer, vertexOffset + static_cast<std::uint32_t>(first * stride),
            static_cast<std::uint32_t>(readBytes)) };
        if (data.size() != readBytes) return refuse(PartBoxRefusal::Unreadable);

        // The compression of the position: cb11[0].xyz scale and cb11[1].xyz offset, read where the box is made (A25).
        ComPtr<ID3D11Buffer> compression{};
        UINT compressionFirst{ 0 };
        UINT compressionCount{ 0 };
        ComPtr<ID3D11DeviceContext1> context1{};
        context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()));
        if (context1 != nullptr) context1->VSGetConstantBuffers1(k_PartBoxCompressionSlot, 1, compression.GetAddressOf(), &compressionFirst, &compressionCount);
        else context->VSGetConstantBuffers(k_PartBoxCompressionSlot, 1, compression.GetAddressOf());
        if (compression == nullptr) return refuse(PartBoxRefusal::NoCompression);

        const std::vector<std::uint8_t> constants{ GhostLod::ReadBack(device.Get(), context, compression.Get(), compressionFirst * 16u, k_PartBoxCompressionBytes) };
        if (constants.size() != k_PartBoxCompressionBytes) return refuse(PartBoxRefusal::NoCompression);

        std::array<float, 12> values{};
        std::memcpy(values.data(), constants.data(), constants.size());
        const std::array<float, 3> scale{ values[0], values[1], values[2] };
        const std::array<float, 3> offset{ values[4], values[5], values[6] };
        if (!Finite(scale) || !Finite(offset)) return refuse(PartBoxRefusal::NoCompression);

        std::vector<std::uint32_t> relative{};
        relative.reserve(vertices.size());
        for (const std::int64_t vertex : vertices) relative.push_back(static_cast<std::uint32_t>(vertex - first));

        // The vertices are kept for the check in game while they fit in the cap of all the parts.
        const std::uint64_t keptBytes{ static_cast<std::uint64_t>(relative.size()) * sizeof(GhostBoxVertex) };
        const bool isKeeping{ m_KeptBytes + keptBytes <= k_PartBoxKeptBytes };
        GhostPartBoxEntry entry{ GhostPartBoxes::Build(*format, data, relative, scale, offset, isKeeping) };
        if (entry.AreVerticesKept) m_KeptBytes += static_cast<std::uint64_t>(entry.Vertices.size()) * sizeof(GhostBoxVertex);
        return entry;
    }

    auto GhostPartBoxes::OnDraw(ID3D11DeviceContext* context, const GhostBoxDraw& draw, const RowsFunction& rows) -> void
    {
        if (!this->IsActive() || draw.Members.empty() || draw.RowBytes == 0) return;

        // A part is read once. With the cache full the part is only counted (and has no box).
        GhostPartBoxKey key{};
        const GhostPartBoxEntry& entry{ this->Lookup(context, draw, key) };

        // The window: each part is counted once, and checked once with a few objects.
        const auto [window, isNew] = m_Window.try_emplace(key);
        if (isNew)
        {
            if (entry.Refusal == PartBoxRefusal::None)
            {
                ++m_Checks.PartsWithBox;
                m_Checks.ZeroWeights += entry.Box.ZeroWeights;
                if (!entry.AreVerticesKept) ++m_Checks.PartsNotKept;
            }
            else
            {
                ++m_Checks.PartsWithoutBox;
                ++m_Checks.Refusals[static_cast<std::size_t>(entry.Refusal)];
            }
        }
        if (entry.Refusal != PartBoxRefusal::None) return;

        m_Rows.assign(draw.RowBytes, 0);
        const auto count{ static_cast<std::uint32_t>(draw.Members.size()) };
        if (m_IsChecking && entry.AreVerticesKept && !window->second.IsChecked && m_Checks.PartsChecked < k_BoxCheckParts)
        {
            window->second.IsChecked = true;
            ++m_Checks.PartsChecked;
            for (std::size_t sample{ 0 }; sample < (std::min<std::size_t>)(count, k_BoxCheckMembers); ++sample)
            {
                // The first object of the group, then objects at random.
                rows(sample == 0 ? 0 : this->Pick(count), m_Rows);
                GhostPartBoxes::Check(entry, m_Rows, m_Checks);
            }
        }

        // The Viewer: the boxes of the objects of the group nearest to the eye (the albedo pass only, the boxes are the same in color).
        if (m_IsShowing && draw.Pass == k_AlbedoPass)
        {
            m_Nearest.clear();
            for (std::uint32_t member{ 0 }; member < count; ++member)
            {
                const Vec3& root{ draw.Members[member].Root };
                const float x{ root.X - m_Eye.X };
                const float y{ root.Y - m_Eye.Y };
                const float z{ root.Z - m_Eye.Z };
                m_Nearest.emplace_back((x * x) + (y * y) + (z * z), member);
            }

            const std::size_t shown{ (std::min)(m_Nearest.size(), k_ShownBoxObjects) };
            std::ranges::partial_sort(m_Nearest, m_Nearest.begin() + static_cast<std::ptrdiff_t>(shown));
            for (std::size_t nearest{ 0 }; nearest < shown && m_Shown.size() < k_MaxShownBoxes; ++nearest)
            {
                rows(m_Nearest[nearest].second, m_Rows);
                const std::optional<GhostBox> box{ GhostPartBoxes::WorldBox(entry.Box, m_Rows) };
                if (!box) continue;

                m_Shown.push_back(Engine::Render::DrawCapture::Type::GhostBoxDrawn{ .Definition = draw.DefinitionTag, .Object = draw.Members[m_Nearest[nearest].second].Slot,
                    .Distance = std::sqrt(m_Nearest[nearest].first), .Min = box->Min, .Max = box->Max });
            }
        }
    }

    auto GhostPartBoxes::Lookup(ID3D11DeviceContext* context, const GhostBoxDraw& draw, GhostPartBoxKey& key) -> GhostPartBoxEntry&
    {
        ComPtr<ID3D11Buffer> vertexBuffer{};
        UINT stride{ 0 };
        UINT vertexOffset{ 0 };
        context->IAGetVertexBuffers(0, 1, vertexBuffer.GetAddressOf(), &stride, &vertexOffset);
        key = GhostPartBoxKey{ .DefinitionTag = draw.DefinitionTag, .StartIndex = draw.StartIndex, .IndexCount = draw.IndexCount, .BaseVertex = draw.BaseVertex,
            .VertexBuffer = reinterpret_cast<std::uintptr_t>(vertexBuffer.Get()), .VertexOffset = vertexOffset };

        auto found{ m_Entries.find(key) };
        if (found == m_Entries.end() && m_Entries.size() < k_MaxPartBoxes)
        {
            found = m_Entries.emplace(key, this->Read(context, draw, vertexBuffer.Get(), stride, vertexOffset)).first;
            if (found->second.Refusal == PartBoxRefusal::None)
            {
                found->second.TableOffset = GhostPartCull::PackBox(m_Table, found->second.Box);
                m_IsTableDirty = true;
            }
        }
        return found != m_Entries.end() ? found->second : m_Capped;
    }

    auto GhostPartBoxes::GetBoxOffset(ID3D11DeviceContext* context, const GhostBoxDraw& draw) -> std::uint32_t
    {
        GhostPartBoxKey key{};
        return this->Lookup(context, draw, key).TableOffset;
    }

    auto GhostPartBoxes::GetTable() const -> std::span<const std::uint8_t>
    {
        return m_Table;
    }

    auto GhostPartBoxes::TakeIsTableDirty() -> bool
    {
        return std::exchange(m_IsTableDirty, false);
    }

    auto GhostPartBoxes::TakeChecks() -> GhostBoxChecks
    {
        m_Window.clear();
        return std::exchange(m_Checks, GhostBoxChecks{});
    }

    auto GhostPartBoxes::TakeShown() -> std::vector<GhostBoxDrawn>
    {
        return std::exchange(m_Shown, {});
    }

    auto GhostPartBoxes::Release() -> void
    {
        m_Entries.clear();
        m_Window.clear();
        m_Checks = GhostBoxChecks{};
        m_Shown.clear();
        m_KeptBytes = 0;
        m_Table.clear();
        m_IsTableDirty = true;
    }
}