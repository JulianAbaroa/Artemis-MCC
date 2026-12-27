module;

#include <emmintrin.h>

module Engine.Render.DrawCapture.System;
import :PaletteMap;

import Blam.Layout.Object.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    using Engine::Render::DrawCapture::Type::GhostSkinCheck;
    using Engine::Render::DrawCapture::Type::GhostSkinEntry;
    using Engine::Render::DrawCapture::Type::GhostSkinLayout;
    using Engine::Render::DrawCapture::Type::GhostSkinReport;
    using Engine::Render::DrawCapture::Type::ModeCompression;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeMeshInfo;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::TargetSources;

    using Engine::Render::DrawCapture::Type::k_MaxPaletteMatrices;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteRegions;
    using Engine::Render::DrawCapture::Type::k_ModeBlockDirOffset;
    using Engine::Render::DrawCapture::Type::k_NoSkinLayout;
    using Engine::Render::DrawCapture::Type::k_MaxModeCompressions;
    using Engine::Render::DrawCapture::Type::k_ModeCompressionOffset;
    using Engine::Render::DrawCapture::Type::k_ModeCompressionPositionOffset;
    using Engine::Render::DrawCapture::Type::k_ModeCompressionSize;
    using Engine::Render::DrawCapture::Type::k_ModeCompressionTexcoordOffset;
    using Engine::Render::DrawCapture::Type::k_ModeFlagsOffset;
    using Engine::Render::DrawCapture::Type::k_ModeHeaderBytes;
    using Engine::Render::DrawCapture::Type::k_ModeMeshesOffset;
    using Engine::Render::DrawCapture::Type::k_ModeMeshFlagsOffset;
    using Engine::Render::DrawCapture::Type::k_ModeMeshVertexTypeOffset;
    using Engine::Render::DrawCapture::Type::k_ModeMeshRigidNodeOffset;
    using Engine::Render::DrawCapture::Type::k_ModeMeshSize;
    using Engine::Render::DrawCapture::Type::k_ModeNodeInverseOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodeNameOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodeParentOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodeMapSize;
    using Engine::Render::DrawCapture::Type::k_ModeNodeMapsOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodesOffset;
    using Engine::Render::DrawCapture::Type::k_ModeRegionsOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodeSize;
    using Engine::Render::DrawCapture::Type::k_PaletteCountOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteMatrixBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionsOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteTranslationFloats;
    using Engine::Render::DrawCapture::Type::k_SkinAmbiguityChecks;
    using Engine::Render::DrawCapture::Type::k_SkinCheckTolerance;
    using Engine::Render::DrawCapture::Type::k_SkinMatchTolerance;

    // The nodes and the meshes a model may have (the interpolation slot holds at most 255 matrices).
    constexpr std::uint32_t k_MaxModeNodes{ 255 };
    constexpr std::uint32_t k_MaxModeMeshes{ 255 };

    struct BlockHeader
    {
        std::int32_t Count{ 0 };
        std::uint32_t Dir{ 0 };
    };

    template <typename T>
    auto Load(std::span<const std::byte> bytes, std::size_t offset) -> T
    {
        T value{};
        if (offset + sizeof(T) <= bytes.size()) std::memcpy(&value, bytes.data() + offset, sizeof(T));
        return value;
    }

    auto LoadBlock(std::span<const std::byte> bytes, std::size_t offset) -> BlockHeader
    {
        return BlockHeader{ .Count = Load<std::int32_t>(bytes, offset), .Dir = Load<std::uint32_t>(bytes, offset + k_ModeBlockDirOffset) };
    }

    // The floats of a skin matrix and of the palette of the instance mesh at +4 (first, count).
    constexpr std::size_t k_SkinFloats{ 12 };
    constexpr std::size_t k_PaletteInstanceOffset{ 4 };
    // The log lists every (first, count) pair of a header up to k_ShortRegionList regions, and at most k_MaxDescribedRegions of those that differ otherwise.
    constexpr std::size_t k_ShortRegionList{ 6 };
    constexpr std::size_t k_MaxDescribedRegions{ 8 };

    struct MatrixRange
    {
        std::int32_t First{ 0 };
        std::int32_t Count{ 0 };
    };

    // return: The ranges of matrices the header of a palette gives: the instance mesh, then each region.
    // GR7: the bytes of a header the engine reads: the matrices, the regions, the instance mesh and the (first, count) of each region. The pairs after the last
    // region are left as the cache had them, so two palettes of the same meshes can differ there.
    auto UsedHeaderBytes(std::span<const std::uint8_t> header) -> std::size_t
    {
        if (header.size() < k_PaletteMatricesOffset) return 0;

        std::uint16_t regions{};
        std::memcpy(&regions, header.data() + sizeof(std::uint16_t), sizeof(regions));
        const std::size_t used{ k_PaletteRegionsOffset + static_cast<std::size_t>((std::min<std::int32_t>)(regions, k_MaxPaletteRegions)) * k_PaletteRegionBytes };
        return (std::min<std::size_t>)(used, k_PaletteMatricesOffset);
    }

    // Whether a palette has the header of a layout in the bytes the engine reads.
    auto IsSameHeader(std::span<const std::uint8_t> header, std::span<const std::uint8_t> palette) -> bool
    {
        const std::size_t used{ UsedHeaderBytes(header) };
        return used > 0 && palette.size() >= k_PaletteMatricesOffset && UsedHeaderBytes(palette) == used && std::memcmp(header.data(), palette.data(), used) == 0;
    }

    auto ReadRanges(std::span<const std::uint8_t> header) -> std::vector<MatrixRange>
    {
        std::vector<MatrixRange> ranges{};
        if (header.size() < k_PaletteMatricesOffset) return ranges;

        const auto word = [&header](std::size_t offset)
        {
            std::uint16_t value{};
            std::memcpy(&value, header.data() + offset, sizeof(value));
            return value;
        };

        if (word(k_PaletteInstanceOffset + sizeof(std::uint16_t)) > 0) ranges.push_back(MatrixRange{ .First = static_cast<std::int16_t>(word(k_PaletteInstanceOffset)), .Count = word(k_PaletteInstanceOffset + sizeof(std::uint16_t)) });

        const std::int32_t regions{ (std::min<std::int32_t>)(word(sizeof(std::uint16_t)), k_MaxPaletteRegions) };
        for (std::int32_t region{ 0 }; region < regions; ++region)
        {
            const std::size_t at{ k_PaletteRegionsOffset + static_cast<std::size_t>(region) * k_PaletteRegionBytes };
            ranges.push_back(MatrixRange{ .First = static_cast<std::int16_t>(word(at)), .Count = word(at + sizeof(std::uint16_t)) });
        }
        return ranges;
    }

    auto LoadMatrix(std::span<const std::uint8_t> palette, std::size_t index) -> std::array<float, k_SkinFloats>
    {
        std::array<float, k_SkinFloats> matrix{};
        std::memcpy(matrix.data(), palette.data() + k_PaletteMatricesOffset + (index * k_PaletteMatrixBytes), k_PaletteMatrixBytes);
        return matrix;
    }

    // return: Whether two floats are equal within a tolerance relative to their size (at least 1).
    auto IsNear(float first, float second) -> bool
    {
        return std::abs(first - second) <= k_SkinMatchTolerance * (std::max)({ 1.0f, std::abs(first), std::abs(second) });
    }

    auto IsSameMatrix(const std::array<float, k_SkinFloats>& first, const std::array<float, k_SkinFloats>& second) -> bool
    {
        for (std::size_t index{ 0 }; index < k_SkinFloats; ++index)
        {
            if (!IsNear(first[index], second[index])) return false;
        }
        return true;
    }

    auto IsPositionFloat(std::size_t index) -> bool
    {
        return std::ranges::find(k_PaletteTranslationFloats, index) != k_PaletteTranslationFloats.end();
    }

    // Reads bytes of the data a dir points to.
    auto ReadDir(const TargetSources& sources, std::uint32_t dir, std::size_t bytes, std::vector<std::byte>& output) -> bool
    {
        output.assign(bytes, std::byte{ 0 });
        if (bytes == 0) return true;

        const std::uintptr_t address{ sources.ResolveData(dir) };
        return address != 0 && sources.Read(address, output.data(), bytes);
    }

}

namespace Engine::Render::DrawCapture::System
{
    auto BuildPaletteLists(const ModeShape& shape) -> std::vector<PaletteList>
    {
        std::vector<PaletteList> lists{};
        lists.push_back(PaletteList{ .Mesh = -1, .Nodes = { 0 } });

        if (!shape.NodeMaps.empty())
        {
            for (std::size_t mesh{ 0 }; mesh < shape.NodeMaps.size(); ++mesh)
            {
                if (!shape.NodeMaps[mesh].empty()) lists.push_back(PaletteList{ .Mesh = static_cast<std::int32_t>(mesh), .Nodes = shape.NodeMaps[mesh] });
            }
            return lists;
        }

        for (std::size_t mesh{ 0 }; mesh < shape.RigidNodes.size(); ++mesh)
        {
            PaletteList list{ .Mesh = static_cast<std::int32_t>(mesh) };
            const std::int8_t rigid{ shape.RigidNodes[mesh] };
            if (rigid != -1)
            {
                if (rigid < 0 || static_cast<std::uint32_t>(rigid) >= shape.NodeCount) continue;
                list.Nodes.push_back(static_cast<std::uint8_t>(rigid));
            }
            else
            {
                for (std::uint32_t node{ 0 }; node < shape.NodeCount && node <= (std::numeric_limits<std::uint8_t>::max)(); ++node) list.Nodes.push_back(static_cast<std::uint8_t>(node));
            }
            if (!list.Nodes.empty()) lists.push_back(std::move(list));
        }
        return lists;
    }

    auto OrderPaletteLists(const std::vector<PaletteList>& lists) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> order{};
        for (std::uint32_t index{ 0 }; index < lists.size(); ++index)
        {
            const bool isRepeated{ std::ranges::any_of(order, [&](std::uint32_t kept) { return lists[kept].Nodes == lists[index].Nodes; }) };
            if (!isRepeated && !lists[index].Nodes.empty()) order.push_back(index);
        }

        std::ranges::stable_sort(order, [&](std::uint32_t first, std::uint32_t second) { return lists[first].Nodes.size() > lists[second].Nodes.size(); });
        return order;
    }

    auto ReadModeLayout(const TargetSources& sources, std::uint32_t tag) -> ModeLayout
    {
        ModeLayout mode{ .Tag = tag };
        if (tag == 0)
        {
            mode.Status = ModeStatus::NoTag;
            return mode;
        }

        mode.Status = ModeStatus::Unresolved;
        if (!sources.ResolveTag || !sources.ResolveData || !sources.Read) return mode;

        const std::uintptr_t address{ sources.ResolveTag(tag) };
        std::array<std::byte, k_ModeHeaderBytes> header{};
        if (address == 0 || !sources.Read(address, header.data(), header.size())) return mode;

        mode.Status = ModeStatus::BadMode;
        mode.Flags = Load<std::uint16_t>(header, k_ModeFlagsOffset);

        const BlockHeader regions{ LoadBlock(header, k_ModeRegionsOffset) };
        mode.RegionCount = static_cast<std::uint32_t>((std::max)(regions.Count, 0));

        const BlockHeader nodes{ LoadBlock(header, k_ModeNodesOffset) };
        const BlockHeader meshes{ LoadBlock(header, k_ModeMeshesOffset) };
        const BlockHeader maps{ LoadBlock(header, k_ModeNodeMapsOffset) };
        if (nodes.Count <= 0 || nodes.Count > static_cast<std::int32_t>(k_MaxModeNodes)) return mode;
        if (meshes.Count < 0 || meshes.Count > static_cast<std::int32_t>(k_MaxModeMeshes)) return mode;
        if (maps.Count < 0 || maps.Count > static_cast<std::int32_t>(k_MaxModeMeshes)) return mode;

        mode.NodeCount = static_cast<std::uint32_t>(nodes.Count);
        mode.MeshCount = static_cast<std::uint32_t>(meshes.Count);
        mode.HasNodeMaps = maps.Count > 0;

        std::vector<std::byte> bytes{};
        if (!ReadDir(sources, nodes.Dir, static_cast<std::size_t>(nodes.Count) * k_ModeNodeSize, bytes)) return mode;

        mode.Inverses.resize(mode.NodeCount);
        mode.Parents.resize(mode.NodeCount);
        mode.Names.resize(mode.NodeCount);
        for (std::size_t node{ 0 }; node < mode.NodeCount; ++node)
        {
            std::memcpy(&mode.Inverses[node], bytes.data() + (node * k_ModeNodeSize) + k_ModeNodeInverseOffset, sizeof(BoneMatrix));
            mode.Parents[node] = Load<std::int16_t>(bytes, (node * k_ModeNodeSize) + k_ModeNodeParentOffset);
            mode.Names[node] = Load<std::uint32_t>(bytes, (node * k_ModeNodeSize) + k_ModeNodeNameOffset);
        }

        ModeShape shape{ .NodeCount = mode.NodeCount };
        if (!ReadDir(sources, meshes.Dir, static_cast<std::size_t>(meshes.Count) * k_ModeMeshSize, bytes)) return mode;
        for (std::size_t mesh{ 0 }; mesh < mode.MeshCount; ++mesh)
        {
            mode.Meshes.push_back(ModeMeshInfo{ .VertexType = Load<std::uint8_t>(bytes, (mesh * k_ModeMeshSize) + k_ModeMeshVertexTypeOffset),
                .Flags = Load<std::uint16_t>(bytes, (mesh * k_ModeMeshSize) + k_ModeMeshFlagsOffset) });
        }
        for (std::size_t mesh{ 0 }; mesh < mode.MeshCount; ++mesh)
        {
            shape.RigidNodes.push_back(Load<std::int8_t>(bytes, (mesh * k_ModeMeshSize) + k_ModeMeshRigidNodeOffset));
        }

        std::vector<std::byte> entries{};
        if (!ReadDir(sources, maps.Dir, static_cast<std::size_t>(maps.Count) * k_ModeNodeMapSize, entries)) return mode;
        for (std::size_t map{ 0 }; map < static_cast<std::size_t>(maps.Count); ++map)
        {
            const std::size_t at{ map * k_ModeNodeMapSize };
            const std::int32_t count{ Load<std::int32_t>(entries, at) };
            if (count < 0 || count > static_cast<std::int32_t>(k_MaxModeNodes)) return mode;

            if (!ReadDir(sources, Load<std::uint32_t>(entries, at + k_ModeBlockDirOffset), static_cast<std::size_t>(count), bytes)) return mode;

            std::vector<std::uint8_t>& list{ shape.NodeMaps.emplace_back() };
            for (const std::byte node : bytes) list.push_back(static_cast<std::uint8_t>(node));
            if (std::ranges::any_of(list, [&](std::uint8_t node) { return node >= mode.NodeCount; })) return mode;
        }

        // The compression info is for the dump of the vertex format only: a block that does not read is left empty.
        const BlockHeader compression{ LoadBlock(header, k_ModeCompressionOffset) };
        if (compression.Count > 0 && compression.Count <= static_cast<std::int32_t>(k_MaxModeCompressions) &&
            ReadDir(sources, compression.Dir, static_cast<std::size_t>(compression.Count) * k_ModeCompressionSize, bytes))
        {
            for (std::size_t entry{ 0 }; entry < static_cast<std::size_t>(compression.Count); ++entry)
            {
                const std::size_t at{ entry * k_ModeCompressionSize };
                ModeCompression& kept{ mode.Compression.emplace_back() };
                kept.Flags = Load<std::uint16_t>(bytes, at);
                for (std::size_t value{ 0 }; value < kept.Position.size(); ++value) kept.Position[value] = Load<float>(bytes, at + k_ModeCompressionPositionOffset + (value * 4));
                for (std::size_t value{ 0 }; value < kept.Texcoord.size(); ++value) kept.Texcoord[value] = Load<float>(bytes, at + k_ModeCompressionTexcoordOffset + (value * 4));
            }
        }

        mode.Lists = BuildPaletteLists(shape);
        mode.MatchOrder = OrderPaletteLists(mode.Lists);
        mode.Status = ModeStatus::Ok;
        return mode;
    }


    auto ComposeSkin(const BoneMatrix& node, const BoneMatrix& inverse) -> std::array<float, 12>
    {
        // The vectors of the product are the ones of the inverse (B) taken through the rotation of the node (A): v = v.x * forward + v.y * left + v.z * up, one
        // vector of four lanes each (the fourth lane of every one is left over and never stored). The three loads of the rotation read the floats after them in the
        // node, which are inside it (the rotation is followed by the translation).
        const __m128 forward{ _mm_loadu_ps(node.Rotation.data()) };
        const __m128 left{ _mm_loadu_ps(node.Rotation.data() + 3) };
        const __m128 up{ _mm_loadu_ps(node.Rotation.data() + 6) };
        const auto rotate = [&](const float* vector) -> __m128
        {
            return _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_set1_ps(vector[0]), forward), _mm_mul_ps(_mm_set1_ps(vector[1]), left)), _mm_mul_ps(_mm_set1_ps(vector[2]), up));
        };

        const __m128 scale{ _mm_set1_ps(node.Scale * inverse.Scale) };
        __m128 columns[4]{ _mm_mul_ps(rotate(inverse.Rotation.data()), scale), _mm_mul_ps(rotate(inverse.Rotation.data() + 3), scale),
            _mm_mul_ps(rotate(inverse.Rotation.data() + 6), scale),
            _mm_add_ps(_mm_mul_ps(_mm_set1_ps(node.Scale), rotate(inverse.Translation.data())), _mm_set_ps(0.0f, node.Translation[2], node.Translation[1], node.Translation[0])) };

        // Row i is (f[i], l[i], u[i], p[i]).
        _MM_TRANSPOSE4_PS(columns[0], columns[1], columns[2], columns[3]);
        std::array<float, 12> matrix{};
        _mm_storeu_ps(matrix.data(), columns[0]);
        _mm_storeu_ps(matrix.data() + 4, columns[1]);
        _mm_storeu_ps(matrix.data() + 8, columns[2]);
        return matrix;
    }

    auto CountPaletteMatrices(std::span<const std::uint8_t> palette) -> std::uint32_t
    {
        if (palette.size() < k_PaletteMatricesOffset) return 0;

        std::int32_t matrices{ 0 };
        const std::vector<MatrixRange> ranges{ ReadRanges(palette.first(k_PaletteMatricesOffset)) };
        for (const MatrixRange& range : ranges)
        {
            if (range.First >= 0 && range.Count > 0) matrices = (std::max)(matrices, range.First + range.Count);
        }

        if (matrices == 0 && ranges.empty())
        {
            std::uint16_t count{};
            std::memcpy(&count, palette.data() + k_PaletteCountOffset, sizeof(count));
            matrices = count;
        }
        return static_cast<std::uint32_t>(matrices);
    }

    auto DeduceSkinLayout(std::span<const std::uint8_t> palette, std::span<const BoneMatrix> nodes, const ModeLayout& mode) -> GhostSkinLayout
    {
        GhostSkinLayout layout{ .NodeCount = static_cast<std::uint32_t>(nodes.size()) };
        const auto fail = [&layout](std::string reason) -> GhostSkinLayout
        {
            layout.IsValid = false;
            layout.Reason = std::move(reason);
            return layout;
        };

        if (mode.Status != Engine::Render::DrawCapture::Type::ModeStatus::Ok || mode.Inverses.size() != mode.NodeCount) return fail("the render model was not read");
        if (nodes.size() != mode.NodeCount) return fail(std::format("the ghost object has {} nodes and the render model {}", nodes.size(), mode.NodeCount));

        const std::uint32_t matrices{ CountPaletteMatrices(palette) };
        if (matrices == 0 || matrices > k_MaxPaletteMatrices) return fail(std::format("the header of the palette gives {} matrices", matrices));
        if (palette.size() < k_PaletteMatricesOffset + (static_cast<std::size_t>(matrices) * k_PaletteMatrixBytes)) return fail("the palette is smaller than its header says");

        layout.Matrices = matrices;
        layout.Header.assign(palette.begin(), palette.begin() + k_PaletteMatricesOffset);
        layout.Inverses = mode.Inverses;

        // The nodes each matrix equals.
        std::vector<std::array<float, k_SkinFloats>> skins{};
        skins.reserve(nodes.size());
        for (std::size_t node{ 0 }; node < nodes.size(); ++node) skins.push_back(ComposeSkin(nodes[node], mode.Inverses[node]));

        std::vector<std::vector<std::uint8_t>> candidates(matrices);
        for (std::uint32_t matrix{ 0 }; matrix < matrices; ++matrix)
        {
            const std::array<float, k_SkinFloats> loaded{ LoadMatrix(palette, matrix) };
            for (std::size_t node{ 0 }; node < skins.size(); ++node)
            {
                if (IsSameMatrix(loaded, skins[node])) candidates[matrix].push_back(static_cast<std::uint8_t>(node));
            }
        }

        const auto has = [](const std::vector<std::uint8_t>& list, std::uint8_t node) { return std::ranges::find(list, node) != list.end(); };

        // Nodes that did not move equal each other. A range of the header that only one list of the model fits gives the node of each of its matrices.
        for (const MatrixRange& range : ReadRanges(layout.Header))
        {
            if (range.First < 0 || range.Count <= 0 || static_cast<std::uint32_t>(range.First + range.Count) > matrices) continue;

            const std::vector<std::uint8_t>* fitting{ nullptr };
            bool isUnique{ true };
            for (const auto& list : mode.Lists)
            {
                if (list.Nodes.size() != static_cast<std::size_t>(range.Count)) continue;

                bool isFit{ true };
                for (std::size_t index{ 0 }; index < list.Nodes.size() && isFit; ++index) isFit = has(candidates[static_cast<std::size_t>(range.First) + index], list.Nodes[index]);
                if (!isFit) continue;

                if (fitting != nullptr && *fitting != list.Nodes) isUnique = false;
                if (fitting == nullptr) fitting = &list.Nodes;
            }

            if (fitting == nullptr || !isUnique) continue;
            for (std::size_t index{ 0 }; index < fitting->size(); ++index) candidates[static_cast<std::size_t>(range.First) + index] = { (*fitting)[index] };
        }

        // A matrix still shared: the first matrix is the node 0, and a model without node maps has the nodes in order.
        for (std::uint32_t matrix{ 0 }; matrix < matrices; ++matrix)
        {
            if (candidates[matrix].size() > 1 && matrix < nodes.size() && (matrix == 0 || !mode.HasNodeMaps) && has(candidates[matrix], static_cast<std::uint8_t>(matrix)))
            {
                candidates[matrix] = { static_cast<std::uint8_t>(matrix) };
            }
        }

        layout.Nodes.assign(matrices, 0);
        std::string reason{};
        std::vector<std::vector<std::uint8_t>> pending(matrices);
        bool isOnlyAmbiguous{ true };
        for (std::uint32_t matrix{ 0 }; matrix < matrices; ++matrix)
        {
            if (candidates[matrix].size() == 1)
            {
                layout.Nodes[matrix] = candidates[matrix].front();
                ++layout.Resolved;
                continue;
            }

            if (candidates[matrix].empty()) isOnlyAmbiguous = false;
            else
            {
                layout.Nodes[matrix] = candidates[matrix].front();
                pending[matrix] = candidates[matrix];
            }

            if (!reason.empty()) continue;
            reason = candidates[matrix].empty() ? std::format("matrix {} of {} is the skin matrix of no node", matrix, matrices)
                : std::format("matrix {} of {} equals {} nodes and the render model does not tell which", matrix, matrices, candidates[matrix].size());
        }

        // GR6 B0: the matrices that equal several nodes in this pose are told apart by the next poses.
        if (!reason.empty() && isOnlyAmbiguous)
        {
            layout.Pending = std::move(pending);
            layout.Poses = 1;
            reason += std::format(" (pose 1 of {})", k_SkinAmbiguityChecks);
        }

        layout.IsValid = reason.empty();
        layout.Reason = std::move(reason);
        return layout;
    }

    auto RefineSkinLayout(GhostSkinLayout& layout, std::span<const std::uint8_t> palette, std::span<const BoneMatrix> nodes) -> bool
    {
        if (layout.Pending.empty()) return true;
        if (nodes.size() != layout.NodeCount || layout.Inverses.size() != layout.NodeCount || layout.Pending.size() != layout.Matrices || layout.Nodes.size() != layout.Matrices ||
            palette.size() < k_PaletteMatricesOffset + (static_cast<std::size_t>(layout.Matrices) * k_PaletteMatrixBytes)) return false;

        std::vector<std::array<float, k_SkinFloats>> skins{};
        skins.reserve(nodes.size());
        for (std::size_t node{ 0 }; node < nodes.size(); ++node) skins.push_back(ComposeSkin(nodes[node], layout.Inverses[node]));

        // The refinement is made on copies, so a palette that does not fit leaves the layout as it was.
        std::vector<std::vector<std::uint8_t>> pending{ layout.Pending };
        std::vector<std::uint8_t> chosen{ layout.Nodes };
        std::uint32_t byPoses{ layout.ByPoses };
        std::uint32_t poseMatrix{ layout.PoseMatrix };
        const std::uint32_t poses{ layout.Poses + 1 };
        std::string reason{};
        for (std::uint32_t matrix{ 0 }; matrix < layout.Matrices; ++matrix)
        {
            std::vector<std::uint8_t>& list{ pending[matrix] };
            if (list.size() < 2) continue;

            const std::array<float, k_SkinFloats> loaded{ LoadMatrix(palette, matrix) };
            std::erase_if(list, [&](std::uint8_t node) { return node >= skins.size() || !IsSameMatrix(loaded, skins[node]); });
            if (list.empty()) return false;

            chosen[matrix] = list.front();
            if (list.size() == 1)
            {
                if (byPoses++ == 0) poseMatrix = matrix;
                list.clear();
                continue;
            }

            if (reason.empty()) reason = std::format("matrix {} of {} equals {} nodes in {} poses", matrix, layout.Matrices, list.size(), poses);
        }

        layout.Poses = poses;
        layout.ByPoses = byPoses;
        layout.PoseMatrix = poseMatrix;
        layout.Nodes = std::move(chosen);
        layout.Pending = std::move(pending);

        // Nodes that have the same skin matrix in every pose seen are the same for drawing: the first is taken.
        if (!reason.empty() && layout.Poses >= k_SkinAmbiguityChecks)
        {
            for (const std::vector<std::uint8_t>& list : layout.Pending) layout.EqualNodes += list.size() > 1 ? 1u : 0u;
            reason.clear();
        }

        if (!reason.empty())
        {
            layout.Reason = std::format("{} (pose {} of {})", reason, layout.Poses, k_SkinAmbiguityChecks);
            return true;
        }

        layout.Pending.clear();
        layout.Resolved = layout.Matrices;
        layout.IsValid = true;
        layout.Reason.clear();
        return true;
    }

    auto FitsSkinLayout(const GhostSkinLayout& layout, std::span<const std::uint8_t> palette) -> bool
    {
        return layout.IsValid && layout.Header.size() == k_PaletteMatricesOffset && palette.size() >= k_PaletteMatricesOffset + (static_cast<std::size_t>(layout.Matrices) * k_PaletteMatrixBytes) &&
            CountPaletteMatrices(palette) == layout.Matrices && IsSameHeader(layout.Header, palette);
    }

    auto FindSkinHeader(std::span<const GhostSkinEntry> entries, std::span<const std::uint8_t> palette) -> std::size_t
    {
        if (palette.size() < k_PaletteMatricesOffset) return k_NoSkinLayout;

        const std::uint32_t matrices{ CountPaletteMatrices(palette) };
        for (std::size_t index{ 0 }; index < entries.size(); ++index)
        {
            const GhostSkinLayout& layout{ entries[index].Layout };
            if (layout.Header.size() == k_PaletteMatricesOffset && layout.Matrices == matrices && IsSameHeader(layout.Header, palette)) return index;
        }
        return k_NoSkinLayout;
    }

    auto FindSkinLayout(std::span<const GhostSkinEntry> entries, std::span<const std::uint8_t> palette) -> std::size_t
    {
        for (std::size_t index{ 0 }; index < entries.size(); ++index)
        {
            if (FitsSkinLayout(entries[index].Layout, palette)) return index;
        }
        return k_NoSkinLayout;
    }

    auto DescribeSkinLayouts(std::span<const GhostSkinEntry> entries) -> std::string
    {
        std::string text{};
        std::vector<MatrixRange> first{};
        for (std::size_t index{ 0 }; index < entries.size(); ++index)
        {
            const GhostSkinEntry& entry{ entries[index] };
            const std::vector<MatrixRange> ranges{ ReadRanges(entry.Layout.Header) };
            if (index == 0) first = ranges;

            std::string pairs{};
            std::size_t shown{ 0 };
            for (std::size_t range{ 0 }; range < ranges.size(); ++range)
            {
                const bool isDifferent{ index > 0 && (range >= first.size() || ranges[range].First != first[range].First || ranges[range].Count != first[range].Count) };
                if (ranges.size() > k_ShortRegionList && !isDifferent) continue;
                if (shown++ == k_MaxDescribedRegions)
                {
                    pairs += " ...";
                    break;
                }
                pairs += std::format("{}{}:({},{})", pairs.empty() ? "" : " ", range, ranges[range].First, ranges[range].Count);
            }

            const char* state{ entry.Layout.IsValid ? "ok" : (entry.Layout.Pending.empty() ? "invalid" : "deducing") };
            text += std::format("{}layout {}: {} matrices, {} regions{}, {}, {} groups", text.empty() ? "" : "; ", index, entry.Layout.Matrices, ranges.size(),
                pairs.empty() ? std::string{} : std::format(" [{}]", pairs), state, entry.Groups);
        }
        return text;
    }

    auto BuildMemberPalette(const GhostSkinLayout& layout, std::span<const BoneMatrix> nodes, std::span<const std::uint8_t> lead, std::size_t offset, std::vector<std::uint8_t>& output) -> bool
    {
        const std::size_t size{ k_PaletteMatricesOffset + (static_cast<std::size_t>(layout.Matrices) * k_PaletteMatrixBytes) };
        if (!layout.IsValid || offset > lead.size() || lead.size() - offset < size) return false;

        output.resize(lead.size());
        if (offset > 0) std::memcpy(output.data(), lead.data(), offset);
        const std::size_t tail{ lead.size() - offset - size };
        if (tail > 0) std::memcpy(output.data() + offset + size, lead.data() + offset + size, tail);
        return BuildPaletteFromNodes(layout, nodes, std::span<std::uint8_t>{ output }.subspan(offset, size));
    }

    auto BuildPaletteFromNodes(const GhostSkinLayout& layout, std::span<const BoneMatrix> nodes, std::span<std::uint8_t> output) -> bool
    {
        if (!layout.IsValid || nodes.size() != layout.NodeCount || layout.Inverses.size() != layout.NodeCount || layout.Nodes.size() != layout.Matrices) return false;
        if (layout.Header.size() != k_PaletteMatricesOffset || output.size() != k_PaletteMatricesOffset + (static_cast<std::size_t>(layout.Matrices) * k_PaletteMatrixBytes)) return false;

        std::memcpy(output.data(), layout.Header.data(), layout.Header.size());

        // The skin matrix of a node is composed once, however many matrices use it: the next matrix of the node is a copy of the first.
        constexpr std::uint16_t k_NoMatrix{ (std::numeric_limits<std::uint16_t>::max)() };
        std::array<std::uint16_t, k_MaxPaletteMatrices + 1> firstOf{};
        firstOf.fill(k_NoMatrix);
        std::uint8_t* matrices{ output.data() + k_PaletteMatricesOffset };
        for (std::uint32_t matrix{ 0 }; matrix < layout.Matrices; ++matrix)
        {
            const std::uint8_t node{ layout.Nodes[matrix] };
            if (node >= nodes.size()) return false;

            std::uint8_t* at{ matrices + (static_cast<std::size_t>(matrix) * k_PaletteMatrixBytes) };
            if (firstOf[node] != k_NoMatrix)
            {
                std::memcpy(at, matrices + (static_cast<std::size_t>(firstOf[node]) * k_PaletteMatrixBytes), k_PaletteMatrixBytes);
                continue;
            }

            const std::array<float, k_SkinFloats> skin{ ComposeSkin(nodes[node], layout.Inverses[node]) };
            std::memcpy(at, skin.data(), k_PaletteMatrixBytes);
            firstOf[node] = static_cast<std::uint16_t>(matrix);
        }
        return true;
    }

    auto CompareSkinPalette(const GhostSkinLayout& layout, std::span<const BoneMatrix> nodes, std::span<const std::uint8_t> palette) -> GhostSkinCheck
    {
        GhostSkinCheck check{};
        std::vector<std::uint8_t> rebuilt(k_PaletteMatricesOffset + (static_cast<std::size_t>(layout.Matrices) * k_PaletteMatrixBytes), 0);
        if (palette.size() < rebuilt.size() || !BuildPaletteFromNodes(layout, nodes, rebuilt)) return check;

        check.Matrices = layout.Matrices;
        for (std::uint32_t matrix{ 0 }; matrix < layout.Matrices; ++matrix)
        {
            const std::array<float, k_SkinFloats> mine{ LoadMatrix(rebuilt, matrix) };
            const std::array<float, k_SkinFloats> theirs{ LoadMatrix(palette, matrix) };
            float worst{ 0.0f };
            for (std::size_t index{ 0 }; index < k_SkinFloats; ++index)
            {
                const float error{ std::abs(mine[index] - theirs[index]) };
                worst = (std::max)(worst, error);
                float& largest{ IsPositionFloat(index) ? check.PositionError : check.RotationError };
                largest = (std::max)(largest, error);
            }
            if (worst <= k_SkinCheckTolerance) ++check.Matched;
        }
        return check;
    }

    auto CheckGhostSkin(GhostSkinLayout& layout, const ModeLayout& mode, std::span<const BoneMatrix> nodes, std::span<const std::uint8_t> palette, GhostSkinReport& report) -> void
    {
        const std::uint32_t matrices{ CountPaletteMatrices(palette) };
        const bool isArmed{ !layout.Header.empty() };
        const bool isSame{ isArmed && layout.Matrices == matrices && layout.NodeCount == nodes.size() && IsSameHeader(layout.Header, palette) };
        if (!isSame)
        {
            // note: A layout that was not valid is deduced again with each object, the nodes of a pose that did not tell the matrices apart may do it in the next.
            if (isArmed) ++report.Rebuilds;
            layout = DeduceSkinLayout(palette, nodes, mode);
        }
        else if (!layout.IsValid && !layout.Pending.empty())
        {
            if (!RefineSkinLayout(layout, palette, nodes)) layout = DeduceSkinLayout(palette, nodes, mode);
        }
        else if (!layout.IsValid && layout.Resolved < layout.Matrices)
        {
            layout = DeduceSkinLayout(palette, nodes, mode);
        }

        ++report.Objects;
        report.Matrices = (std::max)(report.Matrices, matrices);
        report.Poses = layout.Poses;
        report.ByPoses = layout.ByPoses;
        report.PoseMatrix = layout.PoseMatrix;
        report.EqualNodes = layout.EqualNodes;
        if (!layout.IsValid)
        {
            report.Matched = report.Objects == 1 ? layout.Resolved : (std::min)(report.Matched, layout.Resolved);
            if (report.IsValid) report.Reason = layout.Reason;
            report.IsValid = false;
            return;
        }

        const GhostSkinCheck check{ CompareSkinPalette(layout, nodes, palette) };
        report.Matched = report.Objects == 1 ? check.Matched : (std::min)(report.Matched, check.Matched);
        report.RotationError = (std::max)(report.RotationError, check.RotationError);
        report.PositionError = (std::max)(report.PositionError, check.PositionError);
        if (check.Matched < check.Matrices && report.IsValid)
        {
            report.IsValid = false;
            report.Reason = std::format("{} matrices of {} differ from the engine by more than {}", check.Matrices - check.Matched, check.Matrices, k_SkinCheckTolerance);
        }
    }

}