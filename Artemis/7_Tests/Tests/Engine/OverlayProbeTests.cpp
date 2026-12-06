#include <gtest/gtest.h>
#include <d3d11.h>

import Services.Layer;
import Engine.Base.Layer;
import Engine.Base.Memory.Type;
import Engine.Render.Layer;
import Engine.Render.State;
import Engine.Render.System;
import Engine.Render.Type;
import std;

// Q110 probe (temporary): the probe of the passes that draw after the opaque color pass. It runs without the game: the hooks install nothing, the
// pure comparisons and the image are tested with maps made by hand.

namespace
{
    using Engine::Render::System::OverlayProbe;
    using Engine::Render::Type::ChangedMap;
    using Engine::Render::Type::DepthMap;
    using Engine::Render::Type::ProbePhase;
    using Engine::Render::Type::TexelDiff;

    using Engine::Render::Type::k_ColorTexelLayout;
    using Engine::Render::Type::k_ProbePassCount;

    auto MakeMap(std::uint32_t width, std::uint32_t height, std::initializer_list<std::size_t> ones) -> ChangedMap
    {
        ChangedMap map{ .Width = width, .Height = height, .Texels = std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height, 0) };
        for (const std::size_t index : ones) map.Texels[index] = 1;
        return map;
    }

    auto MakeDepth(std::uint32_t width, std::uint32_t height, std::vector<float> values) -> DepthMap
    {
        return DepthMap{ .Width = width, .Height = height, .Values = std::move(values) };
    }
}

TEST(OverlayProbeTests, DetourWithoutTheGameInstallsNothingAndTheProbeDoesNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };
    Engine::Render::Layer render{ service, base };

    // No haloreach.dll in the process: no pass is found, nothing is hooked and the store says so.
    EXPECT_FALSE(render.m_OverlayProbeDetour.Install());
    EXPECT_EQ(render.m_RenderStore.GetProbe().GetHooksInstalled(), 0u);
    render.m_OverlayProbeDetour.Uninstall();

    // Without a probe in its filling frame a call is not copied and nothing is counted or crashes.
    for (std::size_t pass{ 0 }; pass < k_ProbePassCount; ++pass)
    {
        EXPECT_FALSE(render.m_RenderService.BeginProbePoint(pass));
        render.m_RenderService.EndProbePoint(pass);
        EXPECT_EQ(render.m_RenderStore.GetProbe().GetCalls(pass), 0u);
    }

    EXPECT_FALSE(render.m_RenderService.BeginProbePoint(k_ProbePassCount));
    EXPECT_FALSE(render.m_RenderStore.GetProbe().IsPending());
}

TEST(OverlayProbeTests, StoreAsksOnceCountsCallsAndTakesEachPointOncePerFrame)
{
    Engine::Render::State::OverlayProbeStore probe{};

    EXPECT_FALSE(probe.IsPending());
    EXPECT_EQ(probe.GetPhase(), ProbePhase::Idle);

    probe.Request();
    EXPECT_TRUE(probe.IsPending());
    EXPECT_EQ(probe.GetPhase(), ProbePhase::Requested);

    // A second request while one is pending changes nothing.
    probe.SetPhase(ProbePhase::Copying);
    probe.Request();
    EXPECT_EQ(probe.GetPhase(), ProbePhase::Copying);

    EXPECT_FALSE(probe.IsSceneTaken());
    probe.MarkSceneTaken();
    EXPECT_TRUE(probe.IsSceneTaken());

    EXPECT_EQ(probe.CountCall(3), 0u);
    EXPECT_EQ(probe.CountCall(3), 1u);
    EXPECT_EQ(probe.GetCalls(3), 2u);
    EXPECT_EQ(probe.GetCalls(4), 0u);

    EXPECT_TRUE(probe.TakePoint(3));
    EXPECT_FALSE(probe.TakePoint(3));
    EXPECT_FALSE(probe.TakePoint(k_ProbePassCount));

    probe.ResetFrame();
    EXPECT_FALSE(probe.IsSceneTaken());
    EXPECT_EQ(probe.GetCalls(3), 0u);
    EXPECT_TRUE(probe.TakePoint(3));

    probe.SetContextText("camera Free");
    EXPECT_EQ(probe.GetContextText(), "camera Free");
}

TEST(OverlayProbeTests, CompareTexelsFindsTheChangedTexelsOfRowsWithPadding)
{
    constexpr std::uint32_t width{ 3 };
    constexpr std::uint32_t height{ 2 };
    constexpr std::uint32_t pitch{ 16 };

    std::vector<std::uint8_t> before(pitch * height, 0);
    std::vector<std::uint8_t> after{ before };
    ChangedMap map{};

    const auto same{ OverlayProbe::CompareTexels(before.data(), pitch, after.data(), pitch, width, height, k_ColorTexelLayout, &map) };
    ASSERT_TRUE(same.has_value());
    EXPECT_EQ(same->Changed, 0u);
    EXPECT_EQ(OverlayProbe::DescribeBox(*same), "none");

    // Texel (1, 0) and texel (2, 1). The padding bytes of a row change nothing.
    after[1 * 4] = 7;
    after[pitch + 2 * 4 + 3] = 1;
    after[width * 4] = 9;
    after[pitch + width * 4 + 1] = 9;

    const auto diff{ OverlayProbe::CompareTexels(before.data(), pitch, after.data(), pitch, width, height, k_ColorTexelLayout, &map) };
    ASSERT_TRUE(diff.has_value());
    EXPECT_EQ(diff->Changed, 2u);
    EXPECT_EQ(diff->X0, 1u);
    EXPECT_EQ(diff->Y0, 0u);
    EXPECT_EQ(diff->X1, 2u);
    EXPECT_EQ(diff->Y1, 1u);
    EXPECT_EQ(OverlayProbe::DescribeBox(*diff), "1,0..2,1");
    EXPECT_EQ(map.Width, width);
    EXPECT_EQ(map.Texels, (std::vector<std::uint8_t>{ 0, 1, 0, 0, 0, 1 }));

    // A pitch smaller than a row, a null pointer or a layout that compares more than a texel has give nothing.
    EXPECT_FALSE(OverlayProbe::CompareTexels(before.data(), 8, after.data(), pitch, width, height, k_ColorTexelLayout, nullptr).has_value());
    EXPECT_FALSE(OverlayProbe::CompareTexels(nullptr, pitch, after.data(), pitch, width, height, k_ColorTexelLayout, nullptr).has_value());
    EXPECT_FALSE(OverlayProbe::CompareTexels(before.data(), pitch, after.data(), pitch, width, height, { .TexelBytes = 4, .CompareBytes = 5 }, nullptr)
        .has_value());
}

TEST(OverlayProbeTests, ChangedInMaskCountsTheTexelsOfBothMapsAndNothingForOtherSizes)
{
    const ChangedMap changed{ MakeMap(4, 2, { 0, 1, 5, 6 }) };
    const ChangedMap mask{ MakeMap(4, 2, { 1, 2, 5 }) };

    const auto both{ OverlayProbe::Intersect(changed, mask) };
    ASSERT_TRUE(both.has_value());
    EXPECT_EQ(both->Texels, (std::vector<std::uint8_t>{ 0, 1, 0, 0, 0, 1, 0, 0 }));

    const TexelDiff stats{ OverlayProbe::Stats(*both) };
    EXPECT_EQ(stats.Changed, 2u);
    EXPECT_EQ(stats.X0, 1u);
    EXPECT_EQ(stats.Y0, 0u);
    EXPECT_EQ(stats.X1, 1u);
    EXPECT_EQ(stats.Y1, 1u);

    // Different sizes and empty maps: n/a.
    EXPECT_FALSE(OverlayProbe::Intersect(changed, MakeMap(2, 4, { 1 })).has_value());
    EXPECT_FALSE(OverlayProbe::Intersect(changed, ChangedMap{}).has_value());
    EXPECT_EQ(OverlayProbe::Stats(ChangedMap{}).Changed, 0u);
}

TEST(OverlayProbeTests, GameDepthUnderTheMaskSplitsFarFromNearAndGivesTheRangeOfTheNearOnes)
{
    const DepthMap game{ MakeDepth(4, 2, { 0.0f, 0.5f, 0.25f, 0.0f, 0.0f, 0.75f, 0.0f, 0.0f }) };
    const ChangedMap mask{ MakeMap(4, 2, { 0, 1, 2, 5 }) };

    const auto split{ OverlayProbe::SplitByDepth(mask, game) };
    ASSERT_TRUE(split.has_value());
    EXPECT_EQ(split->Zero, 1u);
    EXPECT_EQ(split->NonZero, 3u);
    EXPECT_FLOAT_EQ(split->Min, 0.25f);
    EXPECT_FLOAT_EQ(split->Max, 0.75f);

    // Only far texels: the range is 0..0.
    const auto farOnly{ OverlayProbe::SplitByDepth(MakeMap(4, 2, { 3, 4 }), game) };
    ASSERT_TRUE(farOnly.has_value());
    EXPECT_EQ(farOnly->Zero, 2u);
    EXPECT_EQ(farOnly->NonZero, 0u);
    EXPECT_FLOAT_EQ(farOnly->Min, 0.0f);
    EXPECT_FLOAT_EQ(farOnly->Max, 0.0f);

    // A depth of another size than the mask: n/a. An empty mask: n/a.
    EXPECT_FALSE(OverlayProbe::SplitByDepth(mask, MakeDepth(2, 2, { 0.0f, 0.0f, 0.0f, 0.0f })).has_value());
    EXPECT_FALSE(OverlayProbe::SplitByDepth(ChangedMap{}, game).has_value());
}

TEST(OverlayProbeTests, OverlayInFrontUsesTheReversedZSoANearerTexelHasTheGreaterDepth)
{
    const DepthMap game{ MakeDepth(4, 2, { 0.0f, 0.5f, 0.25f, 0.0f, 0.0f, 0.75f, 0.0f, 0.0f }) };
    const DepthMap overlay{ MakeDepth(4, 2, { 0.9f, 0.4f, 0.25f, 0.0f, 0.0f, 0.8f, 0.0f, 0.0f }) };
    const ChangedMap mask{ MakeMap(4, 2, { 0, 1, 2, 5 }) };

    // Texel 0: 0.9 over a far game (0): in front. Texel 1: 0.4 behind 0.5. Texel 2: equal, not in front. Texel 5: 0.8 over 0.75: in front.
    EXPECT_EQ(OverlayProbe::CountInFront(mask, overlay, game), 2u);

    // The texels outside the mask are not counted.
    EXPECT_EQ(OverlayProbe::CountInFront(MakeMap(4, 2, { 7 }), overlay, game), 0u);

    // Sizes that differ from the mask: n/a.
    EXPECT_FALSE(OverlayProbe::CountInFront(mask, MakeDepth(2, 2, { 0.0f, 0.0f, 0.0f, 0.0f }), game).has_value());
    EXPECT_FALSE(OverlayProbe::CountInFront(mask, overlay, MakeDepth(2, 2, { 0.0f, 0.0f, 0.0f, 0.0f })).has_value());
}

TEST(OverlayProbeTests, ExtractDepthReadsTheFloatOfEachTexelOfR32G8X24AndR32)
{
    // Two texels of 8 bytes: the float depth and the stencil with its padding.
    std::vector<std::uint8_t> bytes(16, 0);
    const float first{ 0.5f };
    const float second{ 0.25f };
    std::memcpy(bytes.data(), &first, sizeof(float));
    bytes[4] = 0xFF;
    std::memcpy(bytes.data() + 8, &second, sizeof(float));

    const auto depth{ OverlayProbe::ExtractDepth(bytes.data(), bytes.size(), 2, 1, 8) };
    ASSERT_TRUE(depth.has_value());
    EXPECT_EQ(depth->Values, (std::vector<float>{ 0.5f, 0.25f }));

    const auto packed{ OverlayProbe::ExtractDepth(bytes.data(), bytes.size(), 4, 1, 4) };
    ASSERT_TRUE(packed.has_value());
    EXPECT_FLOAT_EQ(packed->Values[0], 0.5f);

    // Short data, a texel without room for a float and a size of 0 give nothing.
    EXPECT_FALSE(OverlayProbe::ExtractDepth(bytes.data(), bytes.size(), 3, 1, 8).has_value());
    EXPECT_FALSE(OverlayProbe::ExtractDepth(bytes.data(), bytes.size(), 2, 1, 3).has_value());
    EXPECT_FALSE(OverlayProbe::ExtractDepth(bytes.data(), bytes.size(), 0, 1, 8).has_value());

    EXPECT_EQ(OverlayProbe::DepthTexelBytes(DXGI_FORMAT_R32G8X24_TYPELESS), 8u);
    EXPECT_EQ(OverlayProbe::DepthTexelBytes(DXGI_FORMAT_D32_FLOAT), 4u);
    EXPECT_EQ(OverlayProbe::DepthTexelBytes(DXGI_FORMAT_R24G8_TYPELESS), 0u);
    EXPECT_EQ(OverlayProbe::ColorTexelBytes(DXGI_FORMAT_R11G11B10_FLOAT), 4u);
    EXPECT_EQ(OverlayProbe::ColorTexelBytes(DXGI_FORMAT_R16G16B16A16_FLOAT), 0u);
}

TEST(OverlayProbeTests, BmpOf8BitsHasTheHeaderThePaletteAndRowsFromTheBottomPaddedTo4Bytes)
{
    const std::vector<std::uint8_t> pixels{ 10, 11, 12, 20, 21, 22 };
    const std::vector<std::uint8_t> file{ OverlayProbe::BuildBmp8(3, 2, pixels) };

    auto u16 = [&](std::size_t offset) -> std::uint32_t { return file[offset] | (file[offset + 1] << 8); };
    auto u32 = [&](std::size_t offset) -> std::uint32_t { return u16(offset) | (u16(offset + 2) << 16); };

    constexpr std::size_t pixelOffset{ 14 + 40 + 1024 };
    ASSERT_EQ(file.size(), pixelOffset + 8);

    EXPECT_EQ(file[0], 'B');
    EXPECT_EQ(file[1], 'M');
    EXPECT_EQ(u32(2), file.size());
    EXPECT_EQ(u32(10), pixelOffset);
    EXPECT_EQ(u32(14), 40u);
    EXPECT_EQ(u32(18), 3u);
    EXPECT_EQ(u32(22), 2u);
    EXPECT_EQ(u16(26), 1u);
    EXPECT_EQ(u16(28), 8u);
    EXPECT_EQ(u32(30), 0u);
    EXPECT_EQ(u32(34), 8u);
    EXPECT_EQ(u32(46), 256u);

    // The palette is gray: entry i is (i, i, i, 0).
    EXPECT_EQ(file[54 + 5 * 4], 5);
    EXPECT_EQ(file[54 + 5 * 4 + 1], 5);
    EXPECT_EQ(file[54 + 5 * 4 + 2], 5);
    EXPECT_EQ(file[54 + 5 * 4 + 3], 0);
    EXPECT_EQ(file[54 + 255 * 4], 255);

    // The bottom row of the image first, then the top one, each with one byte of padding.
    EXPECT_EQ((std::vector<std::uint8_t>(file.begin() + pixelOffset, file.end())), (std::vector<std::uint8_t>{ 20, 21, 22, 0, 10, 11, 12, 0 }));

    // A row that already has 4 bytes gets no padding. A wrong count or a size of 0 gives nothing.
    EXPECT_EQ(OverlayProbe::BuildBmp8(4, 1, std::vector<std::uint8_t>(4, 1)).size(), pixelOffset + 4);
    EXPECT_TRUE(OverlayProbe::BuildBmp8(3, 2, std::vector<std::uint8_t>(5, 0)).empty());
    EXPECT_TRUE(OverlayProbe::BuildBmp8(0, 2, {}).empty());
}

TEST(OverlayProbeTests, ImagesPaintTheMaskInWhiteAndThePassInGrayWithItsChangesInWhite)
{
    const ChangedMap mask{ MakeMap(4, 1, { 1, 2 }) };
    const ChangedMap changedInMask{ MakeMap(4, 1, { 2 }) };

    EXPECT_EQ(OverlayProbe::MakeMaskImage(mask), (std::vector<std::uint8_t>{ 0, 255, 255, 0 }));
    EXPECT_EQ(OverlayProbe::MakePassImage(mask, changedInMask), (std::vector<std::uint8_t>{ 0, 64, 255, 0 }));

    EXPECT_TRUE(OverlayProbe::MakePassImage(mask, MakeMap(2, 2, { 1 })).empty());
    EXPECT_TRUE(OverlayProbe::MakeMaskImage(ChangedMap{}).empty());
}

TEST(OverlayProbeTests, D3DEnumsHaveANameAndTheNumberWhenTheyHaveNone)
{
    EXPECT_EQ(OverlayProbe::ComparisonName(D3D11_COMPARISON_GREATER_EQUAL), "GREATER_EQUAL");
    EXPECT_EQ(OverlayProbe::ComparisonName(99), "99");
    EXPECT_EQ(OverlayProbe::BlendName(D3D11_BLEND_INV_SRC_ALPHA), "INV_SRC_ALPHA");
    EXPECT_EQ(OverlayProbe::BlendName(77), "77");
    EXPECT_EQ(OverlayProbe::BlendOpName(D3D11_BLEND_OP_ADD), "ADD");
    EXPECT_EQ(Engine::Render::Type::ProbePassLetter(0), 'a');
    EXPECT_EQ(Engine::Render::Type::ProbePassLetter(10), 'k');
}

TEST(OverlayProbeTests, ProbeSignaturesAreWellFormedAndTheirTableMatchesTheConstants)
{
    namespace Sig = Engine::Base::Memory::Type::Signature;

    static_assert(Sig::k_ProbePassPrologues.size() == k_ProbePassCount);
    static_assert(Sig::k_ProbePassRvas.size() == k_ProbePassCount);

    EXPECT_EQ(Sig::k_ProbePassRvas[0], Sig::k_ProbePassARva);
    EXPECT_EQ(Sig::k_ProbePassRvas[3], Sig::k_ProbePassDRva);
    EXPECT_EQ(Sig::k_ProbePassRvas[6], Sig::k_ProbePassGRva);
    EXPECT_EQ(Sig::k_ProbePassRvas[10], Sig::k_ProbePassKRva);
    EXPECT_EQ(std::string{ Sig::k_ProbePassPrologues[1].Pattern }, std::string{ Sig::k_ProbePassBPrologue.Pattern });
    EXPECT_EQ(Sig::k_ProbePassWindow, 0u);

    std::set<std::uint32_t> rvas{};

    for (std::size_t i{ 0 }; i < k_ProbePassCount; ++i)
    {
        const Sig::Signature& signature{ Sig::k_ProbePassPrologues[i] };
        ASSERT_NE(signature.Name, nullptr);
        ASSERT_NE(signature.Pattern, nullptr);
        EXPECT_TRUE(std::string{ signature.Name }.ends_with("Prologue"));

        // Every token is two hex digits or a wildcard, and 9 bytes at least are enough for a jump.
        std::size_t tokens{ 0 };
        std::istringstream stream{ signature.Pattern };

        for (std::string token{}; stream >> token; ++tokens)
        {
            const bool isHex{ token.size() == 2 && std::isxdigit(static_cast<unsigned char>(token[0])) && std::isxdigit(static_cast<unsigned char>(token[1])) };
            EXPECT_TRUE(isHex || token == "??") << signature.Name << " token " << token;
        }

        EXPECT_GE(tokens, 9u) << signature.Name;
        rvas.insert(Sig::k_ProbePassRvas[i]);
    }

    // Eleven different functions.
    EXPECT_EQ(rvas.size(), k_ProbePassCount);
    EXPECT_FALSE(rvas.contains(Sig::k_OpaqueColorPassRva));
}

// Q110 game depth test (temporary): which depth stencil the scene point gives the overlay.
TEST(OverlayProbeTests, SceneDepthModeIsTheBoundViewWhenWritableANewViewWhenReadOnlyAndOwnWithoutDepthStencil)
{
    using Engine::Render::Type::ChooseSceneDepthMode;
    using Engine::Render::Type::IsReadOnlyDepth;
    using Engine::Render::Type::SceneDepthMode;

    EXPECT_EQ(ChooseSceneDepthMode(true, false), SceneDepthMode::GameBound);
    EXPECT_EQ(ChooseSceneDepthMode(true, true), SceneDepthMode::GameWritableView);
    EXPECT_EQ(ChooseSceneDepthMode(false, false), SceneDepthMode::Own);
    EXPECT_EQ(ChooseSceneDepthMode(false, true), SceneDepthMode::Own);

    EXPECT_TRUE(IsReadOnlyDepth(D3D11_DSV_READ_ONLY_DEPTH));
    EXPECT_TRUE(IsReadOnlyDepth(D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL));
    EXPECT_FALSE(IsReadOnlyDepth(D3D11_DSV_READ_ONLY_STENCIL));
    EXPECT_FALSE(IsReadOnlyDepth(0));

    EXPECT_STREQ(Engine::Render::Type::SceneDepthModeName(SceneDepthMode::GameWritableView), "game, writable view");
}

TEST(OverlayProbeTests, RenderStoreKeepsTheGameDepthRequestAndTheModeOfTheLastFrame)
{
    Engine::Render::State::RenderStore store{};
    using Engine::Render::Type::SceneDepthMode;

    EXPECT_FALSE(store.IsSceneGameDepthRequested());
    EXPECT_EQ(store.GetSceneDepthMode(), SceneDepthMode::Own);

    store.SetSceneGameDepthRequested(true);
    store.SetSceneDepthMode(SceneDepthMode::Failed, -5);
    EXPECT_TRUE(store.IsSceneGameDepthRequested());
    EXPECT_EQ(store.GetSceneDepthMode(), SceneDepthMode::Failed);
    EXPECT_EQ(store.GetSceneDepthResult(), -5);

    // No view was made for any resource.
    EXPECT_EQ(store.GetGameDepthView(nullptr), nullptr);
}

// Q110 game depth bias (temporary): which rasterizer state a surface uses.
TEST(OverlayProbeTests, RasterizerKindBiasesEverySurfaceButTheDepthOnlyOneWhenTheSceneBiasIsOn)
{
    using Engine::Render::Type::ChooseRasterizerKind;
    using Engine::Render::Type::RasterizerKind;
    using Engine::Render::Type::SurfaceMode;

    EXPECT_EQ(ChooseRasterizerKind(false, SurfaceMode::Opaque), RasterizerKind::Solid);
    EXPECT_EQ(ChooseRasterizerKind(false, SurfaceMode::Overlay), RasterizerKind::Solid);
    EXPECT_EQ(ChooseRasterizerKind(false, SurfaceMode::Translucent), RasterizerKind::Solid);
    EXPECT_EQ(ChooseRasterizerKind(false, SurfaceMode::Wireframe), RasterizerKind::Wireframe);
    EXPECT_EQ(ChooseRasterizerKind(false, SurfaceMode::DepthOnly), RasterizerKind::DepthOnly);

    EXPECT_EQ(ChooseRasterizerKind(true, SurfaceMode::Opaque), RasterizerKind::BiasSolid);
    EXPECT_EQ(ChooseRasterizerKind(true, SurfaceMode::Overlay), RasterizerKind::BiasSolid);
    EXPECT_EQ(ChooseRasterizerKind(true, SurfaceMode::Translucent), RasterizerKind::BiasSolid);
    EXPECT_EQ(ChooseRasterizerKind(true, SurfaceMode::Wireframe), RasterizerKind::BiasWireframe);
    EXPECT_EQ(ChooseRasterizerKind(true, SurfaceMode::DepthOnly), RasterizerKind::DepthOnly);

    Engine::Render::State::RenderStore store{};
    store.SetGameDepthBiasValues(300, 4.0f);
    EXPECT_EQ(store.GetGameDepthBias(), 300);
    EXPECT_FLOAT_EQ(store.GetGameDepthSlopeBias(), 4.0f);
}


// Q110 game depth pull (temporary): the pull of the vertex shaders as a pure function.
TEST(OverlayProbeTests, ThePullIsBoundedByTheDistanceAndZeroIsTheIdentity)
{
    using Engine::Render::Type::PulledDistance;
    using Engine::Render::Type::PullTowardEye;

    EXPECT_FLOAT_EQ(PulledDistance(10.0f, 0.15f), 0.15f);
    EXPECT_FLOAT_EQ(PulledDistance(1.0f, 5.0f), 0.9f);
    EXPECT_FLOAT_EQ(PulledDistance(10.0f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(PulledDistance(10.0f, -1.0f), 0.0f);
    EXPECT_FLOAT_EQ(PulledDistance(0.0f, 1.0f), 0.0f);

    const std::array<float, 3> point{ 4.0f, 5.0f, 6.0f };
    const std::array<float, 3> eye{ 4.0f, 5.0f, 16.0f };

    EXPECT_EQ(PullTowardEye(point, eye, 0.0f), point);

    const std::array<float, 3> moved{ PullTowardEye(point, eye, 2.0f) };
    EXPECT_FLOAT_EQ(moved[0], 4.0f);
    EXPECT_FLOAT_EQ(moved[1], 5.0f);
    EXPECT_FLOAT_EQ(moved[2], 8.0f);

    // A point next to the camera is stuck to it: it never crosses the eye.
    const std::array<float, 3> stuck{ PullTowardEye({ 4.0f, 5.0f, 15.5f }, eye, 100.0f) };
    EXPECT_FLOAT_EQ(stuck[2], 15.5f + 0.9f * 0.5f);
    EXPECT_LT(stuck[2], eye[2]);

    // At the eye there is no direction, the point stays.
    EXPECT_EQ(PullTowardEye(eye, eye, 1.0f), eye);

    EXPECT_EQ(sizeof(Engine::Render::Type::CameraConstants), 80u);

    Engine::Render::State::RenderStore store{};
    store.SetGamePullValues(0.15f, 0.02f);
    EXPECT_FLOAT_EQ(store.GetGamePullObjects(), 0.15f);
    EXPECT_FLOAT_EQ(store.GetGamePullLines(), 0.02f);
}