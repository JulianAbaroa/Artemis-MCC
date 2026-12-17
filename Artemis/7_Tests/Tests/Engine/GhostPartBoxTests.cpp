#include <gtest/gtest.h>

#include <d3d11_1.h>

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

// GR9a B and C: the exact box of each part of a ghost (A25): the layout the part is read with, the box from the vertices, the box in the world of an object from its
// palette (it holds every skinned vertex for any pose) and the line the check of the window gives. The reads of the GPU need the game and are not tested here.

namespace
{
    using Engine::Render::DrawCapture::System::GhostPartBoxes;
    using Engine::Render::DrawCapture::Type::GhostBox;
    using Engine::Render::DrawCapture::Type::GhostBoxChecks;
    using Engine::Render::DrawCapture::Type::GhostBoxFormat;
    using Engine::Render::DrawCapture::Type::GhostPartBoxEntry;
    using Engine::Render::DrawCapture::Type::InputElement;
    using Engine::Render::DrawCapture::Type::PartBoxRefusal;

    constexpr std::uint32_t k_Stride{ 44 };

    auto SkinnedLayout() -> std::vector<InputElement>
    {
        return { InputElement{ .Semantic = "POSITION", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Offset = 0 },
            InputElement{ .Semantic = "TEXCOORD", .Format = DXGI_FORMAT_R16G16_UNORM, .Offset = 16 },
            InputElement{ .Semantic = "NORMAL", .Format = DXGI_FORMAT_R16G16B16A16_SNORM, .Offset = 20 },
            InputElement{ .Semantic = "TANGENT", .Format = DXGI_FORMAT_R16G16B16A16_SNORM, .Offset = 28 },
            InputElement{ .Semantic = "BLENDINDICES", .Format = DXGI_FORMAT_R8G8B8A8_UINT, .Offset = 36 },
            InputElement{ .Semantic = "BLENDWEIGHT", .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .Offset = 40 },
            InputElement{ .Semantic = "BLENDWEIGHT", .Index = 1, .Format = DXGI_FORMAT_R32_FLOAT, .Slot = 2, .Offset = 0 } };
    }

    // The A25 skinned format: the float4 position at 0, four bone indices at 36 and four weights at 40.
    struct Mesh
    {
        std::vector<std::uint8_t> Bytes{};

        auto Add(float x, float y, float z, std::array<std::uint8_t, 4> indices = {}, std::array<std::uint8_t, 4> weights = {}) -> void
        {
            std::vector<std::uint8_t> vertex(k_Stride, 0);
            const std::array<float, 4> position{ x, y, z, 1.0f };
            std::memcpy(vertex.data(), position.data(), sizeof(position));
            std::memcpy(vertex.data() + 36, indices.data(), 4);
            std::memcpy(vertex.data() + 40, weights.data(), 4);
            Bytes.insert(Bytes.end(), vertex.begin(), vertex.end());
        }
    };

    auto SkinnedFormat() -> GhostBoxFormat
    {
        PartBoxRefusal refusal{ PartBoxRefusal::None };
        const auto layout{ SkinnedLayout() };
        return *GhostPartBoxes::FindFormat(layout, k_Stride, refusal);
    }

    // The palette of matrices, each 12 floats (three rows of float4).
    auto Palette(const std::vector<std::array<float, 12>>& matrices) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> bytes(matrices.size() * sizeof(float) * 12);
        for (std::size_t index{ 0 }; index < matrices.size(); ++index) std::memcpy(bytes.data() + (index * 48), matrices[index].data(), 48);
        return bytes;
    }

    auto Translation(float x, float y, float z) -> std::array<float, 12>
    {
        return { 1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z };
    }

    // A rotation of angle about the z axis, then the translation.
    auto RotationZ(float angle, float x, float y, float z) -> std::array<float, 12>
    {
        const float c{ std::cos(angle) };
        const float s{ std::sin(angle) };
        return { c, -s, 0, x, s, c, 0, y, 0, 0, 1, z };
    }

    constexpr std::array<float, 3> k_Unit{ 1.0f, 1.0f, 1.0f };
    constexpr std::array<float, 3> k_Zero{ 0.0f, 0.0f, 0.0f };
}

TEST(GhostPartBoxTests, TheLayoutOfASkinnedPartAndARigidOneIsFoundBySemantic)
{
    PartBoxRefusal refusal{ PartBoxRefusal::LayoutFormat };
    const auto skinned{ GhostPartBoxes::FindFormat(SkinnedLayout(), 44, refusal) };
    ASSERT_TRUE(skinned.has_value());
    EXPECT_EQ(refusal, PartBoxRefusal::None);
    EXPECT_TRUE(skinned->IsSkinned);
    EXPECT_TRUE(skinned->IsFloat4Position);
    EXPECT_EQ(skinned->Indices, 36u);
    EXPECT_EQ(skinned->Weights, 40u);
    EXPECT_EQ(skinned->Stride, 44u);

    // Rigid: the first four elements, no blend ones (the position can be float3 and anywhere).
    const std::vector<InputElement> rigid{ InputElement{ .Semantic = "TEXCOORD", .Format = DXGI_FORMAT_R16G16_UNORM, .Offset = 0 },
        InputElement{ .Semantic = "POSITION", .Format = DXGI_FORMAT_R32G32B32_FLOAT, .Offset = 4 } };
    const auto found{ GhostPartBoxes::FindFormat(rigid, 36, refusal) };
    ASSERT_TRUE(found.has_value());
    EXPECT_FALSE(found->IsSkinned);
    EXPECT_FALSE(found->IsFloat4Position);
    EXPECT_EQ(found->Position, 4u);
}

TEST(GhostPartBoxTests, ALayoutThatIsNotTheKnownOneHasNoBoxAndTheReasonIsGiven)
{
    PartBoxRefusal refusal{ PartBoxRefusal::None };
    const auto expectRefused = [&](std::vector<InputElement> elements, std::uint32_t stride, PartBoxRefusal expected)
    {
        EXPECT_FALSE(GhostPartBoxes::FindFormat(elements, stride, refusal).has_value());
        EXPECT_EQ(refusal, expected);
    };

    expectRefused({}, 44, PartBoxRefusal::NoLayout);

    auto packed{ SkinnedLayout() };
    packed[0].Format = DXGI_FORMAT_R16G16B16A16_SNORM;
    expectRefused(packed, 44, PartBoxRefusal::LayoutFormat);

    auto noWeights{ SkinnedLayout() };
    noWeights.erase(noWeights.begin() + 5);
    expectRefused(noWeights, 44, PartBoxRefusal::LayoutFormat);

    auto otherWeights{ SkinnedLayout() };
    otherWeights[5].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    expectRefused(otherWeights, 44, PartBoxRefusal::LayoutFormat);

    auto otherSlot{ SkinnedLayout() };
    otherSlot[4].Slot = 1;
    expectRefused(otherSlot, 44, PartBoxRefusal::LayoutFormat);

    auto perInstance{ SkinnedLayout() };
    perInstance[0].IsPerInstance = true;
    expectRefused(perInstance, 44, PartBoxRefusal::LayoutFormat);

    // The elements do not fit in the stride.
    expectRefused(SkinnedLayout(), 40, PartBoxRefusal::LayoutFormat);
}

TEST(GhostPartBoxTests, ARigidPartHasOneBoxOfTheDecompressedPositionsOfTheVerticesTheIndicesUse)
{
    PartBoxRefusal refusal{ PartBoxRefusal::None };
    const std::vector<InputElement> layout{ InputElement{ .Semantic = "POSITION", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Offset = 0 } };
    const GhostBoxFormat format{ *GhostPartBoxes::FindFormat(layout, 36, refusal) };

    // Four vertices in 0..1; the fourth is never used. p = raw * scale + offset.
    std::vector<std::uint8_t> bytes(4 * 36, 0);
    const std::array<std::array<float, 4>, 4> raw{ { { 0.0f, 0.0f, 0.0f, 1.0f }, { 1.0f, 0.5f, 0.25f, 1.0f }, { 0.5f, 1.0f, 1.0f, 1.0f }, { 9.0f, 9.0f, 9.0f, 1.0f } } };
    for (std::size_t vertex{ 0 }; vertex < raw.size(); ++vertex) std::memcpy(bytes.data() + (vertex * 36), raw[vertex].data(), 16);

    const GhostPartBoxEntry entry{ GhostPartBoxes::Build(format, bytes, std::vector<std::uint32_t>{ 0, 1, 2, 2, 1 }, { 2.0f, 4.0f, 8.0f }, { -1.0f, 0.0f, 1.0f }, true) };
    ASSERT_EQ(entry.Refusal, PartBoxRefusal::None);
    EXPECT_FALSE(entry.IsSkinned);
    EXPECT_EQ(entry.Box.Vertices, 3u);
    ASSERT_EQ(entry.Box.Matrices.size(), 1u);
    EXPECT_EQ(entry.Box.Matrices[0].Index, 0u);
    EXPECT_EQ(entry.Box.Matrices[0].Min, (std::array<float, 3>{ -1.0f, 0.0f, 1.0f }));
    EXPECT_EQ(entry.Box.Matrices[0].Max, (std::array<float, 3>{ 1.0f, 4.0f, 9.0f }));
    EXPECT_EQ(entry.Vertices.size(), 3u);
    EXPECT_TRUE(entry.AreVerticesKept);

    // Not kept when asked not to.
    EXPECT_TRUE(GhostPartBoxes::Build(format, bytes, std::vector<std::uint32_t>{ 0, 1 }, k_Unit, k_Zero, false).Vertices.empty());
}

TEST(GhostPartBoxTests, ASkinnedPartHasABoxPerMatrixWithAWeightAndAWeightOfZeroDoesNotEnlargeIt)
{
    Mesh mesh{};
    mesh.Add(0.0f, 0.0f, 0.0f, { 3, 0, 0, 0 }, { 255, 0, 0, 0 });
    mesh.Add(1.0f, 1.0f, 1.0f, { 3, 7, 0, 0 }, { 128, 127, 0, 0 });
    // Index 9 has weight 0: it is read by the shader but multiplied by 0, so it makes no box.
    mesh.Add(5.0f, 5.0f, 5.0f, { 7, 9, 0, 0 }, { 255, 0, 0, 0 });
    // All four weights 0: the shader divides by 0, the vertex is left out (and counted).
    mesh.Add(-50.0f, -50.0f, -50.0f, { 1, 1, 1, 1 }, { 0, 0, 0, 0 });

    const GhostPartBoxEntry entry{ GhostPartBoxes::Build(SkinnedFormat(), mesh.Bytes, std::vector<std::uint32_t>{ 0, 1, 2, 3 }, k_Unit, k_Zero, true) };
    ASSERT_EQ(entry.Refusal, PartBoxRefusal::None);
    EXPECT_TRUE(entry.IsSkinned);
    EXPECT_EQ(entry.Box.Vertices, 3u);
    EXPECT_EQ(entry.Box.ZeroWeights, 1u);
    ASSERT_EQ(entry.Box.Matrices.size(), 2u);
    EXPECT_EQ(entry.Box.Matrices[0].Index, 3u);
    EXPECT_EQ(entry.Box.Matrices[0].Min, (std::array<float, 3>{ 0.0f, 0.0f, 0.0f }));
    EXPECT_EQ(entry.Box.Matrices[0].Max, (std::array<float, 3>{ 1.0f, 1.0f, 1.0f }));
    EXPECT_EQ(entry.Box.Matrices[1].Index, 7u);
    EXPECT_EQ(entry.Box.Matrices[1].Min, (std::array<float, 3>{ 1.0f, 1.0f, 1.0f }));
    EXPECT_EQ(entry.Box.Matrices[1].Max, (std::array<float, 3>{ 5.0f, 5.0f, 5.0f }));
}

TEST(GhostPartBoxTests, AnIndexOutsideTheVerticesOrNoVerticesGiveNoBox)
{
    Mesh mesh{};
    mesh.Add(0.0f, 0.0f, 0.0f, { 0, 0, 0, 0 }, { 255, 0, 0, 0 });
    EXPECT_EQ(GhostPartBoxes::Build(SkinnedFormat(), mesh.Bytes, std::vector<std::uint32_t>{ 0, 1 }, k_Unit, k_Zero, false).Refusal, PartBoxRefusal::IndexOutside);
    EXPECT_EQ(GhostPartBoxes::Build(SkinnedFormat(), mesh.Bytes, std::vector<std::uint32_t>{}, k_Unit, k_Zero, false).Refusal, PartBoxRefusal::NoVertices);

    // A position that is not a number is not a box.
    Mesh broken{};
    broken.Add(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, { 0, 0, 0, 0 }, { 255, 0, 0, 0 });
    EXPECT_EQ(GhostPartBoxes::Build(SkinnedFormat(), broken.Bytes, std::vector<std::uint32_t>{ 0 }, k_Unit, k_Zero, false).Refusal, PartBoxRefusal::Unreadable);
}

TEST(GhostPartBoxTests, TheBoxInTheWorldIsTheUnionOfTheCornersOfEachMatrixAndNeedsAPaletteThatReachesIt)
{
    Mesh mesh{};
    mesh.Add(0.0f, 0.0f, 0.0f, { 0, 1, 0, 0 }, { 255, 0, 0, 0 });
    mesh.Add(1.0f, 2.0f, 3.0f, { 0, 1, 0, 0 }, { 255, 0, 0, 0 });
    mesh.Add(-1.0f, 0.0f, 0.0f, { 1, 0, 0, 0 }, { 255, 0, 0, 0 });
    const GhostPartBoxEntry entry{ GhostPartBoxes::Build(SkinnedFormat(), mesh.Bytes, std::vector<std::uint32_t>{ 0, 1, 2 }, k_Unit, k_Zero, true) };
    ASSERT_EQ(entry.Box.Matrices.size(), 2u);

    // Matrix 0 moves by (10, 0, 0); matrix 1 by (0, 20, 0). Box 0: [0,1]x[0,2]x[0,3] -> x [10,11] y [0,2] z [0,3]. Box 1: [-1,-1]x0x0 -> (-1, 20, 0).
    const std::vector<std::uint8_t> palette{ Palette({ Translation(10, 0, 0), Translation(0, 20, 0) }) };
    const std::optional<GhostBox> box{ GhostPartBoxes::WorldBox(entry.Box, palette) };
    ASSERT_TRUE(box.has_value());
    EXPECT_FLOAT_EQ(box->Min.X, -1.0f);
    EXPECT_FLOAT_EQ(box->Max.X, 11.0f);
    EXPECT_FLOAT_EQ(box->Min.Y, 0.0f);
    EXPECT_FLOAT_EQ(box->Max.Y, 20.0f);
    EXPECT_FLOAT_EQ(box->Min.Z, 0.0f);
    EXPECT_FLOAT_EQ(box->Max.Z, 3.0f);

    // A palette with the matrix 0 only does not reach the matrix 1.
    EXPECT_FALSE(GhostPartBoxes::WorldBox(entry.Box, Palette({ Translation(10, 0, 0) })).has_value());
    EXPECT_FALSE(GhostPartBoxes::WorldBox(entry.Box, std::vector<std::uint8_t>(40)).has_value());
}

TEST(GhostPartBoxTests, TheSkinOfAVertexIsTheWeightedMatrixOfTheShaderWithTheWeightsNormalized)
{
    const GhostBoxFormat format{ SkinnedFormat() };
    Mesh mesh{};
    mesh.Add(1.0f, 0.0f, 0.0f, { 0, 1, 0, 0 }, { 64, 192, 0, 0 });
    const GhostPartBoxEntry entry{ GhostPartBoxes::Build(format, mesh.Bytes, std::vector<std::uint32_t>{ 0 }, k_Unit, k_Zero, true) };
    ASSERT_EQ(entry.Vertices.size(), 1u);

    const std::vector<std::uint8_t> palette{ Palette({ Translation(4, 0, 0), Translation(0, 8, 0) }) };
    const auto point{ GhostPartBoxes::Skin(entry.Vertices[0], true, palette) };
    ASSERT_TRUE(point.has_value());
    EXPECT_NEAR((*point)[0], 1.0f + 4.0f * 0.25f, 1e-5f);
    EXPECT_NEAR((*point)[1], 8.0f * 0.75f, 1e-5f);
    EXPECT_NEAR((*point)[2], 0.0f, 1e-5f);

    // Rigid: the matrix 0 alone.
    const auto rigid{ GhostPartBoxes::Skin(entry.Vertices[0], false, palette) };
    ASSERT_TRUE(rigid.has_value());
    EXPECT_NEAR((*rigid)[0], 5.0f, 1e-5f);
    EXPECT_FALSE(GhostPartBoxes::Skin(entry.Vertices[0], true, Palette({ Translation(4, 0, 0) })).has_value());
}

TEST(GhostPartBoxTests, TheBoxHoldsEveryVertexForAnyPoseAndTheCheckCountsNoneOutside)
{
    // Random parts with up to four matrices per vertex and random poses (rotations and translations): every skinned vertex is inside the box of the part.
    std::mt19937 random{ 12345 };
    std::uniform_real_distribution<float> unit{ 0.0f, 1.0f };
    std::uniform_real_distribution<float> angle{ -3.14159f, 3.14159f };
    std::uniform_real_distribution<float> place{ -100.0f, 100.0f };
    GhostBoxChecks checks{};
    for (std::size_t part{ 0 }; part < 20; ++part)
    {
        Mesh mesh{};
        std::vector<std::uint32_t> indices{};
        for (std::uint32_t vertex{ 0 }; vertex < 200; ++vertex)
        {
            std::array<std::uint8_t, 4> bones{};
            std::array<std::uint8_t, 4> weights{};
            for (std::size_t slot{ 0 }; slot < 4; ++slot)
            {
                bones[slot] = static_cast<std::uint8_t>(random() % 6);
                weights[slot] = static_cast<std::uint8_t>(random() % 3 == 0 ? 0 : 1 + (random() % 255));
            }
            mesh.Add(unit(random), unit(random), unit(random), bones, weights);
            indices.push_back(vertex);
        }

        const GhostPartBoxEntry entry{ GhostPartBoxes::Build(SkinnedFormat(), mesh.Bytes, indices, { 3.0f, 2.0f, 5.0f }, { -1.0f, 0.5f, -2.0f }, true) };
        ASSERT_EQ(entry.Refusal, PartBoxRefusal::None);

        for (std::size_t pose{ 0 }; pose < 5; ++pose)
        {
            std::vector<std::array<float, 12>> matrices{};
            for (std::size_t bone{ 0 }; bone < 6; ++bone) matrices.push_back(RotationZ(angle(random), place(random), place(random), place(random)));
            GhostPartBoxes::Check(entry, Palette(matrices), checks);
        }
    }

    EXPECT_EQ(checks.MembersChecked, 100u);
    EXPECT_EQ(checks.ShortPalettes, 0u);
    EXPECT_GT(checks.VerticesChecked, 10000u);
    EXPECT_EQ(checks.VerticesOutside, 0u);
    EXPECT_LT(checks.WorstOutside, 1e-4f);
    ASSERT_GT(checks.SlackCount, 0u);
    EXPECT_LE(checks.SlackSum / checks.SlackCount, 1.0 + 1e-6);
    EXPECT_GT(checks.SlackSum / checks.SlackCount, 0.0);
}

TEST(GhostPartBoxTests, ACheckWithAPaletteTooShortIsCountedAndAVertexOutsideTheBoxIsFound)
{
    Mesh mesh{};
    mesh.Add(0.0f, 0.0f, 0.0f, { 0, 0, 0, 0 }, { 255, 0, 0, 0 });
    mesh.Add(1.0f, 1.0f, 1.0f, { 0, 0, 0, 0 }, { 255, 0, 0, 0 });
    GhostPartBoxEntry entry{ GhostPartBoxes::Build(SkinnedFormat(), mesh.Bytes, std::vector<std::uint32_t>{ 0, 1 }, k_Unit, k_Zero, true) };

    GhostBoxChecks checks{};
    GhostPartBoxes::Check(entry, std::vector<std::uint8_t>(16), checks);
    EXPECT_EQ(checks.ShortPalettes, 1u);
    EXPECT_EQ(checks.MembersChecked, 0u);

    // A vertex that is outside the box of the part (a box that was made too small by hand) is counted, with its distance.
    entry.Box.Matrices[0].Max = { 0.5f, 1.0f, 1.0f };
    GhostPartBoxes::Check(entry, Palette({ Translation(0, 0, 0) }), checks);
    EXPECT_EQ(checks.MembersChecked, 1u);
    EXPECT_EQ(checks.VerticesChecked, 2u);
    EXPECT_EQ(checks.VerticesOutside, 1u);
    EXPECT_NEAR(checks.WorstOutside, 0.5f, 1e-6f);
}

TEST(GhostPartBoxTests, TheLineOfTheWindowSaysPartsReasonsAndNumbers)
{
    EXPECT_TRUE(GhostPartBoxes::DescribeChecks(GhostBoxChecks{}).empty());

    GhostBoxChecks checks{ .PartsWithBox = 20, .PartsWithoutBox = 3, .PartsChecked = 20, .PartsNotKept = 2, .ShortPalettes = 1, .MembersChecked = 60, .VerticesChecked = 123456,
        .VerticesOutside = 0, .WorstOutside = 0.0f, .SlackSum = 15.0, .SlackCount = 60, .ZeroWeights = 4 };
    checks.Refusals[static_cast<std::size_t>(PartBoxRefusal::NoLayout)] = 2;
    checks.Refusals[static_cast<std::size_t>(PartBoxRefusal::LayoutFormat)] = 1;

    const std::string line{ GhostPartBoxes::DescribeChecks(checks) };
    for (const std::string_view piece : { "Ghost part boxes in this window: 20 parts with box, 3 without box (layout is not known x 2; layout has other formats x 1), ",
        "20 checked with 60 objects, 123456 vertices checked, ", "0 outside (beyond 0.0001 wu), worst distance outside 0.000000 wu, ",
        "mean slack 0.250 (volume of the skinned vertices over the volume of the box)", "; 2 parts with the vertices not kept (over the cap)",
        "; 1 palettes too short for the part; 4 vertices with all four weights 0 left out" })
    {
        EXPECT_NE(line.find(piece), std::string::npos) << "[" << line.substr(line.find("123456") + 25, 70) << "]";
    }

    GhostBoxChecks none{ .PartsWithBox = 1 };
    EXPECT_NE(GhostPartBoxes::DescribeChecks(none).find("without box (none)"), std::string::npos);
    EXPECT_NE(GhostPartBoxes::DescribeChecks(none).find("mean slack none"), std::string::npos);
}