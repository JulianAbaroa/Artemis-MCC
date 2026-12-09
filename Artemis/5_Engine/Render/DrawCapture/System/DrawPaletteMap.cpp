module;

#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :PaletteMap;
import :Decision;

import Common.Math.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::CloneFrameCounts;
    using Engine::Render::DrawCapture::Type::DumpWrite;
    using Engine::Render::DrawCapture::Type::ListSummary;
    using Engine::Render::DrawCapture::Type::MatchTally;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::ModeSummary;
    using Engine::Render::DrawCapture::Type::NearestSkin;
    using Engine::Render::DrawCapture::Type::PaletteDump;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::PaletteMatch;
    using Engine::Render::DrawCapture::Type::PaletteSource;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetSources;

    using Engine::Render::DrawCapture::Type::k_ListSummaryMax;
    using Engine::Render::DrawCapture::Type::k_ModeBlockDirOffset;
    using Engine::Render::DrawCapture::Type::k_ModeFlagsOffset;
    using Engine::Render::DrawCapture::Type::k_ModeHeaderBytes;
    using Engine::Render::DrawCapture::Type::k_ModeMeshesOffset;
    using Engine::Render::DrawCapture::Type::k_ModeMeshRigidNodeOffset;
    using Engine::Render::DrawCapture::Type::k_ModeMeshSize;
    using Engine::Render::DrawCapture::Type::k_ModeNodeInverseOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodeMapSize;
    using Engine::Render::DrawCapture::Type::k_ModeNodeMapsOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodesOffset;
    using Engine::Render::DrawCapture::Type::k_ModeNodeSize;
    using Engine::Render::DrawCapture::Type::k_MatchBins;
    using Engine::Render::DrawCapture::Type::k_MatchRotation;
    using Engine::Render::DrawCapture::Type::k_MatchTranslation;
    using Engine::Render::DrawCapture::Type::k_PaletteStride;

    // The nodes and the meshes a model may have (the interpolation slot holds at most 255 matrices).
    constexpr std::uint32_t k_MaxModeNodes{ 255 };
    constexpr std::uint32_t k_MaxModeMeshes{ 255 };

    // Elements of a float3x4 that are rotation times scale (the others of each row are the translation).
    constexpr std::array<std::size_t, 9> k_RotationElements{ 0, 1, 2, 4, 5, 6, 8, 9, 10 };
    constexpr std::array<std::size_t, 3> k_TranslationElements{ 3, 7, 11 };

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

    // Reads bytes of the data a dir points to.
    auto ReadDir(const TargetSources& sources, std::uint32_t dir, std::size_t bytes, std::vector<std::byte>& output) -> bool
    {
        output.assign(bytes, std::byte{ 0 });
        if (bytes == 0) return true;

        const std::uintptr_t address{ sources.ResolveData(dir) };
        return address != 0 && sources.Read(address, output.data(), bytes);
    }

    // return: The distance of the translation and the largest difference of the rotation elements between a palette entry and a skin.
    auto Compare(std::span<const std::byte> palette, std::size_t entry, const SkinMatrix& skin) -> std::pair<float, float>
    {
        std::array<float, 12> values{};
        std::memcpy(values.data(), palette.data() + (entry * k_PaletteStride), k_PaletteStride);

        const float dx{ values[k_TranslationElements[0]] - skin.Values[k_TranslationElements[0]] };
        const float dy{ values[k_TranslationElements[1]] - skin.Values[k_TranslationElements[1]] };
        const float dz{ values[k_TranslationElements[2]] - skin.Values[k_TranslationElements[2]] };

        float rotation{ 0.0f };
        for (const std::size_t element : k_RotationElements) rotation = (std::max)(rotation, std::fabs(values[element] - skin.Values[element]));
        return { std::sqrt(dx * dx + dy * dy + dz * dz), rotation };
    }

    auto Score(float translation, float rotation) -> float
    {
        return (std::max)(translation / k_MatchTranslation, rotation / k_MatchRotation);
    }

    auto FormatMatrix(const BoneMatrix& matrix) -> std::string
    {
        const auto& r{ matrix.Rotation };
        return std::format("s {:.4f} f ({:.4f} {:.4f} {:.4f}) l ({:.4f} {:.4f} {:.4f}) u ({:.4f} {:.4f} {:.4f}) p ({:.4f} {:.4f} {:.4f})", matrix.Scale, r[0], r[1], r[2],
            r[3], r[4], r[5], r[6], r[7], r[8], matrix.Translation[0], matrix.Translation[1], matrix.Translation[2]);
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto ComputeSkin(const BoneMatrix& node, const BoneMatrix& inverse) -> SkinMatrix
    {
        const BoneMatrix& a{ node };
        const BoneMatrix& b{ inverse };

        const float scale{ a.Scale * b.Scale };

        // Row i of the rotation is the row i of the inverse times the rotation of the node.
        std::array<float, 9> rotation{};
        for (std::size_t row{ 0 }; row < 3; ++row)
        {
            for (std::size_t column{ 0 }; column < 3; ++column)
            {
                float sum{ 0.0f };
                for (std::size_t k{ 0 }; k < 3; ++k) sum += b.Rotation[(row * 3) + k] * a.Rotation[(k * 3) + column];
                rotation[(row * 3) + column] = sum;
            }
        }

        std::array<float, 3> position{};
        for (std::size_t column{ 0 }; column < 3; ++column)
        {
            float sum{ 0.0f };
            for (std::size_t k{ 0 }; k < 3; ++k) sum += b.Translation[k] * a.Rotation[(k * 3) + column];
            position[column] = (sum * a.Scale) + a.Translation[column];
        }

        SkinMatrix skin{};
        for (std::size_t row{ 0 }; row < 3; ++row)
        {
            for (std::size_t column{ 0 }; column < 3; ++column) skin.Values[(row * 4) + column] = rotation[(column * 3) + row] * scale;
            skin.Values[(row * 4) + 3] = position[row];
        }
        return skin;
    }

    auto ComputeSkins(std::span<const BoneMatrix> matrices, const ModeLayout& mode, std::vector<SkinMatrix>& output) -> bool
    {
        output.clear();
        if (mode.Status != ModeStatus::Ok || matrices.size() != mode.NodeCount || mode.Inverses.size() != mode.NodeCount) return false;

        output.reserve(matrices.size());
        for (std::size_t node{ 0 }; node < matrices.size(); ++node) output.push_back(ComputeSkin(matrices[node], mode.Inverses[node]));
        return true;
    }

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
        for (std::size_t node{ 0 }; node < mode.NodeCount; ++node)
        {
            std::memcpy(&mode.Inverses[node], bytes.data() + (node * k_ModeNodeSize) + k_ModeNodeInverseOffset, sizeof(BoneMatrix));
        }

        ModeShape shape{ .NodeCount = mode.NodeCount };
        if (!ReadDir(sources, meshes.Dir, static_cast<std::size_t>(meshes.Count) * k_ModeMeshSize, bytes)) return mode;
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

        mode.Lists = BuildPaletteLists(shape);
        mode.MatchOrder = OrderPaletteLists(mode.Lists);
        mode.Status = ModeStatus::Ok;
        return mode;
    }

    auto MatchPalette(const ModeLayout& mode, std::span<const SkinMatrix> skins, std::span<const std::byte> palette) -> PaletteMatch
    {
        PaletteMatch best{};
        float bestScore{ 0.0f };
        const std::size_t whole{ palette.size() / k_PaletteStride };

        for (const std::uint32_t index : mode.MatchOrder)
        {
            const std::vector<std::uint8_t>& nodes{ mode.Lists[index].Nodes };
            if (nodes.size() > whole) continue;
            if (best.IsMatch && nodes.size() < best.Count) break;

            float translation{ 0.0f };
            float rotation{ 0.0f };
            bool isMatch{ true };
            for (std::size_t entry{ 0 }; entry < nodes.size() && isMatch; ++entry)
            {
                if (nodes[entry] >= skins.size())
                {
                    isMatch = false;
                    break;
                }

                const auto [translationError, rotationError] = Compare(palette, entry, skins[nodes[entry]]);
                isMatch = translationError <= k_MatchTranslation && rotationError <= k_MatchRotation;
                translation = (std::max)(translation, translationError);
                rotation = (std::max)(rotation, rotationError);
            }
            if (!isMatch) continue;

            const float score{ Score(translation, rotation) };
            if (!best.IsMatch || score < bestScore)
            {
                best = PaletteMatch{ .IsMatch = true, .List = static_cast<std::int32_t>(index), .Count = static_cast<std::uint32_t>(nodes.size()),
                    .TranslationError = translation, .RotationError = rotation };
                bestScore = score;
            }
        }
        return best;
    }

    auto FindNearestSkin(std::span<const SkinMatrix> skins, std::span<const std::byte> entry) -> NearestSkin
    {
        NearestSkin nearest{};
        if (entry.size() < k_PaletteStride) return nearest;

        for (std::size_t node{ 0 }; node < skins.size(); ++node)
        {
            const auto [translation, rotation] = Compare(entry, 0, skins[node]);
            const float score{ Score(translation, rotation) };
            if (nearest.Node < 0 || score < nearest.Error) nearest = NearestSkin{ .Node = static_cast<std::int32_t>(node), .Error = score };
        }
        return nearest;
    }

    auto BuildMirrorPalette(std::span<const SkinMatrix> skins, const PaletteList& list, const Vec3& offset, std::span<const std::byte> shadow,
        std::span<std::byte> output) -> bool
    {
        const std::size_t used{ list.Nodes.size() * k_PaletteStride };
        if (list.Nodes.empty() || shadow.size() < used || output.size() < shadow.size()) return false;
        if (std::ranges::any_of(list.Nodes, [&](std::uint8_t node) { return node >= skins.size(); })) return false;

        std::memcpy(output.data(), shadow.data(), shadow.size());

        const std::array<float, 3> delta{ offset.X, offset.Y, offset.Z };
        for (std::size_t entry{ 0 }; entry < list.Nodes.size(); ++entry)
        {
            SkinMatrix skin{ skins[list.Nodes[entry]] };
            for (std::size_t axis{ 0 }; axis < k_TranslationElements.size(); ++axis) skin.Values[k_TranslationElements[axis]] += delta[axis];
            std::memcpy(output.data() + (entry * k_PaletteStride), skin.Values.data(), k_PaletteStride);
        }
        return true;
    }

    auto RecordMatch(CloneFrameCounts& counts, const PaletteMatch& match) -> void
    {
        ++counts.MatchedWrites;
        counts.MaxTranslationError = (std::max)(counts.MaxTranslationError, match.TranslationError);
        counts.MaxRotationError = (std::max)(counts.MaxRotationError, match.RotationError);
        counts.SumTranslationError += match.TranslationError;
        counts.SumRotationError += match.RotationError;

        for (MatchTally& tally : counts.Matched)
        {
            if (tally.Times == 0)
            {
                tally.Count = match.Count;
                tally.Times = 1;
                return;
            }
            if (tally.Count == match.Count)
            {
                ++tally.Times;
                return;
            }
        }
    }

    auto SummarizeMode(const ModeLayout& mode, std::uint32_t mirrorNodes) -> ModeSummary
    {
        ModeSummary summary{ .Status = mode.Status, .Tag = mode.Tag, .Flags = mode.Flags, .HasNodeMaps = mode.HasNodeMaps, .NodeCount = mode.NodeCount,
            .MirrorNodes = mirrorNodes, .MeshCount = mode.MeshCount };
        if (summary.Status == ModeStatus::Ok && mirrorNodes != mode.NodeCount) summary.Status = ModeStatus::NodeMismatch;

        for (const PaletteList& list : mode.Lists)
        {
            if (summary.Lists.size() >= k_ListSummaryMax) break;
            summary.Lists.push_back(ListSummary{ .Mesh = list.Mesh, .Count = static_cast<std::uint32_t>(list.Nodes.size()) });
        }
        return summary;
    }

    auto DescribeModeStatus(ModeStatus status) -> std::string_view
    {
        switch (status)
        {
        case ModeStatus::NotRead: return "not read";
        case ModeStatus::NoTag: return "the slot has no model tag";
        case ModeStatus::Unresolved: return "the model tag has no address";
        case ModeStatus::BadMode: return "the model does not read";
        case ModeStatus::NodeMismatch: return "the mirror has other nodes than the model";
        case ModeStatus::Ok: return "ok";
        }
        return "unknown";
    }

    auto DescribePaletteSource(PaletteSource source) -> std::string_view
    {
        switch (source)
        {
        case PaletteSource::Engine: return "Engine";
        case PaletteSource::Mirror: return "Mirror";
        }
        return "unknown";
    }

    auto FormatPaletteDump(const PaletteDump& dump) -> std::string
    {
        const ModeLayout& mode{ dump.Mode };
        std::string text{};
        text += "REG2c palette map (one frame)\n";
        text += std::format("mode tag {:#x} status {} flags {:#06x} nodes {} meshes {} node maps {}\n", mode.Tag, DescribeModeStatus(mode.Status), mode.Flags, mode.NodeCount,
            mode.MeshCount, mode.HasNodeMaps ? "yes" : "no");

        text += "palette lists (index, mesh, matrices, nodes):\n";
        for (std::size_t index{ 0 }; index < mode.Lists.size(); ++index)
        {
            const PaletteList& list{ mode.Lists[index] };
            text += std::format("  {} mesh {} c {}:", index, list.Mesh, list.Nodes.size());
            for (const std::uint8_t node : list.Nodes) text += std::format(" {}", node);
            text += "\n";
        }

        text += std::format("M[n] of the mirror ({}):\n", dump.Matrices.size());
        for (std::size_t node{ 0 }; node < dump.Matrices.size(); ++node) text += std::format("  {} {}\n", node, FormatMatrix(dump.Matrices[node]));

        text += std::format("Inv[n] of the model ({}):\n", mode.Inverses.size());
        for (std::size_t node{ 0 }; node < mode.Inverses.size(); ++node) text += std::format("  {} {}\n", node, FormatMatrix(mode.Inverses[node]));

        text += std::format("S[n] = M[n] x Inv[n], float3x4 by rows ({}):\n", dump.Skins.size());
        for (std::size_t node{ 0 }; node < dump.Skins.size(); ++node)
        {
            text += std::format("  {}", node);
            for (const float value : dump.Skins[node].Values) text += std::format(" {:.4f}", value);
            text += "\n";
        }

        text += std::format("writes near the target in the frame: {}\n", dump.Writes.size());
        for (std::size_t write{ 0 }; write < dump.Writes.size(); ++write)
        {
            const DumpWrite& item{ dump.Writes[write] };
            const std::string pass{ DescribePassMark(item.Pass) };
            text += std::format("write {} buffer {:#x} bytewidth {} k {} pass {}", write, item.Buffer, item.ByteWidth, item.Matrices, pass);
            if (item.Match.IsMatch)
            {
                const std::int32_t mesh{ item.Match.List >= 0 && static_cast<std::size_t>(item.Match.List) < mode.Lists.size() ? mode.Lists[item.Match.List].Mesh : -1 };
                text += std::format(" list {} (mesh {}) c {} max error translation {:.4f} rotation {:.4f}\n", item.Match.List, mesh, item.Match.Count, item.Match.TranslationError,
                    item.Match.RotationError);
            }
            else
            {
                text += " list none\n";
            }

            for (std::uint32_t entry{ 0 }; entry < item.Matrices && (entry + 1) * k_PaletteStride <= item.Bytes.size(); ++entry)
            {
                const std::span<const std::byte> bytes{ item.Bytes.data() + (static_cast<std::size_t>(entry) * k_PaletteStride), k_PaletteStride };
                const NearestSkin nearest{ FindNearestSkin(dump.Skins, bytes) };
                text += std::format("  entry {} nearest node {} error {:.3f}", entry, nearest.Node, nearest.Error);

                if (item.Match.IsMatch && entry < item.Match.Count)
                {
                    const std::uint8_t expected{ mode.Lists[item.Match.List].Nodes[entry] };
                    text += std::format(" list node {}{}", expected, expected == nearest.Node ? "" : " DIFFERENT");
                }
                else if (item.Match.IsMatch)
                {
                    text += " (padding)";
                }
                text += "\n";
            }
        }
        return text;
    }
}