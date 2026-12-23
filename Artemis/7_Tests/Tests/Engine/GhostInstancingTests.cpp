#include <gtest/gtest.h>

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import std;

// R2a (GR0), the instanced ghosts: the rows of a palette constant buffer found in the palette of the object, the palettes of the other objects of a group,
// the size of a batch, the cells of the groups and the settings.

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::State::EntryInjectionStore;
    using Engine::Render::DrawCapture::System::GhostInstancing;
    using Engine::Render::DrawCapture::Type::FakePalette;
    using Engine::Render::DrawCapture::Type::GhostFramePlan;
    using Engine::Render::DrawCapture::Type::GhostGroupAction;
    using Engine::Render::DrawCapture::Type::GhostJobList;
    using Engine::Render::DrawCapture::Type::GhostJobSource;
    using Engine::Render::DrawCapture::Type::GhostMapCheck;
    using Engine::Render::DrawCapture::Type::GhostMapEntry;
    using Engine::Render::DrawCapture::Type::GhostMapKey;
    using Engine::Render::DrawCapture::Type::GhostMapMiss;
    using Engine::Render::DrawCapture::Type::GhostPaletteUpload;
    using Engine::Render::DrawCapture::Type::GhostPartDraw;
    using Engine::Render::DrawCapture::Type::GhostPartKey;
    using Engine::Render::DrawCapture::Type::GhostPartTable;
    using Engine::Render::DrawCapture::Type::GhostPaletteEntry;
    using Engine::Render::DrawCapture::Type::GhostPlanGroup;
    using Engine::Render::DrawCapture::Type::GhostPlanSlot;
    using Engine::Render::DrawCapture::Type::GhostRowJob;
    using Engine::Render::DrawCapture::Type::GhostMixedKind;
    using Engine::Render::DrawCapture::Type::GhostSourceFrame;
    using Engine::Render::DrawCapture::Type::GhostSourceKey;
    using Engine::Render::DrawCapture::Type::GhostSourceReport;
    using Engine::Render::DrawCapture::Type::GhostSlotState;
    using Engine::Render::DrawCapture::Type::InstanceCell;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceGroupKeyHash;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_InstanceCellSize;
    using Engine::Render::DrawCapture::Type::k_MaxMixedPieces;
    using Engine::Render::DrawCapture::Type::k_NoPaletteRow;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;
    using Engine::Render::DrawCapture::Type::k_SourceCpu;
    using Engine::Render::DrawCapture::Type::k_SourceGpu;
    using Engine::Render::DrawCapture::Type::k_TopMixedPieces;
    using Engine::Render::DrawCapture::Type::k_GhostPartOtherPass;

    // An object of the list of a frame: its slot, whether it is seen, whether it has a palette, its definition, team and level (one cell).
    auto MakePlanSlot(std::uint32_t slot, bool isVisible, bool hasPalette, std::uint32_t tag, std::uint8_t team, std::uint8_t level) -> GhostPlanSlot
    {
        return GhostPlanSlot{ .Slot = slot, .IsVisible = isVisible, .HasPalette = hasPalette,
            .Key = InstanceGroupKey{ .DefinitionTag = tag, .Team = team, .Level = level } };
    }

    constexpr std::size_t k_RowFloats{ k_PaletteRowBytes / sizeof(float) };

    // A palette as the engine keeps it: a header of 0x48 bytes, then one float3x4 per node, each value distinct (node * 100 + element + seed).
    auto MakePalette(std::size_t nodes, float seed) -> std::vector<std::uint8_t>
    {
        constexpr std::size_t k_Header{ 0x48 };
        std::vector<std::uint8_t> bytes(k_Header + nodes * k_PaletteRowBytes, 0x5A);
        for (std::size_t node{ 0 }; node < nodes; ++node)
        {
            std::array<float, k_RowFloats> row{};
            for (std::size_t element{ 0 }; element < k_RowFloats; ++element) row[element] = static_cast<float>(node * 100 + element) + seed;
            std::memcpy(bytes.data() + k_Header + node * k_PaletteRowBytes, row.data(), k_PaletteRowBytes);
        }
        return bytes;
    }

    // The constants of a draw: the rows of the palette from the node first, count of them, then extra rows of garbage.
    auto MakeConstants(const std::vector<std::uint8_t>& palette, std::size_t first, std::size_t count, std::size_t extra) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> constants((count + extra) * k_PaletteRowBytes, 0xC3);
        std::memcpy(constants.data(), palette.data() + 0x48 + first * k_PaletteRowBytes, count * k_PaletteRowBytes);
        return constants;
    }

    // The buffer of palettes as the upload writes it (WritePalettes into a buffer filled with garbage, to see the gaps written).
    auto LayOut(const GhostPaletteUpload& upload, std::span<const FakePalette> palettes) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> bytes(upload.TotalBytes, 0xEE);
        GhostInstancing::WritePalettes(upload, palettes, bytes);
        return bytes;
    }

    // The map of a draw as a draw makes it: the rows found in the palette of its first object and the rows it checks.
    auto MakeEntry(const std::vector<std::uint8_t>& constants, const std::vector<std::uint8_t>& lead) -> GhostMapEntry
    {
        GhostMapEntry entry{};
        entry.Match = GhostInstancing::FindPaletteRows(constants, lead);
        entry.Constants = constants;
        entry.Samples = GhostInstancing::PickSampleRows(entry.Match);
        return entry;
    }

    // The piece 100/200 of the definition of a spartan, in the group whose first object is at the place first of the table.
    auto MakePiece(std::uint32_t first) -> GhostSourceKey
    {
        return GhostSourceKey{ .DefinitionTag = 0x9A4F3083, .FirstTable = first, .StartIndex = 100, .IndexCount = 200 };
    }

    auto ReadRow(std::span<const std::uint8_t> bytes, std::size_t row) -> std::array<float, k_RowFloats>
    {
        std::array<float, k_RowFloats> values{};
        std::memcpy(values.data(), bytes.data() + row * k_PaletteRowBytes, k_PaletteRowBytes);
        return values;
    }
}

TEST(GhostInstancingTests, TheRowsOfADrawAreFoundAfterTheHeaderOfThePalette)
{
    const std::vector<std::uint8_t> palette{ MakePalette(20, 0.5f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(palette, 3, 9, 0) };

    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, palette) };
    EXPECT_EQ(match.Offset, 0x48u + 3u * k_PaletteRowBytes);
    EXPECT_EQ(match.Rows, 9u);
}

TEST(GhostInstancingTests, RowsAfterTheOnesTheEngineWroteAreNotMatched)
{
    const std::vector<std::uint8_t> palette{ MakePalette(20, 0.5f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(palette, 0, 5, 4) };

    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, palette) };
    EXPECT_EQ(match.Offset, 0x48u);
    EXPECT_EQ(match.Rows, 5u);
}

TEST(GhostInstancingTests, ARowThatIsNowhereGivesNoMatch)
{
    const std::vector<std::uint8_t> palette{ MakePalette(10, 0.5f) };
    const std::vector<std::uint8_t> other{ MakePalette(10, 7.25f) };
    EXPECT_EQ(GhostInstancing::FindPaletteRows(MakeConstants(other, 0, 4, 0), palette).Rows, 0u);
    EXPECT_EQ(GhostInstancing::FindPaletteRows({}, palette).Rows, 0u);
    EXPECT_EQ(GhostInstancing::FindPaletteRows(MakeConstants(palette, 0, 4, 0), {}).Rows, 0u);
}

TEST(GhostInstancingTests, AnotherObjectTakesTheMatchedRowsFromItsPaletteAndCopiesTheRest)
{
    const std::vector<std::uint8_t> lead{ MakePalette(12, 0.5f) };
    const std::vector<std::uint8_t> member{ MakePalette(12, 1000.0f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 2, 6, 2) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    ASSERT_EQ(match.Rows, 6u);

    std::vector<std::uint8_t> out(constants.size(), 0);
    EXPECT_EQ(GhostInstancing::BuildMemberRows(constants, match, member, out), 2u);

    for (std::size_t row{ 0 }; row < 6; ++row)
    {
        EXPECT_EQ(ReadRow(out, row), ReadRow(std::span{ member }.subspan(0x48), row + 2)) << "row " << row;
    }

    for (std::size_t row{ 6 }; row < 8; ++row)
    {
        EXPECT_EQ(ReadRow(out, row), ReadRow(constants, row)) << "row " << row;
    }
}

TEST(GhostInstancingTests, AShorterPaletteMovesTheRowsItDoesNotHave)
{
    const std::vector<std::uint8_t> lead{ MakePalette(12, 0.5f) };
    const std::vector<std::uint8_t> member{ MakePalette(4, 1000.0f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 2, 6, 0) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };

    std::vector<std::uint8_t> out(constants.size(), 0);
    EXPECT_EQ(GhostInstancing::BuildMemberRows(constants, match, member, out), 4u);
    EXPECT_EQ(ReadRow(out, 1), ReadRow(std::span{ member }.subspan(0x48), 3));
    EXPECT_EQ(ReadRow(out, 2), ReadRow(constants, 2));

    std::vector<std::uint8_t> small(constants.size() - 1, 0);
    EXPECT_EQ(GhostInstancing::BuildMemberRows(constants, match, member, small), 0u);
}

TEST(GhostInstancingTests, ABatchHoldsTheInstancesThatFitIn4096Float4)
{
    EXPECT_EQ(GhostInstancing::ChooseBatch(210), 19u);
    EXPECT_EQ(GhostInstancing::ChooseBatch(128), 32u);
    EXPECT_EQ(GhostInstancing::ChooseBatch(4), 1024u);
    EXPECT_EQ(GhostInstancing::ChooseBatch(4096), 1u);
    EXPECT_EQ(GhostInstancing::ChooseBatch(4097), 0u);
    EXPECT_EQ(GhostInstancing::ChooseBatch(0), 0u);
}

TEST(GhostInstancingTests, TheCellOfARootIsRoundedDownAndASizeOfZeroIsOneCell)
{
    EXPECT_EQ(GhostInstancing::MakeCell(Vec3{ .X = 15.0f, .Y = -0.5f, .Z = 29.9f }, 10.0f), (InstanceCell{ .X = 1, .Y = -1, .Z = 2 }));
    EXPECT_EQ(GhostInstancing::MakeCell(Vec3{ .X = 1500.0f, .Y = -800.0f, .Z = 3.0f }, 0.0f), (InstanceCell{}));
    EXPECT_EQ(GhostInstancing::MakeCell(Vec3{ .X = 5.0f }, -3.0f), (InstanceCell{}));
}

TEST(GhostInstancingTests, GroupKeysDifferByDefinitionTeamCellAndLevel)
{
    const InstanceGroupKey key{ .DefinitionTag = 0xE1234, .Team = 0, .Cell = { .X = 1, .Y = 2, .Z = 3 } };
    InstanceGroupKey otherTeam{ key };
    otherTeam.Team = 1;
    InstanceGroupKey otherCell{ key };
    otherCell.Cell.Z = 4;
    InstanceGroupKey otherLevel{ key };
    otherLevel.Level = 2;

    EXPECT_EQ(key, InstanceGroupKey(key));
    EXPECT_NE(key, otherTeam);
    EXPECT_NE(key, otherCell);
    EXPECT_NE(key, otherLevel);
    const InstanceGroupKeyHash hash{};
    EXPECT_NE(hash(key), hash(otherTeam));
    EXPECT_NE(hash(key), hash(otherCell));
    EXPECT_NE(hash(key), hash(otherLevel));
}

TEST(GhostInstancingTests, TheCellSizeIsTheWholeMapByDefault)
{
    EntryInjectionStore store{};
    EXPECT_EQ(Engine::Render::DrawCapture::Type::k_InstanceCellSize, 0.0f);
    EXPECT_EQ(store.GetInstanceCellSize(), 0.0f);
}

TEST(GhostInstancingTests, PartsAreSummedByKeyAndTheirMaterialsCountedPerDefinitionAndPass)
{
    GhostPartTable table{};
    const GhostPartKey key{ .DefinitionTag = 0xAB, .StartIndex = 10, .IndexCount = 30, .BaseVertex = 5, .VertexShader = 1, .PixelShader = 2, .Pass = 0 };
    GhostInstancing::AddPart(table, key, 111, GhostPartDraw{ .Objects = 100, .Triangles = 20, .Level = 0, .Rows = 4, .Scale = 0.5f });
    GhostInstancing::AddPart(table, key, 111, GhostPartDraw{ .Objects = 50, .Triangles = 10, .Level = 2, .Rows = 6, .Scale = 0.0f });
    ASSERT_EQ(table.Parts.size(), 1u);
    const auto& part{ table.Parts.at(key) };
    EXPECT_EQ(part.Draws, 2u);
    EXPECT_EQ(part.Objects, 150u);
    EXPECT_EQ(part.Triangles, 2500u);
    EXPECT_EQ(part.LevelObjects[0], 100u);
    EXPECT_EQ(part.LevelObjects[2], 50u);
    EXPECT_EQ(part.Rows, 6u);
    EXPECT_EQ(part.Scale, 0.5f);

    // Another part of the same definition and pass with another material, one with the same material, and the same geometry in the color pass.
    GhostPartKey other{ key };
    other.StartIndex = 99;
    GhostInstancing::AddPart(table, other, 222, GhostPartDraw{ .Objects = 10, .Triangles = 3 });
    GhostPartKey same{ key };
    same.IndexCount = 31;
    GhostInstancing::AddPart(table, same, 111, GhostPartDraw{ .Objects = 10, .Triangles = 3 });
    GhostPartKey color{ key };
    color.Pass = 1;
    GhostInstancing::AddPart(table, color, 111, GhostPartDraw{ .Objects = 10, .Triangles = 3 });
    EXPECT_EQ(table.Parts.at(key).Material, 0u);
    EXPECT_EQ(table.Parts.at(other).Material, 1u);
    EXPECT_EQ(table.Parts.at(same).Material, 0u);
    EXPECT_EQ(table.Parts.at(color).Material, 0u);

    const std::vector<std::string> lines{ GhostInstancing::DescribeParts(table, 10) };
    ASSERT_GE(lines.size(), 1u);
    EXPECT_NE(lines[0].find("over 10 frames: 4 parts, 18.0 objects drawn per frame"), std::string::npos) << lines[0];
    EXPECT_NE(lines[0].find("000000AB albedo 3 parts, 2 materials, 17.0 objects per frame"), std::string::npos) << lines[0];
    EXPECT_NE(lines[0].find("000000AB color 1 parts, 1 materials, 1.0 objects per frame"), std::string::npos) << lines[0];
}

TEST(GhostInstancingTests, ThePartsOfAWindowAreLimitedAndTheRestIsCounted)
{
    GhostPartTable table{};
    for (std::uint32_t index{ 0 }; index < Engine::Render::DrawCapture::Type::k_MaxGhostParts + 5; ++index)
    {
        GhostInstancing::AddPart(table, GhostPartKey{ .DefinitionTag = 1, .StartIndex = index }, 1, GhostPartDraw{ .Objects = 2, .Triangles = 1 });
    }
    EXPECT_EQ(table.Parts.size(), Engine::Render::DrawCapture::Type::k_MaxGhostParts);
    EXPECT_EQ(table.DroppedDraws, 5u);
    EXPECT_EQ(table.DroppedObjects, 10u);

    // A part already kept still adds up.
    GhostInstancing::AddPart(table, GhostPartKey{ .DefinitionTag = 1, .StartIndex = 0 }, 1, GhostPartDraw{ .Objects = 3, .Triangles = 1 });
    EXPECT_EQ(table.Parts.at(GhostPartKey{ .DefinitionTag = 1, .StartIndex = 0 }).Objects, 5u);
    EXPECT_EQ(table.DroppedDraws, 5u);
    EXPECT_NE(GhostInstancing::DescribeParts(table, 1)[0].find("5 draws with 10 objects beyond the 1024 parts kept are not counted"), std::string::npos);
}

TEST(GhostInstancingTests, ThePartsAreListedByObjectsPerFrameAndOnlyTheTopOnes)
{
    GhostPartTable table{};
    EXPECT_TRUE(GhostInstancing::DescribeParts(table, 5).empty());
    for (std::uint32_t index{ 0 }; index < Engine::Render::DrawCapture::Type::k_TopGhostParts + 10; ++index)
    {
        GhostInstancing::AddPart(table, GhostPartKey{ .DefinitionTag = 7, .StartIndex = index, .IndexCount = 9, .Pass = 1 }, 5,
            GhostPartDraw{ .Objects = 100 + index, .Triangles = 12, .Level = 1, .Rows = 3, .Scale = 0.25f });
    }
    const std::vector<std::string> lines{ GhostInstancing::DescribeParts(table, 10) };
    ASSERT_EQ(lines.size(), 1u + Engine::Render::DrawCapture::Type::k_TopGhostParts);
    EXPECT_NE(lines[1].find("Ghost part: definition 00000007 color draw 49/9/0 material 0 scale 0.250 rows 3: 14.9 objects per frame, 12 triangles per object, levels L1 14.9"), std::string::npos) << lines[1];
    EXPECT_NE(lines[2].find("draw 48/9/0"), std::string::npos) << lines[2];
    EXPECT_NE(lines.back().find("draw 10/9/0"), std::string::npos) << lines.back();
}

TEST(GhostInstancingTests, ThePalettesAreNotBuiltOnTheGpuByDefault)
{
    EntryInjectionStore store{};
    EXPECT_FALSE(store.IsSkinningGhostPalettes());
    store.SetSkinningGhostPalettes(true);
    EXPECT_TRUE(store.IsSkinningGhostPalettes());
}

TEST(GhostInstancingTests, APieceIsMixedWhenAPassTookItsPalettesFromTheGpuAndAnotherFromTheCpu)
{
    // The group from 4 has two objects built on the GPU, the one from 8 one.
    GhostSourceFrame frame{ .Skinned = { 5, 6, 9 } };
    GhostSourceReport report{};
    GhostInstancing::NoteSource(frame, MakePiece(4), 0, true, 4, 3);
    GhostInstancing::NoteSource(frame, MakePiece(4), 1, false, 4, 3);
    GhostInstancing::NoteSource(frame, MakePiece(8), 0, true, 4, 3);
    GhostInstancing::NoteSource(frame, MakePiece(8), 1, true, 4, 3);
    GhostInstancing::SettleSources(frame, report);

    EXPECT_EQ(report.Frames, 1u);
    EXPECT_EQ(report.Pieces, 2u);
    EXPECT_EQ(report.MixedPieces, 1u);
    EXPECT_EQ(report.MixedObjects, 2u);
    EXPECT_EQ(report.MixedFrames, 1u);
    ASSERT_EQ(report.Mixed.size(), 1u);
    EXPECT_EQ(report.Mixed.begin()->first, (GhostMixedKind{ .Geometry = MakePiece(0), .Passes = { k_SourceGpu, k_SourceCpu, 0 } }));
    EXPECT_TRUE(frame.Skinned.empty());
    EXPECT_TRUE(frame.Pieces.empty());
}

TEST(GhostInstancingTests, APieceDrawnTwiceInAPassFromBothSourcesIsMixed)
{
    GhostSourceFrame frame{ .Skinned = { 1 } };
    GhostSourceReport report{};
    GhostInstancing::NoteSource(frame, MakePiece(0), 1, true, 2, 1);
    GhostInstancing::NoteSource(frame, MakePiece(0), 1, false, 2, 1);
    GhostInstancing::SettleSources(frame, report);
    EXPECT_EQ(report.MixedPieces, 1u);
    ASSERT_EQ(report.Mixed.size(), 1u);
    EXPECT_EQ(report.Mixed.begin()->first, (GhostMixedKind{ .Geometry = MakePiece(0), .Passes = { 0, k_SourceGpu | k_SourceCpu, 0 } }));
}

TEST(GhostInstancingTests, WhatIsNotTheSamePieceInTheSameFrameIsNotMixed)
{
    GhostSourceReport report{};
    // Another geometry and another group.
    GhostSourceFrame frame{ .Skinned = { 1, 5 } };
    GhostSourceKey other{ MakePiece(0) };
    other.StartIndex = 300;
    GhostInstancing::NoteSource(frame, MakePiece(0), 0, true, 4, 1);
    GhostInstancing::NoteSource(frame, other, 1, false, 4, 1);
    GhostInstancing::NoteSource(frame, MakePiece(4), 1, false, 4, 1);
    GhostInstancing::SettleSources(frame, report);

    // The same piece in the next frame.
    frame.Skinned = { 1 };
    GhostInstancing::NoteSource(frame, MakePiece(0), 1, false, 4, 1);
    GhostInstancing::SettleSources(frame, report);
    EXPECT_EQ(report.Pieces, 4u);
    EXPECT_EQ(report.Frames, 2u);
    EXPECT_EQ(report.MixedPieces, 0u);
    EXPECT_EQ(report.MixedFrames, 0u);
}

TEST(GhostInstancingTests, AGroupWithNoPaletteBuiltOnTheGpuHasNoSourceToMix)
{
    // The places on the GPU are right before and right after the group of 4 to 7.
    GhostSourceFrame frame{ .Skinned = { 3, 8 } };
    GhostSourceReport report{};
    GhostInstancing::NoteSource(frame, MakePiece(4), 0, true, 4, 1);
    GhostInstancing::NoteSource(frame, MakePiece(4), 1, false, 4, 1);
    EXPECT_TRUE(frame.Pieces.empty());
    GhostInstancing::SettleSources(frame, report);
    EXPECT_EQ(report.Frames, 0u);
    EXPECT_EQ(report.Pieces, 0u);
}

TEST(GhostInstancingTests, ThePlacesBuiltOnTheGpuAreTheOnesPastThePalettesCopiedAsTheyAre)
{
    GhostPaletteUpload upload{};
    upload.RawBytes = 64;
    upload.Entries = { GhostPaletteEntry{ .Offset = 0, .Bytes = 48 }, GhostPaletteEntry{ .Offset = 64, .Bytes = 48 }, GhostPaletteEntry{}, GhostPaletteEntry{ .Offset = 48, .Bytes = 16 },
        GhostPaletteEntry{ .Offset = 112, .Bytes = 48 } };
    EXPECT_EQ(GhostInstancing::ListSkinned(upload), (std::vector<std::uint32_t>{ 1, 4 }));

    // With no palette built on the GPU there is nothing past them.
    upload.RawBytes = 160;
    EXPECT_TRUE(GhostInstancing::ListSkinned(upload).empty());
}

TEST(GhostInstancingTests, TheLinesOfTheSourcesSayThePieceAndTheSourceOfEachPass)
{
    GhostSourceReport report{};
    EXPECT_EQ(GhostInstancing::DescribeSources(report), (std::vector<std::string>{ "Palette sources of the instanced ghosts in this window: 0 pieces with palettes built on the gpu from the nodes "
        "in 0 frames, 0 of them mixed (gpu and cpu in one frame) with 0 objects in 0 frames (a piece counts once per frame, an object once per mixed piece and frame)" }));

    for (std::uint32_t time{ 0 }; time < 2; ++time)
    {
        GhostSourceFrame frame{ .Skinned = { 1, 2 } };
        GhostInstancing::NoteSource(frame, MakePiece(0), 0, true, 3, 1);
        GhostInstancing::NoteSource(frame, MakePiece(0), 1, false, 3, 1);
        GhostInstancing::SettleSources(frame, report);
    }
    const std::vector<std::string> lines{ GhostInstancing::DescribeSources(report) };
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_NE(lines[0].find("2 pieces"), std::string::npos);
    EXPECT_NE(lines[0].find("2 of them mixed (gpu and cpu in one frame) with 4 objects in 2 frames"), std::string::npos);
    EXPECT_EQ(lines[1], "Mixed piece: definition 9A4F3083 draw 100/200/0 rows 1: albedo from gpu, color from cpu, 2 times with 4 objects");
}

TEST(GhostInstancingTests, TheKindsOfMixedPiecesAreLimitedAndTheRestIsCounted)
{
    GhostSourceFrame frame{ .Skinned = { 0 } };
    GhostSourceReport report{};
    for (std::uint32_t index{ 0 }; index < k_MaxMixedPieces + 3; ++index)
    {
        GhostSourceKey key{ MakePiece(0) };
        key.StartIndex = index;
        GhostInstancing::NoteSource(frame, key, 0, true, 1, 1);
        GhostInstancing::NoteSource(frame, key, 1, false, 1, 1);
    }
    GhostInstancing::SettleSources(frame, report);
    EXPECT_EQ(report.Mixed.size(), k_MaxMixedPieces);
    EXPECT_EQ(report.Dropped, 3u);
    EXPECT_EQ(report.MixedPieces, k_MaxMixedPieces + 3);
    EXPECT_NE(GhostInstancing::DescribeSources(report)[0].find(std::format("3 beyond the {} kinds kept are not listed", k_MaxMixedPieces)), std::string::npos);
}

TEST(GhostInstancingTests, TheMixedPiecesSeenMostGoFirstAndTheLinesAreLimited)
{
    // The piece 20 is seen in three frames, the others in one. It is drawn from both sources in the pass that is neither albedo nor color.
    GhostSourceReport report{};
    for (std::uint32_t time{ 0 }; time < 3; ++time)
    {
        GhostSourceFrame frame{ .Skinned = { 0 } };
        for (std::uint32_t index{ time == 0 ? 0u : 20u }; index < 21; ++index)
        {
            GhostSourceKey key{ MakePiece(0) };
            key.StartIndex = index;
            GhostInstancing::NoteSource(frame, key, k_GhostPartOtherPass, true, 1, 1);
            GhostInstancing::NoteSource(frame, key, k_GhostPartOtherPass, false, 1, 1);
        }
        GhostInstancing::SettleSources(frame, report);
    }
    const std::vector<std::string> lines{ GhostInstancing::DescribeSources(report) };
    ASSERT_EQ(lines.size(), k_TopMixedPieces + 1);
    EXPECT_EQ(lines[1], "Mixed piece: definition 9A4F3083 draw 20/200/0 rows 1: other from gpu and cpu, 3 times with 3 objects");
    EXPECT_NE(lines[2].find("draw 0/200/0"), std::string::npos);
}

TEST(GhostInstancingTests, InstancingIsOnByDefaultAndTheCellSizeIsClamped)
{
    EntryInjectionStore store{};
    EXPECT_TRUE(store.IsInstancing());
    EXPECT_EQ(store.GetInstanceCellSize(), k_InstanceCellSize);

    store.SetInstancing(false);
    EXPECT_FALSE(store.IsInstancing());
    store.SetInstancing(true);
    EXPECT_TRUE(store.IsInstancing());
    store.SetInstanceCellSize(-5.0f);
    EXPECT_EQ(store.GetInstanceCellSize(), 0.0f);
    store.SetInstanceCellSize(5000.0f);
    EXPECT_EQ(store.GetInstanceCellSize(), 1000.0f);
    store.SetInstanceCellSize(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(store.GetInstanceCellSize(), k_InstanceCellSize);
}

TEST(GhostInstancingTests, AGroupWithNoDrawLeavesItsDefinitionUnknown)
{
    GhostInstancing instancing{};
    EXPECT_EQ(instancing.GetState(0xABC), Engine::Render::DrawCapture::Type::InstanceTagState::Unknown);

    const std::vector<std::uint8_t> palette{ MakePalette(4, 0.5f) };
    const std::array<Engine::Render::DrawCapture::Type::InstanceMember, 2> members{ { { .Palette = &palette }, { .Palette = &palette } } };
    instancing.Begin(Engine::Render::DrawCapture::Type::InstanceMode::Probe, 0xABC, members, 0, nullptr);
    EXPECT_FALSE(instancing.End());
    EXPECT_EQ(instancing.GetState(0xABC), Engine::Render::DrawCapture::Type::InstanceTagState::Unknown);
    EXPECT_TRUE(instancing.TakeNotes().empty());
    EXPECT_EQ(instancing.TakeCounts().TagsFailing, 0u);
}

TEST(GhostInstancingTests, RowsOfNodesOutOfOrderAreEachFoundAndCopiedFromTheSameNodes)
{
    const std::vector<std::uint8_t> lead{ MakePalette(10, 0.5f) };
    const std::vector<std::uint8_t> member{ MakePalette(10, 1000.0f) };
    std::vector<std::uint8_t> constants(4 * k_PaletteRowBytes, 0xC3);
    for (std::size_t row{ 0 }; const std::size_t node : { 5u, 2u, 7u })
    {
        std::memcpy(constants.data() + row++ * k_PaletteRowBytes, lead.data() + 0x48 + node * k_PaletteRowBytes, k_PaletteRowBytes);
    }

    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    EXPECT_EQ(match.Rows, 3u);
    EXPECT_EQ(match.Offset, 0x48u + 5u * k_PaletteRowBytes);

    std::vector<std::uint8_t> out(constants.size(), 0);
    EXPECT_EQ(GhostInstancing::BuildMemberRows(constants, match, member, out), 1u);
    EXPECT_EQ(ReadRow(out, 0), ReadRow(std::span{ member }.subspan(0x48), 5));
    EXPECT_EQ(ReadRow(out, 1), ReadRow(std::span{ member }.subspan(0x48), 2));
    EXPECT_EQ(ReadRow(out, 2), ReadRow(std::span{ member }.subspan(0x48), 7));
    EXPECT_EQ(ReadRow(out, 3), ReadRow(constants, 3));
}

TEST(GhostInstancingTests, TheListOfAFrameHoldsTheVisibleObjectsTheirLevelsAndTheirGroupsInOrder)
{
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, false, true, 0xA, 0, 0), MakePlanSlot(2, true, false, 0xB, 0, 2), MakePlanSlot(3, true, true, 0xA, 1, 0),
        MakePlanSlot(4, true, true, 0xA, 0, 0), MakePlanSlot(6, true, true, 0xC, 0, 1) };
    const auto stateOf = [](std::uint32_t tag) { return tag == 0xA ? InstanceTagState::Works : tag == 0xB ? InstanceTagState::Fails : InstanceTagState::Unknown; };
    GhostInstancing::BuildPlan(plan, stateOf);

    EXPECT_EQ(plan.Visible, (std::vector<std::uint32_t>{ 0, 2, 3, 4, 6 }));
    EXPECT_EQ(plan.Levels.size(), 7u);
    EXPECT_EQ(plan.Levels[2], 2);
    EXPECT_EQ(plan.Levels[6], 1);
    EXPECT_EQ(plan.Singles, (std::vector<std::uint32_t>{ 2 }));
    ASSERT_EQ(plan.Groups.size(), 3u);
    EXPECT_EQ(plan.Groups[0].Slots, (std::vector<std::uint32_t>{ 0, 4 }));
    EXPECT_EQ(plan.Groups[0].Action, GhostGroupAction::Instance);
    EXPECT_EQ(plan.Groups[1].Slots, (std::vector<std::uint32_t>{ 3 }));
    EXPECT_EQ(plan.Groups[1].Action, GhostGroupAction::Alone);
    EXPECT_EQ(plan.Groups[2].Action, GhostGroupAction::Alone);

    // Asked again with the same objects the list is the same, and a definition checked in the meantime changes the action only when the list is built again.
    GhostFramePlan again{ plan };
    GhostInstancing::BuildPlan(again, [](std::uint32_t) { return InstanceTagState::Unknown; });
    EXPECT_EQ(again.Visible, plan.Visible);
    EXPECT_EQ(again.Groups[0].Slots, plan.Groups[0].Slots);
    EXPECT_EQ(again.Groups[0].Action, GhostGroupAction::Probe);
    EXPECT_EQ(plan.Groups[0].Action, GhostGroupAction::Instance);
}

TEST(GhostInstancingTests, WithoutInstancingTheListHasNoGroupsAndTheLevelsStay)
{
    GhostFramePlan plan{};
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 3), MakePlanSlot(1, true, true, 0xA, 0, 3) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    EXPECT_EQ(plan.Visible.size(), 2u);
    EXPECT_TRUE(plan.Groups.empty());
    EXPECT_TRUE(plan.Singles.empty());
    EXPECT_EQ(plan.Levels[1], 3);
}

// GR5 B1: the palettes of the frame, the map of a draw and what the compute shader writes.
TEST(GhostInstancingTests, ThePalettesOfTheInstancedGroupsAreLaidOutOnceAtMultiplesOf16)
{
    GhostFramePlan plan{};
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0), MakePlanSlot(3, true, true, 0xB, 0, 0),
        MakePlanSlot(4, true, true, 0xB, 0, 0) };
    plan.IsInstancing = true;
    GhostInstancing::BuildPlan(plan, [](std::uint32_t tag) { return tag == 0xA ? InstanceTagState::Works : InstanceTagState::Unknown; });
    ASSERT_EQ(plan.Groups.size(), 2u);
    ASSERT_EQ(plan.Groups[0].Action, GhostGroupAction::Instance);
    ASSERT_EQ(plan.Groups[1].Action, GhostGroupAction::Probe);

    std::vector<FakePalette> palettes(5);
    palettes[0].Bytes = MakePalette(3, 0.0f);
    palettes[1].Bytes = MakePalette(3, 1.0f);
    palettes[2].Bytes = MakePalette(5, 2.0f);
    palettes[3].Bytes = MakePalette(3, 3.0f);
    palettes[4].Bytes = MakePalette(3, 4.0f);

    const auto upload{ GhostInstancing::BuildPaletteUpload(plan, palettes) };
    // Only the group of Instance, its three objects one after the other (the first one too: a cached map holds the rows of another first object).
    ASSERT_EQ(upload.Entries.size(), 3u);
    EXPECT_EQ(plan.Groups[0].TableStart, 0u);
    EXPECT_EQ(upload.Objects, 3u);
    EXPECT_EQ(upload.Entries[0].Offset, 0u);
    EXPECT_EQ(upload.Entries[0].Bytes, palettes[0].Bytes.size());
    const std::size_t second{ (palettes[0].Bytes.size() + 15) / 16 * 16 };
    EXPECT_EQ(upload.Entries[1].Offset, second);
    EXPECT_EQ(upload.Entries[1].Bytes, palettes[1].Bytes.size());
    EXPECT_EQ(upload.Entries[2].Offset % 16u, 0u);
    EXPECT_EQ(upload.Entries[2].Offset, second + (palettes[1].Bytes.size() + 15) / 16 * 16);
    EXPECT_EQ(upload.Entries[2].Bytes, palettes[2].Bytes.size());
    EXPECT_EQ(upload.TotalBytes % 16u, 0u);
    EXPECT_EQ(upload.Slots, (std::vector<std::uint32_t>{ 0, 1, 2 }));
    // The palettes go straight to their offsets, the gaps up to the multiple of 16 are zeros and nothing is written past the end.
    const std::vector<std::uint8_t> laid{ LayOut(upload, palettes) };
    ASSERT_EQ(laid.size(), upload.TotalBytes);
    EXPECT_EQ(std::memcmp(laid.data() + upload.Entries[2].Offset, palettes[2].Bytes.data(), palettes[2].Bytes.size()), 0);
    EXPECT_EQ(std::memcmp(laid.data() + upload.Entries[0].Offset, palettes[0].Bytes.data(), palettes[0].Bytes.size()), 0);
    for (std::size_t index{ upload.Entries[2].Offset + palettes[2].Bytes.size() }; index < laid.size(); ++index) EXPECT_EQ(laid[index], 0u) << "byte " << index;

    // An object with no palette gets an empty entry too, and the next group starts after the ones before it.
    palettes[1].Bytes.clear();
    const auto again{ GhostInstancing::BuildPaletteUpload(plan, palettes) };
    EXPECT_EQ(again.Entries[1].Bytes, 0u);
    EXPECT_EQ(again.Objects, 2u);
}

TEST(GhostInstancingTests, TheMapOfADrawHoldsTheOffsetOfEachRowThenTheConstants)
{
    const std::vector<std::uint8_t> lead{ MakePalette(12, 0.5f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 2, 5, 2) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    const std::uint32_t step{ 7 * 3 };
    const std::vector<std::uint8_t> data{ GhostInstancing::BuildDrawData(constants, match, step) };

    const std::uint32_t fixedOffset{ GhostInstancing::GetFixedOffset(7) };
    EXPECT_EQ(fixedOffset, 32u);
    ASSERT_EQ(data.size(), fixedOffset + step * 16u);
    for (std::size_t row{ 0 }; row < 7; ++row)
    {
        std::uint32_t offset{ 0 };
        std::memcpy(&offset, data.data() + row * sizeof(offset), sizeof(offset));
        EXPECT_EQ(offset, match.Offsets[row]) << "row " << row;
    }
    EXPECT_EQ(std::memcmp(data.data() + fixedOffset, constants.data(), constants.size()), 0);
}

TEST(GhostInstancingTests, TheMapOfADrawHoldsWhileTheFoundRowsAndTheOthersAreTheSame)
{
    const std::vector<std::uint8_t> lead{ MakePalette(12, 0.5f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 2, 5, 2) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    ASSERT_EQ(match.Rows, 5u);

    // Another object leads the same group: another palette in the same layout, the same constants where nothing was found.
    const std::vector<std::uint8_t> otherLead{ MakePalette(12, 77.0f) };
    std::vector<std::uint8_t> otherConstants{ constants };
    std::memcpy(otherConstants.data(), otherLead.data() + 0x48 + 2 * k_PaletteRowBytes, 5 * k_PaletteRowBytes);
    const GhostMapEntry entry{ MakeEntry(constants, lead) };
    for (const bool isFull : { false, true })
    {
        EXPECT_EQ(GhostInstancing::CheckMap(entry, constants, lead, isFull).Miss, GhostMapMiss::None);
        EXPECT_EQ(GhostInstancing::CheckMap(entry, otherConstants, otherLead, isFull).Miss, GhostMapMiss::None);

        // A found row that is not in the palette where the map says, a row that was in no palette that changed, another size or another number of rows: not valid.
        EXPECT_EQ(GhostInstancing::CheckMap(entry, otherConstants, lead, isFull).Miss, GhostMapMiss::FoundRowMoved);
        std::vector<std::uint8_t> changed{ constants };
        changed[5 * k_PaletteRowBytes + 3] ^= 0x01;
        const GhostMapCheck fixedChanged{ GhostInstancing::CheckMap(entry, changed, lead, isFull) };
        EXPECT_EQ(fixedChanged.Miss, GhostMapMiss::FixedRowChanged);
        EXPECT_FALSE(fixedChanged.WasZero);
        EXPECT_FALSE(fixedChanged.IsZero);
        std::vector<std::uint8_t> shorter{ constants.begin(), constants.end() - static_cast<std::ptrdiff_t>(k_PaletteRowBytes) };
        EXPECT_EQ(GhostInstancing::CheckMap(entry, shorter, lead, isFull).Miss, GhostMapMiss::Size);
        EXPECT_EQ(GhostInstancing::CheckMap(entry, constants, MakePalette(3, 0.5f), isFull).Miss, GhostMapMiss::FoundRowMoved);
    }
    GhostMapEntry noMatch{ entry };
    noMatch.Match = PaletteRowMatch{};
    EXPECT_EQ(GhostInstancing::CheckMap(noMatch, constants, lead, true).Miss, GhostMapMiss::Size);
}

TEST(GhostInstancingTests, ACheapCheckLooksAtTheFirstMiddleAndLastRowsAndTheFullCheckAtAll)
{
    // 40 rows found in the palette, then 9 rows in no palette: the samples are the first, middle and last of each kind.
    const std::vector<std::uint8_t> lead{ MakePalette(60, 0.25f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 4, 40, 9) };
    const GhostMapEntry entry{ MakeEntry(constants, lead) };
    ASSERT_EQ(entry.Match.Rows, 40u);
    EXPECT_EQ(entry.Samples, (std::vector<std::uint32_t>{ 0, 20, 39, 40, 44, 48 }));
    EXPECT_TRUE(GhostInstancing::PickSampleRows(PaletteRowMatch{}).empty());
    PaletteRowMatch one{};
    one.Offsets = { 0x48 };
    EXPECT_EQ(GhostInstancing::PickSampleRows(one), (std::vector<std::uint32_t>{ 0 }));

    // A row that nobody samples changes: the cheap check does not see it, the full check does (and says what changed: data to zeros here).
    std::vector<std::uint8_t> other{ constants };
    std::memset(other.data() + 42 * k_PaletteRowBytes, 0, k_PaletteRowBytes);
    EXPECT_EQ(GhostInstancing::CheckMap(entry, other, lead, false).Miss, GhostMapMiss::None);
    const GhostMapCheck full{ GhostInstancing::CheckMap(entry, other, lead, true) };
    EXPECT_EQ(full.Miss, GhostMapMiss::FixedRowChanged);
    EXPECT_FALSE(full.WasZero);
    EXPECT_TRUE(full.IsZero);

    // A sampled row that was zeros and is data now.
    GhostMapEntry zeros{ entry };
    std::memset(zeros.Constants.data() + 44 * k_PaletteRowBytes, 0, k_PaletteRowBytes);
    const GhostMapCheck sampled{ GhostInstancing::CheckMap(zeros, constants, lead, false) };
    EXPECT_EQ(sampled.Miss, GhostMapMiss::FixedRowChanged);
    EXPECT_TRUE(sampled.WasZero);
    EXPECT_FALSE(sampled.IsZero);

    // The bytes after the last whole row are always checked.
    std::vector<std::uint8_t> withTail{ constants };
    withTail.push_back(1);
    GhostMapEntry tailed{ entry };
    tailed.Constants = constants;
    tailed.Constants.push_back(2);
    tailed.Match.Offsets = entry.Match.Offsets;
    EXPECT_EQ(GhostInstancing::CheckMap(tailed, withTail, lead, false).Miss, GhostMapMiss::TailChanged);
}

TEST(GhostInstancingTests, TheMapOfADrawIsKeyedByItsGeometryNotByItsIndexInTheRender)
{
    const GhostMapKey base{ .DefinitionTag = 0xA, .StartIndex = 30, .IndexCount = 600, .BaseVertex = 7, .Occurrence = 0, .Bytes = 480, .Shader = 0x1000 };
    EXPECT_EQ(base, GhostMapKey{ base });

    // Another start, count, base vertex, occurrence, size, shader or definition is another map.
    for (const GhostMapKey& other : { GhostMapKey{ .DefinitionTag = 0xB, .StartIndex = 30, .IndexCount = 600, .BaseVertex = 7, .Occurrence = 0, .Bytes = 480, .Shader = 0x1000 },
        GhostMapKey{ .DefinitionTag = 0xA, .StartIndex = 31, .IndexCount = 600, .BaseVertex = 7, .Occurrence = 0, .Bytes = 480, .Shader = 0x1000 },
        GhostMapKey{ .DefinitionTag = 0xA, .StartIndex = 30, .IndexCount = 601, .BaseVertex = 7, .Occurrence = 0, .Bytes = 480, .Shader = 0x1000 },
        GhostMapKey{ .DefinitionTag = 0xA, .StartIndex = 30, .IndexCount = 600, .BaseVertex = -7, .Occurrence = 0, .Bytes = 480, .Shader = 0x1000 },
        GhostMapKey{ .DefinitionTag = 0xA, .StartIndex = 30, .IndexCount = 600, .BaseVertex = 7, .Occurrence = 1, .Bytes = 480, .Shader = 0x1000 },
        GhostMapKey{ .DefinitionTag = 0xA, .StartIndex = 30, .IndexCount = 600, .BaseVertex = 7, .Occurrence = 0, .Bytes = 528, .Shader = 0x1000 },
        GhostMapKey{ .DefinitionTag = 0xA, .StartIndex = 30, .IndexCount = 600, .BaseVertex = 7, .Occurrence = 0, .Bytes = 480, .Shader = 0x2000 } })
    {
        EXPECT_NE(base, other);
    }
}

TEST(GhostInstancingTests, TheRowsTheShaderBuildsAreTheOnesTheCpuBuildsByteForByte)
{
    const std::vector<std::uint8_t> lead{ MakePalette(14, 0.5f) };
    // A draw with rows out of order, one that is in no palette, extra rows and a tail that is not a whole row.
    std::vector<std::uint8_t> constants{ MakeConstants(lead, 2, 4, 0) };
    const std::vector<std::uint8_t> moved{ MakeConstants(lead, 9, 1, 0) };
    constants.insert(constants.end(), moved.begin(), moved.end());
    const std::vector<std::uint8_t> extra(k_PaletteRowBytes * 2 + 16, 0xC3);
    constants.insert(constants.end(), extra.begin(), extra.end());
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    ASSERT_GT(match.Rows, 0u);
    ASSERT_LT(match.Rows, constants.size() / k_PaletteRowBytes);

    const std::uint32_t step{ static_cast<std::uint32_t>((constants.size() + 15) / 16) };
    const std::vector<std::uint8_t> data{ GhostInstancing::BuildDrawData(constants, match, step) };

    // The group: the first object, a full palette, a palette too short for some rows, an object with no palette.
    const std::vector<std::vector<std::uint8_t>> palettes{ lead, MakePalette(14, 1000.0f), MakePalette(5, 2000.0f), {} };
    FakePalette none{};
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0), MakePlanSlot(3, true, true, 0xA, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    std::vector<FakePalette> fakes(4, none);
    for (std::size_t index{ 0 }; index < palettes.size(); ++index) fakes[index].Bytes = palettes[index];
    const auto upload{ GhostInstancing::BuildPaletteUpload(plan, fakes) };
    ASSERT_EQ(upload.Entries.size(), 4u);

    const std::array<GhostRowJob, 1> jobs{ GhostRowJob{ .Members = 4, .Rows = static_cast<std::uint32_t>(constants.size() / k_PaletteRowBytes), .Step = step,
        .FirstTable = plan.Groups[0].TableStart, .FixedOffset = GhostInstancing::GetFixedOffset(constants.size() / k_PaletteRowBytes) } };
    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference(LayOut(upload, fakes), upload.Entries, data, jobs) };
    ASSERT_EQ(built.size(), 4u * step * 16u);

    for (std::size_t member{ 0 }; member < 4; ++member)
    {
        std::vector<std::uint8_t> expected(constants.size(), 0);
        if (palettes[member].empty()) expected = constants;
        else GhostInstancing::BuildMemberRows(constants, match, palettes[member], expected);
        EXPECT_EQ(std::memcmp(built.data() + member * step * 16u, expected.data(), expected.size()), 0) << "member " << member;
    }
}

TEST(GhostInstancingTests, AMemberWithAnEntryOutsideTheTableOrThePaletteKeepsTheFixedRows)
{
    const std::vector<std::uint8_t> lead{ MakePalette(6, 0.5f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 0, 3, 0) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    const std::vector<std::uint8_t> data{ GhostInstancing::BuildDrawData(constants, match, 9) };
    const std::array<GhostPaletteEntry, 1> table{ GhostPaletteEntry{} };
    const std::array<GhostRowJob, 1> jobs{ GhostRowJob{ .Members = 2, .Rows = 3, .Step = 9, .FirstTable = 0, .FixedOffset = GhostInstancing::GetFixedOffset(3) } };
    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference({}, table, data, jobs) };
    ASSERT_EQ(built.size(), 2u * 9u * 16u);
    EXPECT_EQ(std::memcmp(built.data(), constants.data(), constants.size()), 0);
    EXPECT_EQ(std::memcmp(built.data() + 9 * 16, constants.data(), constants.size()), 0);
    EXPECT_NE(k_NoPaletteRow, 0u);
}

TEST(GhostInstancingTests, TheFirstObjectOfAGroupTakesItsOwnRowsWhenTheMapWasMadeByAnother)
{
    // The map of a draw is cached with the constants of the first object that made it. A later group whose first object has another pose must draw it with its
    // own rows, not with the cached ones (2026-12-16: the base ghosts lost their body).
    const std::vector<std::uint8_t> older{ MakePalette(6, 0.5f) };
    const std::vector<std::uint8_t> olderConstants{ MakeConstants(older, 0, 3, 0) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(olderConstants, older) };
    ASSERT_GT(match.Rows, 0u);

    const std::uint32_t step{ static_cast<std::uint32_t>((olderConstants.size() + 15) / 16) };
    const std::vector<std::uint8_t> data{ GhostInstancing::BuildDrawData(olderConstants, match, step) };

    const std::vector<std::uint8_t> lead{ MakePalette(6, 900.0f) };
    std::vector<std::uint8_t> leadConstants(olderConstants.size(), 0);
    GhostInstancing::BuildMemberRows(olderConstants, match, lead, leadConstants);
    ASSERT_NE(std::memcmp(leadConstants.data(), olderConstants.data(), olderConstants.size()), 0);

    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    std::vector<FakePalette> fakes(2);
    fakes[0].Bytes = lead;
    fakes[1].Bytes = MakePalette(6, 50.0f);
    const auto upload{ GhostInstancing::BuildPaletteUpload(plan, fakes) };

    const std::array<GhostRowJob, 1> jobs{ GhostRowJob{ .Members = 1, .Rows = static_cast<std::uint32_t>(olderConstants.size() / k_PaletteRowBytes), .Step = step,
        .FirstTable = plan.Groups[0].TableStart, .FixedOffset = GhostInstancing::GetFixedOffset(olderConstants.size() / k_PaletteRowBytes) } };
    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference(LayOut(upload, fakes), upload.Entries, data, jobs) };
    EXPECT_EQ(std::memcmp(built.data(), leadConstants.data(), leadConstants.size()), 0);
}

// GR5 B1b: the jobs of a frame, built into one output and one dispatch.
TEST(GhostInstancingTests, TheJobsOfAFrameAreOnePerBatchOfEachKnownDrawOfEachInstancedGroup)
{
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    // Group 0: definition 0xA with 3 objects. Group 1: definition 0xB with 3. Group 2: definition 0xC (not known yet, a Probe). Group 3: definition 0xD with one object.
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0),
        MakePlanSlot(3, true, true, 0xB, 0, 0), MakePlanSlot(4, true, true, 0xB, 0, 0), MakePlanSlot(5, true, true, 0xB, 0, 0),
        MakePlanSlot(6, true, true, 0xC, 0, 0), MakePlanSlot(7, true, true, 0xC, 0, 0), MakePlanSlot(8, true, true, 0xD, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t tag) { return tag == 0xC ? InstanceTagState::Unknown : InstanceTagState::Works; });
    ASSERT_EQ(plan.Groups.size(), 4u);
    plan.Groups[0].TableStart = 0;
    plan.Groups[1].TableStart = 3;

    // Definition A: two draws (steps 30 and 100), one batch each. Definition B: a draw of step 2000, two instances per batch, so two batches for three objects.
    std::unordered_map<std::uint32_t, std::vector<GhostJobSource>> sources{};
    sources[0xA] = { GhostJobSource{ .MapOffset = 0, .Rows = 9, .Step = 30, .FixedOffset = 48 }, GhostJobSource{ .MapOffset = 400, .Rows = 33, .Step = 100, .FixedOffset = 144 } };
    sources[0xB] = { GhostJobSource{ .MapOffset = 1000, .Rows = 600, .Step = 2000, .FixedOffset = 2400 } };
    sources[0xC] = { GhostJobSource{ .MapOffset = 5000, .Rows = 9, .Step = 30, .FixedOffset = 48 } };
    sources[0xD] = { GhostJobSource{ .MapOffset = 6000, .Rows = 9, .Step = 30, .FixedOffset = 48 } };

    GhostJobList list{};
    GhostInstancing::BuildJobList(plan, sources, 1u << 20, 4, list);
    ASSERT_EQ(list.Jobs.size(), 4u);
    EXPECT_EQ(list.Dropped, 0u);
    // The threads follow one another, the places are at multiples of 16 float4.
    EXPECT_EQ(list.Jobs[0].ThreadStart, 0u);
    EXPECT_EQ(list.Jobs[0].Members, 3u);
    EXPECT_EQ(list.Jobs[0].Step, 30u);
    EXPECT_EQ(list.Jobs[0].FirstTable, 0u);
    EXPECT_EQ(list.Jobs[0].OutFloat4, 0u);
    EXPECT_EQ(list.Jobs[1].ThreadStart, 90u);
    EXPECT_EQ(list.Jobs[1].MapOffset, 400u);
    EXPECT_EQ(list.Jobs[1].OutFloat4, 96u);
    EXPECT_EQ(list.Jobs[2].ThreadStart, 390u);
    EXPECT_EQ(list.Jobs[2].Members, 2u);
    EXPECT_EQ(list.Jobs[2].FirstTable, 3u);
    EXPECT_EQ(list.Jobs[2].OutFloat4, 96u + 304u);
    EXPECT_EQ(list.Jobs[3].ThreadStart, 390u + 4000u);
    EXPECT_EQ(list.Jobs[3].Members, 1u);
    EXPECT_EQ(list.Jobs[3].FirstTable, 5u);
    EXPECT_EQ(list.Jobs[3].OutFloat4 % 16u, 0u);
    EXPECT_EQ(list.Threads, 390u + 4000u + 2000u);
    ASSERT_EQ(list.ChunkFloat4s.size(), 1u);
    EXPECT_EQ(list.ChunkFloat4s[0], list.Jobs[3].OutFloat4 + 2000u);

    // A batch is found by its first table index and the map of its draw.
    ASSERT_NE(GhostInstancing::FindJob(list, 0, 400), nullptr);
    EXPECT_EQ(GhostInstancing::FindJob(list, 0, 400)->First, 96u);
    ASSERT_NE(GhostInstancing::FindJob(list, 5, 1000), nullptr);
    EXPECT_EQ(GhostInstancing::FindJob(list, 5, 1000)->First, list.Jobs[3].OutFloat4);
    EXPECT_EQ(GhostInstancing::FindJob(list, 4, 1000), nullptr);
    EXPECT_EQ(GhostInstancing::FindJob(list, 0, 401), nullptr);
    // Not a group of Instance (a Probe, a group of one), and a definition with no known draw: no job.
    EXPECT_EQ(GhostInstancing::FindJob(list, 6, 5000), nullptr);
    EXPECT_EQ(GhostInstancing::FindJob(list, 8, 6000), nullptr);

    // No known draw at all: no job and no chunk.
    GhostInstancing::BuildJobList(plan, {}, 1u << 20, 4, list);
    EXPECT_TRUE(list.Jobs.empty());
    EXPECT_TRUE(list.ChunkFloat4s.empty());
    EXPECT_EQ(list.Threads, 0u);
}

TEST(GhostInstancingTests, DrawsWithTheSameMapShareAJobAndTheChunksHoldTheWindowOfEveryBatch)
{
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    plan.Groups[0].TableStart = 0;

    // Two draws (the albedo and the color pass) with the same map: one job. A third one with another map.
    std::unordered_map<std::uint32_t, std::vector<GhostJobSource>> sources{};
    const GhostJobSource same{ .MapOffset = 64, .Rows = 9, .Step = 4000, .FixedOffset = 48 };
    sources[0xA] = { same, same, GhostJobSource{ .MapOffset = 9000, .Rows = 9, .Step = 4000, .FixedOffset = 48 } };

    GhostJobList list{};
    // Chunks of 8192 float4 (a window is 4096): a job of 2 x 4000 float4 does not exist (one instance per batch), so each batch takes 4000 -> aligned 4000.
    GhostInstancing::BuildJobList(plan, sources, 8192, 2, list);
    // 2 batches of one object each for the first map, 2 for the second: 4 jobs. The window of 4096 must fit: 0 and 4000 do not, so the second is in the next chunk.
    ASSERT_EQ(list.Jobs.size(), 4u);
    ASSERT_NE(GhostInstancing::FindJob(list, 0, 64), nullptr);
    EXPECT_EQ(GhostInstancing::FindJob(list, 0, 64)->Chunk, 0u);
    EXPECT_EQ(GhostInstancing::FindJob(list, 0, 64)->First, 0u);
    ASSERT_NE(GhostInstancing::FindJob(list, 1, 64), nullptr);
    EXPECT_EQ(GhostInstancing::FindJob(list, 1, 64)->Chunk, 0u);
    EXPECT_EQ(GhostInstancing::FindJob(list, 1, 64)->First, 4000u);
    // After 4000 + 4000 float4 in the chunk the window of the next does not fit (8000 + 4096 > 8192): the chunk ends, and the third job goes to chunk 1.
    ASSERT_NE(GhostInstancing::FindJob(list, 0, 9000), nullptr);
    EXPECT_EQ(GhostInstancing::FindJob(list, 0, 9000)->Chunk, 1u);
    EXPECT_EQ(GhostInstancing::FindJob(list, 0, 9000)->First, 0u);
    EXPECT_EQ(list.Jobs[2].OutFloat4, 8192u);
    for (const auto& [id, place] : list.Places) EXPECT_LE(place.First + 4096u, 8192u);

    // With one chunk only, what does not fit is left out and counted.
    GhostInstancing::BuildJobList(plan, sources, 8192, 1, list);
    EXPECT_EQ(list.Jobs.size(), 2u);
    EXPECT_EQ(list.Dropped, 2u);
    EXPECT_EQ(GhostInstancing::FindJob(list, 0, 9000), nullptr);
    ASSERT_EQ(list.ChunkFloat4s.size(), 1u);
}

TEST(GhostInstancingTests, TheShaderFindsItsJobByThreadAndBuildsTheRowsOfEachDrawByteForByte)
{
    // Two draws of one group (different rows and sizes) in one buffer of maps, two jobs, one dispatch.
    const std::vector<std::uint8_t> lead{ MakePalette(14, 0.5f) };
    const std::vector<std::uint8_t> constantsA{ MakeConstants(lead, 2, 4, 1) };
    const std::vector<std::uint8_t> constantsB{ MakeConstants(lead, 7, 2, 3) };
    const PaletteRowMatch matchA{ GhostInstancing::FindPaletteRows(constantsA, lead) };
    const PaletteRowMatch matchB{ GhostInstancing::FindPaletteRows(constantsB, lead) };
    ASSERT_GT(matchA.Rows, 0u);
    ASSERT_GT(matchB.Rows, 0u);
    const auto stepOf{ [](const std::vector<std::uint8_t>& constants) { return static_cast<std::uint32_t>((constants.size() + 15) / 16); } };
    const std::uint32_t stepA{ stepOf(constantsA) };
    const std::uint32_t stepB{ stepOf(constantsB) };

    std::vector<std::uint8_t> maps{ GhostInstancing::BuildDrawData(constantsA, matchA, stepA) };
    maps.resize((maps.size() + 15) / 16 * 16, 0);
    const auto offsetB{ static_cast<std::uint32_t>(maps.size()) };
    const std::vector<std::uint8_t> dataB{ GhostInstancing::BuildDrawData(constantsB, matchB, stepB) };
    maps.insert(maps.end(), dataB.begin(), dataB.end());

    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    const std::vector<std::vector<std::uint8_t>> palettes{ lead, MakePalette(14, 1000.0f), MakePalette(5, 2000.0f) };
    std::vector<FakePalette> fakes(3);
    for (std::size_t index{ 0 }; index < palettes.size(); ++index) fakes[index].Bytes = palettes[index];
    const auto upload{ GhostInstancing::BuildPaletteUpload(plan, fakes) };

    std::unordered_map<std::uint32_t, std::vector<GhostJobSource>> sources{};
    sources[0xA] = { GhostJobSource{ .MapOffset = 0, .Rows = static_cast<std::uint32_t>(constantsA.size() / k_PaletteRowBytes), .Step = stepA,
        .FixedOffset = GhostInstancing::GetFixedOffset(constantsA.size() / k_PaletteRowBytes) },
        GhostJobSource{ .MapOffset = offsetB, .Rows = static_cast<std::uint32_t>(constantsB.size() / k_PaletteRowBytes), .Step = stepB,
            .FixedOffset = GhostInstancing::GetFixedOffset(constantsB.size() / k_PaletteRowBytes) } };
    GhostJobList list{};
    GhostInstancing::BuildJobList(plan, sources, 1u << 20, 2, list);
    ASSERT_EQ(list.Jobs.size(), 2u);

    // Every thread belongs to the job that starts at or before it.
    EXPECT_EQ(GhostInstancing::FindJobIndex(list.Jobs, 0), 0u);
    EXPECT_EQ(GhostInstancing::FindJobIndex(list.Jobs, list.Jobs[1].ThreadStart - 1), 0u);
    EXPECT_EQ(GhostInstancing::FindJobIndex(list.Jobs, list.Jobs[1].ThreadStart), 1u);
    EXPECT_EQ(GhostInstancing::FindJobIndex(list.Jobs, list.Threads - 1), 1u);

    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference(LayOut(upload, fakes), upload.Entries, maps, list.Jobs) };
    const std::array<const std::vector<std::uint8_t>*, 2> constants{ &constantsA, &constantsB };
    const std::array<const PaletteRowMatch*, 2> matches{ &matchA, &matchB };
    for (std::size_t job{ 0 }; job < 2; ++job)
    {
        const GhostRowJob& made{ list.Jobs[job] };
        for (std::size_t member{ 0 }; member < made.Members; ++member)
        {
            std::vector<std::uint8_t> expected(constants[job]->size(), 0);
            GhostInstancing::BuildMemberRows(*constants[job], *matches[job], palettes[member], expected);
            const std::size_t at{ (static_cast<std::size_t>(made.OutFloat4) + member * made.Step) * 16u };
            ASSERT_LE(at + expected.size(), built.size());
            EXPECT_EQ(std::memcmp(built.data() + at, expected.data(), expected.size()), 0) << "job " << job << " member " << member;
        }
    }
}

// GR6 B: the list of the frame is decided before the preparation, the engine prepares only the first object of the groups drawn from nodes, and the list is settled
// with what each object became.
TEST(GhostInstancingTests, OnlyAGroupOfInstanceWithALayoutIsPreparedFromNodesAndItsFirstObjectStaysWithTheEngine)
{
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    // Definition A is checked (Instance, with a layout), B is checked without a layout, C is not checked yet (Probe), D is alone in its group, E has a layout but fails.
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xB, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0), MakePlanSlot(3, true, true, 0xC, 0, 0),
        MakePlanSlot(4, true, true, 0xA, 0, 0), MakePlanSlot(5, true, true, 0xB, 0, 0), MakePlanSlot(6, true, true, 0xC, 0, 0), MakePlanSlot(7, true, true, 0xD, 0, 0),
        MakePlanSlot(8, true, true, 0xE, 0, 0), MakePlanSlot(9, true, true, 0xE, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t tag) { return tag == 0xC ? InstanceTagState::Unknown : tag == 0xE ? InstanceTagState::Fails : InstanceTagState::Works; });
    GhostInstancing::MarkNodeGroups(plan, [](std::uint32_t tag) { return tag == 0xA || tag == 0xD || tag == 0xE || tag == 0xC; });

    ASSERT_EQ(plan.Groups.size(), 5u);
    EXPECT_TRUE(plan.Groups[0].IsFromNodes);
    EXPECT_EQ(plan.Groups[0].Slots, (std::vector<std::uint32_t>{ 0, 2, 4 }));
    EXPECT_EQ(plan.Groups[1].Action, GhostGroupAction::Instance);
    EXPECT_FALSE(plan.Groups[1].IsFromNodes);
    EXPECT_EQ(plan.Groups[2].Action, GhostGroupAction::Probe);
    EXPECT_FALSE(plan.Groups[2].IsFromNodes);
    EXPECT_EQ(plan.Groups[3].Action, GhostGroupAction::Alone);
    EXPECT_FALSE(plan.Groups[3].IsFromNodes);
    EXPECT_EQ(plan.Groups[4].Action, GhostGroupAction::Alone);
    EXPECT_FALSE(plan.Groups[4].IsFromNodes);

    // Without instancing nothing is prepared from nodes.
    GhostFramePlan off{ plan };
    off.IsInstancing = false;
    GhostInstancing::MarkNodeGroups(off, [](std::uint32_t) { return true; });
    EXPECT_TRUE(std::ranges::none_of(off.Groups, &GhostPlanGroup::IsFromNodes));
}

TEST(GhostInstancingTests, TheListIsSettledWithWhatEachObjectBecameAfterThePreparation)
{
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0), MakePlanSlot(3, true, true, 0xB, 0, 0),
        MakePlanSlot(4, true, true, 0xB, 0, 0), MakePlanSlot(5, true, true, 0xB, 0, 0), MakePlanSlot(6, true, true, 0xC, 0, 0), MakePlanSlot(7, true, true, 0xC, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    GhostInstancing::MarkNodeGroups(plan, [](std::uint32_t tag) { return tag == 0xA; });
    ASSERT_EQ(plan.Groups.size(), 3u);

    // A: the first object has an entry and its palette, the others come from nodes. B: the first one is hidden for the engine (no entry), a second has an entry and no
    // palette, the third is a normal one. C: the engine built none of them.
    const auto stateOf = [](std::uint32_t slot) -> GhostSlotState
    {
        switch (slot)
        {
        case 0: return GhostSlotState{ .HasEntry = true, .HasPalette = true };
        case 1:
        case 2: return GhostSlotState{ .HasPalette = true, .IsFromNodes = true };
        case 4: return GhostSlotState{ .HasEntry = true };
        case 5: return GhostSlotState{ .HasEntry = true, .HasPalette = true };
        default: return GhostSlotState{};
        }
    };
    GhostInstancing::SettlePlan(plan, stateOf);

    EXPECT_EQ(plan.Visible, (std::vector<std::uint32_t>{ 0, 1, 2, 4, 5 }));
    ASSERT_EQ(plan.Groups.size(), 2u);
    EXPECT_EQ(plan.Groups[0].Slots, (std::vector<std::uint32_t>{ 0, 1, 2 }));
    EXPECT_EQ(plan.Groups[0].Action, GhostGroupAction::Instance);
    EXPECT_TRUE(plan.Groups[0].IsFromNodes);
    // B has one object left: it is drawn alone, and the one with no palette is drawn on its own.
    EXPECT_EQ(plan.Groups[1].Slots, (std::vector<std::uint32_t>{ 5 }));
    EXPECT_EQ(plan.Groups[1].Action, GhostGroupAction::Alone);
    EXPECT_EQ(plan.Singles, (std::vector<std::uint32_t>{ 4 }));
}

TEST(GhostInstancingTests, TheListOfAFrameWithoutInstancingKeepsOnlyTheObjectsTheEngineBuilt)
{
    GhostFramePlan plan{};
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 1), MakePlanSlot(1, true, true, 0xA, 0, 2), MakePlanSlot(2, false, true, 0xA, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    GhostInstancing::SettlePlan(plan, [](std::uint32_t slot) { return GhostSlotState{ .HasEntry = slot != 1, .HasPalette = true }; });
    EXPECT_EQ(plan.Visible, (std::vector<std::uint32_t>{ 0 }));
    EXPECT_EQ(plan.Levels[0], 1);
    EXPECT_TRUE(plan.Groups.empty());
    EXPECT_TRUE(plan.Singles.empty());
}

TEST(GhostInstancingTests, TheEngineStartsAGroupFromNodesWithAnObjectThatAlreadyHoldsABlockOfRenderState)
{
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0), MakePlanSlot(3, true, true, 0xB, 0, 0),
        MakePlanSlot(4, true, true, 0xB, 0, 0), MakePlanSlot(5, true, true, 0xC, 0, 0), MakePlanSlot(6, true, true, 0xC, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    GhostInstancing::MarkNodeGroups(plan, [](std::uint32_t tag) { return tag != 0xC; });

    // Slot 2 holds a block (the first object of A changes), slot 3 does (B keeps its first), no slot of C does (it is not prepared from nodes anyway).
    const std::uint32_t changed{ GhostInstancing::ChooseLeads(plan, [](std::uint32_t slot) { return slot == 2 || slot == 3; }) };
    EXPECT_EQ(changed, 1u);
    ASSERT_EQ(plan.Groups.size(), 3u);
    EXPECT_EQ(plan.Groups[0].Slots.front(), 2u);
    EXPECT_EQ(plan.Groups[0].Slots.size(), 3u);
    EXPECT_EQ(plan.Groups[1].Slots, (std::vector<std::uint32_t>{ 3, 4 }));
    EXPECT_EQ(plan.Groups[2].Slots, (std::vector<std::uint32_t>{ 5, 6 }));

    // A group with no such object keeps its order.
    EXPECT_EQ(GhostInstancing::ChooseLeads(plan, [](std::uint32_t) { return false; }), 0u);
    EXPECT_EQ(plan.Groups[0].Slots.front(), 2u);
}

TEST(GhostInstancingTests, ThePartsOfAGroupThatTheEngineWouldPrepareWholeWaitForItsFirstObject)
{
    GhostFramePlan plan{};
    plan.IsInstancing = true;
    plan.Slots = { MakePlanSlot(0, true, true, 0xA, 0, 0), MakePlanSlot(1, true, true, 0xA, 0, 0), MakePlanSlot(2, true, true, 0xA, 0, 0), MakePlanSlot(3, true, true, 0xB, 0, 0),
        MakePlanSlot(4, true, true, 0xB, 0, 0), MakePlanSlot(5, true, true, 0xC, 0, 0) };
    GhostInstancing::BuildPlan(plan, [](std::uint32_t) { return InstanceTagState::Works; });
    GhostInstancing::MarkNodeGroups(plan, [](std::uint32_t tag) { return tag == 0xB; });

    // A is prepared whole (its first object, slot 0, goes first), B from nodes (no deferral), C is alone.
    std::vector<std::uint8_t> isDeferred(6, 0);
    EXPECT_EQ(GhostInstancing::MarkDeferred(plan, isDeferred), 2u);
    EXPECT_EQ(isDeferred, (std::vector<std::uint8_t>{ 0, 1, 1, 0, 0, 0 }));
}