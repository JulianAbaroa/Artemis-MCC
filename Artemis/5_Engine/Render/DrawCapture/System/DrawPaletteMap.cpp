module Engine.Render.DrawCapture.System;
import :PaletteMap;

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

    using Engine::Render::DrawCapture::Type::AttachedMatch;
    using Engine::Render::DrawCapture::Type::EntryMeasure;
    using Engine::Render::DrawCapture::Type::ObjectLinks;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::PaletteMatch;
    using Engine::Render::DrawCapture::Type::ReadLinksFunction;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetSources;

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
    using Engine::Render::DrawCapture::Type::k_AttachedReach;
    using Engine::Render::DrawCapture::Type::k_CoverageDivisor;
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

    // A float3x4 whose 3x3 part has a determinant this small (a scale near 0) is not inverted.
    constexpr float k_MinDeterminant{ 1.0e-9f };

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

    auto ComposeSkins(const SkinMatrix& a, const SkinMatrix& b) -> SkinMatrix
    {
        SkinMatrix result{};
        for (std::size_t row{ 0 }; row < 3; ++row)
        {
            for (std::size_t column{ 0 }; column < 4; ++column)
            {
                float sum{ 0.0f };
                for (std::size_t k{ 0 }; k < 3; ++k) sum += a.Values[(row * 4) + k] * b.Values[(k * 4) + column];
                result.Values[(row * 4) + column] = sum;
            }
            result.Values[(row * 4) + 3] += a.Values[(row * 4) + 3];
        }
        return result;
    }

    auto InvertSkin(const SkinMatrix& skin) -> std::optional<SkinMatrix>
    {
        const auto at = [&skin](std::size_t row, std::size_t column) { return skin.Values[(row * 4) + column]; };

        const float determinant{ (at(0, 0) * ((at(1, 1) * at(2, 2)) - (at(1, 2) * at(2, 1)))) - (at(0, 1) * ((at(1, 0) * at(2, 2)) - (at(1, 2) * at(2, 0)))) +
            (at(0, 2) * ((at(1, 0) * at(2, 1)) - (at(1, 1) * at(2, 0)))) };
        if (std::abs(determinant) < k_MinDeterminant) return std::nullopt;

        // The inverse of the 3x3 part is its adjugate over the determinant, the translation is minus that inverse times the translation.
        const float scale{ 1.0f / determinant };
        SkinMatrix inverse{};
        for (std::size_t row{ 0 }; row < 3; ++row)
        {
            for (std::size_t column{ 0 }; column < 3; ++column)
            {
                const std::size_t r1{ (column + 1) % 3 };
                const std::size_t r2{ (column + 2) % 3 };
                const std::size_t c1{ (row + 1) % 3 };
                const std::size_t c2{ (row + 2) % 3 };
                inverse.Values[(row * 4) + column] = ((at(r1, c1) * at(r2, c2)) - (at(r1, c2) * at(r2, c1))) * scale;
            }
        }

        for (std::size_t row{ 0 }; row < 3; ++row)
        {
            float sum{ 0.0f };
            for (std::size_t k{ 0 }; k < 3; ++k) sum += inverse.Values[(row * 4) + k] * at(k, 3);
            inverse.Values[(row * 4) + 3] = -sum;
        }
        return inverse;
    }

    auto MatchAttachedPalette(std::span<const SetObject> objects, std::span<const std::byte> palette) -> AttachedMatch
    {
        if (palette.size() / k_PaletteStride != 1) return AttachedMatch{};

        SkinMatrix written{};
        std::memcpy(written.Values.data(), palette.data(), k_PaletteStride);

        AttachedMatch best{};
        float nearest{ k_AttachedReach };
        for (std::size_t object{ 0 }; object < objects.size(); ++object)
        {
            const SetObject& item{ objects[object] };
            if (!IsMatchable(item) || item.Mode->NodeCount != 1) continue;

            const SkinMatrix* skin{ SegmentOf(item, 0).first };
            if (skin == nullptr) continue;

            const float distance{ std::hypot(written.Values[3] - skin->Values[3], written.Values[7] - skin->Values[7], written.Values[11] - skin->Values[11]) };
            if (distance > nearest) continue;

            const std::optional<SkinMatrix> inverse{ InvertSkin(*skin) };
            if (!inverse) continue;

            nearest = distance;
            best = AttachedMatch{ .IsMatch = true, .Object = static_cast<std::int32_t>(object), .Local = ComposeSkins(*inverse, written), .Distance = distance,
                .Inverse = *inverse };
        }
        return best;
    }

    auto AttachPalette(std::span<std::byte> palette, const SkinMatrix& local) -> bool
    {
        if (palette.size() < k_PaletteStride) return false;

        SkinMatrix first{};
        std::memcpy(first.Values.data(), palette.data(), k_PaletteStride);
        const SkinMatrix attached{ ComposeSkins(first, local) };
        std::memcpy(palette.data(), attached.Values.data(), k_PaletteStride);
        return true;
    }
}