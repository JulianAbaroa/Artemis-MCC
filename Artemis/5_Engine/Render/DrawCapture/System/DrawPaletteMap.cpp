module;

#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :PaletteMap;
import :Decision;

import Common.Engine.Type;
import Common.Math.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::System::MeasureEntry;

    using Engine::Render::DrawCapture::Type::CloneFrameCounts;
    using Engine::Render::DrawCapture::Type::DumpObject;
    using Engine::Render::DrawCapture::Type::DumpWrite;
    using Engine::Render::DrawCapture::Type::EntryMeasure;
    using Engine::Render::DrawCapture::Type::ObjectLinks;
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
    using Engine::Render::DrawCapture::Type::ReadLinksFunction;
    using Engine::Render::DrawCapture::Type::ReadTrace;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetReadPoint;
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
    using Engine::Render::DrawCapture::Type::k_CoverageDivisor;
    using Engine::Render::DrawCapture::Type::k_MatchBins;
    using Engine::Render::DrawCapture::Type::k_MatchRotation;
    using Engine::Render::DrawCapture::Type::k_MatchTranslation;
    using Engine::Render::DrawCapture::Type::k_MaxSetDepth;
    using Engine::Render::DrawCapture::Type::k_MaxSetObjects;
    using Engine::Render::DrawCapture::Type::k_MirrorMatchRotation;
    using Engine::Render::DrawCapture::Type::k_MirrorMatchTranslation;
    using Engine::Render::DrawCapture::Type::k_PaletteStride;

    // The nodes and the meshes a model may have (the interpolation slot holds at most 255 matrices).
    constexpr std::uint32_t k_MaxModeNodes{ 255 };
    constexpr std::uint32_t k_MaxModeMeshes{ 255 };

    // Elements of a float3x4 that are rotation times scale (the others of each row are the translation).
    constexpr std::array<std::size_t, 9> k_RotationElements{ 0, 1, 2, 4, 5, 6, 8, 9, 10 };
    constexpr std::array<std::size_t, 3> k_TranslationElements{ 3, 7, 11 };

    // A segment whose ends are this close (squared distance over the 12 elements) is a point.
    constexpr float k_DegenerateSegment{ 1.0e-12f };

    // Most siblings read in one chain of children: a chain longer than the set cannot be a real one.
    constexpr std::size_t k_MaxSiblingChain{ k_MaxSetObjects };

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

    struct Tolerance
    {
        float Translation{ 0.0f };
        float Rotation{ 0.0f };
    };

    // return: The tolerance of an object: the narrow one when the skins of its slot are the ends of the segment, the wide one when the mirror (one tick old) is all there is.
    auto ToleranceOf(const SetObject& object) -> Tolerance
    {
        return object.HasSlot ? Tolerance{ .Translation = k_MatchTranslation, .Rotation = k_MatchRotation } :
            Tolerance{ .Translation = k_MirrorMatchTranslation, .Rotation = k_MirrorMatchRotation };
    }

    // return: The two ends of the segment a node moves along: the skins of the slot, or the one of the mirror twice. Null when the node has no skin.
    auto SegmentOf(const SetObject& object, std::size_t node) -> std::pair<const SkinMatrix*, const SkinMatrix*>
    {
        if (object.HasSlot && node < object.SlotCurrent.size() && node < object.SlotPrevious.size()) return { &object.SlotCurrent[node], &object.SlotPrevious[node] };
        if (node < object.Skins.size()) return { &object.Skins[node], &object.Skins[node] };
        return { nullptr, nullptr };
    }

    auto Score(float translation, float rotation, const Tolerance& tolerance) -> float
    {
        return (std::max)(translation / tolerance.Translation, rotation / tolerance.Rotation);
    }

    // return: Whether an object can be matched against: its model was read and its skins computed.
    auto IsMatchable(const SetObject& object) -> bool
    {
        return object.IsSkinned && object.Mode != nullptr && object.Mode->Status == ModeStatus::Ok;
    }

    struct ListFit
    {
        bool IsFit{ false };
        float Translation{ 0.0f };
        float Rotation{ 0.0f };
    };

    // return: Whether every entry j of the palette is within the tolerance of the segment of node list[j] of the object, and the largest errors.
    auto FitList(const SetObject& object, const PaletteList& list, std::span<const std::byte> palette) -> ListFit
    {
        const Tolerance tolerance{ ToleranceOf(object) };
        ListFit fit{ .IsFit = true };
        for (std::size_t entry{ 0 }; entry < list.Nodes.size(); ++entry)
        {
            const auto [first, second] = SegmentOf(object, list.Nodes[entry]);
            if (first == nullptr) return ListFit{};

            const EntryMeasure measure{ MeasureEntry(palette, entry, *first, *second) };
            if (measure.Translation > tolerance.Translation || measure.Rotation > tolerance.Rotation) return ListFit{};
            fit.Translation = (std::max)(fit.Translation, measure.Translation);
            fit.Rotation = (std::max)(fit.Rotation, measure.Rotation);
        }
        return fit;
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

    auto CollectSetObjects(std::uint32_t root, const ReadLinksFunction& readLinks) -> std::size_t
    {
        std::vector<std::uint32_t> taken{};

        // Reads an object and takes it, then takes its children and theirs down to k_MaxSetDepth, each level along the chain of siblings.
        // return: The links of the object, none when it was not taken (a handle already taken, the cap, or not read).
        const std::function<std::optional<ObjectLinks>(std::uint32_t, std::size_t)> take = [&](std::uint32_t handle, std::size_t depth) -> std::optional<ObjectLinks>
        {
            if (taken.size() >= k_MaxSetObjects || handle == k_NoHandle || std::ranges::find(taken, handle) != taken.end()) return std::nullopt;

            const ObjectLinks links{ readLinks(handle) };
            if (!links.IsRead) return std::nullopt;

            taken.push_back(handle);
            std::uint32_t child{ depth < k_MaxSetDepth ? links.Child : k_NoHandle };
            for (std::size_t chain{ 0 }; chain < k_MaxSiblingChain; ++chain)
            {
                const std::optional<ObjectLinks> childLinks{ take(child, depth + 1) };
                if (!childLinks) break;
                child = childLinks->NextSibling;
            }
            return links;
        };

        take(root, 0);
        return taken.size();
    }

    auto ComputeObjectSkins(SetObject& object) -> void
    {
        object.IsSkinned = false;
        object.HasSlot = false;
        object.Skins.clear();
        object.SlotCurrent.clear();
        object.SlotPrevious.clear();
        if (object.Mode == nullptr || !object.Mirror.IsRead) return;

        object.IsSkinned = ComputeSkins(object.Mirror.Matrices, *object.Mode, object.Skins);
        if (!object.IsSkinned || !object.Mirror.HasSlot) return;

        object.HasSlot = ComputeSkins(object.Mirror.SlotCurrent, *object.Mode, object.SlotCurrent) && ComputeSkins(object.Mirror.SlotPrevious, *object.Mode, object.SlotPrevious);
        if (!object.HasSlot)
        {
            object.SlotCurrent.clear();
            object.SlotPrevious.clear();
        }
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

    auto MeasureEntry(std::span<const std::byte> palette, std::size_t entry, const SkinMatrix& first, const SkinMatrix& second) -> EntryMeasure
    {
        std::array<float, 12> values{};
        if ((entry + 1) * k_PaletteStride <= palette.size()) std::memcpy(values.data(), palette.data() + (entry * k_PaletteStride), k_PaletteStride);

        float lengthSquared{ 0.0f };
        float projection{ 0.0f };
        for (std::size_t element{ 0 }; element < values.size(); ++element)
        {
            const float step{ second.Values[element] - first.Values[element] };
            lengthSquared += step * step;
            projection += (values[element] - first.Values[element]) * step;
        }

        const float t{ lengthSquared > k_DegenerateSegment ? std::clamp(projection / lengthSquared, 0.0f, 1.0f) : 0.0f };
        const auto pointAt = [&](std::size_t element) { return first.Values[element] + (t * (second.Values[element] - first.Values[element])); };

        const float dx{ values[k_TranslationElements[0]] - pointAt(k_TranslationElements[0]) };
        const float dy{ values[k_TranslationElements[1]] - pointAt(k_TranslationElements[1]) };
        const float dz{ values[k_TranslationElements[2]] - pointAt(k_TranslationElements[2]) };

        float rotation{ 0.0f };
        for (const std::size_t element : k_RotationElements) rotation = (std::max)(rotation, std::fabs(values[element] - pointAt(element)));
        return EntryMeasure{ .T = t, .Translation = std::sqrt(dx * dx + dy * dy + dz * dz), .Rotation = rotation };
    }

    auto IsListCovered(std::size_t matrices, std::size_t byteWidth) -> bool
    {
        return matrices * k_PaletteStride > byteWidth / k_CoverageDivisor;
    }

    auto MatchPaletteSet(std::span<const SetObject> objects, std::span<const std::byte> palette) -> PaletteMatch
    {
        PaletteMatch best{};
        float bestScore{ 0.0f };
        const std::size_t whole{ palette.size() / k_PaletteStride };

        for (std::size_t object{ 0 }; object < objects.size(); ++object)
        {
            if (!IsMatchable(objects[object])) continue;

            const Tolerance tolerance{ ToleranceOf(objects[object]) };
            for (const std::uint32_t index : objects[object].Mode->MatchOrder)
            {
                const PaletteList& list{ objects[object].Mode->Lists[index] };
                if (list.Nodes.size() > whole) continue;

                // The lists go from the longest: once one covers too little of the palette, so do the rest.
                if (!IsListCovered(list.Nodes.size(), palette.size())) break;
                if (best.IsMatch && list.Nodes.size() < best.Count) break;

                const ListFit fit{ FitList(objects[object], list, palette) };
                if (!fit.IsFit) continue;

                const float score{ Score(fit.Translation, fit.Rotation, tolerance) };
                if (!best.IsMatch || list.Nodes.size() > best.Count || score < bestScore)
                {
                    best = PaletteMatch{ .IsMatch = true, .List = static_cast<std::int32_t>(index), .Count = static_cast<std::uint32_t>(list.Nodes.size()),
                        .TranslationError = fit.Translation, .RotationError = fit.Rotation, .Object = static_cast<std::int32_t>(object), .HasSlot = objects[object].HasSlot };
                    bestScore = score;
                }
            }
        }

        if (best.IsMatch) return best;

        // Told apart from "nothing matches": a short list that would have matched, which is what the coverage rule keeps out.
        for (const SetObject& object : objects)
        {
            if (!IsMatchable(object)) continue;
            for (const PaletteList& list : object.Mode->Lists)
            {
                if (list.Nodes.empty() || list.Nodes.size() > whole || IsListCovered(list.Nodes.size(), palette.size())) continue;
                if (FitList(object, list, palette).IsFit) return PaletteMatch{ .IsShortRejected = true };
            }
        }
        return best;
    }

    auto FindNearestSkin(std::span<const SetObject> objects, std::span<const std::byte> entry) -> NearestSkin
    {
        NearestSkin nearest{};
        if (entry.size() < k_PaletteStride) return nearest;

        for (std::size_t object{ 0 }; object < objects.size(); ++object)
        {
            if (!objects[object].IsSkinned) continue;

            const Tolerance tolerance{ ToleranceOf(objects[object]) };
            for (std::size_t node{ 0 }; node < objects[object].Skins.size(); ++node)
            {
                const auto [first, second] = SegmentOf(objects[object], node);
                const EntryMeasure measure{ MeasureEntry(entry, 0, *first, *second) };
                const float score{ Score(measure.Translation, measure.Rotation, tolerance) };
                if (nearest.Node < 0 || score < nearest.Error)
                {
                    nearest = NearestSkin{ .Object = static_cast<std::int32_t>(object), .Node = static_cast<std::int32_t>(node), .Error = score };
                }
            }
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
        if (!match.HasSlot) ++counts.MatchedWithoutSlot;
        if (match.Object >= 0 && static_cast<std::size_t>(match.Object) < counts.ObjectMatched.size()) ++counts.ObjectMatched[static_cast<std::size_t>(match.Object)];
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

    auto DescribeTargetReadPoint(TargetReadPoint point) -> std::string_view
    {
        switch (point)
        {
        case TargetReadPoint::Present: return "Present";
        case TargetReadPoint::FirstWrite: return "First palette write";
        }
        return "unknown";
    }

    auto FormatPaletteDump(const PaletteDump& dump) -> std::string
    {
        std::string text{};
        text += "REG2c.3 palette map (one frame)\n";
        text += std::format("read point: {}\n", DescribeTargetReadPoint(dump.ReadPoint));
        const auto traceRow = [&](std::string_view title, const ReadTrace& trace)
        {
            if (!trace.IsRead)
            {
                text += std::format("{} read: none\n", title);
                return;
            }
            text += std::format("{} read: object table {:#x} state bytes {} {} {} node 0 of the target {:.4f} {:.4f} {:.4f}\n", title, trace.Table, trace.State[0], trace.State[1],
                trace.State[2], trace.Node0[0], trace.Node0[1], trace.Node0[2]);
        };
        traceRow("Present", dump.Present);
        traceRow("Late", dump.Late);
        text += std::format("set used for the match: {}\n", dump.Late.IsRead ? "the late read" : "the read of Present");
        text += std::format("objects of the set: {} (the target first)\n", dump.Objects.size());

        for (std::size_t index{ 0 }; index < dump.Objects.size(); ++index)
        {
            const DumpObject& object{ dump.Objects[index] };
            const ModeLayout& mode{ object.Mode };
            text += std::format("object {} handle {:#x} mode tag {:#x} status {} flags {:#06x} nodes {} meshes {} node maps {} slot {}\n", index, object.Handle, mode.Tag,
                DescribeModeStatus(mode.Status), mode.Flags, mode.NodeCount, mode.MeshCount, mode.HasNodeMaps ? "yes" : "no", object.HasSlot ? "yes" : "no");
            text += "  palette lists (index, mesh, matrices, nodes):\n";
            for (std::size_t list{ 0 }; list < mode.Lists.size(); ++list)
            {
                text += std::format("    {} mesh {} c {}:", list, mode.Lists[list].Mesh, mode.Lists[list].Nodes.size());
                for (const std::uint8_t node : mode.Lists[list].Nodes) text += std::format(" {}", node);
                text += "\n";
            }
        }

        if (!dump.Objects.empty())
        {
            const DumpObject& target{ dump.Objects.front() };
            text += std::format("M[n] of the mirror of the target ({}):\n", target.Matrices.size());
            for (std::size_t node{ 0 }; node < target.Matrices.size(); ++node) text += std::format("  {} {}\n", node, FormatMatrix(target.Matrices[node]));

            text += std::format("Inv[n] of the model of the target ({}):\n", target.Mode.Inverses.size());
            for (std::size_t node{ 0 }; node < target.Mode.Inverses.size(); ++node) text += std::format("  {} {}\n", node, FormatMatrix(target.Mode.Inverses[node]));

            const auto skinRows = [&](std::string_view title, const std::vector<SkinMatrix>& skins)
            {
                text += std::format("{} ({}):\n", title, skins.size());
                for (std::size_t node{ 0 }; node < skins.size(); ++node)
                {
                    text += std::format("  {}", node);
                    for (const float value : skins[node].Values) text += std::format(" {:.4f}", value);
                    text += "\n";
                }
            };
            skinRows("S[n] = M[n] x Inv[n] of the mirror, float3x4 by rows", target.Skins);
            skinRows("Sa[n] of the slot, current frame", target.SlotCurrent);
            skinRows("Sb[n] of the slot, previous frame", target.SlotPrevious);
        }

        // The objects as the match sees them, for the nearest node over all of them.
        std::vector<SetObject> view{};
        for (const DumpObject& object : dump.Objects)
        {
            view.push_back(SetObject{ .Handle = object.Handle, .Mode = nullptr, .IsSkinned = !object.Skins.empty(), .HasSlot = object.HasSlot, .Skins = object.Skins,
                .SlotCurrent = object.SlotCurrent, .SlotPrevious = object.SlotPrevious });
        }

        text += std::format("writes near the set in the frame: {}\n", dump.Writes.size());
        for (std::size_t write{ 0 }; write < dump.Writes.size(); ++write)
        {
            const DumpWrite& item{ dump.Writes[write] };
            const std::string pass{ DescribePassMark(item.Pass) };
            text += std::format("write {} buffer {:#x} bytewidth {} k {} pass {}", write, item.Buffer, item.ByteWidth, item.Matrices, pass);

            const bool isListed{ item.Match.IsMatch && item.Match.Object >= 0 && static_cast<std::size_t>(item.Match.Object) < dump.Objects.size() &&
                item.Match.List >= 0 && static_cast<std::size_t>(item.Match.List) < dump.Objects[static_cast<std::size_t>(item.Match.Object)].Mode.Lists.size() };
            const DumpObject* owner{ isListed ? &dump.Objects[static_cast<std::size_t>(item.Match.Object)] : nullptr };
            if (owner != nullptr)
            {
                const std::int32_t mesh{ owner->Mode.Lists[static_cast<std::size_t>(item.Match.List)].Mesh };
                text += std::format(" object {} list {} (mesh {}) c {} {} max error translation {:.4f} rotation {:.4f}\n", item.Match.Object, item.Match.List, mesh, item.Match.Count,
                    item.Match.HasSlot ? "slot" : "mirror", item.Match.TranslationError, item.Match.RotationError);
            }
            else
            {
                text += item.Match.IsShortRejected ? " list none (a short list was rejected for covering too little)\n" : " list none\n";
            }

            for (std::uint32_t entry{ 0 }; entry < item.Matrices && (entry + 1) * k_PaletteStride <= item.Bytes.size(); ++entry)
            {
                const std::span<const std::byte> bytes{ item.Bytes.data() + (static_cast<std::size_t>(entry) * k_PaletteStride), k_PaletteStride };
                const NearestSkin nearest{ FindNearestSkin(view, bytes) };
                text += std::format("  entry {} nearest object {} node {} error {:.3f}", entry, nearest.Object, nearest.Node, nearest.Error);

                if (owner != nullptr && entry < item.Match.Count)
                {
                    const std::uint8_t expected{ owner->Mode.Lists[static_cast<std::size_t>(item.Match.List)].Nodes[entry] };
                    const SetObject& owned{ view[static_cast<std::size_t>(item.Match.Object)] };
                    const auto [first, second] = SegmentOf(owned, expected);
                    text += std::format(" list node {}", expected);
                    if (first != nullptr)
                    {
                        const EntryMeasure measure{ MeasureEntry(bytes, 0, *first, *second) };
                        text += std::format(" t {:.3f} translation {:.4f} rotation {:.4f}", measure.T, measure.Translation, measure.Rotation);
                    }
                    if (nearest.Object != item.Match.Object || nearest.Node != expected) text += " DIFFERENT";
                }
                else if (owner != nullptr)
                {
                    text += " (padding)";
                }
                text += "\n";
            }
        }
        return text;
    }
}