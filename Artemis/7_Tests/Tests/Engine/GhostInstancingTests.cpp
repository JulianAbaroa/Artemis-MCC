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
    using Engine::Render::DrawCapture::Type::GhostPaletteEntry;
    using Engine::Render::DrawCapture::Type::GhostPlanSlot;
    using Engine::Render::DrawCapture::Type::GhostRowJob;
    using Engine::Render::DrawCapture::Type::InstanceCell;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceGroupKeyHash;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_InstanceCellSize;
    using Engine::Render::DrawCapture::Type::k_NoPaletteRow;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;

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
    EXPECT_EQ(upload.Bytes.size() % 16u, 0u);
    EXPECT_EQ(std::memcmp(upload.Bytes.data() + upload.Entries[2].Offset, palettes[2].Bytes.data(), palettes[2].Bytes.size()), 0);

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
    EXPECT_TRUE(GhostInstancing::IsMapValid(match, constants, constants, lead));
    EXPECT_TRUE(GhostInstancing::IsMapValid(match, constants, otherConstants, otherLead));

    // A found row that is not in the palette where the map says, a row that was in no palette that changed, another size or another number of rows: not valid.
    EXPECT_FALSE(GhostInstancing::IsMapValid(match, constants, otherConstants, lead));
    std::vector<std::uint8_t> changed{ constants };
    changed[5 * k_PaletteRowBytes + 3] ^= 0x01;
    EXPECT_FALSE(GhostInstancing::IsMapValid(match, constants, changed, lead));
    std::vector<std::uint8_t> shorter{ constants.begin(), constants.end() - static_cast<std::ptrdiff_t>(k_PaletteRowBytes) };
    EXPECT_FALSE(GhostInstancing::IsMapValid(match, constants, shorter, lead));
    EXPECT_FALSE(GhostInstancing::IsMapValid(PaletteRowMatch{}, constants, constants, lead));
    EXPECT_FALSE(GhostInstancing::IsMapValid(match, constants, constants, MakePalette(3, 0.5f)));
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

    const GhostRowJob job{ .Members = 4, .Rows = static_cast<std::uint32_t>(constants.size() / k_PaletteRowBytes), .Step = step, .FirstTable = plan.Groups[0].TableStart,
        .FixedOffset = GhostInstancing::GetFixedOffset(constants.size() / k_PaletteRowBytes) };
    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference(upload.Bytes, upload.Entries, data, job) };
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
    const GhostRowJob job{ .Members = 2, .Rows = 3, .Step = 9, .FirstTable = 0, .FixedOffset = GhostInstancing::GetFixedOffset(3) };
    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference({}, table, data, job) };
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

    const GhostRowJob job{ .Members = 1, .Rows = static_cast<std::uint32_t>(olderConstants.size() / k_PaletteRowBytes), .Step = step, .FirstTable = plan.Groups[0].TableStart,
        .FixedOffset = GhostInstancing::GetFixedOffset(olderConstants.size() / k_PaletteRowBytes) };
    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference(upload.Bytes, upload.Entries, data, job) };
    EXPECT_EQ(std::memcmp(built.data(), leadConstants.data(), leadConstants.size()), 0);
}