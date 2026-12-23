#include <gtest/gtest.h>

#include <d3d11.h>
#include <wrl/client.h>

import Blam.Layout.Object.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

#pragma comment(lib, "d3d11.lib")

// GR6 A, the palette of a ghost object from its nodes: the skin matrix of a node (numbers by hand), the palette built from a layout, the layout deduced from a
// palette of the engine by content, and the check of an object against it.
// GR9b G: the palettes of the members built on the GPU, the upload of their nodes and the reference of the shader against the CPU build, and the shader against the
// reference on a software device.

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Engine::Render::DrawCapture::System::BuildMemberPalette;
    using Engine::Render::DrawCapture::System::BuildPaletteFromNodes;
    using Engine::Render::DrawCapture::System::BuildPaletteLists;
    using Engine::Render::DrawCapture::System::CheckGhostSkin;
    using Engine::Render::DrawCapture::System::ComposeSkin;
    using Engine::Render::DrawCapture::System::CompareSkinPalette;
    using Engine::Render::DrawCapture::System::CountPaletteMatrices;
    using Engine::Render::DrawCapture::System::DeduceSkinLayout;
    using Engine::Render::DrawCapture::System::DescribeSkinLayouts;
    using Engine::Render::DrawCapture::System::FindSkinHeader;
    using Engine::Render::DrawCapture::System::FindSkinLayout;
    using Engine::Render::DrawCapture::System::FitsSkinLayout;
    using Engine::Render::DrawCapture::System::RefineSkinLayout;
    using Engine::Render::DrawCapture::Type::GhostSkinCheck;
    using Engine::Render::DrawCapture::Type::GhostSkinEntry;
    using Engine::Render::DrawCapture::Type::GhostSkinLayout;
    using Engine::Render::DrawCapture::Type::GhostSkinReport;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::k_MaxSkinLayouts;
    using Engine::Render::DrawCapture::Type::k_NoSkinLayout;
    using Engine::Render::DrawCapture::Type::k_SkinAmbiguityChecks;

    constexpr std::size_t k_Header{ 0x48 };
    constexpr std::size_t k_Matrix{ 0x30 };

    auto Identity() -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, .Translation = { 0, 0, 0 } };
    }

    // A quarter turn about up: forward (0, 1, 0), left (-1, 0, 0), up (0, 0, 1).
    auto Quarter(float x, float y, float z) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 0, 1, 0, -1, 0, 0, 0, 0, 1 }, .Translation = { x, y, z } };
    }

    auto Moved(float x, float y, float z) -> BoneMatrix
    {
        BoneMatrix matrix{ Identity() };
        matrix.Translation = { x, y, z };
        return matrix;
    }

    // The header of a palette: its regions as (first, count), the rest zero.
    auto Header(std::initializer_list<std::pair<std::int16_t, std::uint16_t>> regions) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> header(k_Header, 0);
        const auto count{ static_cast<std::uint16_t>(regions.size()) };
        std::memcpy(header.data() + 2, &count, sizeof(count));
        std::size_t at{ 8 };
        for (const auto& [first, matrices] : regions)
        {
            std::memcpy(header.data() + at, &first, sizeof(first));
            std::memcpy(header.data() + at + 2, &matrices, sizeof(matrices));
            at += 4;
        }
        return header;
    }

    // The palette of an object: the header and the skin matrix of the node of each matrix.
    auto Palette(std::vector<std::uint8_t> header, const std::vector<BoneMatrix>& nodes, const std::vector<BoneMatrix>& inverses, const std::vector<std::uint8_t>& order) -> std::vector<std::uint8_t>
    {
        for (const std::uint8_t node : order)
        {
            const std::array<float, 12> skin{ ComposeSkin(nodes[node], inverses[node]) };
            const std::size_t at{ header.size() };
            header.resize(at + k_Matrix);
            std::memcpy(header.data() + at, skin.data(), k_Matrix);
        }
        return header;
    }

    auto PlainMode(const std::vector<BoneMatrix>& inverses, bool hasMaps, const std::vector<std::vector<std::uint8_t>>& maps) -> ModeLayout
    {
        ModeLayout mode{ .Status = ModeStatus::Ok, .HasNodeMaps = hasMaps, .NodeCount = static_cast<std::uint32_t>(inverses.size()), .Inverses = inverses };
        mode.Lists = BuildPaletteLists(ModeShape{ .NodeCount = mode.NodeCount, .RigidNodes = std::vector<std::int8_t>(maps.size(), -1), .NodeMaps = hasMaps ? maps : std::vector<std::vector<std::uint8_t>>{} });
        mode.MeshCount = static_cast<std::uint32_t>(maps.size());
        return mode;
    }

    void ExpectRows(const std::array<float, 12>& skin, const std::array<float, 12>& expected)
    {
        for (std::size_t index{ 0 }; index < 12; ++index) EXPECT_NEAR(skin[index], expected[index], 1.0e-6f) << "float " << index;
    }
}

TEST(GhostSkinTests, TheSkinMatrixOfIdentitiesIsTheIdentityByRows)
{
    ExpectRows(ComposeSkin(Identity(), Identity()), { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 });
}

TEST(GhostSkinTests, TheSkinMatrixRotatesTheInverseThroughTheNodeAndAddsItsPosition)
{
    // Node: a quarter turn at (1, 2, 3). Inverse: a move of (1, 0, 0). A point p goes to the node after it is moved: the quarter turn of (1, 0, 0) is (0, 1, 0), so the
    // position is (1, 3, 3), the forward vector (0, 1, 0), the left one (-1, 0, 0) and the up one (0, 0, 1). The rows are (f[i], l[i], u[i], p[i]).
    ExpectRows(ComposeSkin(Quarter(1, 2, 3), Moved(1, 0, 0)), { 0, -1, 0, 1, 1, 0, 0, 3, 0, 0, 1, 3 });
}

TEST(GhostSkinTests, TheSkinMatrixMultipliesTheScalesAndTheNodeScalesTheInversePosition)
{
    BoneMatrix node{ Identity() };
    node.Scale = 2.0f;
    BoneMatrix inverse{ Moved(1, 1, 1) };
    inverse.Scale = 0.5f;
    ExpectRows(ComposeSkin(node, inverse), { 1, 0, 0, 2, 0, 1, 0, 2, 0, 0, 1, 2 });

    node.Scale = 3.0f;
    node.Translation = { 0.5f, 0.0f, -1.0f };
    ExpectRows(ComposeSkin(node, Identity()), { 3, 0, 0, 0.5f, 0, 3, 0, 0, 0, 0, 3, -1 });
}

TEST(GhostSkinTests, ANodeAfterItsInverseIsTheIdentity)
{
    // The inverse of the quarter turn at (1, 2, 3): forward (0, -1, 0), left (1, 0, 0), up (0, 0, 1) and position (-2, 1, -3).
    const BoneMatrix inverse{ .Scale = 1.0f, .Rotation = { 0, -1, 0, 1, 0, 0, 0, 0, 1 }, .Translation = { -2, 1, -3 } };
    ExpectRows(ComposeSkin(Quarter(1, 2, 3), inverse), { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 });
}

TEST(GhostSkinTests, ThePaletteHoldsTheHeaderAndTheSkinMatrixOfTheNodeOfEachMatrix)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const std::vector<BoneMatrix> nodes{ Moved(5, 0, 0), Quarter(1, 1, 1), Moved(0, 3, 0) };
    const std::vector<std::uint8_t> header{ Header({ { 1, 2 } }) };

    // The matrices are the node 0, then the nodes 2 and 1 of a list of the model.
    const std::vector<std::uint8_t> expected{ Palette(header, nodes, inverses, { 0, 2, 1 }) };
    EXPECT_EQ(CountPaletteMatrices(expected), 3u);

    GhostSkinLayout layout{ .IsValid = true, .NodeCount = 3, .Matrices = 3, .Resolved = 3, .Header = header, .Nodes = { 0, 2, 1 }, .Inverses = inverses };
    std::vector<std::uint8_t> built(expected.size(), 0xCD);
    ASSERT_TRUE(BuildPaletteFromNodes(layout, nodes, built));
    EXPECT_EQ(built, expected);

    // What does not fit is refused: nodes of another count, a wrong size, a layout that is not valid.
    EXPECT_FALSE(BuildPaletteFromNodes(layout, std::span<const BoneMatrix>{ nodes }.first(2), built));
    std::vector<std::uint8_t> shorter(expected.size() - 1, 0);
    EXPECT_FALSE(BuildPaletteFromNodes(layout, nodes, shorter));
    layout.IsValid = false;
    EXPECT_FALSE(BuildPaletteFromNodes(layout, nodes, built));
}

TEST(GhostSkinTests, TheMatricesOfAPaletteAreCountedFromItsRanges)
{
    EXPECT_EQ(CountPaletteMatrices(Header({ { 0, 4 }, { 4, 3 } })), 7u);
    EXPECT_EQ(CountPaletteMatrices(Header({ { 2, 1 } })), 3u);
    EXPECT_EQ(CountPaletteMatrices(std::vector<std::uint8_t>(k_Header, 0)), 0u);
    EXPECT_EQ(CountPaletteMatrices(std::vector<std::uint8_t>(8, 0)), 0u);

    // With no region the count at +0 is the matrices, and the instance mesh has its own range.
    std::vector<std::uint8_t> counted(k_Header, 0);
    counted[0] = 5;
    EXPECT_EQ(CountPaletteMatrices(counted), 5u);
    std::vector<std::uint8_t> instance{ Header({ { 0, 2 } }) };
    instance[4] = 2;
    instance[6] = 3;
    EXPECT_EQ(CountPaletteMatrices(instance), 5u);
}

TEST(GhostSkinTests, TheLayoutIsDeducedFromTheContentOfThePaletteOfTheEngine)
{
    // A model with node maps: the matrix 0 is the node 0, and the region has the map of its mesh {3, 1}.
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0), Moved(0, 0, -3) };
    const std::vector<BoneMatrix> nodes{ Moved(5, 0, 0), Quarter(1, 1, 1), Moved(0, 3, 0), Quarter(2, 0, 2) };
    const ModeLayout mode{ PlainMode(inverses, true, { { 3, 1 } }) };
    const std::vector<std::uint8_t> palette{ Palette(Header({ { 1, 2 } }), nodes, inverses, { 0, 3, 1 }) };

    const GhostSkinLayout layout{ DeduceSkinLayout(palette, nodes, mode) };
    ASSERT_TRUE(layout.IsValid) << layout.Reason;
    EXPECT_EQ(layout.Nodes, (std::vector<std::uint8_t>{ 0, 3, 1 }));
    EXPECT_EQ(layout.Resolved, 3u);
    EXPECT_EQ(layout.Header, Header({ { 1, 2 } }));

    // Another pose of the same object is rebuilt exactly.
    const std::vector<BoneMatrix> other{ Moved(0, 7, 0), Quarter(-1, 4, 1), Moved(9, 3, 0), Moved(2, 2, 2) };
    const GhostSkinCheck check{ CompareSkinPalette(layout, other, Palette(Header({ { 1, 2 } }), other, inverses, { 0, 3, 1 })) };
    EXPECT_EQ(check.Matrices, 3u);
    EXPECT_EQ(check.Matched, 3u);
    EXPECT_LT(check.RotationError, 1.0e-6f);
    EXPECT_LT(check.PositionError, 1.0e-6f);
}

TEST(GhostSkinTests, NodesThatDidNotMoveAreToldApartWithTheListsOfTheModel)
{
    // The pose is the bind pose: every skin matrix is the identity, so the content gives every node for every matrix. The matrix 0 is the node 0 and the range
    // (1, 2) fits only the map {2, 3}.
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0), Moved(0, 0, -3) };
    const std::vector<BoneMatrix> nodes{ Identity(), Moved(1, 0, 0), Moved(0, 2, 0), Moved(0, 0, 3) };
    const ModeLayout mode{ PlainMode(inverses, true, { { 2, 3 } }) };
    const std::vector<std::uint8_t> palette{ Palette(Header({ { 1, 2 } }), nodes, inverses, { 0, 2, 3 }) };

    const GhostSkinLayout layout{ DeduceSkinLayout(palette, nodes, mode) };
    ASSERT_TRUE(layout.IsValid) << layout.Reason;
    EXPECT_EQ(layout.Nodes, (std::vector<std::uint8_t>{ 0, 2, 3 }));

    // A model with two maps of the same size that fit the content leaves the matrices undecided: the layout is not valid.
    const ModeLayout twoMaps{ PlainMode(inverses, true, { { 2, 3 }, { 1, 3 } }) };
    const GhostSkinLayout undecided{ DeduceSkinLayout(palette, nodes, twoMaps) };
    EXPECT_FALSE(undecided.IsValid);
    EXPECT_EQ(undecided.Resolved, 1u);
    EXPECT_NE(undecided.Reason.find("matrix 1"), std::string::npos) << undecided.Reason;
}

TEST(GhostSkinTests, AModelWithoutNodeMapsHasTheNodesInOrder)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const std::vector<BoneMatrix> nodes{ Identity(), Moved(1, 0, 0), Moved(0, 2, 0) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0 } }) };
    const std::vector<std::uint8_t> palette{ Palette(Header({ { 0, 3 } }), nodes, inverses, { 0, 1, 2 }) };

    const GhostSkinLayout layout{ DeduceSkinLayout(palette, nodes, mode) };
    ASSERT_TRUE(layout.IsValid) << layout.Reason;
    EXPECT_EQ(layout.Nodes, (std::vector<std::uint8_t>{ 0, 1, 2 }));
}

TEST(GhostSkinTests, AMatrixOfNoNodeAModelNotReadAndANodeCountThatDoesNotFitMakeTheLayoutInvalid)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0) };
    const std::vector<BoneMatrix> nodes{ Moved(4, 0, 0), Quarter(0, 1, 0) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0 } }) };
    std::vector<std::uint8_t> palette{ Palette(Header({ { 0, 2 } }), nodes, inverses, { 0, 1 }) };

    // The second matrix is changed so that it is the skin matrix of no node.
    const float wrong{ 77.0f };
    std::memcpy(palette.data() + k_Header + k_Matrix + 4, &wrong, sizeof(wrong));
    const GhostSkinLayout none{ DeduceSkinLayout(palette, nodes, mode) };
    EXPECT_FALSE(none.IsValid);
    EXPECT_EQ(none.Resolved, 1u);
    EXPECT_NE(none.Reason.find("no node"), std::string::npos) << none.Reason;

    const std::vector<std::uint8_t> good{ Palette(Header({ { 0, 2 } }), nodes, inverses, { 0, 1 }) };
    ModeLayout unread{ mode };
    unread.Status = ModeStatus::BadMode;
    EXPECT_FALSE(DeduceSkinLayout(good, nodes, unread).IsValid);
    EXPECT_FALSE(DeduceSkinLayout(good, std::span<const BoneMatrix>{ nodes }.first(1), mode).IsValid);
    EXPECT_FALSE(DeduceSkinLayout(std::span<const std::uint8_t>{ good }.first(k_Header + 10), nodes, mode).IsValid);
    EXPECT_FALSE(DeduceSkinLayout(std::vector<std::uint8_t>(k_Header, 0), nodes, mode).IsValid);
}

TEST(GhostSkinTests, TheCheckArmsTheLayoutFromTheFirstObjectAndComparesTheOthersWithIt)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0 } }) };
    const std::vector<std::uint8_t> header{ Header({ { 0, 3 } }) };
    GhostSkinLayout layout{};
    GhostSkinReport report{};

    const std::vector<BoneMatrix> first{ Moved(4, 0, 0), Quarter(0, 1, 0), Moved(3, 3, 3) };
    CheckGhostSkin(layout, mode, first, Palette(header, first, inverses, { 0, 1, 2 }), report);
    EXPECT_TRUE(layout.IsValid);
    EXPECT_EQ(report.Objects, 1u);
    EXPECT_EQ(report.Matched, 3u);
    EXPECT_TRUE(report.IsValid);

    const std::vector<BoneMatrix> second{ Moved(-4, 8, 0), Quarter(5, 1, 0), Moved(0, 3, 3) };
    CheckGhostSkin(layout, mode, second, Palette(header, second, inverses, { 0, 1, 2 }), report);
    EXPECT_EQ(report.Objects, 2u);
    EXPECT_EQ(report.Rebuilds, 0u);
    EXPECT_EQ(report.Matched, 3u);
    EXPECT_EQ(report.Matrices, 3u);
    EXPECT_LT(report.RotationError, 1.0e-6f);
    EXPECT_LT(report.PositionError, 1.0e-6f);
    EXPECT_TRUE(report.IsValid);

    // A matrix of the engine that is not what the nodes give is reported with its error.
    std::vector<std::uint8_t> off{ Palette(header, second, inverses, { 0, 1, 2 }) };
    float moved{};
    std::memcpy(&moved, off.data() + k_Header + (2 * k_Matrix) + 44, sizeof(moved));
    moved += 0.01f;
    std::memcpy(off.data() + k_Header + (2 * k_Matrix) + 44, &moved, sizeof(moved));
    CheckGhostSkin(layout, mode, second, off, report);
    EXPECT_FALSE(report.IsValid);
    EXPECT_EQ(report.Matched, 2u);
    EXPECT_NEAR(report.PositionError, 0.01f, 1.0e-4f);
    EXPECT_NE(report.Reason.find("1 matrices of 3"), std::string::npos) << report.Reason;

    // A palette with another header arms the layout again.
    CheckGhostSkin(layout, mode, second, Palette(Header({ { 0, 3 }, { 1, 1 } }), second, inverses, { 0, 1, 2 }), report);
    EXPECT_EQ(report.Rebuilds, 1u);
    EXPECT_TRUE(layout.IsValid);
}

// GR6 B0: a matrix that equals several nodes in a pose is told apart by the next poses, or taken as equal after k_SkinAmbiguityChecks of them.
TEST(GhostSkinTests, AMatrixThatEqualsSeveralNodesIsToldApartByTheNextPose)
{
    // The bind pose: every skin matrix is the identity, and the range (1, 2) fits both maps of the model, so the matrices 1 and 2 stay undecided (the matrix 0 is the node 0).
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0), Moved(0, 0, -3) };
    const std::vector<BoneMatrix> bind{ Identity(), Moved(1, 0, 0), Moved(0, 2, 0), Moved(0, 0, 3) };
    const ModeLayout mode{ PlainMode(inverses, true, { { 2, 3 }, { 1, 3 } }) };
    const std::vector<std::uint8_t> header{ Header({ { 1, 2 } }) };
    GhostSkinLayout layout{ DeduceSkinLayout(Palette(header, bind, inverses, { 0, 2, 3 }), bind, mode) };
    ASSERT_FALSE(layout.IsValid);
    EXPECT_EQ(layout.Poses, 1u);
    EXPECT_EQ(layout.Pending.size(), 3u);
    EXPECT_EQ(layout.Pending[1].size(), 4u);
    EXPECT_NE(layout.Reason.find("matrix 1"), std::string::npos) << layout.Reason;

    // Another pose of another ghost: the skin matrices differ, so each matrix keeps one node.
    const std::vector<BoneMatrix> other{ Moved(0, 7, 0), Quarter(-1, 4, 1), Moved(9, 3, 0), Quarter(2, 2, 2) };
    EXPECT_TRUE(RefineSkinLayout(layout, Palette(header, other, inverses, { 0, 2, 3 }), other));
    ASSERT_TRUE(layout.IsValid) << layout.Reason;
    EXPECT_EQ(layout.Nodes, (std::vector<std::uint8_t>{ 0, 2, 3 }));
    EXPECT_EQ(layout.ByPoses, 2u);
    EXPECT_EQ(layout.PoseMatrix, 1u);
    EXPECT_EQ(layout.Poses, 2u);
    EXPECT_EQ(layout.EqualNodes, 0u);
    EXPECT_TRUE(layout.Pending.empty());

    // The layout rebuilds a third pose exactly.
    const std::vector<BoneMatrix> third{ Moved(3, 3, 3), Moved(1, 4, 1), Quarter(0, 0, 5), Moved(0, 0, 8) };
    EXPECT_EQ(CompareSkinPalette(layout, third, Palette(header, third, inverses, { 0, 2, 3 })).Matched, 3u);
}

TEST(GhostSkinTests, AnAmbiguityThatNoPoseResolvesTakesTheFirstNodeAfterTheChecks)
{
    // The nodes 2 and 3 have the same inverse and the same node matrix in every pose, so the matrices 1 and 2 equal both nodes always.
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0), Moved(0, -2, 0) };
    const ModeLayout mode{ PlainMode(inverses, true, { { 2, 3 }, { 3, 2 } }) };
    const std::vector<std::uint8_t> header{ Header({ { 1, 2 } }) };
    const auto pose = [](float seed) { return std::vector<BoneMatrix>{ Moved(seed, 0, 0), Quarter(seed, 1, 0), Moved(0, 3 + seed, 0), Moved(0, 3 + seed, 0) }; };

    std::vector<BoneMatrix> nodes{ pose(0.0f) };
    GhostSkinLayout layout{ DeduceSkinLayout(Palette(header, nodes, inverses, { 0, 2, 3 }), nodes, mode) };
    ASSERT_FALSE(layout.IsValid);
    ASSERT_EQ(layout.Poses, 1u);

    for (std::uint32_t poseIndex{ 2 }; poseIndex < k_SkinAmbiguityChecks; ++poseIndex)
    {
        nodes = pose(static_cast<float>(poseIndex));
        ASSERT_TRUE(RefineSkinLayout(layout, Palette(header, nodes, inverses, { 0, 2, 3 }), nodes));
        ASSERT_FALSE(layout.IsValid) << "pose " << poseIndex;
        EXPECT_EQ(layout.Poses, poseIndex);
    }

    // The last check: the nodes that stayed are taken as equal, the first one of each matrix.
    nodes = pose(100.0f);
    ASSERT_TRUE(RefineSkinLayout(layout, Palette(header, nodes, inverses, { 0, 2, 3 }), nodes));
    ASSERT_TRUE(layout.IsValid) << layout.Reason;
    EXPECT_EQ(layout.Poses, k_SkinAmbiguityChecks);
    EXPECT_EQ(layout.EqualNodes, 2u);
    EXPECT_EQ(layout.ByPoses, 0u);
    EXPECT_EQ(layout.Nodes, (std::vector<std::uint8_t>{ 0, 2, 2 }));

    // The palette built with them is the one of the engine, the equal nodes having the same skin matrix.
    const std::vector<BoneMatrix> last{ pose(7.0f) };
    EXPECT_EQ(CompareSkinPalette(layout, last, Palette(header, last, inverses, { 0, 2, 3 })).Matched, 3u);
}

TEST(GhostSkinTests, ARefinementThatNoNodeFitsAsksForTheLayoutToBeDeducedAgain)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0), Moved(0, 0, -3) };
    const std::vector<BoneMatrix> bind{ Identity(), Moved(1, 0, 0), Moved(0, 2, 0), Moved(0, 0, 3) };
    const ModeLayout mode{ PlainMode(inverses, true, { { 2, 3 }, { 1, 3 } }) };
    const std::vector<std::uint8_t> header{ Header({ { 1, 2 } }) };
    GhostSkinLayout layout{ DeduceSkinLayout(Palette(header, bind, inverses, { 0, 2, 3 }), bind, mode) };
    ASSERT_FALSE(layout.Pending.empty());

    // A palette with a matrix that is the skin matrix of no node of this pose, and nodes of another count.
    const std::vector<BoneMatrix> other{ Moved(0, 7, 0), Quarter(-1, 4, 1), Moved(9, 3, 0), Quarter(2, 2, 2) };
    std::vector<std::uint8_t> palette{ Palette(header, other, inverses, { 0, 2, 3 }) };
    const float wrong{ 99.0f };
    std::memcpy(palette.data() + k_Header + k_Matrix + 4, &wrong, sizeof(wrong));
    EXPECT_FALSE(RefineSkinLayout(layout, palette, other));
    EXPECT_FALSE(RefineSkinLayout(layout, Palette(header, other, inverses, { 0, 2, 3 }), std::span<const BoneMatrix>{ other }.first(2)));

    // The check of an object refines the layout with its pose and deduces it again when the refinement fails.
    GhostSkinReport report{};
    CheckGhostSkin(layout, mode, other, Palette(header, other, inverses, { 0, 2, 3 }), report);
    EXPECT_TRUE(layout.IsValid);
    EXPECT_EQ(report.ByPoses, 2u);
    EXPECT_EQ(report.Poses, 2u);
}

TEST(GhostSkinTests, ThePaletteOfAnObjectOfAGroupKeepsTheBytesAroundThePaletteOfTheFirstObject)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const std::vector<BoneMatrix> first{ Moved(4, 0, 0), Quarter(0, 1, 0), Moved(3, 3, 3) };
    const std::vector<BoneMatrix> second{ Moved(-4, 8, 0), Quarter(5, 1, 0), Moved(0, 3, 3) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0 } }) };
    const std::vector<std::uint8_t> header{ Header({ { 0, 3 } }) };

    // The bytes of the first object: 5 bytes before the palette and 7 after it.
    std::vector<std::uint8_t> lead(5, 0xAA);
    const std::vector<std::uint8_t> palette{ Palette(header, first, inverses, { 0, 1, 2 }) };
    lead.insert(lead.end(), palette.begin(), palette.end());
    lead.insert(lead.end(), 7, 0xBB);
    const std::span<const std::uint8_t> bytes{ std::span<const std::uint8_t>{ lead }.subspan(5) };

    GhostSkinLayout layout{};
    GhostSkinReport report{};
    CheckGhostSkin(layout, mode, first, bytes, report);
    ASSERT_TRUE(layout.IsValid);
    EXPECT_TRUE(FitsSkinLayout(layout, bytes));
    EXPECT_FALSE(FitsSkinLayout(layout, std::span<const std::uint8_t>{ lead }.subspan(0, 5 + k_Header + k_Matrix)));
    std::vector<std::uint8_t> other{ palette };
    other[2] = 2;
    EXPECT_FALSE(FitsSkinLayout(layout, other));

    std::vector<std::uint8_t> built{};
    ASSERT_TRUE(BuildMemberPalette(layout, second, lead, 5, built));
    std::vector<std::uint8_t> expected(5, 0xAA);
    const std::vector<std::uint8_t> rebuilt{ Palette(header, second, inverses, { 0, 1, 2 }) };
    expected.insert(expected.end(), rebuilt.begin(), rebuilt.end());
    expected.insert(expected.end(), 7, 0xBB);
    EXPECT_EQ(built, expected);

    // Nodes of another count, a palette that does not fit in the bytes and a layout that is not valid build nothing.
    EXPECT_FALSE(BuildMemberPalette(layout, std::span<const BoneMatrix>{ second }.first(2), lead, 5, built));
    EXPECT_FALSE(BuildMemberPalette(layout, second, lead, 13, built));
    layout.IsValid = false;
    EXPECT_FALSE(BuildMemberPalette(layout, second, lead, 5, built));
}

namespace
{
    // What ArmSkins does with the first object of a group: the layout of its header, a new one while the list is not full, else none.
    auto ArmLayout(std::vector<GhostSkinEntry>& skins, const ModeLayout& mode, const std::vector<BoneMatrix>& nodes, const std::vector<std::uint8_t>& palette) -> std::size_t
    {
        std::size_t index{ FindSkinHeader(skins, palette) };
        if (index == k_NoSkinLayout)
        {
            if (skins.size() >= k_MaxSkinLayouts) return k_NoSkinLayout;
            skins.emplace_back();
            index = skins.size() - 1;
        }

        GhostSkinReport report{};
        CheckGhostSkin(skins[index].Layout, mode, nodes, palette, report);
        return index;
    }
}

TEST(GhostSkinTests, TwoHeadersOfOneDefinitionKeepTheirOwnValidLayoutAndEachPaletteFindsIt)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0, 1, 2 } }) };
    const std::vector<std::uint8_t> header{ Header({ { 0, 3 } }) };
    const std::vector<std::uint8_t> other{ Header({ { 0, 2 }, { 2, 1 } }) };
    const std::vector<BoneMatrix> nodes{ Moved(1, 0, 0), Quarter(0, 1, 0), Moved(0, 3, 0) };
    const std::vector<std::uint8_t> first{ Palette(header, nodes, inverses, { 0, 1, 2 }) };
    const std::vector<std::uint8_t> second{ Palette(other, nodes, inverses, { 0, 1, 2 }) };

    std::vector<GhostSkinEntry> skins{};
    EXPECT_EQ(FindSkinLayout(skins, first), k_NoSkinLayout);
    EXPECT_EQ(ArmLayout(skins, mode, nodes, first), 0u);
    EXPECT_EQ(ArmLayout(skins, mode, nodes, second), 1u);
    ASSERT_EQ(skins.size(), 2u);
    EXPECT_TRUE(skins[0].Layout.IsValid);
    EXPECT_TRUE(skins[1].Layout.IsValid);
    EXPECT_EQ(skins[0].Layout.Header, header);
    EXPECT_EQ(skins[1].Layout.Header, other);
    EXPECT_EQ(FindSkinLayout(skins, first), 0u);
    EXPECT_EQ(FindSkinLayout(skins, second), 1u);
    EXPECT_EQ(FindSkinHeader(skins, second), 1u);

    // The same header again finds its layout and adds none.
    EXPECT_EQ(ArmLayout(skins, mode, nodes, first), 0u);
    EXPECT_EQ(skins.size(), 2u);
    EXPECT_FALSE(DescribeSkinLayouts(skins).empty());
}

TEST(GhostSkinTests, AValidLayoutIsNotLostWhenAnotherHeaderComesWhoseDeductionIsNotValid)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0, 1, 2 } }) };
    const std::vector<std::uint8_t> header{ Header({ { 0, 3 } }) };
    const std::vector<std::uint8_t> other{ Header({ { 0, 2 }, { 2, 1 } }) };
    const std::vector<BoneMatrix> nodes{ Moved(1, 0, 0), Quarter(0, 1, 0), Moved(0, 3, 0) };
    const std::vector<std::uint8_t> first{ Palette(header, nodes, inverses, { 0, 1, 2 }) };

    std::vector<GhostSkinEntry> skins{};
    ASSERT_EQ(ArmLayout(skins, mode, nodes, first), 0u);
    ASSERT_TRUE(skins[0].Layout.IsValid);

    // A palette of another header whose matrices are the skin matrix of no node: its layout is not valid, the first one stays and still fits.
    std::vector<std::uint8_t> strange{ Palette(other, nodes, inverses, { 0, 1, 2 }) };
    const float wrong{ 123.0f };
    std::memcpy(strange.data() + k_Header + 4, &wrong, sizeof(wrong));
    EXPECT_EQ(ArmLayout(skins, mode, nodes, strange), 1u);
    ASSERT_EQ(skins.size(), 2u);
    EXPECT_FALSE(skins[1].Layout.IsValid);
    EXPECT_TRUE(skins[0].Layout.IsValid);
    EXPECT_EQ(FindSkinLayout(skins, first), 0u);
    EXPECT_EQ(FindSkinLayout(skins, strange), k_NoSkinLayout);
    EXPECT_EQ(FindSkinHeader(skins, strange), 1u);
}

TEST(GhostSkinTests, AFullListTakesNoNewHeaderAndTheSearchFindsNone)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0, 1, 2 } }) };
    const std::vector<BoneMatrix> nodes{ Moved(1, 0, 0), Quarter(0, 1, 0), Moved(0, 3, 0) };

    // Headers with another count of regions (the regions past the first are empty): the same matrices, another header each.
    std::vector<GhostSkinEntry> skins{};
    for (std::int16_t start{ 0 }; start < static_cast<std::int16_t>(k_MaxSkinLayouts); ++start)
    {
        std::vector<std::uint8_t> header{ Header({ { 0, 3 } }) };
        header[2] = static_cast<std::uint8_t>(start + 1);
        ASSERT_EQ(ArmLayout(skins, mode, nodes, Palette(header, nodes, inverses, { 0, 1, 2 })), static_cast<std::size_t>(start));
    }
    ASSERT_EQ(skins.size(), k_MaxSkinLayouts);
    for (const GhostSkinEntry& entry : skins) EXPECT_TRUE(entry.Layout.IsValid);

    std::vector<std::uint8_t> extraHeader{ Header({ { 0, 3 } }) };
    extraHeader[2] = 0x7F;
    const std::vector<std::uint8_t> extra{ Palette(extraHeader, nodes, inverses, { 0, 1, 2 }) };
    EXPECT_EQ(FindSkinHeader(skins, extra), k_NoSkinLayout);
    EXPECT_EQ(ArmLayout(skins, mode, nodes, extra), k_NoSkinLayout);
    EXPECT_EQ(FindSkinLayout(skins, extra), k_NoSkinLayout);
    EXPECT_EQ(skins.size(), k_MaxSkinLayouts);
}


TEST(GhostSkinTests, TheBytesOfAHeaderAfterItsLastRegionDoNotMakeAnotherLayout)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const ModeLayout mode{ PlainMode(inverses, false, { { 0, 1, 2 } }) };
    const std::vector<BoneMatrix> nodes{ Moved(1, 0, 0), Quarter(0, 1, 0), Moved(0, 3, 0) };
    const std::vector<std::uint8_t> header{ Header({ { 0, 3 } }) };
    std::vector<std::uint8_t> stale{ header };
    stale[k_Header - 1] = 0x5A;
    stale[k_Header - 6] = 0x11;

    std::vector<GhostSkinEntry> skins{};
    ASSERT_EQ(ArmLayout(skins, mode, nodes, Palette(header, nodes, inverses, { 0, 1, 2 })), 0u);
    ASSERT_TRUE(skins[0].Layout.IsValid);

    // The engine reads the pairs up to its count of regions: what the cache left after them is the same header.
    const std::vector<std::uint8_t> other{ Palette(stale, nodes, inverses, { 0, 1, 2 }) };
    EXPECT_EQ(FindSkinHeader(skins, other), 0u);
    EXPECT_EQ(FindSkinLayout(skins, other), 0u);
    EXPECT_EQ(ArmLayout(skins, mode, nodes, other), 0u);
    EXPECT_EQ(skins.size(), 1u);
}

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Engine::Render::DrawCapture::System::GhostInstancing;
    using Engine::Render::DrawCapture::System::GhostPaletteSkin;
    using Engine::Render::DrawCapture::Type::FakePalette;
    using Engine::Render::DrawCapture::Type::GhostFramePlan;
    using Engine::Render::DrawCapture::Type::GhostGroupAction;
    using Engine::Render::DrawCapture::Type::GhostPaletteEntry;
    using Engine::Render::DrawCapture::Type::GhostPaletteUpload;
    using Engine::Render::DrawCapture::Type::GhostPlanGroup;
    using Engine::Render::DrawCapture::Type::GhostSkinJob;
    using Engine::Render::DrawCapture::Type::GhostSkinSource;

    // The layout of a definition of three nodes whose palette has four matrices (the node of the last one is the node of the second, its matrix a copy).
    auto MakeSkinLayout(const std::vector<BoneMatrix>& inverses) -> GhostSkinLayout
    {
        return GhostSkinLayout{ .IsValid = true, .NodeCount = 3, .Matrices = 4, .Resolved = 4, .Header = Header({ { 0, 4 } }), .Nodes = { 2, 0, 1, 0 },
            .Inverses = inverses };
    }

    // The bytes of a first object: prefix bytes before the palette (a multiple of 4) and 7 after it, so its size is no multiple of 16.
    auto MakeLeadBytes(const GhostSkinLayout& layout, const std::vector<BoneMatrix>& nodes, std::size_t prefix, std::uint8_t fill) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> bytes(prefix, fill);
        const std::vector<std::uint8_t> palette{ Palette(layout.Header, nodes, layout.Inverses, layout.Nodes) };
        bytes.insert(bytes.end(), palette.begin(), palette.end());
        bytes.insert(bytes.end(), 7, static_cast<std::uint8_t>(fill + 1));
        return bytes;
    }

    // What the buffer the rows read holds after the frame: the palettes copied as they are (the source up to RawBytes) and the ones the shader builds (its reference).
    auto LayOutSkinned(const GhostPaletteUpload& upload, std::span<const FakePalette> palettes, std::span<const GhostSkinSource> skins, std::vector<std::uint8_t>& source)
        -> std::vector<std::uint8_t>
    {
        source.assign(upload.SourceBytes, 0xEE);
        GhostInstancing::WritePalettes(upload, palettes, source, skins);
        std::vector<std::uint8_t> out(upload.TotalBytes, 0xCD);
        std::memcpy(out.data(), source.data(), upload.RawBytes);
        GhostPaletteSkin::BuildReference(source, upload.SkinJobs, out);
        return out;
    }
}

TEST(GhostSkinTests, ALayoutIsBuiltOnTheGpuOnlyWhenItsPartsHaveTheirSizesAndAMemberOnlyWhenItsPaletteFits)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    GhostSkinLayout layout{ MakeSkinLayout(inverses) };
    EXPECT_TRUE(GhostPaletteSkin::IsLayoutSkinnable(layout));

    const std::size_t size{ k_Header + 4 * k_Matrix };
    EXPECT_TRUE(GhostPaletteSkin::CanSkin(layout, 3, 8 + size, 8));
    EXPECT_TRUE(GhostPaletteSkin::CanSkin(layout, 3, size, 0));
    EXPECT_FALSE(GhostPaletteSkin::CanSkin(layout, 2, 8 + size, 8));
    EXPECT_FALSE(GhostPaletteSkin::CanSkin(layout, 3, 8 + size - 1, 8));
    EXPECT_FALSE(GhostPaletteSkin::CanSkin(layout, 3, 8 + size, 6));
    EXPECT_FALSE(GhostPaletteSkin::CanSkin(layout, 3, 4, 8));

    GhostSkinLayout invalid{ layout };
    invalid.IsValid = false;
    EXPECT_FALSE(GhostPaletteSkin::IsLayoutSkinnable(invalid));
    GhostSkinLayout shortHeader{ layout };
    shortHeader.Header.resize(k_Header - 4);
    EXPECT_FALSE(GhostPaletteSkin::IsLayoutSkinnable(shortHeader));
    GhostSkinLayout missingInverse{ layout };
    missingInverse.Inverses.pop_back();
    EXPECT_FALSE(GhostPaletteSkin::IsLayoutSkinnable(missingInverse));
    GhostSkinLayout outOfRange{ layout };
    outOfRange.Nodes[3] = 3;
    EXPECT_FALSE(GhostPaletteSkin::IsLayoutSkinnable(outOfRange));
}

// Two groups: the first one with its first object, two members built on the GPU and one with a palette of its own, the second one a member built on the GPU whose
// first object is in no group (its palette goes after the others), and a member whose first object has no palette (it keeps its empty entry).
TEST(GhostSkinTests, ThePalettesBuiltFromTheNodesOfTheUploadAreTheOnesTheCpuBuilds)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0) };
    const GhostSkinLayout layout{ MakeSkinLayout(inverses) };
    ASSERT_TRUE(GhostPaletteSkin::IsLayoutSkinnable(layout));

    const std::vector<std::vector<BoneMatrix>> nodes{
        { Moved(4, 0, 0), Quarter(0, 1, 0), Moved(3, 3, 3) },
        { Moved(-4, 8, 0), Quarter(5, 1, 0), Moved(0, 3, 3) },
        { Quarter(2, 2, 2), Moved(1, 0, 0), Quarter(-1, -1, 0.5f) },
        { Moved(9, 9, 9), Moved(8, 8, 8), Moved(7, 7, 7) },
        { Quarter(0, 0, 4), Moved(0, 0, 4), Moved(0, 4, 0) },
        { Moved(0.5f, 0.25f, 2), Quarter(3, 0, 0), Moved(-2, 0, 0) },
        { Moved(1, 1, 1), Moved(1, 1, 1), Moved(1, 1, 1) } };
    BoneMatrix scaled{ Quarter(1, 2, 3) };
    scaled.Scale = 2.0f;
    std::vector<std::vector<BoneMatrix>> skinNodes{ nodes };
    skinNodes[2][0] = scaled;

    std::vector<FakePalette> palettes(8);
    palettes[0].Bytes = MakeLeadBytes(layout, nodes[0], 8, 0xA0);
    palettes[3].Bytes = MakeLeadBytes(layout, nodes[3], 8, 0xB0);
    palettes[4].Bytes = MakeLeadBytes(layout, nodes[4], 12, 0xC0);

    std::vector<GhostSkinSource> skins(8);
    skins[1] = GhostSkinSource{ .Layout = &layout, .Lead = 0, .HeaderOffset = 8, .Nodes = skinNodes[1] };
    skins[2] = GhostSkinSource{ .Layout = &layout, .Lead = 0, .HeaderOffset = 8, .Nodes = skinNodes[2] };
    skins[5] = GhostSkinSource{ .Layout = &layout, .Lead = 4, .HeaderOffset = 12, .Nodes = skinNodes[5] };
    skins[6] = GhostSkinSource{ .Layout = &layout, .Lead = 7, .HeaderOffset = 8, .Nodes = skinNodes[6] };

    GhostFramePlan plan{};
    plan.Groups = { GhostPlanGroup{ .Action = GhostGroupAction::Instance, .Slots = { 0, 1, 2, 3 } }, GhostPlanGroup{ .Action = GhostGroupAction::Alone, .Slots = { 4 } },
        GhostPlanGroup{ .Action = GhostGroupAction::Instance, .Slots = { 5, 6 } } };

    const GhostPaletteUpload upload{ GhostInstancing::BuildPaletteUpload(plan, palettes, skins) };
    ASSERT_EQ(upload.Entries.size(), 6u);
    EXPECT_EQ(plan.Groups[2].TableStart, 4u);
    EXPECT_EQ(upload.Objects, 5u);
    ASSERT_EQ(upload.SkinJobs.size(), 3u);
    EXPECT_EQ(upload.SkinSlots, (std::vector<std::uint32_t>{ 1, 2, 5 }));
    ASSERT_EQ(upload.SkinLayouts.size(), 1u);
    ASSERT_EQ(upload.ExtraLeads.size(), 1u);
    EXPECT_EQ(upload.ExtraLeads[0].Slot, 4u);
    EXPECT_EQ(upload.Entries[5].Bytes, 0u);
    EXPECT_EQ(upload.RawBytes % 16u, 0u);
    EXPECT_EQ(GhostInstancing::ListSkinned(upload), (std::vector<std::uint32_t>{ 1, 2, 4 }));
    EXPECT_EQ(upload.SkinJobsOffset, upload.RawBytes);
    EXPECT_EQ(upload.TotalBytes % 16u, 0u);
    std::uint32_t threads{ 0 };
    for (const GhostSkinJob& job : upload.SkinJobs)
    {
        EXPECT_EQ(job.ThreadStart, threads);
        EXPECT_EQ(job.Destination % 16u, 0u);
        EXPECT_GE(job.Destination, upload.RawBytes);
        EXPECT_EQ(job.Nodes % 16u, 0u);
        EXPECT_EQ(job.NodeCount, 3u);
        threads += (job.Bytes + 15) / 16;
    }
    EXPECT_EQ(upload.SkinThreads, threads);
    EXPECT_EQ(upload.SkinJobs[1].Nodes - upload.SkinJobs[0].Nodes, 3u * 32u);
    ASSERT_EQ(upload.SkinGroupJobs.size(), 1u);
    EXPECT_EQ(upload.SkinGroupJobs[0], 0u);
    EXPECT_EQ(upload.SkinGroupsOffset, upload.SkinJobs[2].Nodes + 3u * 32u);
    EXPECT_EQ(upload.SkinJobs[2].Destination + (upload.SkinJobs[2].Bytes + 15) / 16 * 16, upload.TotalBytes);

    std::vector<std::uint8_t> source{};
    const std::vector<std::uint8_t> out{ LayOutSkinned(upload, palettes, skins, source) };
    for (std::size_t index{ 0 }; index < upload.Entries.size(); ++index)
    {
        const GhostPaletteEntry& entry{ upload.Entries[index] };
        if (entry.Bytes == 0) continue;

        const std::uint32_t slot{ upload.Slots[index] };
        std::vector<std::uint8_t> expected{ palettes[slot].Bytes };
        if (expected.empty())
        {
            ASSERT_TRUE(BuildMemberPalette(layout, skins[slot].Nodes, palettes[skins[slot].Lead].Bytes, skins[slot].HeaderOffset, expected)) << "slot " << slot;
        }
        ASSERT_EQ(entry.Bytes, expected.size()) << "slot " << slot;
        if (palettes[slot].Bytes.empty())
        {
            // Built on the GPU from packed nodes: the words outside the matrices are the same, the floats of the matrices within the rounding of the axes.
            const std::size_t matrices{ skins[slot].HeaderOffset + k_Header };
            EXPECT_EQ(std::memcmp(out.data() + entry.Offset, expected.data(), matrices), 0) << "slot " << slot;
            for (std::size_t at{ matrices }; at + 4 <= expected.size(); at += 4)
            {
                float built{};
                float cpu{};
                std::memcpy(&built, out.data() + entry.Offset + at, 4);
                std::memcpy(&cpu, expected.data() + at, 4);
                if (at < matrices + 4 * k_Matrix) EXPECT_NEAR(built, cpu, 1.0e-3f) << "slot " << slot << " byte " << at;
                else EXPECT_EQ(std::memcmp(&built, &cpu, 4), 0) << "slot " << slot << " byte " << at;
            }
        }
        else
        {
            EXPECT_EQ(std::memcmp(out.data() + entry.Offset, expected.data(), expected.size()), 0) << "slot " << slot;
        }
        // The bytes up to the multiple of 16 are zeros.
        for (std::size_t at{ entry.Offset + entry.Bytes }; at < (entry.Offset + entry.Bytes + 15) / 16 * 16; ++at) EXPECT_EQ(out[at], 0u) << "slot " << slot << " byte " << at;
    }

    // The first object in no group is in the source where the job of its member reads it.
    EXPECT_EQ(upload.SkinJobs[2].Lead, upload.ExtraLeads[0].Offset);
    EXPECT_EQ(std::memcmp(source.data() + upload.ExtraLeads[0].Offset, palettes[4].Bytes.data(), palettes[4].Bytes.size()), 0);

    // Without layouts nothing is built on the GPU and the source is what the rows read.
    const GhostPaletteUpload plain{ GhostInstancing::BuildPaletteUpload(plan, palettes) };
    EXPECT_TRUE(plain.SkinJobs.empty());
    EXPECT_EQ(plain.RawBytes, plain.TotalBytes);
    EXPECT_EQ(plain.SourceBytes, plain.TotalBytes);
    EXPECT_EQ(plain.Objects, 2u);
}

// The shader against the reference: many members with nodes of their own (fractions, scales and turns), so every float of every palette must be the one of the CPU.
TEST(GhostSkinTests, TheShaderBuildsThePalettesOfTheReference)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
    {
        GTEST_SKIP() << "No software D3D11 device.";
    }

    std::uint32_t seed{ 2463534242u };
    const auto random = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return static_cast<float>(seed & 0xFFFFFFu) / 16777216.0f; };
    const auto randomNode = [&random]()
    {
        const float angle{ random() * 6.28318f };
        const float cosine{ std::cos(angle) };
        const float sine{ std::sin(angle) };
        return BoneMatrix{ .Scale = 0.5f + random(), .Rotation = { cosine, sine, 0, -sine, cosine, 0, 0, 0, 1 },
            .Translation = { random() * 20.0f - 10.0f, random() * 20.0f - 10.0f, random() * 4.0f } };
    };

    const std::vector<BoneMatrix> inverses{ randomNode(), randomNode(), randomNode() };
    const GhostSkinLayout layout{ MakeSkinLayout(inverses) };
    constexpr std::uint32_t k_Members{ 700 };
    std::vector<std::vector<BoneMatrix>> nodes(k_Members + 1);
    for (std::vector<BoneMatrix>& member : nodes) member = { randomNode(), randomNode(), randomNode() };

    std::vector<FakePalette> palettes(k_Members + 1);
    palettes[0].Bytes = MakeLeadBytes(layout, nodes[0], 8, 0xA0);
    std::vector<GhostSkinSource> skins(k_Members + 1);
    GhostFramePlan plan{};
    plan.Groups = { GhostPlanGroup{ .Action = GhostGroupAction::Instance } };
    for (std::uint32_t slot{ 0 }; slot <= k_Members; ++slot)
    {
        plan.Groups[0].Slots.push_back(slot);
        if (slot > 0) skins[slot] = GhostSkinSource{ .Layout = &layout, .Lead = 0, .HeaderOffset = 8, .Nodes = nodes[slot] };
    }
    const GhostPaletteUpload upload{ GhostInstancing::BuildPaletteUpload(plan, palettes, skins) };
    ASSERT_EQ(upload.SkinJobs.size(), k_Members);

    std::vector<std::uint8_t> source{};
    const std::vector<std::uint8_t> expected{ LayOutSkinned(upload, palettes, skins, source) };
    std::vector<std::uint8_t> sourceBytes{ source };
    sourceBytes.resize((sourceBytes.size() + 15) / 16 * 16, 0);

    // The source as the frame uploads it, and the palettes the rows read: the copied ones first, the rest left with garbage to see it written.
    D3D11_BUFFER_DESC sourceDesc{ .ByteWidth = static_cast<UINT>(sourceBytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    const D3D11_SUBRESOURCE_DATA sourceData{ .pSysMem = sourceBytes.data() };
    ComPtr<ID3D11Buffer> sourceBuffer{};
    ASSERT_TRUE(SUCCEEDED(device->CreateBuffer(&sourceDesc, &sourceData, sourceBuffer.GetAddressOf())));
    D3D11_SHADER_RESOURCE_VIEW_DESC sourceView{ .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX };
    sourceView.BufferEx = { .FirstElement = 0, .NumElements = static_cast<UINT>(sourceBytes.size() / 4), .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW };
    ComPtr<ID3D11ShaderResourceView> sourceSrv{};
    ASSERT_TRUE(SUCCEEDED(device->CreateShaderResourceView(sourceBuffer.Get(), &sourceView, sourceSrv.GetAddressOf())));

    std::vector<std::uint8_t> initial(upload.TotalBytes, 0xCD);
    std::memcpy(initial.data(), source.data(), upload.RawBytes);
    D3D11_BUFFER_DESC palettesDesc{ .ByteWidth = upload.TotalBytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    const D3D11_SUBRESOURCE_DATA palettesData{ .pSysMem = initial.data() };
    ComPtr<ID3D11Buffer> palettesBuffer{};
    ASSERT_TRUE(SUCCEEDED(device->CreateBuffer(&palettesDesc, &palettesData, palettesBuffer.GetAddressOf())));
    D3D11_UNORDERED_ACCESS_VIEW_DESC palettesView{ .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER };
    palettesView.Buffer = { .FirstElement = 0, .NumElements = upload.TotalBytes / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW };
    ComPtr<ID3D11UnorderedAccessView> palettesUav{};
    ASSERT_TRUE(SUCCEEDED(device->CreateUnorderedAccessView(palettesBuffer.Get(), &palettesView, palettesUav.GetAddressOf())));

    GhostPaletteSkin skin{};
    ASSERT_TRUE(skin.Run(device.Get(), context.Get(), sourceSrv.Get(), palettesUav.Get(), static_cast<std::uint32_t>(upload.SkinJobs.size()), upload.SkinThreads,
        upload.SkinJobsOffset, upload.SkinGroupsOffset)) << skin.GetReason();

    D3D11_BUFFER_DESC readDesc{ .ByteWidth = upload.TotalBytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ };
    ComPtr<ID3D11Buffer> readBuffer{};
    ASSERT_TRUE(SUCCEEDED(device->CreateBuffer(&readDesc, nullptr, readBuffer.GetAddressOf())));
    context->CopyResource(readBuffer.Get(), palettesBuffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    ASSERT_TRUE(SUCCEEDED(context->Map(readBuffer.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    std::vector<std::uint8_t> built(upload.TotalBytes);
    std::memcpy(built.data(), mapped.pData, built.size());
    context->Unmap(readBuffer.Get(), 0);

    std::size_t mismatches{ 0 };
    for (std::size_t at{ 0 }; at < built.size(); at += 4)
    {
        if (std::memcmp(built.data() + at, expected.data() + at, 4) != 0 && mismatches++ < 8) ADD_FAILURE() << "word at byte " << at;
    }
    EXPECT_EQ(mismatches, 0u);

    // Against the CPU too, within the rounding of the packed axes: the build of the members on the CPU composes the nodes as the engine gives them.
    std::vector<std::uint8_t> cpu{};
    ASSERT_TRUE(BuildMemberPalette(layout, nodes[1], palettes[0].Bytes, 8, cpu));
    const GhostPaletteEntry& first{ upload.Entries[1] };
    ASSERT_EQ(first.Bytes, cpu.size());
    for (std::size_t at{ 8 + k_Header }; at + 4 <= 8 + k_Header + 4 * k_Matrix; at += 4)
    {
        float gpu{};
        float reference{};
        std::memcpy(&gpu, built.data() + first.Offset + at, 4);
        std::memcpy(&reference, cpu.data() + at, 4);
        EXPECT_NEAR(gpu, reference, 5.0e-3f) << "byte " << at;
    }
}

// A packed node gives back its scale and position as they are and its axes within 1 / 32767, up made again from forward and left, also for a mirrored rotation.
TEST(GhostSkinTests, APackedNodeKeepsItsScaleAndPositionAndItsAxesWithinTheirRounding)
{
    BoneMatrix turned{ Quarter(1.5f, -2.0f, 3.25f) };
    turned.Scale = 1.25f;
    BoneMatrix mirrored{ turned };
    for (std::size_t at{ 6 }; at < 9; ++at) mirrored.Rotation[at] = -mirrored.Rotation[at];
    const float angle{ 0.7f };
    const BoneMatrix tilted{ .Scale = 0.8f, .Rotation = { std::cos(angle), std::sin(angle), 0, -std::sin(angle), std::cos(angle), 0, 0, 0, 1 }, .Translation = { -4, 5, 6 } };

    for (const BoneMatrix& node : { turned, mirrored, tilted })
    {
        std::array<std::uint8_t, 32> packed{};
        GhostPaletteSkin::PackNode(node, packed.data());
        float scale{};
        std::array<float, 3> position{};
        std::memcpy(&scale, packed.data(), 4);
        std::memcpy(position.data(), packed.data() + 4, 12);
        EXPECT_EQ(position, node.Translation);

        // The axes as the shader reads them, and up as forward x left.
        const auto axis = [&packed](std::size_t which, std::size_t component)
        {
            std::uint32_t word{};
            std::memcpy(&word, packed.data() + 16 + which * 8 + (component / 2) * 4, 4);
            return static_cast<float>(static_cast<std::int16_t>(component % 2 != 0 ? word >> 16 : word & 0xFFFFu)) / 32767.0f;
        };
        const float sign{ scale < 0.0f ? -1.0f : 1.0f };
        EXPECT_FLOAT_EQ(scale * sign, node.Scale);
        for (std::size_t component{ 0 }; component < 3; ++component)
        {
            const std::size_t next{ (component + 1) % 3 };
            const std::size_t after{ (component + 2) % 3 };
            const float up{ (axis(0, next) * axis(1, after)) - (axis(0, after) * axis(1, next)) };
            EXPECT_NEAR(axis(0, component) * sign, node.Rotation[component], 2.0e-5f);
            EXPECT_NEAR(axis(1, component) * sign, node.Rotation[3 + component], 2.0e-5f);
            EXPECT_NEAR(up * sign, node.Rotation[6 + component], 1.0e-4f);
        }
        std::uint32_t pad{};
        std::memcpy(&pad, packed.data() + 20, 4);
        EXPECT_EQ(pad >> 16, 0u);
    }
}

// Only the nodes the matrices of a layout use go to the GPU, in the order of their first matrix, and every group of the dispatch starts at the job of its first thread.
TEST(GhostSkinTests, OnlyTheNodesTheMatricesUseAreUploadedAndEachGroupKnowsItsFirstJob)
{
    const std::vector<BoneMatrix> inverses{ Identity(), Moved(-1, 0, 0), Moved(0, -2, 0), Moved(0, 0, -3) };
    const GhostSkinLayout layout{ .IsValid = true, .NodeCount = 4, .Matrices = 4, .Resolved = 4, .Header = Header({ { 0, 4 } }), .Nodes = { 3, 1, 3, 1 },
        .Inverses = inverses };
    ASSERT_TRUE(GhostPaletteSkin::IsLayoutSkinnable(layout));

    constexpr std::uint32_t k_Members{ 90 };
    std::vector<std::vector<BoneMatrix>> nodes(k_Members + 1);
    for (std::uint32_t member{ 0 }; member <= k_Members; ++member)
    {
        const float step{ static_cast<float>(member) };
        nodes[member] = { Moved(step, 0, 0), Quarter(0, step, 0), Moved(0, 0, step), Quarter(step, 1, 2) };
    }
    std::vector<FakePalette> palettes(k_Members + 1);
    palettes[0].Bytes = MakeLeadBytes(layout, nodes[0], 8, 0xA0);
    std::vector<GhostSkinSource> skins(k_Members + 1);
    GhostFramePlan plan{};
    plan.Groups = { GhostPlanGroup{ .Action = GhostGroupAction::Instance } };
    for (std::uint32_t slot{ 0 }; slot <= k_Members; ++slot)
    {
        plan.Groups[0].Slots.push_back(slot);
        if (slot > 0) skins[slot] = GhostSkinSource{ .Layout = &layout, .Lead = 0, .HeaderOffset = 8, .Nodes = nodes[slot] };
    }

    const GhostPaletteUpload upload{ GhostInstancing::BuildPaletteUpload(plan, palettes, skins) };
    ASSERT_EQ(upload.SkinJobs.size(), k_Members);
    ASSERT_EQ(upload.SkinLayouts.size(), 1u);
    EXPECT_EQ(upload.SkinLayouts[0].Used, (std::vector<std::uint8_t>{ 3, 1 }));
    EXPECT_EQ(upload.SkinLayouts[0].MatrixNodes, (std::vector<std::uint32_t>{ 0, 1, 0, 1 }));
    for (const GhostSkinJob& job : upload.SkinJobs) EXPECT_EQ(job.NodeCount, 2u);
    EXPECT_EQ(upload.SkinJobs[1].Nodes - upload.SkinJobs[0].Nodes, 2u * 32u);

    // Each member is 4 float4 of the first object (8 + 72 + 4 x 48 + 7 bytes = 279, 18 float4), so 128 threads hold several jobs.
    ASSERT_EQ(upload.SkinGroupJobs.size(), (upload.SkinThreads + 127) / 128);
    for (std::size_t group{ 0 }; group < upload.SkinGroupJobs.size(); ++group)
    {
        const std::uint32_t first{ static_cast<std::uint32_t>(group * 128) };
        const GhostSkinJob& job{ upload.SkinJobs[upload.SkinGroupJobs[group]] };
        const std::uint32_t end{ upload.SkinGroupJobs[group] + 1 < upload.SkinJobs.size() ? upload.SkinJobs[upload.SkinGroupJobs[group] + 1].ThreadStart : upload.SkinThreads };
        EXPECT_LE(job.ThreadStart, first) << "group " << group;
        EXPECT_LT(first, end) << "group " << group;
    }

    // The members built from the used nodes are the ones the CPU builds from all of them.
    std::vector<std::uint8_t> source{};
    const std::vector<std::uint8_t> out{ LayOutSkinned(upload, palettes, skins, source) };
    for (std::uint32_t slot{ 1 }; slot <= k_Members; slot += 17)
    {
        std::vector<std::uint8_t> cpu{};
        ASSERT_TRUE(BuildMemberPalette(layout, skins[slot].Nodes, palettes[0].Bytes, 8, cpu));
        const GhostPaletteEntry& entry{ upload.Entries[slot] };
        ASSERT_EQ(entry.Bytes, cpu.size());
        for (std::size_t at{ 8 + k_Header }; at + 4 <= 8 + k_Header + 4 * k_Matrix; at += 4)
        {
            float built{};
            float reference{};
            std::memcpy(&built, out.data() + entry.Offset + at, 4);
            std::memcpy(&reference, cpu.data() + at, 4);
            EXPECT_NEAR(built, reference, 1.0e-3f) << "slot " << slot << " byte " << at;
        }
    }
}