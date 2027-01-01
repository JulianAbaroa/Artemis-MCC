module Blam.Map.Reader.System;
import :Geometry.MeshDecoder;

import Common.Math.Type;
import Common.Math.System;

namespace
{
    using Common::Math::Type::Vec2;
    using Common::Math::System::TransformPoint3x4;

    using Blam::Map::Tag::Type::Mode::Object::Mode_MeshesObject;
    using Blam::Map::Tag::Type::Mode::Structure::Mode_CompressionInfoEntry;
    using Blam::Map::Reader::Type::Geometry::SkinnedVertex;

    using Blam::Map::Reader::Type::Constant::k_FixupMask;
    using Blam::Map::Reader::Type::Constant::k_ResourceDatumMask;
    using Blam::Map::Reader::Type::Constant::k_VertexBufferStride;
    using Blam::Map::Reader::Type::Constant::k_XOffset;
    using Blam::Map::Reader::Type::Constant::k_YOffset;
    using Blam::Map::Reader::Type::Constant::k_ZOffset;
    using Blam::Map::Reader::Type::Constant::k_MeshFlagUnindexed;
    using Blam::Map::Reader::Type::Constant::k_InstanceStride;
    using Blam::Map::Reader::Type::Constant::k_InstanceFixupFromEnd;
    using Blam::Map::Reader::Type::Constant::k_InstanceMatrixFloats;
    using Blam::Map::Reader::Type::Constant::k_InstanceScaledFloats;
    using Blam::Map::Reader::Type::Constant::k_InstanceScaleOffset;
    using Blam::Map::Reader::Type::Constant::k_InstanceMatrixOffset;
    using Blam::Map::Reader::Type::Constant::k_InstanceSectionOffset;
    using Blam::Map::Reader::Type::Constant::k_ModelFlagNodeMaps;
    using Blam::Map::Reader::Type::Constant::k_SkinnedVertexStride;
    using Blam::Map::Reader::Type::Constant::k_VertexNodesOffset;
    using Blam::Map::Reader::Type::Constant::k_VertexWeightsOffset;
    using Blam::Map::Reader::Type::Constant::k_VertexTexcoordOffset;
    using Blam::Map::Reader::Type::Constant::k_TexcoordScale;

    // Buffer types of an index buffer that holds strips.
    constexpr std::uint8_t k_StripType{ 5 };
    constexpr std::uint8_t k_DefaultType{ 0 };

    // Walks the triangles of a range of indices, as a list or as a strip.
    // param readIndex: Gives the vertex of a place of the index buffer.
    // param emit: Takes the three vertices of each triangle.
    template <typename ReadIndex, typename Emit>
    auto WalkTriangles(std::uint64_t start, std::uint64_t end, bool isStrip, const ReadIndex& readIndex, const Emit& emit) -> void
    {
        if (!isStrip)
        {
            for (std::uint64_t i{ start }; i + 2 < end; i += 3) emit(readIndex(i), readIndex(i + 1), readIndex(i + 2));
            return;
        }

        std::uint32_t i0{}, i1{}, i2{};
        std::uint64_t pos{};
        for (std::uint64_t i{ start }; i < end; ++i)
        {
            i0 = i1;
            i1 = i2;
            i2 = readIndex(i);

            if (pos++ < 2) continue;
            if (i0 == i1 || i0 == i2 || i1 == i2) continue;

            if (pos & 1) emit(i0, i1, i2);
            else emit(i0, i2, i1);
        }
    }
}

namespace Blam::Map::Reader::System
{
    auto GeometryMeshDecoderService::EmitSection(const std::vector<std::uint8_t>& pageData,
        const Zone_TagResourcesObject& entry, std::int32_t vbCount,
        const std::vector<BufferInfo>& vbInfo,
        const std::vector<BufferInfo>& ibInfo, const Lbsp_MeshesObject& section,
        const Sbsp_CompressionInfoEntry_3* compressionInfo,
        const char* tagName, const float* transformMatrix,
        std::vector<Triangle>& out) const -> std::uint32_t
    {
        int vbIdx = section.VertexBufferIndex1;
        int ibIdx = section.IndexBufferIndex;

        if (vbIdx < 0 || vbIdx >= vbCount) return 0;
        if (vbIdx >= (int)vbInfo.size()) return 0;
        if (vbIdx >= (int)entry.ResourceFixups.size()) return 0;

        const auto& vbFixup = entry.ResourceFixups[vbIdx];
        std::uint32_t vbOffset = m_FormulaService.ResolveFixupOffset(
            vbFixup.Address, vbFixup.AddressUpperBits, vbFixup.AddressLocationHighBits);

        std::uint32_t vbLength = vbInfo[vbIdx].DataLength;

        if ((std::int64_t)vbOffset + vbLength > (std::int64_t)pageData.size())
        {
            return 0;
        }

        const std::uint8_t* vertexBuffer = pageData.data() + vbOffset;

        std::uint32_t vCountInfo = vbInfo[vbIdx].Aux;
        std::uint32_t stride = k_VertexBufferStride;

        if (vCountInfo > 0 && (vbLength % vCountInfo) == 0)
        {
            stride = vbLength / vCountInfo;
        }
        else if (vCountInfo > 0)
        {
            m_Log.Message("[GeometryMeshDecoderService] WARNING: '{}':"
                " VB {} DataLength={} not divisible by VertexCount={},"
                " stride fallback 0x{:X} (VertexType={}).", tagName ?
                tagName : "?", vbIdx, vbLength, vCountInfo,
                k_VertexBufferStride, (unsigned)section.VertexType);
        }

        if (stride == 0) return 0;
        std::uint32_t vertexCount = vbLength / stride;
        if (vertexCount == 0) return 0;

        bool hasBounds{ false };

        float minX{}, minY{}, minZ{};
        float lengthX{ 1.0f }, lengthY{ 1.0f }, lengthZ{ 1.0f };

        if (compressionInfo != nullptr)
        {
            const auto& bx = compressionInfo->PositionBoundsX;
            const auto& by = compressionInfo->PositionBoundsY;
            const auto& bz = compressionInfo->PositionBoundsZ;

            hasBounds = !(bx.Min == bx.Max &&
                by.Min == by.Max && bz.Min == bz.Max);

            if (hasBounds)
            {
                minX = bx.Min; lengthX = bx.Max - bx.Min;
                minY = by.Min; lengthY = by.Max - by.Min;
                minZ = bz.Min; lengthZ = bz.Max - bz.Min;
            }
        }

        VertexDecodeContext context{};
        context.Buffer = vertexBuffer;
        context.Count = vertexCount;
        context.Stride = stride;
        context.HasBounds = hasBounds;
        context.MinX = minX;
        context.MinY = minY;
        context.MinZ = minZ;
        context.LengthX = lengthX;
        context.LengthY = lengthY;
        context.LengthZ = lengthZ;
        context.TransformMatrix = transformMatrix;

        std::uint32_t emitted{};

        bool unindexed = (ibIdx < 0) ||
            (section.MeshFlags & k_MeshFlagUnindexed);

        if (unindexed)
        {
            for (std::uint32_t i = 0; i + 2 < vertexCount; ++i)
            {
                if (i & 1)
                {
                    this->PushTriangle(i, i + 2, i + 1, context, emitted, out);
                }
                else
                {
                    this->PushTriangle(i, i + 1, i + 2, context, emitted, out);
                }
            }

            return emitted;
        }

        if (ibIdx >= (int)ibInfo.size()) return emitted;

        int fixupIB = vbCount * 2 + ibIdx;
        if (fixupIB < 0 || fixupIB >= (int)entry.ResourceFixups.size())
        {
            return emitted;
        }

        const auto& ibFixup = entry.ResourceFixups[fixupIB];
        std::uint32_t ibOffset = m_FormulaService.ResolveFixupOffset(
            ibFixup.Address, ibFixup.AddressUpperBits, ibFixup.AddressLocationHighBits);

        std::uint32_t ibLength = ibInfo[ibIdx].DataLength;

        if ((std::int64_t)ibOffset + ibLength > (std::int64_t)pageData.size())
        {
            return emitted;
        }

        bool wide = (vertexCount > (std::numeric_limits<std::uint16_t>::max)());
        std::uint32_t idxStride = wide ? sizeof(std::uint32_t) : sizeof(std::uint16_t);
        std::uint32_t idxCount = ibLength / idxStride;
        const std::uint8_t* ibPointer = pageData.data() + ibOffset;

        bool isStrip = (section.IndexBufferType == k_StripType) || (section.IndexBufferType == k_DefaultType);

        if (!section.Parts.empty())
        {
            for (const auto& part : section.Parts)
            {
                this->EmitRange(part.IndexStart, part.IndexCount,
                    context, ibPointer, wide, idxCount, isStrip, emitted, out);
            }
        }
        else
        {
            this->EmitRange(0, idxCount, context, ibPointer,
                wide, idxCount, isStrip, emitted, out);
        }

        return emitted;
    }

    auto GeometryMeshDecoderService::FindBuffer(const std::vector<std::uint8_t>& pageData, const Zone_TagResourcesObject& entry, std::int64_t fixup,
        std::uint32_t length) const -> std::span<const std::uint8_t>
    {
        if (fixup < 0 || fixup >= static_cast<std::int64_t>(entry.ResourceFixups.size())) return {};

        const auto& place{ entry.ResourceFixups[static_cast<std::size_t>(fixup)] };
        const std::uint64_t offset{ m_FormulaService.ResolveFixupOffset(place.Address, place.AddressUpperBits, place.AddressLocationHighBits) };
        if (offset + length > pageData.size()) return {};
        return std::span{ pageData }.subspan(offset, length);
    }

    auto GeometryMeshDecoderService::ReadSkinnedMesh(const std::vector<std::uint8_t>& pageData, const Zone_TagResourcesObject& entry,
        const std::vector<BufferInfo>& vbInfo, const std::vector<BufferInfo>& ibInfo, const ModeObject& mode, std::int32_t meshIndex) const -> SkinnedMesh
    {
        if (meshIndex < 0 || meshIndex >= static_cast<std::int32_t>(mode.Meshes.size()) || mode.CompressionInfo.empty()) return {};
        const Mode_MeshesObject& mesh{ mode.Meshes[static_cast<std::size_t>(meshIndex)] };
        if (mesh.VertexBufferIndex1 < 0 || mesh.VertexBufferIndex1 >= static_cast<std::int32_t>(vbInfo.size())) return {};
        if (mesh.IndexBufferIndex < 0 || mesh.IndexBufferIndex >= static_cast<std::int32_t>(ibInfo.size())) return {};

        const BufferInfo& vertices{ vbInfo[static_cast<std::size_t>(mesh.VertexBufferIndex1)] };
        const std::span<const std::uint8_t> vertexBuffer{ this->FindBuffer(pageData, entry, mesh.VertexBufferIndex1, vertices.DataLength) };
        const std::span<const std::uint8_t> indexBuffer{ this->FindBuffer(pageData, entry, static_cast<std::int64_t>(vbInfo.size()) * 2 + mesh.IndexBufferIndex,
            ibInfo[static_cast<std::size_t>(mesh.IndexBufferIndex)].DataLength) };
        if (vertices.Aux == 0 || vertexBuffer.empty() || indexBuffer.empty()) return {};

        const std::uint32_t stride{ vertices.DataLength / vertices.Aux };
        const bool isRigid{ mesh.RigidNodeIndex >= 0 };
        if (stride < (isRigid ? k_VertexNodesOffset : k_SkinnedVertexStride)) return {};

        const Mode_CompressionInfoEntry& bounds{ mode.CompressionInfo.front() };
        const VertexDecodeContext context{ .Buffer = vertexBuffer.data(), .Count = vertices.Aux, .Stride = stride, .HasBounds = true,
            .MinX = bounds.PositionBoundsX.Min, .MinY = bounds.PositionBoundsY.Min, .MinZ = bounds.PositionBoundsZ.Min,
            .LengthX = bounds.PositionBoundsX.Max - bounds.PositionBoundsX.Min, .LengthY = bounds.PositionBoundsY.Max - bounds.PositionBoundsY.Min,
            .LengthZ = bounds.PositionBoundsZ.Max - bounds.PositionBoundsZ.Min };
        const bool hasMap{ (mode.Data.Flags & k_ModelFlagNodeMaps) != 0 && meshIndex < static_cast<std::int32_t>(mode.PerMeshNodeMap.size()) };

        SkinnedMesh out{};
        out.Vertices.reserve(vertices.Aux);
        for (std::uint32_t index{ 0 }; index < vertices.Aux; ++index)
        {
            const std::uint8_t* const pointer{ context.Buffer + (static_cast<std::size_t>(index) * stride) };
            std::array<std::uint16_t, 2> packed{};
            std::memcpy(packed.data(), pointer + k_VertexTexcoordOffset, sizeof(packed));
            const Vec2 texcoord{ static_cast<float>(packed[0]) * k_TexcoordScale, static_cast<float>(packed[1]) * k_TexcoordScale };
            SkinnedVertex vertex{ .Position = this->ReadVertex(index, context),
                .Texcoord = { bounds.TexcoordBoundsX.Min + (texcoord.X * (bounds.TexcoordBoundsX.Max - bounds.TexcoordBoundsX.Min)),
                    bounds.TexcoordBoundsY.Min + (texcoord.Y * (bounds.TexcoordBoundsY.Max - bounds.TexcoordBoundsY.Min)) } };
            if (isRigid)
            {
                vertex.Nodes[0] = static_cast<std::uint8_t>(mesh.RigidNodeIndex);
                vertex.Weights[0] = 1.0f;
                out.Vertices.push_back(vertex);
                continue;
            }

            float total{ 0.0f };
            for (std::size_t k{ 0 }; k < vertex.Nodes.size(); ++k)
            {
                const std::uint8_t weight{ pointer[k_VertexWeightsOffset + k] };
                if (weight == 0) continue;

                std::uint8_t node{ pointer[k_VertexNodesOffset + k] };
                if (hasMap)
                {
                    const auto& map{ mode.PerMeshNodeMap[static_cast<std::size_t>(meshIndex)].NodeMap };
                    if (node >= map.size()) return {};
                    node = static_cast<std::uint8_t>(map[node].NodeIndex);
                }
                if (node >= mode.Nodes.size()) return {};
                vertex.Nodes[k] = node;
                vertex.Weights[k] = static_cast<float>(weight);
                total += vertex.Weights[k];
            }
            if (total <= 0.0f) return {};
            for (float& weight : vertex.Weights) weight /= total;
            out.Vertices.push_back(vertex);
        }

        const bool isWide{ vertices.Aux > (std::numeric_limits<std::uint16_t>::max)() };
        const std::uint64_t indices{ indexBuffer.size() / (isWide ? sizeof(std::uint32_t) : sizeof(std::uint16_t)) };
        const bool isStrip{ mesh.IndexBufferType == k_StripType || mesh.IndexBufferType == k_DefaultType };
        for (const auto& part : mesh.Parts)
        {
            WalkTriangles(part.IndexStart, (std::min)(static_cast<std::uint64_t>(part.IndexStart) + part.IndexCount, indices), isStrip,
                [&](std::uint64_t i) -> std::uint32_t { return this->ReadIndex(static_cast<std::uint32_t>(i), isWide, indexBuffer.data()); },
                [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) -> void
                {
                    if (a >= vertices.Aux || b >= vertices.Aux || c >= vertices.Aux) return;
                    out.Triangles.push_back({ a, b, c });
                    out.Materials.push_back(part.RenderMaterialIndex);
                });
        }
        return out;
    }

    auto GeometryMeshDecoderService::EmitInstancedGeometry(
        const std::vector<std::uint8_t>& pageData,
        const Zone_TagResourcesObject& lbspEntry,
        std::int32_t vbCount, const std::vector<BufferInfo>& vbInfo,
        const std::vector<BufferInfo>& ibInfo, const SbspObject* sbsp,
        const LbspObject* lbsp, const ZoneObject* zone,
        std::int64_t fixupDataBase, const char* tagName,
        std::vector<Triangle>& out) const -> std::uint32_t
    {
        const std::vector<std::uint8_t> blob = this->ReadInstanceTable(sbsp, zone, fixupDataBase, tagName);
        if (blob.empty()) return 0;

        int instCount = (int)sbsp->InstancedGeometryInstances.size();

        std::uint32_t emitted{};

        for (int i = 0; i < instCount; ++i)
        {
            const std::int64_t base = (std::int64_t)i * k_InstanceStride;
            if (base + k_InstanceStride > (std::int64_t)blob.size()) break;

            const std::uint8_t* pointer = blob.data() + base;

            float scale{};
            std::memcpy(&scale, pointer + k_InstanceScaleOffset, sizeof(scale));

            float m[k_InstanceMatrixFloats]{};
            for (int k = 0; k < k_InstanceMatrixFloats; ++k)
            {
                std::memcpy(&m[k], pointer + k_InstanceMatrixOffset + k * (int)sizeof(float), sizeof(float));
            }

            for (int k = 0; k < k_InstanceScaledFloats; ++k)
            {
                m[k] *= scale;
            }

            std::int16_t sectionIdx16{};
            std::memcpy(&sectionIdx16, pointer + k_InstanceSectionOffset, sizeof(sectionIdx16));

            int sectionIdx = (int)sectionIdx16;
            if (sectionIdx < 0 || sectionIdx >= (int)lbsp->Meshes.size()) continue;

            const Lbsp_MeshesObject& section = lbsp->Meshes[sectionIdx];

            emitted += this->EmitSection(pageData, lbspEntry, vbCount,
                vbInfo, ibInfo, section, this->GetCompressionInfo(sectionIdx, sbsp),
                tagName, m, out);
        }

        return emitted;
    }

    auto GeometryMeshDecoderService::ReadInstanceTable(const SbspObject* sbsp, const ZoneObject* zone,
        std::int64_t fixupDataBase, const char* tagName) const -> std::vector<std::uint8_t>
    {
        if (sbsp->InstancedGeometryInstances.empty()) return {};

        int instResIdx = (int)(sbsp->Data.ZoneAssetDatum5 & k_ResourceDatumMask);
        if (instResIdx < 0 || instResIdx >= (int)zone->TagResources.size()) return {};

        const Zone_TagResourcesObject& instEntry = zone->TagResources[instResIdx];

        int fixupIdx = (int)instEntry.ResourceFixups.size() - k_InstanceFixupFromEnd;
        if (fixupIdx < 0 || fixupIdx >= (int)instEntry.ResourceFixups.size())
        {
            m_Log.Message("[GeometryMeshDecoderService] WARNING: '{}':"
                " InstancesEntry.ResourceFixups is too short (Count={}, need >={}).",
                tagName, (int)instEntry.ResourceFixups.size(), k_InstanceFixupFromEnd);
            return {};
        }

        const auto& fixup = instEntry.ResourceFixups[fixupIdx];

        // This address intentionally does not use FormulaService::ResolveFixupOffset.
        // It is a different formula than EmitSection: it adds
        // instEntry.FixupInformationOffset and ignores AddressLocationHighBits.
        // Do not merge it with the one in EmitSection.
        std::uint32_t rawOffset = ((std::uint32_t)fixup.AddressUpperBits << 16) | fixup.Address;
        std::uint32_t address = ((std::uint32_t)instEntry.FixupInformationOffset + rawOffset) & k_FixupMask;
        std::int64_t transformsBase = fixupDataBase + address;

        return m_DataStreamService.ReadData(
            m_FileStore.GetMapFilePath(), transformsBase,
            k_InstanceStride * (int)sbsp->InstancedGeometryInstances.size());
    }

    auto GeometryMeshDecoderService::GetCompressionInfo(int sectionIdx,
        const SbspObject* sbsp) const -> const Sbsp_CompressionInfoEntry_3*
    {
        if (sectionIdx < 0 || sectionIdx >= (int)sbsp->CompressionInfo_3.size())
        {
            return nullptr;
        }

        return &sbsp->CompressionInfo_3[sectionIdx];
    }

    auto GeometryMeshDecoderService::EmitRange(
        std::uint32_t start, std::uint32_t count,
        const VertexDecodeContext& context,
        const std::uint8_t* ibPointer, bool wide,
        std::uint32_t idxCount, bool isStrip,
        std::uint32_t& emitted, std::vector<Triangle>& out) const -> void
    {
        if (count == 0) return;

        std::uint64_t end = (std::uint64_t)start + count;
        if (end > idxCount) end = idxCount;
        if (start >= end) return;

        WalkTriangles(start, end, isStrip,
            [&](std::uint64_t i) -> std::uint32_t { return this->ReadIndex((std::uint32_t)i, wide, ibPointer); },
            [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) -> void { this->PushTriangle(a, b, c, context, emitted, out); });
    }

    auto GeometryMeshDecoderService::PushTriangle(std::uint32_t a, std::uint32_t b,
        std::uint32_t c, const VertexDecodeContext& context,
        std::uint32_t& emitted, std::vector<Triangle>& out) const -> void
    {
        if (a == b || b == c || a == c) return;
        if (a >= context.Count || b >= context.Count || c >= context.Count) return;

        Triangle triangle{};
        triangle.A = this->ReadVertex(a, context);
        triangle.B = this->ReadVertex(b, context);
        triangle.C = this->ReadVertex(c, context);

        out.push_back(triangle);
        ++emitted;
    }

    auto GeometryMeshDecoderService::ReadVertex(std::uint32_t idx,
        const VertexDecodeContext& context) const -> Vec3
    {
        if (idx >= context.Count) return Vec3{};

        const std::uint8_t* pointer = context.Buffer + (std::size_t)idx * context.Stride;

        float x{}, y{}, z{};

        std::memcpy(&x, pointer + k_XOffset, sizeof(x));
        std::memcpy(&y, pointer + k_YOffset, sizeof(y));
        std::memcpy(&z, pointer + k_ZOffset, sizeof(z));

        if (context.HasBounds)
        {
            x = context.MinX + x * context.LengthX;
            y = context.MinY + y * context.LengthY;
            z = context.MinZ + z * context.LengthZ;
        }

        if (context.TransformMatrix)
        {
            return TransformPoint3x4({ x, y, z }, context.TransformMatrix);
        }

        return { x, y, z };
    }

    auto GeometryMeshDecoderService::ReadIndex(std::uint32_t i, bool wide,
        const std::uint8_t* ibPointer) const -> std::uint32_t
    {
        if (wide)
        {
            std::uint32_t value{};
            std::memcpy(&value, ibPointer + (std::size_t)i * sizeof(value), sizeof(value));
            return value;
        }

        std::uint16_t value{};
        std::memcpy(&value, ibPointer + (std::size_t)i * sizeof(value), sizeof(value));
        return value;
    }
}