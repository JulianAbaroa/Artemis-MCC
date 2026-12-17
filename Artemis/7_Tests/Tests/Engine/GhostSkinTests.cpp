#include <gtest/gtest.h>

import Blam.Layout.Object.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

// GR6 A, the palette of a ghost object from its nodes: the skin matrix of a node (numbers by hand), the palette built from a layout, the layout deduced from a
// palette of the engine by content, and the check of an object against it.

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
    std::vector<std::uint8_t> small(expected.size() - 1, 0);
    EXPECT_FALSE(BuildPaletteFromNodes(layout, nodes, small));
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