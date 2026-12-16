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
    using Engine::Render::DrawCapture::Type::GhostFramePlan;
    using Engine::Render::DrawCapture::Type::GhostGroupAction;
    using Engine::Render::DrawCapture::Type::GhostPlanSlot;
    using Engine::Render::DrawCapture::Type::InstanceCell;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceGroupKeyHash;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_InstanceCellSize;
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