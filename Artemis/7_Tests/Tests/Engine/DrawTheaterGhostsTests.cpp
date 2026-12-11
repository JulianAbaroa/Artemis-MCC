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
    using Engine::Render::DrawCapture::System::FindGhostObject;
    using Engine::Render::DrawCapture::System::FindGhostSkins;
    using Engine::Render::DrawCapture::System::FindRecipeOwner;
    using Engine::Render::DrawCapture::System::MakeRecipeOwners;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::GhostSkinTable;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::RecipeOwner;
    using Engine::Render::DrawCapture::Type::SetObject;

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