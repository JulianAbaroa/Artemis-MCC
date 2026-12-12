#include <gtest/gtest.h>

import Blam.Layout.Object.Type;
import Engine.Base.Puppet.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import std;

// P6 of the theater (Diseno/27): the owners a recipe keeps, the match of a ghost object to an owner by its definition and its nodes, the skins of every ghost, and
// the store the theater publishes its frames into.

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Engine::Render::DrawCapture::State::GhostFrameStore;
    using Engine::Render::DrawCapture::System::BuildGhostSkins;
    using Engine::Render::DrawCapture::System::AddToRecipe;
    using Engine::Render::DrawCapture::System::CountTeamRun;
    using Engine::Render::DrawCapture::System::FindGhostObject;
    using Engine::Render::DrawCapture::System::FindGhostSkins;
    using Engine::Render::DrawCapture::System::FindGhostTeam;
    using Engine::Render::DrawCapture::System::FindShapesToEmit;
    using Engine::Render::DrawCapture::System::FindRecipeOwner;
    using Engine::Render::DrawCapture::System::FindTeamColor;
    using Engine::Render::DrawCapture::System::FindTeamRgb;
    using Engine::Render::DrawCapture::System::ListOwnerTags;
    using Engine::Render::DrawCapture::System::MakeRecipeOwners;
    using Engine::Render::DrawCapture::System::NeedsTeamColor;
    using Engine::Render::DrawCapture::System::OrderGhostsByTeam;
    using Engine::Render::DrawCapture::System::PatchTeamColor;
    using Engine::Render::DrawCapture::Type::ExcludedShape;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::GhostSkinTable;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using Engine::Render::DrawCapture::Type::k_MaxTeamConstantBytes;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxBookShapes;
    using Engine::Render::DrawCapture::Type::TeamColorMatch;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::Recipe;
    using Engine::Render::DrawCapture::Type::RecipeAddition;
    using Engine::Render::DrawCapture::Type::RecipeDraw;
    using Engine::Render::DrawCapture::Type::RecipeOwner;
    using Engine::Render::DrawCapture::Type::RecipeShapeData;
    using Engine::Render::DrawCapture::Type::SegmentShape;
    using Engine::Render::DrawCapture::Type::SetObject;

    // The pixel cb0 of a red spartan as color_diff.py found it (172, 6, 6 over 255 at +0x00 and +0x10), the rest some other constants.
    constexpr std::array<float, 16> k_RedConstants{ 172.0f / 255.0f, 6.0f / 255.0f, 6.0f / 255.0f, 1.0f, 172.0f / 255.0f, 6.0f / 255.0f, 6.0f / 255.0f, 0.5f,
        0.25f, 0.0f, 3.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };

    auto Bytes(std::span<const float> floats) -> std::vector<std::byte>
    {
        std::vector<std::byte> bytes(floats.size() * sizeof(float));
        std::memcpy(bytes.data(), floats.data(), bytes.size());
        return bytes;
    }

    auto FloatAt(std::span<const std::byte> bytes, std::size_t index) -> float
    {
        float value{ 0.0f };
        std::memcpy(&value, bytes.data() + index * sizeof(float), sizeof(float));
        return value;
    }

    auto TeamGhost(std::uint8_t team) -> GhostPose
    {
        return GhostPose{ .Team = team };
    }

    constexpr std::uint32_t k_Spartan{ 0xE1000010 };
    constexpr std::uint32_t k_Rifle{ 0xE1000020 };

    auto Node(float x) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { x, 0.0f, 0.0f } };
    }

    // A model read with that many nodes, each with the identity as its inverse (so the skin of a node is its matrix).
    auto Mode(std::uint32_t nodes) -> ModeLayout
    {
        ModeLayout mode{ .Status = ModeStatus::Ok, .Tag = 1, .NodeCount = nodes };
        mode.Inverses.assign(nodes, Node(0.0f));
        return mode;
    }

    auto Owner(std::uint32_t handle, std::uint32_t tag, std::uint32_t nodes) -> RecipeOwner
    {
        return RecipeOwner{ .Handle = handle, .DefinitionTag = tag, .Mode = Mode(nodes) };
    }

    auto Object(std::uint32_t tag, std::size_t nodes, float x) -> GhostObject
    {
        return GhostObject{ .DefinitionTag = tag, .Nodes = std::vector<BoneMatrix>(nodes, Node(x)) };
    }
}

TEST(DrawTheaterGhostsTests, TheOwnersAreTheObjectsOfTheSetWithAModel)
{
    const ModeLayout spartan{ Mode(3) };
    ModeLayout broken{ Mode(2) };
    broken.Status = ModeStatus::NodeMismatch;

    std::vector<SetObject> objects(3);
    objects[0].Handle = 0x10001;
    objects[0].Mirror.DefinitionTag = k_Spartan;
    objects[0].Mode = &spartan;
    objects[1].Handle = 0x10002;
    objects[1].Mode = &broken;
    objects[2].Handle = 0x10003;

    const std::vector<RecipeOwner> owners{ MakeRecipeOwners(objects) };
    ASSERT_EQ(owners.size(), 1u);
    EXPECT_EQ(owners[0].Handle, 0x10001u);
    EXPECT_EQ(owners[0].DefinitionTag, k_Spartan);
    EXPECT_EQ(owners[0].Mode.NodeCount, 3u);

    EXPECT_EQ(FindRecipeOwner(owners, 0x10001), std::optional<std::size_t>{ 0 });
    EXPECT_FALSE(FindRecipeOwner(owners, 0x10002).has_value());
}

TEST(DrawTheaterGhostsTests, AGhostObjectMatchesByItsDefinitionAndItsNodes)
{
    const GhostPose ghost{ .Objects = { Object(k_Rifle, 2, 0.0f), Object(k_Spartan, 3, 0.0f), Object(k_Spartan, 3, 1.0f) } };
    std::vector<std::uint8_t> used(3, 0);

    EXPECT_EQ(FindGhostObject(ghost, k_Spartan, 3, used), std::optional<std::size_t>{ 1 });
    EXPECT_FALSE(FindGhostObject(ghost, k_Spartan, 4, used).has_value());
    EXPECT_FALSE(FindGhostObject(ghost, 0, 2, used).has_value());

    // A used object is skipped, so a second owner of the same definition takes the next one.
    used[1] = 1;
    EXPECT_EQ(FindGhostObject(ghost, k_Spartan, 3, used), std::optional<std::size_t>{ 2 });
}

TEST(DrawTheaterGhostsTests, EachGhostGetsTheSkinsOfTheOwnersItHas)
{
    const std::vector<RecipeOwner> owners{ Owner(0x10001, k_Spartan, 3), Owner(0x10002, k_Rifle, 2) };
    const std::vector<GhostPose> ghosts{
        GhostPose{ .Objects = { Object(k_Spartan, 3, 5.0f), Object(k_Rifle, 2, 7.0f) } },
        GhostPose{ .Objects = { Object(k_Spartan, 3, 9.0f) } },
        GhostPose{ .Objects = { Object(k_Spartan, 4, 1.0f) } } };

    GhostSkinTable table{};
    BuildGhostSkins(ghosts, owners, table);
    EXPECT_EQ(table.Ghosts, 3u);
    EXPECT_EQ(table.Owners, 2u);

    const auto* spartan{ FindGhostSkins(table, 0, 0) };
    ASSERT_NE(spartan, nullptr);
    ASSERT_EQ(spartan->size(), 3u);
    EXPECT_FLOAT_EQ((*spartan)[0].Values[3], 5.0f);

    const auto* rifle{ FindGhostSkins(table, 0, 1) };
    ASSERT_NE(rifle, nullptr);
    EXPECT_FLOAT_EQ((*rifle)[1].Values[3], 7.0f);

    // The second ghost has no rifle, the third has a biped with other nodes: those cells stay empty.
    ASSERT_NE(FindGhostSkins(table, 1, 0), nullptr);
    EXPECT_FLOAT_EQ((*FindGhostSkins(table, 1, 0))[2].Values[3], 9.0f);
    EXPECT_EQ(FindGhostSkins(table, 1, 1), nullptr);
    EXPECT_EQ(FindGhostSkins(table, 2, 0), nullptr);
    EXPECT_EQ(FindGhostSkins(table, 3, 0), nullptr);
    EXPECT_EQ(FindGhostSkins(table, 0, 2), nullptr);

    // A smaller frame reuses the table and leaves nothing of the old one.
    BuildGhostSkins(std::span<const GhostPose>{ ghosts.data() + 1, 1 }, owners, table);
    EXPECT_EQ(table.Ghosts, 1u);
    ASSERT_NE(FindGhostSkins(table, 0, 0), nullptr);
    EXPECT_FLOAT_EQ((*FindGhostSkins(table, 0, 0))[0].Values[3], 9.0f);
    EXPECT_EQ(FindGhostSkins(table, 0, 1), nullptr);
}

TEST(DrawTheaterGhostsTests, TheStoreHandsEachFrameOnceAndCapsTheGhosts)
{
    GhostFrameStore store{};
    EXPECT_FALSE(store.IsActive());
    store.SetActive(true);
    EXPECT_TRUE(store.IsActive());

    GhostFrame frame{};
    frame.Ghosts.resize(k_MaxGhosts + 5);
    store.Publish(std::move(frame));

    GhostFrame copy{};
    ASSERT_TRUE(store.CopyIfNewer(0, copy));
    EXPECT_EQ(copy.Ghosts.size(), k_MaxGhosts);
    EXPECT_NE(copy.Version, 0u);
    EXPECT_FALSE(store.CopyIfNewer(copy.Version, copy));

    const std::uint64_t seen{ copy.Version };
    store.Clear();
    ASSERT_TRUE(store.CopyIfNewer(seen, copy));
    EXPECT_TRUE(copy.Ghosts.empty());
}

TEST(DrawTheaterGhostsTests, TheTeamColorIsFoundWhereTheShaderReadsIt)
{
    const std::vector<std::byte> red{ Bytes(k_RedConstants) };
    const TeamColorMatch match{ FindTeamColor(red) };
    EXPECT_EQ(match.Slots, 0b11u);
    EXPECT_EQ(match.Team, 0u);

    // Only the secondary holds it.
    std::array<float, 16> secondary{ k_RedConstants };
    secondary[0] = 0.9f;
    EXPECT_EQ(FindTeamColor(Bytes(secondary)).Slots, 0b10u);

    // A blue one, a cb0 with no team color, one too short for the secondary and one larger than the emitter recolors.
    const std::array<float, 4> blue{ 10.0f / 255.0f, 45.0f / 255.0f, 153.0f / 255.0f, 1.0f };
    const TeamColorMatch blueMatch{ FindTeamColor(Bytes(blue)) };
    EXPECT_EQ(blueMatch.Slots, 0b01u);
    EXPECT_EQ(blueMatch.Team, 1u);
    const std::array<float, 8> none{ 0.5f, 0.5f, 0.5f, 1.0f, 0.1f, 0.2f, 0.3f, 1.0f };
    EXPECT_EQ(FindTeamColor(Bytes(none)).Slots, 0u);
    EXPECT_EQ(FindTeamColor(Bytes(none)).Team, k_NoTeam);
    std::vector<std::byte> large(k_MaxTeamConstantBytes + 16);
    std::memcpy(large.data(), red.data(), red.size());
    EXPECT_EQ(FindTeamColor(large).Slots, 0u);

    ASSERT_TRUE(FindTeamRgb(1).has_value());
    EXPECT_FLOAT_EQ((*FindTeamRgb(1))[2], 153.0f / 255.0f);
    EXPECT_FALSE(FindTeamRgb(2).has_value());
    EXPECT_FALSE(FindTeamRgb(k_NoTeam).has_value());
}

TEST(DrawTheaterGhostsTests, AGhostOfTheOtherTeamGetsItsColorAndNothingElseChanges)
{
    // Only a ghost of a measured team that is not the one the cb0 shows needs a copy.
    EXPECT_TRUE(NeedsTeamColor(0b11, 0, 1));
    EXPECT_FALSE(NeedsTeamColor(0b11, 0, 0));
    EXPECT_FALSE(NeedsTeamColor(0b11, 0, 4));
    EXPECT_FALSE(NeedsTeamColor(0b11, 0, k_NoTeam));
    EXPECT_FALSE(NeedsTeamColor(0, 0, 1));

    const std::vector<std::byte> red{ Bytes(k_RedConstants) };
    std::vector<std::byte> output(k_MaxTeamConstantBytes, std::byte{ 0x7F });
    ASSERT_TRUE(PatchTeamColor(red, 0b11, 1, output));
    EXPECT_FLOAT_EQ(FloatAt(output, 0), 10.0f / 255.0f);
    EXPECT_FLOAT_EQ(FloatAt(output, 1), 45.0f / 255.0f);
    EXPECT_FLOAT_EQ(FloatAt(output, 2), 153.0f / 255.0f);
    EXPECT_FLOAT_EQ(FloatAt(output, 3), 1.0f);
    EXPECT_FLOAT_EQ(FloatAt(output, 4), 10.0f / 255.0f);
    EXPECT_FLOAT_EQ(FloatAt(output, 6), 153.0f / 255.0f);
    EXPECT_FLOAT_EQ(FloatAt(output, 7), 0.5f);
    EXPECT_FLOAT_EQ(FloatAt(output, 10), 3.0f);

    // Only the slots asked for change.
    ASSERT_TRUE(PatchTeamColor(red, 0b10, 1, output));
    EXPECT_FLOAT_EQ(FloatAt(output, 0), 172.0f / 255.0f);
    EXPECT_FLOAT_EQ(FloatAt(output, 4), 10.0f / 255.0f);

    // A team that was not measured, an output too small or slots that do not fit leave the output as it was.
    std::vector<std::byte> untouched(k_MaxTeamConstantBytes, std::byte{ 0x7F });
    EXPECT_FALSE(PatchTeamColor(red, 0b11, 5, untouched));
    std::vector<std::byte> small(16);
    EXPECT_FALSE(PatchTeamColor(red, 0b11, 1, small));
    EXPECT_FALSE(PatchTeamColor(std::span<const std::byte>{ red.data(), 8 }, 0b11, 1, untouched));
    EXPECT_EQ(untouched[0], std::byte{ 0x7F });
}

TEST(DrawTheaterGhostsTests, TheGhostsGoInRunsOfOneTeam)
{
    const std::vector<GhostPose> ghosts{ TeamGhost(1), TeamGhost(0), TeamGhost(1), TeamGhost(k_NoTeam), TeamGhost(0) };
    std::vector<std::uint32_t> order{ 9, 9 };
    OrderGhostsByTeam(ghosts, order);
    EXPECT_EQ(order, (std::vector<std::uint32_t>{ 1, 4, 0, 2, 3 }));

    // The runs go by the team of the object that serves the owner: one owner, the teams of the ghosts above.
    GhostSkinTable table{ .Ghosts = 5, .Owners = 1 };
    table.Teams = { 1, 0, 1, k_NoTeam, 0 };
    EXPECT_EQ(CountTeamRun(table, 0, order, 0), 2u);
    EXPECT_EQ(CountTeamRun(table, 0, order, 1), 1u);
    EXPECT_EQ(CountTeamRun(table, 0, order, 2), 2u);
    EXPECT_EQ(CountTeamRun(table, 0, order, 4), 1u);
    EXPECT_EQ(CountTeamRun(table, 0, order, 5), 0u);

    // A list cut short (fewer ghosts allowed) ends the run there.
    EXPECT_EQ(CountTeamRun(table, 0, std::span<const std::uint32_t>{ order }.first(3), 2), 1u);
}

TEST(DrawTheaterGhostsTests, EachCellKeepsTheTeamOfItsObject)
{
    // A red ghost that carries a blue flag: the cell of the flag has the team of the flag, not the one of the ghost.
    constexpr std::uint32_t k_Flag{ 0xE1000030 };
    const std::vector<RecipeOwner> owners{ Owner(0x10001, k_Spartan, 3), Owner(0x10002, k_Flag, 2) };
    GhostObject spartan{ Object(k_Spartan, 3, 0.0f) };
    spartan.Team = 0;
    GhostObject flag{ Object(k_Flag, 2, 0.0f) };
    flag.Team = 1;
    const std::vector<GhostPose> ghosts{ GhostPose{ .Objects = { spartan, flag }, .Team = 0 }, GhostPose{ .Objects = { spartan }, .Team = 1 } };

    GhostSkinTable table{};
    BuildGhostSkins(ghosts, owners, table);
    EXPECT_EQ(FindGhostTeam(table, 0, 0), 0u);
    EXPECT_EQ(FindGhostTeam(table, 0, 1), 1u);
    EXPECT_EQ(FindGhostTeam(table, 1, 0), 0u);

    // An empty cell and one out of the table have no team.
    EXPECT_EQ(FindGhostTeam(table, 1, 1), k_NoTeam);
    EXPECT_EQ(FindGhostTeam(table, 2, 0), k_NoTeam);
    EXPECT_EQ(FindGhostTeam(table, 0, 2), k_NoTeam);
}

TEST(DrawTheaterGhostsTests, AFlagCapturedApartJoinsTheRecipe)
{
    Recipe recipe{ .Target = 0x10001 };
    recipe.Owners.push_back(Owner(0x10001, k_Spartan, 3));
    recipe.Shapes.push_back(RecipeShapeData{ .Draws = std::vector<RecipeDraw>(2) });
    recipe.Excluded[0] = 1;
    recipe.CopyBytes = 100;

    // The flag: its owner, the spartan again (the same handle stays once), a shape with draws on the same targets and an empty one.
    Recipe flag{ .Target = 0x10003 };
    flag.Owners.push_back(Owner(0x10003, 0xE1000030, 2));
    flag.Owners.push_back(Owner(0x10001, k_Spartan, 3));
    flag.Shapes.push_back(RecipeShapeData{ .Draws = std::vector<RecipeDraw>(3) });
    flag.Shapes.push_back(RecipeShapeData{});
    flag.Excluded[0] = 2;
    flag.OutOfShape.push_back(ExcludedShape{});
    flag.CopyBytes = 20;

    const RecipeAddition added{ AddToRecipe(recipe, std::move(flag)) };
    EXPECT_EQ(added.Draws, 3u);
    EXPECT_EQ(added.Owners, 1u);
    EXPECT_EQ(added.KnownOwners, 1u);
    EXPECT_FALSE(added.IsFull);
    EXPECT_EQ(recipe.Target, 0x10001u);
    ASSERT_EQ(recipe.Owners.size(), 2u);
    EXPECT_EQ(recipe.Owners[1].Handle, 0x10003u);
    ASSERT_EQ(recipe.Shapes.size(), 2u);
    EXPECT_EQ(recipe.Shapes[0].Draws.size(), 2u);
    EXPECT_EQ(recipe.Shapes[1].Draws.size(), 3u);
    EXPECT_EQ(recipe.Excluded[0], 3u);
    EXPECT_EQ(recipe.OutOfShape.size(), 1u);
    EXPECT_EQ(recipe.CopyBytes, 120u);
}

TEST(DrawTheaterGhostsTests, AClassTheRecipeHasIsNotAddedAgain)
{
    constexpr std::uint32_t k_Rifle{ 0xE1000040 };
    constexpr std::uint32_t k_Pistol{ 0xE1000050 };

    // The recipe of a bot holding a rifle.
    Recipe recipe{ .Target = 0x10001 };
    recipe.Owners.push_back(Owner(0x10001, k_Spartan, 3));
    recipe.Owners.push_back(Owner(0x10002, k_Rifle, 2));
    recipe.Shapes.push_back(RecipeShapeData{ .Draws = std::vector<RecipeDraw>(2) });

    // Another bot captured apart: its spartan and its rifle are classes the recipe has (other handles, same tags), only its pistol is new.
    Recipe other{ .Target = 0x10005 };
    other.Owners.push_back(Owner(0x10005, k_Spartan, 3));
    other.Owners.push_back(Owner(0x10006, k_Rifle, 2));
    other.Owners.push_back(Owner(0x10007, k_Pistol, 2));
    std::vector<RecipeDraw> draws(4);
    draws[0].ObjectHandle = 0x10005;
    draws[1].ObjectHandle = 0x10006;
    draws[2].ObjectHandle = 0x10007;
    draws[3].ObjectHandle = 0x10007;
    other.Shapes.push_back(RecipeShapeData{ .Draws = draws });

    // A shape with only draws of known classes is not added.
    std::vector<RecipeDraw> known(1);
    known[0].ObjectHandle = 0x10005;
    other.Shapes.push_back(RecipeShapeData{ .Draws = known });

    const RecipeAddition added{ AddToRecipe(recipe, std::move(other)) };
    EXPECT_EQ(added.Draws, 2u);
    EXPECT_EQ(added.Owners, 1u);
    EXPECT_EQ(added.KnownOwners, 2u);
    ASSERT_EQ(recipe.Owners.size(), 3u);
    EXPECT_EQ(recipe.Owners[2].DefinitionTag, k_Pistol);
    ASSERT_EQ(recipe.Shapes.size(), 2u);
    ASSERT_EQ(recipe.Shapes[1].Draws.size(), 2u);
    EXPECT_EQ(recipe.Shapes[1].Draws[0].ObjectHandle, 0x10007u);
    EXPECT_EQ(ListOwnerTags(recipe.Owners), (std::vector<std::uint32_t>{ k_Spartan, k_Rifle, k_Pistol }));
}

TEST(DrawTheaterGhostsTests, AFullRecipeTakesNoMoreObjects)
{
    Recipe recipe{ .Target = 0x10001 };
    recipe.Owners.push_back(Owner(0x10001, k_Spartan, 3));
    for (std::size_t i{ 0 }; i + 1 < k_RecipeMaxBookShapes; ++i) recipe.Shapes.push_back(RecipeShapeData{ .Draws = std::vector<RecipeDraw>(1) });

    // Two shapes do not fit in the one left: nothing is added, not even the owner.
    Recipe weapon{ .Target = 0x10009 };
    weapon.Owners.push_back(Owner(0x10009, 0xE1000060, 2));
    weapon.Shapes.push_back(RecipeShapeData{ .Draws = std::vector<RecipeDraw>(1) });
    weapon.Shapes.push_back(RecipeShapeData{ .Draws = std::vector<RecipeDraw>(1) });
    weapon.CopyBytes = 10;

    const RecipeAddition added{ AddToRecipe(recipe, std::move(weapon)) };
    EXPECT_TRUE(added.IsFull);
    EXPECT_EQ(added.Draws, 0u);
    EXPECT_EQ(recipe.Owners.size(), 1u);
    EXPECT_EQ(recipe.Shapes.size(), k_RecipeMaxBookShapes - 1);
    EXPECT_EQ(recipe.CopyBytes, 0u);
}

TEST(DrawTheaterGhostsTests, TheClassesOfTheOwnersHaveNoRepeatsAndNoZero)
{
    const std::vector<RecipeOwner> owners{ Owner(1, k_Spartan, 3), Owner(2, 0, 2), Owner(3, 0xE1000040, 2), Owner(4, k_Spartan, 3) };
    EXPECT_EQ(ListOwnerTags(owners), (std::vector<std::uint32_t>{ k_Spartan, 0xE1000040 }));
    EXPECT_TRUE(ListOwnerTags({}).empty());
}

TEST(DrawTheaterGhostsTests, EveryShapeOfTheSegmentIsEmittedOnce)
{
    // The shape of the spartan and the one of the flag are the same segment, a third one is another pass.
    SegmentShape opaque{};
    opaque.Pass = 1;
    SegmentShape other{};
    other.Pass = 2;
    const std::vector<SegmentShape> shapes{ opaque, other, opaque };

    EXPECT_EQ(FindShapesToEmit(shapes, opaque, 0), (std::vector<std::size_t>{ 0, 2 }));
    EXPECT_EQ(FindShapesToEmit(shapes, other, 0), (std::vector<std::size_t>{ 1 }));

    // A shape already emitted in this frame is left out.
    EXPECT_EQ(FindShapesToEmit(shapes, opaque, 0b001), (std::vector<std::size_t>{ 2 }));
    EXPECT_TRUE(FindShapesToEmit(shapes, opaque, 0b101).empty());

    SegmentShape none{};
    none.Pass = 3;
    EXPECT_TRUE(FindShapesToEmit(shapes, none, 0).empty());
}