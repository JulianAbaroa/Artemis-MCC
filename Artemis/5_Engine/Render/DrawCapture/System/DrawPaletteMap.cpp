module Engine.Render.DrawCapture.System;
import :PaletteMap;

import Blam.Layout.Object.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteList;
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

}