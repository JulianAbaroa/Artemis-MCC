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
    using Engine::Render::DrawCapture::Type::InstanceCell;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceGroupKeyHash;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_InstanceCellSize;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;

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

TEST(GhostInstancingTests, TheRowsNotFoundAreDescribedByRangesWithTheValuesTheSecondObjectGets)
{
    const std::vector<std::uint8_t> lead{ MakePalette(12, 0.5f) };
    const std::vector<std::uint8_t> member{ MakePalette(12, 1000.0f) };
    const std::vector<std::uint8_t> all{ MakeConstants(lead, 0, 6, 0) };
    const PaletteRowMatch allMatch{ GhostInstancing::FindPaletteRows(all, lead) };
    EXPECT_TRUE(GhostInstancing::DescribeUnmatchedRows(all, allMatch, lead, member).empty());

    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 0, 6, 3) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    const std::string text{ GhostInstancing::DescribeUnmatchedRows(constants, match, lead, member) };
    EXPECT_NE(text.find("6 rows found in the palette and 3 not found in 1 ranges (6-8)"), std::string::npos) << text;
    EXPECT_NE(text.find("row 6: constants ["), std::string::npos) << text;
    EXPECT_NE(text.find("at none"), std::string::npos) << text;
}

TEST(GhostInstancingTests, TheComparisonCountsTheRowsTheSecondObjectGetsWrong)
{
    const std::vector<std::uint8_t> lead{ MakePalette(12, 0.5f) };
    const std::vector<std::uint8_t> member{ MakePalette(12, 1000.0f) };
    const std::vector<std::uint8_t> constants{ MakeConstants(lead, 0, 6, 2) };
    const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(constants, lead) };
    const Vec3 delta{ .X = 10.0f, .Y = -20.0f, .Z = 0.5f };

    // The real constants of the second object: its palette rows, then the extra rows as the first object has them, except the last one (zeros, like the real ones).
    std::vector<std::uint8_t> real(constants.size(), 0);
    GhostInstancing::BuildMemberRows(constants, match, member, real);
    EXPECT_NE(GhostInstancing::DescribeMemberComparison(constants, real, match, member, delta).find("writes 0 rows wrong"), std::string::npos);

    std::memset(real.data() + 7 * k_PaletteRowBytes, 0, k_PaletteRowBytes);
    const std::string text{ GhostInstancing::DescribeMemberComparison(constants, real, match, member, delta) };
    EXPECT_NE(text.find("writes 1 rows wrong (rows of the palette 0, rows copied from the first object 1)"), std::string::npos) << text;
    EXPECT_NE(text.find("row 7 (copied)"), std::string::npos) << text;

    EXPECT_FALSE(GhostInstancing::DescribeMemberComparison(constants, std::span{ real }.first(real.size() - k_PaletteRowBytes), match, member, delta).empty());
}

TEST(GhostInstancingTests, TheBuffersOfTwoDrawsAreComparedByStageAndSlot)
{
    using Engine::Render::DrawCapture::Type::BoundBuffer;
    using Engine::Render::DrawCapture::Type::BoundStage;
    using Engine::Render::DrawCapture::Type::DrawSnapshot;

    const auto bytesOf = [](std::initializer_list<float> floats) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> bytes(floats.size() * sizeof(float), 0);
        std::memcpy(bytes.data(), floats.begin(), bytes.size());
        return bytes;
    };
    int first{ 0 };
    int second{ 0 };
    const auto buffer = [&](BoundStage stage, std::uint8_t slot, const void* resource, bool isCaptured, std::vector<std::uint8_t> bytes) -> BoundBuffer
    {
        return BoundBuffer{ .Stage = stage, .Slot = slot, .Resource = resource, .IsCaptured = isCaptured, .Bytes = std::move(bytes) };
    };

    DrawSnapshot a{};
    DrawSnapshot b{};
    a.Buffers.push_back(buffer(BoundStage::Pixel, 2, &first, true, bytesOf({ 1, 2, 3, 4, 5, 6, 7, 8 })));
    b.Buffers.push_back(buffer(BoundStage::Pixel, 2, &second, true, bytesOf({ 1, 2, 3, 4, 5, 6, 7, 9 })));
    a.Buffers.push_back(buffer(BoundStage::Vertex, 0, &first, true, bytesOf({ 1, 1, 1, 1 })));
    b.Buffers.push_back(buffer(BoundStage::Vertex, 0, &first, true, bytesOf({ 1, 1, 1, 1 })));
    a.Buffers.push_back(buffer(BoundStage::Vertex, 4, &first, false, {}));
    b.Buffers.push_back(buffer(BoundStage::Vertex, 4, &first, false, {}));
    a.Buffers.push_back(buffer(BoundStage::Input, 1, &first, false, {}));
    b.Buffers.push_back(buffer(BoundStage::Input, 1, &second, false, {}));
    a.Buffers.push_back(buffer(BoundStage::Vertex, 7, &first, false, {}));
    a.Views[3] = &first;
    b.Views[3] = &second;

    const std::string text{ GhostInstancing::DescribeBufferDifferences(a, b) };
    EXPECT_NE(text.find("differing buffers 3"), std::string::npos) << text;
    EXPECT_NE(text.find("PS cb2 (32 bytes): 1 of 2 rows differ; row 1 [5 6 7 8 | 40a00000 40c00000 40e00000 41000000] first, [5 6 7 9 | 40a00000 40c00000 40e00000 41100000] second"),
        std::string::npos) << text;
    EXPECT_NE(text.find("IA vb1 another buffer or offset"), std::string::npos) << text;
    EXPECT_NE(text.find("VS cb7 bound only in the first object"), std::string::npos) << text;
    EXPECT_NE(text.find("equal VS cb0"), std::string::npos) << text;
    EXPECT_NE(text.find("same buffer, bytes not seen VS cb4"), std::string::npos) << text;
    EXPECT_NE(text.find("pixel views that differ 3"), std::string::npos) << text;
}

TEST(GhostInstancingTests, ACompareIsOnlyAskedForAfterADiagnosedGroup)
{
    GhostInstancing instancing{};
    EXPECT_FALSE(instancing.TakeCompare(0xABC));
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

TEST(GhostInstancingTests, InstancingIsOffByDefaultAndTheCellSizeIsClamped)
{
    EntryInjectionStore store{};
    EXPECT_FALSE(store.IsInstancing());
    EXPECT_EQ(store.GetInstanceCellSize(), k_InstanceCellSize);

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

TEST(GhostInstancingTests, RowsNotFoundAreWrittenWithTheNearestRowReadByColumns)
{
    // A palette with its node kept by columns (float4x3), and constants by rows whose translation is moved by 10 20 30.
    constexpr std::size_t k_Header{ 0x48 };
    const std::array<float, k_RowFloats> columns{ 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 100.0f, 200.0f, 300.0f };
    const std::array<float, k_RowFloats> rows{ 1.0f, 4.0f, 7.0f, 110.0f, 2.0f, 5.0f, 8.0f, 220.0f, 3.0f, 6.0f, 9.0f, 330.0f };
    std::vector<std::uint8_t> palette(k_Header + k_PaletteRowBytes, 0);
    std::memcpy(palette.data() + k_Header, columns.data(), k_PaletteRowBytes);
    std::vector<std::uint8_t> constants(k_PaletteRowBytes, 0);
    std::memcpy(constants.data(), rows.data(), k_PaletteRowBytes);

    EXPECT_EQ(GhostInstancing::FindPaletteRows(constants, palette).Rows, 0u);
    const std::string text{ GhostInstancing::DescribeRowMismatch(constants, palette, Vec3{ .X = 1.0f, .Y = 2.0f, .Z = 3.0f }) };
    EXPECT_NE(text.find("read by columns: offset 72, rotation differs by 0, translation minus the palette 10.000 20.000 30.000"), std::string::npos) << text;
    EXPECT_NE(text.find("root 1.000 2.000 3.000"), std::string::npos) << text;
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