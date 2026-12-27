#include <gtest/gtest.h>

#include <windows.h>
#include <d3d11_1.h>

import Blam.Layout.Object.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

#pragma comment(lib, "d3d11.lib")

// What is left of the draw clone (RE-G2b, DA0423, removed on 2026-12-12, A23 sec. 12) and of the draw recipe (removed on 2026-12-14, A24 sec. 13) that the
// capture and the engine path use: the vtable indices of the hooked methods and the model layout of RE-G2c (lists and model). The hooks of the real game have
// no test without MCC.

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Engine::Render::DrawCapture::System::BuildPaletteLists;
    using Engine::Render::DrawCapture::System::OrderPaletteLists;
    using Engine::Render::DrawCapture::System::ReadModeLayout;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::TargetSources;

    // return: The slot of a virtual method, read from the thunk that MSVC makes for a pointer to it ("mov rax,[rcx]; jmp [rax+disp]").
    template <typename Method>
    auto VirtualSlot(Method method) -> std::optional<std::size_t>
    {
        static_assert(sizeof(Method) == sizeof(void*));
        const std::uint8_t* code{ nullptr };
        std::memcpy(&code, &method, sizeof(code));

        // A jump of the incremental linker goes first.
        if (code[0] == 0xE9)
        {
            std::int32_t relative{};
            std::memcpy(&relative, code + 1, sizeof(relative));
            code += 5 + relative;
        }

        if (code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x01 || code[3] != 0xFF) return std::nullopt;
        if (code[4] == 0x20) return 0;
        if (code[4] == 0x60) return code[5] / 8;
        if (code[4] == 0xA0)
        {
            std::uint32_t displacement{};
            std::memcpy(&displacement, code + 5, sizeof(displacement));
            return displacement / 8;
        }
        return std::nullopt;
    }
}

TEST(DrawCloneTests, TheSlotsOfTheHookedMethodsAreTheOnesOfTheInterfaces)
{
    const std::optional<std::size_t> map{ VirtualSlot(&ID3D11DeviceContext::Map) };
    const std::optional<std::size_t> unmap{ VirtualSlot(&ID3D11DeviceContext::Unmap) };
    const std::optional<std::size_t> update{ VirtualSlot(&ID3D11DeviceContext::UpdateSubresource) };
    const std::optional<std::size_t> update1{ VirtualSlot(&ID3D11DeviceContext1::UpdateSubresource1) };
    const std::optional<std::size_t> drawIndexed{ VirtualSlot(&ID3D11DeviceContext::DrawIndexed) };
    const std::optional<std::size_t> createShader{ VirtualSlot(&ID3D11Device::CreateVertexShader) };
    const std::optional<std::size_t> createLayout{ VirtualSlot(&ID3D11Device::CreateInputLayout) };
    if (!map || !unmap || !update || !update1 || !drawIndexed || !createShader || !createLayout) GTEST_SKIP() << "The thunk of a virtual method does not have the expected code.";

    EXPECT_EQ(*drawIndexed, Engine::Render::DrawCapture::Type::k_DrawIndexedSlot);
    EXPECT_EQ(*map, Engine::Render::DrawCapture::Type::k_MapSlot);
    EXPECT_EQ(*unmap, Engine::Render::DrawCapture::Type::k_UnmapSlot);
    EXPECT_EQ(*update, Engine::Render::DrawCapture::Type::k_UpdateSubresourceSlot);
    EXPECT_EQ(*update1, Engine::Render::DrawCapture::Type::k_UpdateSubresource1Slot);
    EXPECT_EQ(*createShader, Engine::Render::DrawCapture::Type::k_CreateVertexShaderSlot);
    EXPECT_EQ(*createLayout, Engine::Render::DrawCapture::Type::k_CreateInputLayoutSlot);
    std::cout << "[ vtable   ] DrawIndexed " << *drawIndexed << ", Map " << *map << ", Unmap " << *unmap << ", UpdateSubresource " << *update << ", UpdateSubresource1 "
              << *update1 << "\n";
}

// RE-G2c (DA0424): the palette lists of a model and the model read from memory, which the engine path checks a template against.
namespace
{
    auto IdentityMatrix(float x, float y, float z) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { x, y, z } };
    }

    // The model of a target in memory as the engine keeps it: the header, the nodes with their inverse matrices, the meshes, the node maps and their lists of nodes.
    // The dirs are in units of 4 bytes from the start of the memory, which is what the fake functions of the sources resolve.
    struct FakeMode
    {
        std::vector<std::byte> Memory{ std::vector<std::byte>(0x4000) };
        std::size_t Next{ 0x100 };
        std::uint32_t Tag{ 0x1234 };

        template <typename T>
        auto PutValue(std::size_t offset, T value) -> void
        {
            std::memcpy(Memory.data() + offset, &value, sizeof(T));
        }

        auto Allocate(std::size_t bytes) -> std::size_t
        {
            const std::size_t at{ Next };
            Next += (bytes + 3) & ~static_cast<std::size_t>(3);
            return at;
        }

        auto PutBlock(std::size_t offset, std::size_t count, std::size_t elements) -> void
        {
            this->PutValue<std::int32_t>(offset, static_cast<std::int32_t>(count));
            this->PutValue<std::uint32_t>(offset + 4, static_cast<std::uint32_t>(elements / 4));
        }

        // param inverseStep: The inverse matrix of node n has its translation x at n times this.
        FakeMode(std::uint16_t flags, std::uint32_t nodes, const std::vector<std::int8_t>& rigid, const std::vector<std::vector<std::uint8_t>>& maps, float inverseStep = 0.0f)
        {
            this->PutValue<std::uint16_t>(0x04, flags);

            const std::size_t nodeAt{ this->Allocate(nodes * 0x60) };
            for (std::uint32_t node{ 0 }; node < nodes; ++node)
            {
                const BoneMatrix inverse{ IdentityMatrix(static_cast<float>(node) * inverseStep, 0.0f, 0.0f) };
                std::memcpy(Memory.data() + nodeAt + (node * 0x60) + 0x28, &inverse, sizeof(inverse));
            }
            this->PutBlock(0x30, nodes, nodeAt);

            const std::size_t meshAt{ this->Allocate(rigid.size() * 0x5C) };
            for (std::size_t mesh{ 0 }; mesh < rigid.size(); ++mesh) this->PutValue<std::int8_t>(meshAt + (mesh * 0x5C) + 0x2E, rigid[mesh]);
            this->PutBlock(0x68, rigid.size(), meshAt);

            const std::size_t mapAt{ this->Allocate(maps.size() * 0x0C) };
            for (std::size_t map{ 0 }; map < maps.size(); ++map)
            {
                const std::size_t listAt{ this->Allocate(maps[map].size()) };
                if (!maps[map].empty()) std::memcpy(Memory.data() + listAt, maps[map].data(), maps[map].size());
                this->PutBlock(mapAt + (map * 0x0C), maps[map].size(), listAt);
            }
            this->PutBlock(0xB0, maps.size(), mapAt);
        }

        FakeMode(const FakeMode&) = delete;
        auto operator=(const FakeMode&) -> FakeMode& = delete;

        auto Sources() -> TargetSources
        {
            TargetSources sources{};
            sources.ResolveTag = [this](std::uint32_t tag) -> std::uintptr_t { return tag == Tag ? reinterpret_cast<std::uintptr_t>(Memory.data()) : 0; };
            sources.ResolveData = [this](std::uint32_t dir) -> std::uintptr_t { return reinterpret_cast<std::uintptr_t>(Memory.data()) + (static_cast<std::size_t>(dir) * 4); };
            sources.Read = [this](std::uintptr_t address, void* destination, std::size_t bytes)
            {
                const std::uintptr_t base{ reinterpret_cast<std::uintptr_t>(Memory.data()) };
                if (address < base || address + bytes > base + Memory.size()) return false;
                std::memcpy(destination, reinterpret_cast<const void*>(address), bytes);
                return true;
            };
            return sources;
        }
    };
}

TEST(DrawCloneTests, ThePaletteListsOfAModelAreTheRigidNodeAllTheNodesOrTheNodeMapOfEachMesh)
{
    // No node maps: a rigid mesh is its node alone, the others have all the nodes, a rigid node out of range gives no list. The list of node 0 is always first.
    const std::vector<PaletteList> plain{ BuildPaletteLists(ModeShape{ .NodeCount = 3, .RigidNodes = { -1, 2, 9 } }) };
    ASSERT_EQ(plain.size(), 3u);
    EXPECT_EQ(plain[0].Mesh, -1);
    EXPECT_EQ(plain[0].Nodes, (std::vector<std::uint8_t>{ 0 }));
    EXPECT_EQ(plain[1].Mesh, 0);
    EXPECT_EQ(plain[1].Nodes, (std::vector<std::uint8_t>{ 0, 1, 2 }));
    EXPECT_EQ(plain[2].Mesh, 1);
    EXPECT_EQ(plain[2].Nodes, (std::vector<std::uint8_t>{ 2 }));

    // With node maps: the map of each mesh, in order, and the meshes without nodes give nothing.
    const std::vector<PaletteList> mapped{ BuildPaletteLists(ModeShape{ .NodeCount = 8, .RigidNodes = { -1, -1, -1 }, .NodeMaps = { { 0, 4, 5 }, {}, { 7 } } }) };
    ASSERT_EQ(mapped.size(), 3u);
    EXPECT_EQ(mapped[1].Mesh, 0);
    EXPECT_EQ(mapped[1].Nodes, (std::vector<std::uint8_t>{ 0, 4, 5 }));
    EXPECT_EQ(mapped[2].Mesh, 2);

    // The order to try: most matrices first, the repeated lists out.
    const std::vector<PaletteList> lists{ PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } }, PaletteList{ .Mesh = 1, .Nodes = { 0 } },
        PaletteList{ .Mesh = 2, .Nodes = { 3, 4, 5 } }, PaletteList{ .Mesh = 3, .Nodes = { 1, 2 } } };
    EXPECT_EQ(OrderPaletteLists(lists), (std::vector<std::uint32_t>{ 3, 1, 0 }));
}

TEST(DrawCloneTests, TheVertexTypeFlagsAndCompressionInfoOfTheModelAreRead)
{
    // GR9a: the meshes give their vertex type and flags, and the compression info block (at 0x74) its flags and bounds.
    FakeMode mode{ 0x0000, 3, { -1, 2 }, {} };
    std::uint32_t meshDir{ 0 };
    std::memcpy(&meshDir, mode.Memory.data() + 0x68 + 4, sizeof(meshDir));
    const std::size_t meshAt{ static_cast<std::size_t>(meshDir) * 4 };
    mode.PutValue<std::uint16_t>(meshAt + 0x2C, 0x0100);
    mode.PutValue<std::uint8_t>(meshAt + 0x2F, 2);
    mode.PutValue<std::uint16_t>(meshAt + 0x5C + 0x2C, 0x0201);
    mode.PutValue<std::uint8_t>(meshAt + 0x5C + 0x2F, 1);

    const std::size_t compressionAt{ mode.Allocate(2 * 0x34) };
    for (std::size_t entry{ 0 }; entry < 2; ++entry)
    {
        const std::size_t at{ compressionAt + (entry * 0x34) };
        mode.PutValue<std::uint16_t>(at, static_cast<std::uint16_t>(entry + 1));
        for (std::size_t value{ 0 }; value < 6; ++value) mode.PutValue<float>(at + 4 + (value * 4), static_cast<float>(entry * 10 + value) - 2.5f);
        for (std::size_t value{ 0 }; value < 4; ++value) mode.PutValue<float>(at + 0x1C + (value * 4), static_cast<float>(value) * 0.25f);
    }
    mode.PutBlock(0x74, 2, compressionAt);

    const ModeLayout read{ ReadModeLayout(mode.Sources(), mode.Tag) };
    ASSERT_EQ(read.Status, ModeStatus::Ok);
    ASSERT_EQ(read.Meshes.size(), 2u);
    EXPECT_EQ(read.Meshes[0].VertexType, 2);
    EXPECT_EQ(read.Meshes[0].Flags, 0x0100);
    EXPECT_EQ(read.Meshes[1].VertexType, 1);
    EXPECT_EQ(read.Meshes[1].Flags, 0x0201);
    ASSERT_EQ(read.Compression.size(), 2u);
    EXPECT_EQ(read.Compression[0].Flags, 1);
    EXPECT_EQ(read.Compression[1].Flags, 2);
    EXPECT_FLOAT_EQ(read.Compression[0].Position[0], -2.5f);
    EXPECT_FLOAT_EQ(read.Compression[1].Position[5], 12.5f);
    EXPECT_FLOAT_EQ(read.Compression[1].Texcoord[3], 0.75f);

    // No block (the usual fake) gives none, and a model without the block still reads.
    FakeMode plain{ 0x0000, 3, { -1 }, {} };
    EXPECT_TRUE(ReadModeLayout(plain.Sources(), plain.Tag).Compression.empty());
}

TEST(DrawCloneTests, TheModelIsReadFromMemoryWithItsListsAndInverses)
{
    FakeMode plain{ 0x0000, 3, { -1, 2 }, {}, 0.25f };
    plain.PutValue<std::int32_t>(0x0C, 5);
    const ModeLayout mode{ ReadModeLayout(plain.Sources(), plain.Tag) };
    ASSERT_EQ(mode.Status, ModeStatus::Ok);
    EXPECT_EQ(mode.RegionCount, 5u);
    EXPECT_EQ(mode.NodeCount, 3u);
    EXPECT_EQ(mode.MeshCount, 2u);
    EXPECT_FALSE(mode.HasNodeMaps);
    ASSERT_EQ(mode.Inverses.size(), 3u);
    EXPECT_FLOAT_EQ(mode.Inverses[2].Translation[0], 0.5f);
    EXPECT_FLOAT_EQ(mode.Inverses[2].Scale, 1.0f);
    ASSERT_EQ(mode.Lists.size(), 3u);
    EXPECT_EQ(mode.Lists[1].Nodes, (std::vector<std::uint8_t>{ 0, 1, 2 }));
    EXPECT_EQ(mode.Lists[2].Nodes, (std::vector<std::uint8_t>{ 2 }));

    FakeMode mapped{ 0x0004, 3, { -1, -1 }, { { 1, 2 }, { 0 } } };
    const ModeLayout withMaps{ ReadModeLayout(mapped.Sources(), mapped.Tag) };
    ASSERT_EQ(withMaps.Status, ModeStatus::Ok);
    EXPECT_TRUE(withMaps.HasNodeMaps);
    EXPECT_EQ(withMaps.Flags, 0x0004u);
    ASSERT_EQ(withMaps.Lists.size(), 3u);
    EXPECT_EQ(withMaps.Lists[1].Nodes, (std::vector<std::uint8_t>{ 1, 2 }));
    EXPECT_EQ(withMaps.MatchOrder, (std::vector<std::uint32_t>{ 1, 0 }));

    // What does not read: no tag, a tag without address, no functions, a node of a map out of range, a model without nodes.
    EXPECT_EQ(ReadModeLayout(mapped.Sources(), 0).Status, ModeStatus::NoTag);
    EXPECT_EQ(ReadModeLayout(mapped.Sources(), 0x4321).Status, ModeStatus::Unresolved);
    EXPECT_EQ(ReadModeLayout(TargetSources{}, mapped.Tag).Status, ModeStatus::Unresolved);
    FakeMode outOfRange{ 0x0004, 3, { -1 }, { { 1, 3 } } };
    EXPECT_EQ(ReadModeLayout(outOfRange.Sources(), outOfRange.Tag).Status, ModeStatus::BadMode);
    FakeMode empty{ 0x0000, 0, {}, {} };
    EXPECT_EQ(ReadModeLayout(empty.Sources(), empty.Tag).Status, ModeStatus::BadMode);
}
