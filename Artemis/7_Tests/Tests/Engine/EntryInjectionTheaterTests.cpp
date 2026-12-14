#include <gtest/gtest.h>

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import std;

// TEMPORAL RE-H1 with the theater as its source: which node each matrix of the palette of a template takes, and the palette of a ghost object written from the
// template and the skins of its recorded nodes.

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::State::GhostFrameStore;
    using Engine::Render::DrawCapture::System::EntryInjectionService;
    using Engine::Render::DrawCapture::Type::k_NoMesh;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteMatrixBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionsOffset;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::k_ObjectHeaderBytes;
    using Engine::Render::DrawCapture::Type::SkinMatrix;

    struct Region
    {
        std::int16_t First{ 0 };
        std::uint16_t Count{ 0 };
    };

    // return: A palette of that many matrices with the ranges of the regions in its header, every float of matrix m equal to m * 100 + its index.
    auto MakePalette(std::size_t matrices, std::span<const Region> regions) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> palette(k_PaletteMatricesOffset + matrices * k_PaletteMatrixBytes);
        for (std::size_t region{ 0 }; region < regions.size(); ++region)
        {
            const std::size_t range{ k_PaletteRegionsOffset + region * k_PaletteRegionBytes };
            std::memcpy(palette.data() + range, &regions[region].First, sizeof(std::int16_t));
            std::memcpy(palette.data() + range + sizeof(std::int16_t), &regions[region].Count, sizeof(std::uint16_t));
        }

        for (std::size_t matrix{ 0 }; matrix < matrices; ++matrix)
        {
            for (std::size_t index{ 0 }; index < k_PaletteMatrixBytes / sizeof(float); ++index)
            {
                const float value{ static_cast<float>(matrix * 100 + index) };
                std::memcpy(palette.data() + k_PaletteMatricesOffset + matrix * k_PaletteMatrixBytes + index * sizeof(float), &value, sizeof(float));
            }
        }

        return palette;
    }

    auto FloatOf(std::span<const std::uint8_t> palette, std::size_t matrix, std::size_t index) -> float
    {
        float value{ 0.0f };
        std::memcpy(&value, palette.data() + k_PaletteMatricesOffset + matrix * k_PaletteMatrixBytes + index * sizeof(float), sizeof(float));
        return value;
    }

    // A spartan like model: node maps, four nodes, mesh 0 skinned on nodes 1 and 2, mesh 1 on node 3.
    auto MappedMode() -> ModeLayout
    {
        return ModeLayout{
            .Status = ModeStatus::Ok,
            .HasNodeMaps = true,
            .NodeCount = 4,
            .MeshCount = 2,
            .Lists = { PaletteList{ .Mesh = -1, .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } }, PaletteList{ .Mesh = 1, .Nodes = { 3 } } } };
    }

    auto Skin(float base) -> SkinMatrix
    {
        SkinMatrix skin{};
        for (std::size_t index{ 0 }; index < skin.Values.size(); ++index) skin.Values[index] = base + static_cast<float>(index);
        return skin;
    }
}

TEST(EntryInjectionTheater, MapsNodeMapsAfterTheFirstMatrix)
{
    const std::array<Region, 2> regions{ Region{ .First = 1, .Count = 2 }, Region{ .First = 3, .Count = 1 } };
    const std::vector<std::uint8_t> palette{ MakePalette(4, regions) };
    const std::array<std::uint8_t, 2> meshes{ 0, 1 };

    const std::optional<std::vector<std::int16_t>> nodes{ EntryInjectionService::MapPaletteNodes(palette, meshes, 2, MappedMode()) };

    ASSERT_TRUE(nodes.has_value());
    EXPECT_EQ(*nodes, (std::vector<std::int16_t>{ 0, 1, 2, 3 }));
}

TEST(EntryInjectionTheater, KeepsTheTemplateForARegionNotDrawnOrWithoutAList)
{
    const std::array<Region, 2> regions{ Region{ .First = 1, .Count = 2 }, Region{ .First = 3, .Count = 1 } };
    const std::vector<std::uint8_t> palette{ MakePalette(4, regions) };
    const std::array<std::uint8_t, 2> meshes{ 0, k_NoMesh };

    const std::optional<std::vector<std::int16_t>> nodes{ EntryInjectionService::MapPaletteNodes(palette, meshes, 2, MappedMode()) };

    ASSERT_TRUE(nodes.has_value());
    EXPECT_EQ(*nodes, (std::vector<std::int16_t>{ 0, 1, 2, -1 }));

    ModeLayout mode{ MappedMode() };
    mode.Lists.pop_back();
    const std::array<std::uint8_t, 2> drawn{ 0, 1 };
    EXPECT_EQ(*EntryInjectionService::MapPaletteNodes(palette, drawn, 2, mode), (std::vector<std::int16_t>{ 0, 1, 2, -1 }));
}

TEST(EntryInjectionTheater, MapsARigidMeshWithoutNodeMaps)
{
    const std::array<Region, 1> regions{ Region{ .First = 0, .Count = 1 } };
    const std::vector<std::uint8_t> palette{ MakePalette(1, regions) };
    const std::array<std::uint8_t, 1> meshes{ 0 };
    const ModeLayout mode{ .Status = ModeStatus::Ok, .NodeCount = 3, .MeshCount = 1,
        .Lists = { PaletteList{ .Mesh = -1, .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 2 } } } };

    const std::optional<std::vector<std::int16_t>> nodes{ EntryInjectionService::MapPaletteNodes(palette, meshes, 1, mode) };

    ASSERT_TRUE(nodes.has_value());
    EXPECT_EQ(*nodes, (std::vector<std::int16_t>{ 2 }));
}

TEST(EntryInjectionTheater, RejectsATemplateThatDoesNotFitTheModel)
{
    const std::array<std::uint8_t, 2> meshes{ 0, 1 };

    // A mesh the model does not have.
    const std::array<Region, 2> regions{ Region{ .First = 1, .Count = 2 }, Region{ .First = 3, .Count = 1 } };
    const std::array<std::uint8_t, 2> outside{ 0, 5 };
    EXPECT_FALSE(EntryInjectionService::MapPaletteNodes(MakePalette(4, regions), outside, 2, MappedMode()).has_value());

    // Matrices past the palette.
    EXPECT_FALSE(EntryInjectionService::MapPaletteNodes(MakePalette(3, regions), meshes, 2, MappedMode()).has_value());

    // Two regions giving one matrix different nodes.
    const std::array<Region, 2> overlapping{ Region{ .First = 1, .Count = 2 }, Region{ .First = 2, .Count = 1 } };
    EXPECT_FALSE(EntryInjectionService::MapPaletteNodes(MakePalette(4, overlapping), meshes, 2, MappedMode()).has_value());

    // A palette that is not whole matrices.
    std::vector<std::uint8_t> broken{ MakePalette(4, regions) };
    broken.pop_back();
    EXPECT_FALSE(EntryInjectionService::MapPaletteNodes(broken, meshes, 2, MappedMode()).has_value());
}

TEST(EntryInjectionTheater, WritesSkinsAndMovesTheMatricesOfTheTemplate)
{
    const std::array<Region, 1> regions{ Region{ .First = 0, .Count = 2 } };
    const std::vector<std::uint8_t> palette{ MakePalette(2, regions) };
    const std::array<std::int16_t, 2> nodes{ 1, -1 };
    const std::array<SkinMatrix, 2> skins{ Skin(1000.0f), Skin(2000.0f) };
    std::vector<std::uint8_t> output(palette.size());

    ASSERT_TRUE(EntryInjectionService::WriteGhostPalette(palette, nodes, skins, Vec3{ .X = 1.0f, .Y = 2.0f, .Z = 3.0f }, output));

    EXPECT_TRUE(std::equal(palette.begin(), palette.begin() + k_PaletteMatricesOffset, output.begin()));
    for (std::size_t index{ 0 }; index < 12; ++index) EXPECT_FLOAT_EQ(FloatOf(output, 0, index), 2000.0f + static_cast<float>(index));

    EXPECT_FLOAT_EQ(FloatOf(output, 1, 0), 100.0f);
    EXPECT_FLOAT_EQ(FloatOf(output, 1, 3), 104.0f);
    EXPECT_FLOAT_EQ(FloatOf(output, 1, 7), 109.0f);
    EXPECT_FLOAT_EQ(FloatOf(output, 1, 11), 114.0f);
}

TEST(EntryInjectionTheater, WritesNothingWhenThePaletteDoesNotFit)
{
    const std::array<Region, 1> regions{ Region{ .First = 0, .Count = 2 } };
    const std::vector<std::uint8_t> palette{ MakePalette(2, regions) };
    const std::array<SkinMatrix, 1> skins{ Skin(1000.0f) };
    std::vector<std::uint8_t> output(palette.size(), std::uint8_t{ 0xAB });

    const std::array<std::int16_t, 2> missingSkin{ 0, 1 };
    EXPECT_FALSE(EntryInjectionService::WriteGhostPalette(palette, missingSkin, skins, Vec3{}, output));
    EXPECT_TRUE(std::ranges::all_of(output, [](std::uint8_t value) { return value == 0xAB; }));

    const std::array<std::int16_t, 1> fewNodes{ 0 };
    EXPECT_FALSE(EntryInjectionService::WriteGhostPalette(palette, fewNodes, skins, Vec3{}, output));

    std::vector<std::uint8_t> small(palette.size() - 1);
    const std::array<std::int16_t, 2> nodes{ 0, -1 };
    EXPECT_FALSE(EntryInjectionService::WriteGhostPalette(palette, nodes, skins, Vec3{}, small));
}

TEST(EntryInjectionTheater, TheGhostStoreSaysWhenTheEntriesDrawTheGhosts)
{
    GhostFrameStore store{};
    EXPECT_FALSE(store.IsDrawnByEntries());

    store.SetDrawnByEntries(true);
    EXPECT_TRUE(store.IsDrawnByEntries());

    store.SetDrawnByEntries(false);
    EXPECT_FALSE(store.IsDrawnByEntries());
}

TEST(EntryInjectionTheater, ClearsTheHandlesOfLiveObjectsInADatum)
{
    // Two headers: index 0 empty, index 1 live with salt 0xE001.
    std::vector<std::uint8_t> headers(2 * k_ObjectHeaderBytes);
    const std::uint16_t salt{ 0xE001 };
    const std::uintptr_t address{ 0x1000 };
    std::memcpy(headers.data() + k_ObjectHeaderBytes, &salt, sizeof(salt));
    std::memcpy(headers.data() + k_ObjectHeaderBytes + 0x10, &address, sizeof(address));

    // A live handle at 4, a handle with another salt at 8, a handle past the table at 12 and a float at 0.
    std::vector<std::uint8_t> datum(16);
    const float value{ 1.5f };
    const std::array<std::uint32_t, 3> handles{ 0xE0010001, 0xE0020001, 0xE0010005 };
    std::memcpy(datum.data(), &value, sizeof(value));
    std::memcpy(datum.data() + 4, handles.data(), sizeof(handles));

    const std::vector<std::size_t> cleared{ EntryInjectionService::ClearObjectHandles(datum, headers) };
    ASSERT_EQ(cleared.size(), 1u);
    EXPECT_EQ(cleared[0], 4u);

    std::array<std::uint32_t, 3> after{};
    std::memcpy(after.data(), datum.data() + 4, sizeof(after));
    EXPECT_EQ(after[0], 0xFFFFFFFFu);
    EXPECT_EQ(after[1], handles[1]);
    EXPECT_EQ(after[2], handles[2]);
}

TEST(EntryInjectionTheater, SavedDatumsReadBackAsWritten)
{
    SavedDatum first{ .ModeTag = 0xE1230456, .NodeCount = 51, .MeshCount = 12 };
    first.Header.Bytes[4] = 1;
    first.Datum.assign(20304, 0x5A);
    SavedDatum second{ .ModeTag = 0xE7890ABC, .NodeCount = 3, .MeshCount = 1 };
    second.Datum.assign(0x200, 0x11);
    const std::array<SavedDatum, 2> saved{ first, second };

    const std::vector<std::uint8_t> bytes{ EntryInjectionService::EncodeSavedDatums(saved) };
    const auto read{ EntryInjectionService::DecodeSavedDatums(bytes) };
    ASSERT_TRUE(read.has_value());
    ASSERT_EQ(read->size(), 2u);
    EXPECT_EQ((*read)[0].ModeTag, first.ModeTag);
    EXPECT_EQ((*read)[0].NodeCount, first.NodeCount);
    EXPECT_EQ((*read)[0].MeshCount, first.MeshCount);
    EXPECT_EQ((*read)[0].Header.Bytes, first.Header.Bytes);
    EXPECT_EQ((*read)[0].Datum, first.Datum);
    EXPECT_EQ((*read)[1].Datum, second.Datum);

    std::vector<std::uint8_t> cut{ bytes.begin(), bytes.end() - 1 };
    EXPECT_FALSE(EntryInjectionService::DecodeSavedDatums(cut).has_value());

    std::vector<std::uint8_t> otherMagic{ bytes };
    otherMagic[0] = 0;
    EXPECT_FALSE(EntryInjectionService::DecodeSavedDatums(otherMagic).has_value());
}
