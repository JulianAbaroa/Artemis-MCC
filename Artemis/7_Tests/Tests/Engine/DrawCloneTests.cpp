#include <gtest/gtest.h>

#include <windows.h>
#include <d3d11_1.h>

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Puppet.Type;
import Blam.Layout.Object.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

#pragma comment(lib, "d3d11.lib")

// What is left of the draw clone (RE-G2b, D423, removed on 2026-12-12, A23 sec. 12) that the recipe and the ghosts use: the offset and caps of the ghosts, the
// ranged bind, the vtable indices of the hooked methods, and the palette map of RE-G2c (skins, lists, model, match, set). The hooks of the real game have no
// test without MCC.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Engine::Render::DrawCapture::System::AttachPalette;
    using Engine::Render::DrawCapture::System::BuildMirrorPalette;
    using Engine::Render::DrawCapture::System::BuildPaletteLists;
    using Engine::Render::DrawCapture::System::ComposeSkins;
    using Engine::Render::DrawCapture::System::ComputeSkin;
    using Engine::Render::DrawCapture::System::ComputeSkins;
    using Engine::Render::DrawCapture::System::CollectSetObjects;
    using Engine::Render::DrawCapture::System::ComputeObjectSkins;
    using Engine::Render::DrawCapture::System::InvertSkin;
    using Engine::Render::DrawCapture::System::IsListCovered;
    using Engine::Render::DrawCapture::System::MatchAttachedPalette;
    using Engine::Render::DrawCapture::System::MatchPaletteSet;
    using Engine::Render::DrawCapture::System::MeasureEntry;
    using Engine::Render::DrawCapture::System::OrderPaletteLists;
    using Engine::Render::DrawCapture::System::ReadModeLayout;
    using Engine::Render::DrawCapture::System::ClampCloneCount;
    using Engine::Render::DrawCapture::System::CountAllowedClones;
    using Engine::Render::DrawCapture::System::CloneOffset;
    using Engine::Render::DrawCapture::System::NeedsRangedBind;
    using Engine::Render::DrawCapture::Type::AttachedMatch;
    using Engine::Render::DrawCapture::Type::EntryMeasure;
    using Engine::Render::DrawCapture::Type::ObjectLinks;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::PaletteMatch;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetSources;
    using Engine::Render::DrawCapture::Type::k_MaxCloneDraws;
    using Engine::Render::DrawCapture::Type::k_MaxClones;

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

TEST(DrawCloneTests, TheOffsetOfCloneIIsITimesTheOffsetAndTheCountIsClamped)
{
    const Vec3 third{ CloneOffset(Vec3{ .X = 1.0f, .Y = 0.0f, .Z = -0.5f }, 3) };
    EXPECT_FLOAT_EQ(third.X, 3.0f);
    EXPECT_FLOAT_EQ(third.Y, 0.0f);
    EXPECT_FLOAT_EQ(third.Z, -1.5f);

    EXPECT_EQ(ClampCloneCount(0), 1u);
    EXPECT_EQ(ClampCloneCount(7), 7u);
    EXPECT_EQ(ClampCloneCount(1000), k_MaxClones);
    EXPECT_EQ(k_MaxClones, 256u);
}

TEST(DrawCloneTests, TheDrawsOfAFrameHaveACap)
{
    EXPECT_EQ(CountAllowedClones(0, 64), 64u);
    EXPECT_EQ(CountAllowedClones(k_MaxCloneDraws - 10, 64), 10u);
    EXPECT_EQ(CountAllowedClones(k_MaxCloneDraws, 1), 0u);
    EXPECT_EQ(CountAllowedClones(k_MaxCloneDraws + 5, 1), 0u);
    EXPECT_EQ(k_MaxCloneDraws, 32768u);
}

TEST(DrawCloneTests, OnlyABindingWithAnOffsetOrFewerConstantsIsRestoredWithTheRangedMethod)
{
    EXPECT_FALSE(NeedsRangedBind(0, 12, 192));
    EXPECT_FALSE(NeedsRangedBind(0, 4096, 192));
    EXPECT_FALSE(NeedsRangedBind(0, 0, 192));
    EXPECT_TRUE(NeedsRangedBind(16, 16, 960));
    EXPECT_TRUE(NeedsRangedBind(0, 4, 192));
}

TEST(DrawCloneTests, TheSlotsOfTheHookedMethodsAreTheOnesOfTheInterfaces)
{
    const std::optional<std::size_t> map{ VirtualSlot(&ID3D11DeviceContext::Map) };
    const std::optional<std::size_t> unmap{ VirtualSlot(&ID3D11DeviceContext::Unmap) };
    const std::optional<std::size_t> update{ VirtualSlot(&ID3D11DeviceContext::UpdateSubresource) };
    const std::optional<std::size_t> update1{ VirtualSlot(&ID3D11DeviceContext1::UpdateSubresource1) };
    const std::optional<std::size_t> drawIndexed{ VirtualSlot(&ID3D11DeviceContext::DrawIndexed) };
    if (!map || !unmap || !update || !update1 || !drawIndexed) GTEST_SKIP() << "The thunk of a virtual method does not have the expected code.";

    EXPECT_EQ(*drawIndexed, Engine::Render::DrawCapture::Type::k_DrawIndexedSlot);
    EXPECT_EQ(*map, Engine::Render::DrawCapture::Type::k_MapSlot);
    EXPECT_EQ(*unmap, Engine::Render::DrawCapture::Type::k_UnmapSlot);
    EXPECT_EQ(*update, Engine::Render::DrawCapture::Type::k_UpdateSubresourceSlot);
    EXPECT_EQ(*update1, Engine::Render::DrawCapture::Type::k_UpdateSubresource1Slot);
    std::cout << "[ vtable   ] DrawIndexed " << *drawIndexed << ", Map " << *map << ", Unmap " << *unmap << ", UpdateSubresource " << *update << ", UpdateSubresource1 "
              << *update1 << "\n";
}

// RE-G2c (D424): the palette of the clone from matrices of our own. The skin of a node, the palette lists of a model, the model read from memory, the match of
// a palette by content and the palette built from the skins.
namespace
{
    auto IdentityMatrix(float x, float y, float z) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { x, y, z } };
    }

    auto Skin(float x, float y, float z) -> SkinMatrix
    {
        return SkinMatrix{ .Values = { 1.0f, 0.0f, 0.0f, x, 0.0f, 1.0f, 0.0f, y, 0.0f, 0.0f, 1.0f, z } };
    }

    // The skins one after the other as the engine writes them, then padding matrices of zeros.
    auto SkinBytes(const std::vector<SkinMatrix>& skins, std::size_t padding = 0) -> std::vector<std::byte>
    {
        std::vector<std::byte> bytes((skins.size() + padding) * 48, std::byte{ 0 });
        for (std::size_t index{ 0 }; index < skins.size(); ++index) std::memcpy(bytes.data() + (index * 48), skins[index].Values.data(), 48);
        return bytes;
    }

    auto MakeMode(std::uint32_t nodes, std::vector<PaletteList> lists) -> ModeLayout
    {
        ModeLayout mode{ .Status = ModeStatus::Ok, .Tag = 1, .NodeCount = nodes, .Lists = std::move(lists) };
        mode.MatchOrder = OrderPaletteLists(mode.Lists);
        return mode;
    }

    // An object of the set that has only the skins of its mirror (no slot) and the model.
    auto MirrorObject(const ModeLayout& mode, const std::vector<SkinMatrix>& skins) -> SetObject
    {
        return SetObject{ .Handle = 0x10005, .Mode = &mode, .IsSkinned = true, .Skins = skins };
    }

    // return: The match of a palette against one object with the skins of the mirror.
    auto MatchPalette(const ModeLayout& mode, const std::vector<SkinMatrix>& skins, std::span<const std::byte> palette) -> PaletteMatch
    {
        const SetObject object{ MirrorObject(mode, skins) };
        return MatchPaletteSet(std::span<const SetObject>{ &object, 1 }, palette);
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

TEST(DrawCloneTests, TheSkinOfANodeIsTheProductOfItsMatrixAndItsInverseWrittenByRows)
{
    EXPECT_EQ(ComputeSkin(IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f)).Values, Skin(0.0f, 0.0f, 0.0f).Values);
    EXPECT_EQ(ComputeSkin(IdentityMatrix(5.0f, 6.0f, 7.0f), IdentityMatrix(0.0f, 0.0f, 0.0f)).Values, Skin(5.0f, 6.0f, 7.0f).Values);

    // By hand: the node has scale 2, a quarter turn (forward (0, 1, 0), left (-1, 0, 0), up (0, 0, 1)) and position (10, 0, 0). The inverse has scale 0.25, no
    // rotation and position (1, 2, 3). Scale 2 * 0.25 = 0.5. Translation = 2 * ((1, 2, 3) times the rotation = (-2, 1, 3)) + (10, 0, 0) = (6, 2, 6).
    const BoneMatrix node{ .Scale = 2.0f, .Rotation = { 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { 10.0f, 0.0f, 0.0f } };
    BoneMatrix inverse{ IdentityMatrix(1.0f, 2.0f, 3.0f) };
    inverse.Scale = 0.25f;

    const std::array<float, 12> expected{ 0.0f, -0.5f, 0.0f, 6.0f, 0.5f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.5f, 6.0f };
    const SkinMatrix skin{ ComputeSkin(node, inverse) };
    for (std::size_t element{ 0 }; element < expected.size(); ++element) EXPECT_NEAR(skin.Values[element], expected[element], 1.0e-5f) << element;

    // Two quarter turns make a half turn: the rotation of the inverse is applied first.
    const BoneMatrix turn{ .Scale = 1.0f, .Rotation = { 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { 0.0f, 0.0f, 0.0f } };
    const SkinMatrix half{ ComputeSkin(turn, turn) };
    const std::array<float, 12> halfExpected{ -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
    for (std::size_t element{ 0 }; element < halfExpected.size(); ++element) EXPECT_NEAR(half.Values[element], halfExpected[element], 1.0e-5f) << element;
}

TEST(DrawCloneTests, TheSkinsNeedAMirrorWithTheNodesOfTheModel)
{
    ModeLayout mode{ MakeMode(3, { PaletteList{ .Mesh = -1, .Nodes = { 0 } } }) };
    mode.Inverses = { IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f) };

    std::vector<SkinMatrix> skins{};
    const std::vector<BoneMatrix> three{ IdentityMatrix(1.0f, 0.0f, 0.0f), IdentityMatrix(2.0f, 0.0f, 0.0f), IdentityMatrix(3.0f, 0.0f, 0.0f) };
    ASSERT_TRUE(ComputeSkins(three, mode, skins));
    ASSERT_EQ(skins.size(), 3u);
    EXPECT_FLOAT_EQ(skins[2].Values[3], 3.0f);

    // A mirror of another size: no skins.
    const std::vector<BoneMatrix> four{ three[0], three[1], three[2], three[2] };
    EXPECT_FALSE(ComputeSkins(four, mode, skins));
    EXPECT_TRUE(skins.empty());

    // A model that was not read gives no skins.
    mode.Status = ModeStatus::BadMode;
    EXPECT_FALSE(ComputeSkins(three, mode, skins));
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

TEST(DrawCloneTests, TheModelIsReadFromMemoryWithItsListsAndInverses)
{
    FakeMode plain{ 0x0000, 3, { -1, 2 }, {}, 0.25f };
    const ModeLayout mode{ ReadModeLayout(plain.Sources(), plain.Tag) };
    ASSERT_EQ(mode.Status, ModeStatus::Ok);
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

TEST(DrawCloneTests, APaletteMatchesTheLongestListWhoseEntriesAreTheSkinsAndTheTolerancesAreThoseOfTheTask)
{
    // Skins of nodes 0..3 along x, and node 4 almost where node 1 is.
    const std::vector<SkinMatrix> skins{ Skin(0.0f, 0.0f, 0.0f), Skin(1.0f, 0.0f, 0.0f), Skin(2.0f, 0.0f, 0.0f), Skin(3.0f, 0.0f, 0.0f), Skin(1.1f, 0.0f, 0.0f) };
    const ModeLayout mode{ MakeMode(5, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2, 3 } }, PaletteList{ .Mesh = 1, .Nodes = { 1, 2 } },
        PaletteList{ .Mesh = 2, .Nodes = { 4, 2 } } }) };

    // Exact, with padding after the three matrices: the list of three, with no error.
    PaletteMatch match{ MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2], skins[3] }, 2)) };
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.List, 1);
    EXPECT_EQ(match.Count, 3u);
    EXPECT_FLOAT_EQ(match.TranslationError, 0.0f);
    EXPECT_FLOAT_EQ(match.RotationError, 0.0f);

    // Inside the tolerance (0.2 wu, 0.05 in an element): still the list of three, and the errors are the largest ones.
    SkinMatrix inside{ skins[2] };
    inside.Values[3] += 0.2f;
    inside.Values[1] += 0.05f;
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], inside, skins[3] }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 3u);
    EXPECT_NEAR(match.TranslationError, 0.2f, 1.0e-4f);
    EXPECT_NEAR(match.RotationError, 0.05f, 1.0e-4f);

    // One entry out of the translation tolerance (0.4) or of the rotation one (0.1): the list of three fails and the one of two wins.
    SkinMatrix outside{ skins[3] };
    outside.Values[3] += 0.4f;
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2], outside }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 2u);
    SkinMatrix turned{ skins[3] };
    turned.Values[5] += 0.1f;
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2], turned }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 2u);

    // A palette of two matrices cannot match the list of three (k < c is not tried).
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2] }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 2u);

    // Nothing in common with the lists, and a palette smaller than one matrix.
    EXPECT_FALSE(MatchPalette(mode, skins, SkinBytes({ Skin(9.0f, 9.0f, 9.0f), Skin(9.0f, 9.0f, 9.0f) })).IsMatch);
    EXPECT_FALSE(MatchPalette(mode, skins, std::span<const std::byte>{}).IsMatch);

    // The same length in two lists: the smaller error wins. Node 4 is 0.1 from node 1.
    EXPECT_EQ(MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2] })).List, 2);
    EXPECT_EQ(MatchPalette(mode, skins, SkinBytes({ skins[4], skins[2] })).List, 3);
}

TEST(DrawCloneTests, ThePaletteOfTheMirrorHasTheSkinsMovedAndTheShadowPaddingUntouched)
{
    const std::vector<SkinMatrix> skins{ Skin(0.0f, 0.0f, 0.0f), Skin(1.0f, 2.0f, 3.0f), Skin(4.0f, 5.0f, 6.0f) };
    const PaletteList list{ .Mesh = 0, .Nodes = { 2, 1 } };

    // A shadow of 2 matrices and 16 bytes of padding, with a pattern.
    std::vector<std::byte> shadow(2 * 48 + 16);
    for (std::size_t i{ 0 }; i < shadow.size(); ++i) shadow[i] = static_cast<std::byte>(0xA0 + (i % 7));

    std::vector<std::byte> output(4096, std::byte{ 0xEE });
    ASSERT_TRUE(BuildMirrorPalette(skins, list, Vec3{ .X = 1.0f, .Y = 10.0f, .Z = 100.0f }, shadow, output));

    std::array<float, 12> first{};
    std::array<float, 12> second{};
    std::memcpy(first.data(), output.data(), 48);
    std::memcpy(second.data(), output.data() + 48, 48);
    EXPECT_FLOAT_EQ(first[3], 5.0f);
    EXPECT_FLOAT_EQ(first[7], 15.0f);
    EXPECT_FLOAT_EQ(first[11], 106.0f);
    EXPECT_FLOAT_EQ(first[0], 1.0f);
    EXPECT_FLOAT_EQ(second[3], 2.0f);
    EXPECT_FLOAT_EQ(second[7], 12.0f);
    EXPECT_FLOAT_EQ(second[11], 103.0f);
    EXPECT_EQ(std::memcmp(output.data() + 96, shadow.data() + 96, 16), 0);
    EXPECT_EQ(output[112], std::byte{ 0xEE });

    // The list does not fit the shadow, the output or the skins: nothing is written.
    std::vector<std::byte> tiny(64, std::byte{ 0 });
    EXPECT_FALSE(BuildMirrorPalette(skins, list, Vec3{}, shadow, tiny));
    EXPECT_FALSE(BuildMirrorPalette(skins, PaletteList{ .Nodes = { 1, 2, 1 } }, Vec3{}, shadow, output));
    EXPECT_FALSE(BuildMirrorPalette(skins, PaletteList{ .Nodes = { 1, 7 } }, Vec3{}, shadow, output));
    EXPECT_FALSE(BuildMirrorPalette(skins, PaletteList{}, Vec3{}, shadow, output));
}

// RE-G2c.2: the match against the segment of the slot, the coverage of the lists, the set of the target and its children and the skins of each object.
TEST(DrawCloneTests, AnEntryIsMeasuredAgainstTheSegmentBetweenTwoSkinsWithItsFractionClampedAndAZeroLengthSegmentIsAPoint)
{
    const SkinMatrix first{ Skin(0.0f, 0.0f, 0.0f) };
    const SkinMatrix second{ Skin(10.0f, 0.0f, 0.0f) };

    // Inside: t is the projection and the distance is the one to that point.
    EntryMeasure inside{ MeasureEntry(SkinBytes({ Skin(4.0f, 0.5f, 0.0f) }), 0, first, second) };
    EXPECT_NEAR(inside.T, 0.4f, 1.0e-5f);
    EXPECT_NEAR(inside.Translation, 0.5f, 1.0e-5f);
    EXPECT_NEAR(inside.Rotation, 0.0f, 1.0e-6f);

    // Before the first end and past the second: t is clamped and the distance is to the end.
    const EntryMeasure before{ MeasureEntry(SkinBytes({ Skin(-5.0f, 0.0f, 0.0f) }), 0, first, second) };
    EXPECT_FLOAT_EQ(before.T, 0.0f);
    EXPECT_NEAR(before.Translation, 5.0f, 1.0e-5f);
    const EntryMeasure past{ MeasureEntry(SkinBytes({ Skin(15.0f, 0.0f, 0.0f) }), 0, first, second) };
    EXPECT_FLOAT_EQ(past.T, 1.0f);
    EXPECT_NEAR(past.Translation, 5.0f, 1.0e-5f);

    // An entry other than the first of the palette, and an element of the rotation that is off.
    SkinMatrix turned{ Skin(6.0f, 0.0f, 0.0f) };
    turned.Values[5] += 0.02f;
    const EntryMeasure second_entry{ MeasureEntry(SkinBytes({ Skin(9.0f, 9.0f, 9.0f), turned }), 1, first, second) };
    EXPECT_NEAR(second_entry.T, 0.6f, 1.0e-5f);
    EXPECT_NEAR(second_entry.Translation, 0.0f, 1.0e-5f);
    EXPECT_NEAR(second_entry.Rotation, 0.02f, 1.0e-5f);

    // A segment of zero length is a point: t is 0 and the distance is the one to the point.
    const EntryMeasure point{ MeasureEntry(SkinBytes({ Skin(3.0f, 4.0f, 0.0f) }), 0, first, first) };
    EXPECT_FLOAT_EQ(point.T, 0.0f);
    EXPECT_NEAR(point.Translation, 5.0f, 1.0e-5f);
}

TEST(DrawCloneTests, AListOnlyCoversAPaletteWhenItHasMoreThanHalfOfItsBytes)
{
    // 3360 bytes (70 matrices) take lists of 36 to 70, 2048 (42) take 22 to 42, and the 64 of a single matrix take the list of one.
    EXPECT_FALSE(IsListCovered(35, 3360));
    EXPECT_TRUE(IsListCovered(36, 3360));
    EXPECT_TRUE(IsListCovered(70, 3360));
    EXPECT_FALSE(IsListCovered(1, 2048));
    EXPECT_FALSE(IsListCovered(21, 2048));
    EXPECT_TRUE(IsListCovered(22, 2048));
    EXPECT_TRUE(IsListCovered(1, 64));
    EXPECT_TRUE(IsListCovered(5, 256));
    EXPECT_FALSE(IsListCovered(2, 256));
}

TEST(DrawCloneTests, AShortListThatWouldMatchIsRejectedAndToldApartFromNothingMatching)
{
    const std::vector<SkinMatrix> skins{ Skin(0.0f, 0.0f, 0.0f), Skin(1.0f, 0.0f, 0.0f), Skin(2.0f, 0.0f, 0.0f), Skin(3.0f, 0.0f, 0.0f) };
    const ModeLayout mode{ MakeMode(4, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2, 3 } } }) };

    // The skin of node 0 followed by five matrices of padding: the list of one node fits its first entry but covers a sixth of the palette.
    PaletteMatch match{ MatchPalette(mode, skins, SkinBytes({ skins[0] }, 5)) };
    EXPECT_FALSE(match.IsMatch);
    EXPECT_TRUE(match.IsShortRejected);

    // Nothing in common with any list: no match and nothing was rejected.
    match = MatchPalette(mode, skins, SkinBytes({ Skin(9.0f, 9.0f, 9.0f) }, 5));
    EXPECT_FALSE(match.IsMatch);
    EXPECT_FALSE(match.IsShortRejected);

    // A palette of one matrix is covered by the list of one.
    match = MatchPalette(mode, skins, SkinBytes({ skins[0] }));
    EXPECT_TRUE(match.IsMatch);
    EXPECT_FALSE(match.IsShortRejected);
}

TEST(DrawCloneTests, APaletteMatchesTheListOfAnyObjectOfTheSetAndAnObjectWithoutSkinsIsNotTried)
{
    // Two objects with their own skins: A along x at y 0, B along x at y 5.
    std::vector<SkinMatrix> a{};
    std::vector<SkinMatrix> b{};
    for (std::size_t node{ 0 }; node < 5; ++node)
    {
        a.push_back(Skin(static_cast<float>(node), 0.0f, 0.0f));
        b.push_back(Skin(static_cast<float>(node), 5.0f, 0.0f));
    }
    const ModeLayout modeA{ MakeMode(5, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } } }) };
    const ModeLayout modeB{ MakeMode(5, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 1, .Nodes = { 3, 4 } } }) };
    std::vector<SetObject> set{ MirrorObject(modeA, a), MirrorObject(modeB, b) };

    PaletteMatch match{ MatchPaletteSet(set, SkinBytes({ b[3], b[4] })) };
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Object, 1);
    EXPECT_EQ(match.List, 1);
    EXPECT_EQ(match.Count, 2u);
    EXPECT_FALSE(match.HasSlot);

    match = MatchPaletteSet(set, SkinBytes({ a[1], a[2] }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Object, 0);

    // The first entry of one object and the second of another is the palette of none.
    EXPECT_FALSE(MatchPaletteSet(set, SkinBytes({ b[3], a[2] })).IsMatch);

    // An object that is not skinned (its model did not read) is skipped, and its list does not match.
    set[0].IsSkinned = false;
    EXPECT_FALSE(MatchPaletteSet(set, SkinBytes({ a[1], a[2] })).IsMatch);
    set[0].IsSkinned = true;
    set[0].Mode = nullptr;
    EXPECT_FALSE(MatchPaletteSet(set, SkinBytes({ a[1], a[2] })).IsMatch);
}

TEST(DrawCloneTests, WithASlotTheTolerancesAreNarrowAndTheEntryMayBeAnywhereOnTheSegmentWithoutOneTheyAreWide)
{
    std::vector<SkinMatrix> current{};
    std::vector<SkinMatrix> previous{};
    std::vector<SkinMatrix> mirror{};
    for (std::size_t node{ 0 }; node < 3; ++node)
    {
        current.push_back(Skin(static_cast<float>(node) + 1.0f, 0.0f, 0.0f));
        previous.push_back(Skin(static_cast<float>(node), 0.0f, 0.0f));
        mirror.push_back(Skin(static_cast<float>(node) + 0.5f, 0.0f, 0.0f));
    }
    const ModeLayout mode{ MakeMode(3, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } } }) };
    SetObject slot{ MirrorObject(mode, mirror) };
    slot.HasSlot = true;
    slot.SlotCurrent = current;
    slot.SlotPrevious = previous;

    // Halfway along the segment of each node: the entries are far from the skins of the ends but on the segment.
    PaletteMatch match{ MatchPaletteSet(std::span<const SetObject>{ &slot, 1 }, SkinBytes({ Skin(1.5f, 0.0f, 0.0f), Skin(2.5f, 0.0f, 0.0f) })) };
    ASSERT_TRUE(match.IsMatch);
    EXPECT_TRUE(match.HasSlot);
    EXPECT_NEAR(match.TranslationError, 0.0f, 1.0e-5f);

    // 0.05 off the segment: out with the narrow tolerance (0.03), in without a slot (0.30).
    const std::vector<std::byte> off{ SkinBytes({ Skin(1.5f, 0.05f, 0.0f), Skin(2.5f, 0.0f, 0.0f) }) };
    EXPECT_FALSE(MatchPaletteSet(std::span<const SetObject>{ &slot, 1 }, off).IsMatch);

    SetObject wide{ MirrorObject(mode, mirror) };
    match = MatchPaletteSet(std::span<const SetObject>{ &wide, 1 }, SkinBytes({ Skin(1.5f, 0.05f, 0.0f), Skin(2.5f, 0.0f, 0.0f) }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_FALSE(match.HasSlot);
    EXPECT_NEAR(match.TranslationError, 0.05f, 1.0e-5f);

    // Within 0.03 of the segment but not of the mirror (the mirror is at 1.5 and 2.5 here, so the entries at 1.0 and 2.0 are 0.5 away from it): the slot takes them.
    EXPECT_TRUE(MatchPaletteSet(std::span<const SetObject>{ &slot, 1 }, SkinBytes({ Skin(1.0f, 0.02f, 0.0f), Skin(2.0f, 0.0f, 0.0f) })).IsMatch);
    EXPECT_FALSE(MatchPaletteSet(std::span<const SetObject>{ &wide, 1 }, SkinBytes({ Skin(1.0f, 0.02f, 0.0f), Skin(2.0f, 0.0f, 0.0f) })).IsMatch);
}

TEST(DrawCloneTests, TheSetIsTheTargetAndItsChildrenDownToTwoLevelsWithACapAndEachHandleOnce)
{
    std::map<std::uint32_t, ObjectLinks> links{};
    std::vector<std::uint32_t> asked{};
    const auto read = [&](std::uint32_t handle)
    {
        asked.push_back(handle);
        const auto found{ links.find(handle) };
        return found == links.end() ? ObjectLinks{} : found->second;
    };

    // 1 has the children 2 and 3, 3 has the child 4, 4 has 5 (a third level, left out). 2 has a sibling chain that ends.
    links[1] = ObjectLinks{ .IsRead = true, .Child = 2 };
    links[2] = ObjectLinks{ .IsRead = true, .NextSibling = 3 };
    links[3] = ObjectLinks{ .IsRead = true, .Child = 4 };
    links[4] = ObjectLinks{ .IsRead = true, .Child = 5 };
    links[5] = ObjectLinks{ .IsRead = true };
    EXPECT_EQ(CollectSetObjects(1, read), 4u);
    EXPECT_EQ(asked, (std::vector<std::uint32_t>{ 1, 2, 3, 4 }));

    // The target alone, and a target that does not read: its children are not asked.
    links[1].Child = k_NoHandle;
    asked.clear();
    EXPECT_EQ(CollectSetObjects(1, read), 1u);
    links[1] = ObjectLinks{ .IsRead = false, .Child = 2 };
    asked.clear();
    EXPECT_EQ(CollectSetObjects(1, read), 0u);
    EXPECT_EQ(asked, (std::vector<std::uint32_t>{ 1 }));
    EXPECT_EQ(CollectSetObjects(k_NoHandle, read), 0u);

    // A child that does not read ends the chain.
    links[1] = ObjectLinks{ .IsRead = true, .Child = 2 };
    links[2] = ObjectLinks{ .IsRead = false, .NextSibling = 3 };
    EXPECT_EQ(CollectSetObjects(1, read), 1u);

    // Twelve children: the set stops at eight objects. A chain that loops takes each handle once.
    links.clear();
    links[1] = ObjectLinks{ .IsRead = true, .Child = 10 };
    for (std::uint32_t child{ 10 }; child < 22; ++child) links[child] = ObjectLinks{ .IsRead = true, .NextSibling = child + 1 };
    EXPECT_EQ(CollectSetObjects(1, read), 8u);

    links.clear();
    links[1] = ObjectLinks{ .IsRead = true, .Child = 2 };
    links[2] = ObjectLinks{ .IsRead = true, .Child = 1, .NextSibling = 3 };
    links[3] = ObjectLinks{ .IsRead = true, .NextSibling = 2 };
    EXPECT_EQ(CollectSetObjects(1, read), 3u);
}

TEST(DrawCloneTests, TheSkinsOfAnObjectNeedItsModelAndTheSlotNeedsAsManyMatricesAsTheModelHasNodes)
{
    ModeLayout mode{ MakeMode(3, { PaletteList{ .Nodes = { 0 } } }) };
    mode.Inverses = { IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f) };

    const std::vector<BoneMatrix> three{ IdentityMatrix(1.0f, 0.0f, 0.0f), IdentityMatrix(2.0f, 0.0f, 0.0f), IdentityMatrix(3.0f, 0.0f, 0.0f) };
    const std::vector<BoneMatrix> moved{ IdentityMatrix(1.5f, 0.0f, 0.0f), IdentityMatrix(2.5f, 0.0f, 0.0f), IdentityMatrix(3.5f, 0.0f, 0.0f) };
    SetObject object{};
    object.Mode = &mode;
    object.Mirror.IsRead = true;
    object.Mirror.Matrices = three;
    object.Mirror.HasSlot = true;
    object.Mirror.SlotCurrent = moved;
    object.Mirror.SlotPrevious = three;

    ComputeObjectSkins(object);
    EXPECT_TRUE(object.IsSkinned);
    EXPECT_TRUE(object.HasSlot);
    ASSERT_EQ(object.SlotCurrent.size(), 3u);
    EXPECT_FLOAT_EQ(object.SlotCurrent[2].Values[3], 3.5f);
    EXPECT_FLOAT_EQ(object.SlotPrevious[2].Values[3], 3.0f);
    EXPECT_FLOAT_EQ(object.Skins[0].Values[3], 1.0f);

    // A slot with other matrices than the model has nodes is no slot, the mirror still gives the skins.
    object.Mirror.SlotPrevious.pop_back();
    ComputeObjectSkins(object);
    EXPECT_TRUE(object.IsSkinned);
    EXPECT_FALSE(object.HasSlot);
    EXPECT_TRUE(object.SlotCurrent.empty());

    // Without the slot, with a mirror of other nodes, a model that was not read, and no model.
    object.Mirror.HasSlot = false;
    ComputeObjectSkins(object);
    EXPECT_TRUE(object.IsSkinned);
    EXPECT_FALSE(object.HasSlot);
    object.Mirror.Matrices.pop_back();
    ComputeObjectSkins(object);
    EXPECT_FALSE(object.IsSkinned);
    EXPECT_TRUE(object.Skins.empty());
    object.Mirror.Matrices = three;
    object.Mode = nullptr;
    ComputeObjectSkins(object);
    EXPECT_FALSE(object.IsSkinned);
}

// P8 (flag cloth): a palette of one matrix that follows node 0 of an object of one node at a fixed place, the product and the inverse of the skins.
TEST(DrawCloneTests, ASkinTimesItsInverseIsTheIdentityAndTheProductMovesThroughTheFirst)
{
    // A rotation of 90 degrees about z, scale 2, translation (1, 2, 3).
    const SkinMatrix a{ .Values = { 0.0f, -2.0f, 0.0f, 1.0f, 2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 2.0f, 3.0f } };
    const SkinMatrix b{ Skin(1.0f, 0.0f, 0.0f) };

    const SkinMatrix product{ ComposeSkins(a, b) };
    EXPECT_FLOAT_EQ(product.Values[3], 1.0f);
    EXPECT_FLOAT_EQ(product.Values[7], 4.0f);
    EXPECT_FLOAT_EQ(product.Values[11], 3.0f);
    EXPECT_FLOAT_EQ(product.Values[1], -2.0f);

    const std::optional<SkinMatrix> inverse{ InvertSkin(a) };
    ASSERT_TRUE(inverse.has_value());
    const SkinMatrix identity{ ComposeSkins(a, *inverse) };
    for (std::size_t row{ 0 }; row < 3; ++row)
    {
        for (std::size_t column{ 0 }; column < 4; ++column) EXPECT_NEAR(identity.Values[(row * 4) + column], (row == column) ? 1.0f : 0.0f, 1.0e-5f);
    }

    EXPECT_FALSE(InvertSkin(SkinMatrix{}).has_value());
}

TEST(DrawCloneTests, APaletteOfOneMatrixNearNodeZeroOfAnObjectOfOneNodeFollowsIt)
{
    const ModeLayout flag{ MakeMode(1, { PaletteList{ .Nodes = { 0 } } }) };
    const ModeLayout spartan{ MakeMode(2, { PaletteList{ .Nodes = { 0 } } }) };

    // The cloth: 0.3 wu under node 0 of the flag.
    const std::vector<std::byte> cloth{ SkinBytes({ Skin(44.0f, 132.0f, 20.3f) }) };
    const std::array<SetObject, 2> objects{ MirrorObject(spartan, { Skin(44.0f, 132.0f, 20.5f), Skin(0.0f, 0.0f, 0.0f) }),
        MirrorObject(flag, { Skin(44.0f, 132.0f, 20.6f) }) };

    const AttachedMatch match{ MatchAttachedPalette(objects, cloth) };
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Object, 1);
    EXPECT_NEAR(match.Local.Values[11], -0.3f, 1.0e-4f);
    EXPECT_NEAR(match.Local.Values[3], 0.0f, 1.0e-4f);
    EXPECT_NEAR(match.Distance, 0.3f, 1.0e-4f);

    // A ghost carries the flag elsewhere: its cloth is the skin of node 0 there times the local place.
    std::vector<std::byte> palette{ SkinBytes({ Skin(10.0f, 20.0f, 30.0f) }, 1) };
    ASSERT_TRUE(AttachPalette(palette, match.Local));
    std::array<float, 12> moved{};
    std::memcpy(moved.data(), palette.data(), 48);
    EXPECT_NEAR(moved[3], 10.0f, 1.0e-4f);
    EXPECT_NEAR(moved[11], 29.7f, 1.0e-4f);

    // Too far, more than one matrix, or only objects of more nodes: no match.
    EXPECT_FALSE(MatchAttachedPalette(objects, SkinBytes({ Skin(44.0f, 132.0f, 25.0f) })).IsMatch);
    EXPECT_FALSE(MatchAttachedPalette(objects, SkinBytes({ Skin(44.0f, 132.0f, 20.3f) }, 1)).IsMatch);
    EXPECT_FALSE(MatchAttachedPalette(std::span<const SetObject>{ objects.data(), 1 }, cloth).IsMatch);
    std::vector<std::byte> tiny(16, std::byte{ 0 });
    EXPECT_FALSE(AttachPalette(tiny, match.Local));
}
