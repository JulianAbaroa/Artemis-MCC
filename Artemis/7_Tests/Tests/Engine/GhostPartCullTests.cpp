#include <gtest/gtest.h>

#include <d3d11.h>
#include <wrl/client.h>

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

#pragma comment(lib, "d3d11.lib")

// GR9b B, the culling of the parts of the ghosts on the GPU: the table of the boxes, the jobs, the view and the depth tests of one member (the reference of the shader),
// and the shader against that reference on a software device.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::System::GhostHiZ;
    using Engine::Render::DrawCapture::System::GhostInstancing;
    using Engine::Render::DrawCapture::System::GhostOcclusion;
    using Engine::Render::DrawCapture::System::GhostPartCull;
    using Engine::Render::DrawCapture::Type::GhostBoxMatrix;
    using Engine::Render::DrawCapture::Type::GhostCullCounts;
    using Engine::Render::DrawCapture::Type::GhostCullGeometry;
    using Engine::Render::DrawCapture::Type::GhostCullJob;
    using Engine::Render::DrawCapture::Type::GhostCullVerdict;
    using Engine::Render::DrawCapture::Type::GhostCullView;
    using Engine::Render::DrawCapture::Type::GhostOcclusionGrid;
    using Engine::Render::DrawCapture::Type::GhostPaletteEntry;
    using Engine::Render::DrawCapture::Type::GhostPartBox;
    using Engine::Render::DrawCapture::Type::GhostRowJob;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_CullMaxPyramidAge;
    using Engine::Render::DrawCapture::Type::k_NoPartBox;
    using Engine::Render::DrawCapture::Type::k_NoPaletteRow;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;

    constexpr std::uint32_t k_TilesWide{ 120 };
    constexpr std::uint32_t k_TilesHigh{ 68 };

    // A camera at the origin that looks along +X, with +Y to its right and +Z up, a field of view of about 69 degrees and the depth row of the game.
    auto MakeCamera() -> GameCamera
    {
        const float focal{ 1.0f / std::tan(0.6f) };
        return GameCamera{ .Right = Vec3{ .Y = 1.0f }, .Up = Vec3{ .Z = 1.0f }, .Forward = Vec3{ .X = 1.0f }, .M00 = focal * (9.0f / 16.0f), .M11 = focal,
            .M22 = 0.0f, .M32 = 0.0625f };
    }

    // A grid of 1920 by 1080 pixels in tiles of 16 with every tile at the depth given, its levels built.
    auto MakeGrid(float depth) -> GhostOcclusionGrid
    {
        GhostOcclusionGrid grid{ .ViewportWidth = 1920.0f, .ViewportHeight = 1080.0f, .Widths = { k_TilesWide }, .Heights = { k_TilesHigh },
            .Levels = { std::vector<float>(static_cast<std::size_t>(k_TilesWide) * k_TilesHigh, depth) } };
        GhostOcclusion::BuildLevels(grid);
        return grid;
    }

    // The 12 floats of a matrix of the palette: a scale and a translation.
    auto MakeMatrix(float scale, float x, float y, float z) -> std::array<float, 12>
    {
        return { scale, 0.0f, 0.0f, x, 0.0f, scale, 0.0f, y, 0.0f, 0.0f, scale, z };
    }

    // The rows of a member (the matrices one after the other) for a box that uses the matrix 0 only.
    auto MakeRows(const std::array<float, 12>& matrix) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> rows(k_PaletteRowBytes);
        std::memcpy(rows.data(), matrix.data(), k_PaletteRowBytes);
        return rows;
    }

    // A part with one matrix (the 0) and a box of half a wu around the origin of the model.
    auto MakeTable(std::vector<std::uint8_t>& table) -> std::uint32_t
    {
        const GhostPartBox box{ .Matrices = { GhostBoxMatrix{ .Index = 0, .Min = { -0.5f, -0.5f, -0.5f }, .Max = { 0.5f, 0.5f, 0.5f } } } };
        return GhostPartCull::PackBox(table, box);
    }

    auto Verdict(const GhostCullView& view, const GhostOcclusionGrid* grid, const std::vector<std::uint8_t>& table, std::uint32_t box, float x, float y, float z) -> GhostCullVerdict
    {
        return GhostPartCull::TestMember(view, grid, table, box, MakeRows(MakeMatrix(1.0f, x, y, z)));
    }
}

TEST(GhostPartCullTests, ABoxIsPackedWithItsMatricesAndTheJobsKeepTheirOrder)
{
    std::vector<std::uint8_t> table{ 1, 2, 3 };
    const GhostPartBox box{ .Matrices = { GhostBoxMatrix{ .Index = 3, .Min = { -1.0f, -2.0f, -3.0f }, .Max = { 1.0f, 2.0f, 3.0f } }, GhostBoxMatrix{ .Index = 5 } } };
    const std::uint32_t at{ GhostPartCull::PackBox(table, box) };
    EXPECT_EQ(at % 16, 0u);
    EXPECT_EQ(at, 16u);
    EXPECT_EQ(table.size(), 16u + 16u + 2u * 32u);
    std::uint32_t first{ 0 };
    std::uint32_t count{ 0 };
    std::memcpy(&first, table.data() + at, 4);
    std::memcpy(&count, table.data() + at + 4, 4);
    EXPECT_EQ(first, at + 16u);
    EXPECT_EQ(count, 2u);
    std::uint32_t index{ 0 };
    float maxZ{ 0.0f };
    std::memcpy(&index, table.data() + first, 4);
    std::memcpy(&maxZ, table.data() + first + 24, 4);
    EXPECT_EQ(index, 3u);
    EXPECT_FLOAT_EQ(maxZ, 3.0f);

    // No matrix, no box. Too many matrices, no box.
    EXPECT_EQ(GhostPartCull::PackBox(table, GhostPartBox{}), k_NoPartBox);
    GhostPartBox many{};
    many.Matrices.resize(257);
    EXPECT_EQ(GhostPartCull::PackBox(table, many), k_NoPartBox);

    const std::array<GhostRowJob, 3> jobs{ GhostRowJob{ .Members = 5 }, GhostRowJob{ .Members = 1 }, GhostRowJob{ .Members = 7 } };
    const std::array<std::uint32_t, 3> boxes{ 16, k_NoPartBox, 48 };
    std::vector<GhostCullJob> cullJobs{};
    EXPECT_EQ(GhostPartCull::BuildCullJobs(boxes, jobs, cullJobs), 13u);
    ASSERT_EQ(cullJobs.size(), 3u);
    EXPECT_EQ(cullJobs[0].VisibleStart, 0u);
    EXPECT_EQ(cullJobs[1].VisibleStart, 5u);
    EXPECT_EQ(cullJobs[2].VisibleStart, 6u);
    EXPECT_EQ(cullJobs[1].PartBox, k_NoPartBox);
    EXPECT_EQ(cullJobs[2].PartBox, 48u);
}

TEST(GhostPartCullTests, AMemberOutOfTheViewOrBehindTheDepthIsLeftOutAndAnythingElseIsKept)
{
    std::vector<std::uint8_t> table{};
    const std::uint32_t box{ MakeTable(table) };
    const GameCamera camera{ MakeCamera() };
    GhostCullView view{ .Current = camera };

    // The view: in front, behind, far to a side, above, and crossing the plane of the camera.
    EXPECT_EQ(Verdict(view, nullptr, table, box, 10.0f, 0.0f, 0.0f), GhostCullVerdict::Visible);
    EXPECT_EQ(Verdict(view, nullptr, table, box, -10.0f, 0.0f, 0.0f), GhostCullVerdict::OutOfView);
    EXPECT_EQ(Verdict(view, nullptr, table, box, 10.0f, 30.0f, 0.0f), GhostCullVerdict::OutOfView);
    EXPECT_EQ(Verdict(view, nullptr, table, box, 10.0f, 0.0f, 30.0f), GhostCullVerdict::OutOfView);
    EXPECT_EQ(Verdict(view, nullptr, table, box, 0.0f, 40.0f, 0.0f), GhostCullVerdict::Visible);
    EXPECT_EQ(Verdict(view, nullptr, table, box, 0.2f, 0.0f, 0.0f), GhostCullVerdict::Visible);

    // Nothing to test: no box, rows that do not reach the matrix of the box.
    EXPECT_EQ(GhostPartCull::TestMember(view, nullptr, table, k_NoPartBox, MakeRows(MakeMatrix(1.0f, 10.0f, 0.0f, 0.0f))), GhostCullVerdict::NoBox);
    EXPECT_EQ(GhostPartCull::TestMember(view, nullptr, table, box, std::vector<std::uint8_t>(40)), GhostCullVerdict::NoBox);

    // The depth: a wall at 5 wu hides a box at 10 and not one at 3, and the box at 5 touches it. Without the pyramid in the view nothing is hidden.
    const GhostOcclusionGrid wall{ MakeGrid(GhostOcclusion::ToGameDepth(camera, 5.0f)) };
    EXPECT_EQ(Verdict(view, &wall, table, box, 10.0f, 0.0f, 0.0f), GhostCullVerdict::Visible);
    view.IsHiZ = true;
    view.Pyramid = camera;
    view.Viewport = { 0.0f, 0.0f, 1920.0f, 1080.0f };
    view.TilesWidth = k_TilesWide;
    view.TilesHeight = k_TilesHigh;
    view.Levels = static_cast<std::uint32_t>(wall.Levels.size());
    EXPECT_EQ(Verdict(view, &wall, table, box, 10.0f, 0.0f, 0.0f), GhostCullVerdict::BehindDepth);
    EXPECT_EQ(Verdict(view, &wall, table, box, 3.0f, 0.0f, 0.0f), GhostCullVerdict::Visible);
    EXPECT_EQ(Verdict(view, &wall, table, box, 5.0f, 0.0f, 0.0f), GhostCullVerdict::Visible);
    EXPECT_EQ(Verdict(view, nullptr, table, box, 10.0f, 0.0f, 0.0f), GhostCullVerdict::Visible);

    // A wall that covers only the tiles to the left leaves a box to the right visible.
    GhostOcclusionGrid half{ MakeGrid(0.0f) };
    for (std::uint32_t y{ 0 }; y < k_TilesHigh; ++y)
    {
        for (std::uint32_t x{ 0 }; x < k_TilesWide / 2; ++x) half.Levels[0][static_cast<std::size_t>(y) * k_TilesWide + x] = GhostOcclusion::ToGameDepth(camera, 5.0f);
    }
    GhostOcclusion::BuildLevels(half);
    EXPECT_EQ(Verdict(view, &half, table, box, 10.0f, -3.0f, 0.0f), GhostCullVerdict::BehindDepth);
    EXPECT_EQ(Verdict(view, &half, table, box, 10.0f, 3.0f, 0.0f), GhostCullVerdict::Visible);
}

TEST(GhostPartCullTests, ThePyramidIsOnlyUsedWhenItIsMadeAndRecent)
{
    const GameCamera camera{ MakeCamera() };
    GhostHiZ pyramid{};
    const GhostCullView none{ GhostPartCull::MakeView(camera, pyramid, 10) };
    EXPECT_FALSE(none.IsHiZ);
    EXPECT_FLOAT_EQ(none.Current.M11, camera.M11);

    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
    {
        GTEST_SKIP() << "No software D3D11 device.";
    }

    const std::vector<float> tiles(static_cast<std::size_t>(k_TilesWide) * k_TilesHigh, 0.5f);
    D3D11_TEXTURE2D_DESC desc{ .Width = k_TilesWide, .Height = k_TilesHigh, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS };
    const D3D11_SUBRESOURCE_DATA data{ .pSysMem = tiles.data(), .SysMemPitch = k_TilesWide * sizeof(float) };
    ComPtr<ID3D11Texture2D> texture{};
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
    ASSERT_TRUE(pyramid.Build(device.Get(), context.Get(), texture.Get(), k_TilesWide, k_TilesHigh, 100, { 0.0f, 0.0f, 1920.0f, 1080.0f }, camera)) << pyramid.GetReason();

    const GhostCullView fresh{ GhostPartCull::MakeView(camera, pyramid, 100 + k_CullMaxPyramidAge) };
    EXPECT_TRUE(fresh.IsHiZ);
    EXPECT_EQ(fresh.TilesWidth, k_TilesWide);
    EXPECT_EQ(fresh.Levels, GhostHiZ::CountLevels(k_TilesWide, k_TilesHigh));
    EXPECT_FALSE(GhostPartCull::MakeView(camera, pyramid, 100 + k_CullMaxPyramidAge + 1).IsHiZ);
    EXPECT_FALSE(GhostPartCull::MakeView(camera, pyramid, 99).IsHiZ);
}

// The shader against the reference: many members of a part, each with its own palette, some of the rows of the box fixed ones of the draw, a wall that covers half of the
// screen. The verdict of every member and the counters must be the ones of the reference.
TEST(GhostPartCullTests, TheShaderGivesTheVerdictsOfTheReference)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
    {
        GTEST_SKIP() << "No software D3D11 device.";
    }

    constexpr std::uint32_t k_Members{ 750 };
    constexpr std::uint32_t k_Matrices{ 4 };
    constexpr std::uint32_t k_PaletteStride{ 272 };
    const GameCamera camera{ MakeCamera() };

    // The wall: the tiles of the left half at 12 wu, the others as far as it goes.
    GhostOcclusionGrid grid{ MakeGrid(0.0f) };
    for (std::uint32_t y{ 0 }; y < k_TilesHigh; ++y)
    {
        for (std::uint32_t x{ 0 }; x < k_TilesWide / 2; ++x) grid.Levels[0][static_cast<std::size_t>(y) * k_TilesWide + x] = GhostOcclusion::ToGameDepth(camera, 12.0f);
    }
    GhostOcclusion::BuildLevels(grid);
    D3D11_TEXTURE2D_DESC tilesDesc{ .Width = k_TilesWide, .Height = k_TilesHigh, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS };
    const D3D11_SUBRESOURCE_DATA tilesData{ .pSysMem = grid.Levels[0].data(), .SysMemPitch = k_TilesWide * sizeof(float) };
    ComPtr<ID3D11Texture2D> tiles{};
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&tilesDesc, &tilesData, tiles.GetAddressOf())));
    GhostHiZ pyramid{};
    ASSERT_TRUE(pyramid.Build(device.Get(), context.Get(), tiles.Get(), k_TilesWide, k_TilesHigh, 7, { 0.0f, 0.0f, 1920.0f, 1080.0f }, camera)) << pyramid.GetReason();
    const GhostCullView view{ GhostPartCull::MakeView(camera, pyramid, 8) };
    ASSERT_TRUE(view.IsHiZ);

    // The boxes: one of the matrices 0 and 2 (of the palette of each member), and one of the matrix 3, a row of the draw that is in no palette (the same for every member).
    std::vector<std::uint8_t> boxes{};
    const GhostPartBox box{ .Matrices = { GhostBoxMatrix{ .Index = 0, .Min = { -0.5f, -0.4f, -0.3f }, .Max = { 0.5f, 0.6f, 0.7f } },
        GhostBoxMatrix{ .Index = 2, .Min = { -0.2f, -0.2f, 0.0f }, .Max = { 0.3f, 0.3f, 1.0f } } } };
    const GhostPartBox fixedBox{ .Matrices = { GhostBoxMatrix{ .Index = 3, .Min = { 0.0f, 0.0f, 0.0f }, .Max = { 0.4f, 0.4f, 0.4f } } } };
    const std::uint32_t boxOffset{ GhostPartCull::PackBox(boxes, box) };
    const std::uint32_t fixedOffset{ GhostPartCull::PackBox(boxes, fixedBox) };
    ASSERT_NE(boxOffset, k_NoPartBox);
    ASSERT_NE(fixedOffset, k_NoPartBox);

    // The palettes: each member a scale and a place of its own for the matrices 0 to 2 (the rows of the draw 0, 1 and 2 are found at the offsets of the palette).
    std::uint32_t seed{ 2463534242u };
    const auto random = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return static_cast<float>(seed & 0xFFFFFFu) / 16777216.0f; };
    std::vector<std::uint8_t> palettes(static_cast<std::size_t>(k_Members) * k_PaletteStride, 0);
    std::vector<GhostPaletteEntry> table(k_Members);
    for (std::uint32_t member{ 0 }; member < k_Members; ++member)
    {
        const float x{ -4.0f + random() * 44.0f };
        const float y{ -30.0f + random() * 60.0f };
        const float z{ -14.0f + random() * 28.0f };
        for (std::uint32_t matrix{ 0 }; matrix < 3; ++matrix)
        {
            const std::array<float, 12> values{ MakeMatrix(0.6f + random(), x + static_cast<float>(matrix) * 0.3f, y, z) };
            std::memcpy(palettes.data() + static_cast<std::size_t>(member) * k_PaletteStride + k_PaletteMatricesOffset + matrix * k_PaletteRowBytes, values.data(), k_PaletteRowBytes);
        }
        table[member] = GhostPaletteEntry{ .Offset = member * k_PaletteStride, .Bytes = k_PaletteStride };
    }

    // The draw: four rows, the first three in the palette and the last the constants of the first object as they are.
    std::vector<std::uint8_t> constants(static_cast<std::size_t>(k_Matrices) * k_PaletteRowBytes, 0);
    const std::array<float, 12> fixedMatrix{ MakeMatrix(1.0f, 20.0f, -4.0f, 0.0f) };
    std::memcpy(constants.data() + 3 * k_PaletteRowBytes, fixedMatrix.data(), k_PaletteRowBytes);
    PaletteRowMatch match{};
    match.Offsets = { k_PaletteMatricesOffset, k_PaletteMatricesOffset + k_PaletteRowBytes, k_PaletteMatricesOffset + 2 * k_PaletteRowBytes, k_NoPaletteRow };
    match.Rows = 3;
    const std::uint32_t step{ k_Matrices * 3 };
    std::vector<std::uint8_t> maps{ GhostInstancing::BuildDrawData(constants, match, step) };
    maps.resize((maps.size() + 15) / 16 * 16, 0);

    // Three jobs of the same draw: the part of the palettes, the part of the fixed row, and a part with no box.
    const std::uint32_t rowsOffset{ GhostInstancing::GetFixedOffset(k_Matrices) };
    const std::array<GhostRowJob, 3> jobs{
        GhostRowJob{ .ThreadStart = 0, .OutFloat4 = 0, .Members = 600, .Rows = k_Matrices, .Step = step, .FirstTable = 0, .MapOffset = 0, .FixedOffset = rowsOffset },
        GhostRowJob{ .ThreadStart = 600 * step, .OutFloat4 = 600 * step, .Members = 100, .Rows = k_Matrices, .Step = step, .FirstTable = 600, .MapOffset = 0, .FixedOffset = rowsOffset },
        GhostRowJob{ .ThreadStart = 700 * step, .OutFloat4 = 700 * step, .Members = 50, .Rows = k_Matrices, .Step = step, .FirstTable = 700, .MapOffset = 0, .FixedOffset = rowsOffset } };
    const std::array<std::uint32_t, 3> jobBoxes{ boxOffset, fixedOffset, k_NoPartBox };
    std::vector<GhostCullJob> cullJobs{};
    const std::uint32_t threads{ GhostPartCull::BuildCullJobs(jobBoxes, jobs, cullJobs) };
    ASSERT_EQ(threads, k_Members);

    // The reference: the rows of every member as the job builds them, and the verdict of each.
    const std::vector<std::uint8_t> built{ GhostInstancing::BuildRowsReference(palettes, table, maps, jobs) };
    std::vector<GhostCullVerdict> expected{};
    std::array<std::uint32_t, 4> tally{};
    for (std::uint32_t member{ 0 }; member < k_Members; ++member)
    {
        const std::size_t job{ member < 600 ? 0u : (member < 700 ? 1u : 2u) };
        const std::size_t first{ (static_cast<std::size_t>(jobs[job].OutFloat4) + static_cast<std::size_t>(member - cullJobs[job].VisibleStart) * step) * 16 };
        const GhostCullVerdict verdict{ GhostPartCull::TestMember(view, &grid, boxes, jobBoxes[job], std::span<const std::uint8_t>{ built.data() + first, step * 16 }) };
        expected.push_back(verdict);
        ++tally[static_cast<std::size_t>(verdict)];
    }
    EXPECT_GT(tally[static_cast<std::size_t>(GhostCullVerdict::Visible)], 20u);
    EXPECT_GT(tally[static_cast<std::size_t>(GhostCullVerdict::OutOfView)], 20u);
    EXPECT_GT(tally[static_cast<std::size_t>(GhostCullVerdict::BehindDepth)], 20u);
    EXPECT_EQ(tally[static_cast<std::size_t>(GhostCullVerdict::NoBox)], 50u);
    EXPECT_GE(tally[static_cast<std::size_t>(GhostCullVerdict::BehindDepth)], 100u);

    // The same on the GPU.
    const auto makeRaw = [&device](std::span<const std::uint8_t> bytes, ComPtr<ID3D11Buffer>& buffer, ComPtr<ID3D11ShaderResourceView>& view) -> bool
    {
        std::vector<std::uint8_t> padded{ bytes.begin(), bytes.end() };
        padded.resize(std::max<std::size_t>((padded.size() + 15) / 16 * 16, 16), 0);
        D3D11_BUFFER_DESC desc{ .ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
        const D3D11_SUBRESOURCE_DATA data{ .pSysMem = padded.data() };
        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{ .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX };
        viewDesc.BufferEx.NumElements = desc.ByteWidth / 4;
        viewDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        return SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), &viewDesc, view.GetAddressOf()));
    };
    const auto asBytes = []<typename T>(const T& values) { return std::span<const std::uint8_t>{ reinterpret_cast<const std::uint8_t*>(values.data()), values.size() * sizeof(typename T::value_type) }; };
    std::array<ComPtr<ID3D11Buffer>, 6> buffers{};
    std::array<ComPtr<ID3D11ShaderResourceView>, 6> srvs{};
    ASSERT_TRUE(makeRaw(palettes, buffers[0], srvs[0]));
    ASSERT_TRUE(makeRaw(asBytes(table), buffers[1], srvs[1]));
    ASSERT_TRUE(makeRaw(maps, buffers[2], srvs[2]));
    ASSERT_TRUE(makeRaw(asBytes(jobs), buffers[3], srvs[3]));
    ASSERT_TRUE(makeRaw(boxes, buffers[4], srvs[4]));
    ASSERT_TRUE(makeRaw(asBytes(cullJobs), buffers[5], srvs[5]));
    const std::array<ID3D11ShaderResourceView*, 7> views{ srvs[0].Get(), srvs[1].Get(), srvs[2].Get(), srvs[3].Get(), srvs[4].Get(), srvs[5].Get(), pyramid.GetView() };

    // The geometry each job was last drawn with: what its arguments are made of.
    const std::array<GhostCullGeometry, 3> geometry{ GhostCullGeometry{ .IndexCount = 300, .StartIndex = 12, .BaseVertex = -5, .IsKnown = 1 },
        GhostCullGeometry{ .IndexCount = 450, .StartIndex = 0, .BaseVertex = 7, .IsKnown = 1 }, GhostCullGeometry{ .IndexCount = 90, .StartIndex = 30, .BaseVertex = 0, .IsKnown = 1 } };
    ComPtr<ID3D11Buffer> geometryBuffer{};
    ComPtr<ID3D11ShaderResourceView> geometryView{};
    ASSERT_TRUE(makeRaw(asBytes(geometry), geometryBuffer, geometryView));

    GhostPartCull cull{};
    ASSERT_TRUE(cull.Run(device.Get(), context.Get(), views, geometryView.Get(), static_cast<std::uint32_t>(jobs.size()), threads, view, nullptr));
    EXPECT_FALSE(cull.Run(device.Get(), context.Get(), std::span<ID3D11ShaderResourceView* const>{ views.data(), 3 }, geometryView.Get(), 3, threads, view, nullptr));

    const auto readBack = [&](ID3D11Buffer* source, std::uint32_t bytes) -> std::vector<std::uint32_t>
    {
        D3D11_BUFFER_DESC desc{ .ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ };
        ComPtr<ID3D11Buffer> staging{};
        std::vector<std::uint32_t> values(bytes / 4, 0xDEADBEEFu);
        if (FAILED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) return values;

        const D3D11_BOX region{ .left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1 };
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &region);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return values;

        std::memcpy(values.data(), mapped.pData, bytes);
        context->Unmap(staging.Get(), 0);
        return values;
    };
    const std::vector<std::uint32_t> visible{ readBack(cull.GetVisibility(), k_Members * 4) };
    const std::vector<std::uint32_t> counts{ readBack(cull.GetCounters(), 32) };
    const std::vector<std::uint32_t> args{ readBack(cull.GetArgs(), 3 * 20) };

    // The visible members of each job are numbered in order from 0 and the others have no slot; the arguments are its geometry and its visible members.
    std::uint32_t differences{ 0 };
    std::array<std::uint32_t, 3> seen{};
    for (std::uint32_t member{ 0 }; member < k_Members; ++member)
    {
        const std::size_t job{ member < 600 ? 0u : (member < 700 ? 1u : 2u) };
        const bool isVisible{ expected[member] == GhostCullVerdict::Visible || expected[member] == GhostCullVerdict::NoBox };
        if (visible[member] != (isVisible ? seen[job]++ : 0xFFFFFFFFu)) ++differences;
    }
    EXPECT_EQ(differences, 0u);
    for (std::size_t job{ 0 }; job < 3; ++job)
    {
        EXPECT_EQ(args[job * 5 + 0], geometry[job].IndexCount);
        EXPECT_EQ(args[job * 5 + 1], seen[job]);
        EXPECT_EQ(args[job * 5 + 2], geometry[job].StartIndex);
        EXPECT_EQ(static_cast<std::int32_t>(args[job * 5 + 3]), geometry[job].BaseVertex);
        EXPECT_EQ(args[job * 5 + 4], 0u);
    }

    // The counters are read back some frames later without waiting: the copy of the dispatch is there after a few polls.
    GhostCullCounts read{};
    for (int poll{ 0 }; poll < 200 && read.Dispatches == 0; ++poll)
    {
        context->Flush();
        cull.OnFrame(context.Get());
        read = cull.TakeCounts();
    }
    EXPECT_EQ(read.Dispatches, 1u);
    EXPECT_EQ(read.Tested, k_Members);
    EXPECT_EQ(read.Visible, counts[4]);
    EXPECT_EQ(read.BehindDepth, counts[3]);
    EXPECT_EQ(read.NoBox, counts[1]);
    EXPECT_EQ(read.Skipped, 0u);

    // The arguments written again by the CPU change only the geometry, not the instances.
    cull.PatchArgs(context.Get(), 1, GhostCullGeometry{ .IndexCount = 111, .StartIndex = 22, .BaseVertex = 3, .IsKnown = 1 });
    const std::vector<std::uint32_t> patched{ readBack(cull.GetArgs(), 3 * 20) };
    EXPECT_EQ(patched[5], 111u);
    EXPECT_EQ(patched[6], seen[1]);
    EXPECT_EQ(patched[7], 22u);
    EXPECT_EQ(patched[8], 3u);
    EXPECT_EQ(patched[0], geometry[0].IndexCount);
    EXPECT_EQ(counts[0], k_Members);
    EXPECT_EQ(counts[1], tally[static_cast<std::size_t>(GhostCullVerdict::NoBox)]);
    EXPECT_EQ(counts[2], tally[static_cast<std::size_t>(GhostCullVerdict::OutOfView)]);
    EXPECT_EQ(counts[3], tally[static_cast<std::size_t>(GhostCullVerdict::BehindDepth)]);
    EXPECT_EQ(counts[4], tally[static_cast<std::size_t>(GhostCullVerdict::Visible)] + tally[static_cast<std::size_t>(GhostCullVerdict::NoBox)]);

    // Without the pyramid in the view nothing is left out for the depth, and the counters start again.
    GhostCullView noDepth{ view };
    noDepth.IsHiZ = false;
    const std::array<ID3D11ShaderResourceView*, 7> noPyramid{ views[0], views[1], views[2], views[3], views[4], views[5], nullptr };
    ASSERT_TRUE(cull.Run(device.Get(), context.Get(), noPyramid, geometryView.Get(), 3, threads, noDepth, nullptr));
    const std::vector<std::uint32_t> again{ readBack(cull.GetCounters(), 32) };
    EXPECT_EQ(again[0], k_Members);
    EXPECT_EQ(again[3], 0u);
    EXPECT_EQ(again[2], tally[static_cast<std::size_t>(GhostCullVerdict::OutOfView)]);
}

// GR9b E: the numbering with more jobs than one side of a dispatch holds (the groups go along x and then along y) and jobs of 0, 1 and 2 members, none with a box,
// so every member is visible. Each job gets its own arguments (its geometry, made of its index here) and its members are numbered 0, 1 in order.
TEST(GhostPartCullTests, TheNumberingOfTheJobsGoesPastOneSideOfADispatch)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
    {
        GTEST_SKIP() << "No software D3D11 device.";
    }

    constexpr std::uint32_t k_Jobs{ 65600 };
    std::vector<GhostRowJob> jobs(k_Jobs);
    std::vector<GhostCullGeometry> geometry(k_Jobs);
    for (std::uint32_t job{ 0 }; job < k_Jobs; ++job)
    {
        jobs[job] = GhostRowJob{ .Members = job % 3, .Rows = 1, .Step = 3 };
        geometry[job] = GhostCullGeometry{ .IndexCount = job, .StartIndex = job * 2, .BaseVertex = 0, .IsKnown = 1 };
    }
    std::vector<GhostCullJob> cullJobs{};
    const std::uint32_t threads{ GhostPartCull::BuildCullJobs({}, jobs, cullJobs) };
    ASSERT_EQ(cullJobs.size(), k_Jobs);

    const auto makeRaw = [&device](std::span<const std::uint8_t> bytes, ComPtr<ID3D11Buffer>& buffer, ComPtr<ID3D11ShaderResourceView>& view) -> bool
    {
        std::vector<std::uint8_t> padded{ bytes.begin(), bytes.end() };
        padded.resize(std::max<std::size_t>((padded.size() + 15) / 16 * 16, 16), 0);
        D3D11_BUFFER_DESC desc{ .ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
        const D3D11_SUBRESOURCE_DATA data{ .pSysMem = padded.data() };
        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{ .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX };
        viewDesc.BufferEx.NumElements = desc.ByteWidth / 4;
        viewDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        return SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())) && SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), &viewDesc, view.GetAddressOf()));
    };
    const auto asBytes = []<typename T>(const T& values) { return std::span<const std::uint8_t>{ reinterpret_cast<const std::uint8_t*>(values.data()), values.size() * sizeof(typename T::value_type) }; };
    const std::vector<std::uint8_t> empty(16, 0);
    std::array<ComPtr<ID3D11Buffer>, 7> buffers{};
    std::array<ComPtr<ID3D11ShaderResourceView>, 7> srvs{};
    ASSERT_TRUE(makeRaw(empty, buffers[0], srvs[0]));
    ASSERT_TRUE(makeRaw(empty, buffers[1], srvs[1]));
    ASSERT_TRUE(makeRaw(empty, buffers[2], srvs[2]));
    ASSERT_TRUE(makeRaw(asBytes(jobs), buffers[3], srvs[3]));
    ASSERT_TRUE(makeRaw(empty, buffers[4], srvs[4]));
    ASSERT_TRUE(makeRaw(asBytes(cullJobs), buffers[5], srvs[5]));
    ASSERT_TRUE(makeRaw(asBytes(geometry), buffers[6], srvs[6]));
    const std::array<ID3D11ShaderResourceView*, 7> views{ srvs[0].Get(), srvs[1].Get(), srvs[2].Get(), srvs[3].Get(), srvs[4].Get(), srvs[5].Get(), nullptr };

    GhostPartCull cull{};
    const GhostCullView view{ .Current = MakeCamera() };
    ASSERT_TRUE(cull.Run(device.Get(), context.Get(), views, srvs[6].Get(), k_Jobs, threads, view, nullptr));

    const auto readBack = [&](ID3D11Buffer* source, std::uint32_t bytes) -> std::vector<std::uint32_t>
    {
        D3D11_BUFFER_DESC desc{ .ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ };
        ComPtr<ID3D11Buffer> staging{};
        std::vector<std::uint32_t> values(bytes / 4, 0xDEADBEEFu);
        if (FAILED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) return values;

        const D3D11_BOX region{ .left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1 };
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &region);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return values;

        std::memcpy(values.data(), mapped.pData, bytes);
        context->Unmap(staging.Get(), 0);
        return values;
    };
    const std::vector<std::uint32_t> visible{ readBack(cull.GetVisibility(), threads * 4) };
    const std::vector<std::uint32_t> args{ readBack(cull.GetArgs(), k_Jobs * 20) };

    std::uint32_t wrongArgs{ 0 };
    std::uint32_t wrongSlots{ 0 };
    for (std::uint32_t job{ 0 }; job < k_Jobs; ++job)
    {
        const std::size_t at{ static_cast<std::size_t>(job) * 5 };
        if (args[at] != job || args[at + 1] != jobs[job].Members || args[at + 2] != job * 2 || args[at + 3] != 0 || args[at + 4] != 0) ++wrongArgs;
        for (std::uint32_t member{ 0 }; member < jobs[job].Members; ++member)
        {
            if (visible[cullJobs[job].VisibleStart + member] != member) ++wrongSlots;
        }
    }
    EXPECT_EQ(wrongArgs, 0u);
    EXPECT_EQ(wrongSlots, 0u);
}