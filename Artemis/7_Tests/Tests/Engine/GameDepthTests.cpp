#include <gtest/gtest.h>
#include <d3d11.h>

import Engine.Render.State;
import Engine.Render.Type;
import std;

// The overlay draws in the depth of the game (DA0414): the choice of the depth stencil and the pull of the vertex shaders as pure functions.

TEST(GameDepthTests, SceneDepthModeIsTheBoundViewWhenWritableANewViewWhenReadOnlyAndOwnWithoutDepthStencil)
{
    using Engine::Render::Type::ChooseSceneDepthMode;
    using Engine::Render::Type::IsReadOnlyDepth;
    using Engine::Render::Type::SceneDepthMode;

    using Engine::Render::Type::SceneStage;

    EXPECT_EQ(ChooseSceneDepthMode(true, false, SceneStage::Opaque), SceneDepthMode::GameBound);
    EXPECT_EQ(ChooseSceneDepthMode(true, true, SceneStage::Opaque), SceneDepthMode::GameWritableView);
    EXPECT_EQ(ChooseSceneDepthMode(false, false, SceneStage::Opaque), SceneDepthMode::Own);
    EXPECT_EQ(ChooseSceneDepthMode(false, true, SceneStage::Opaque), SceneDepthMode::Own);

    // The Translucent stage writes no depth: a read only depth stencil is used as it is, never a writable view.
    EXPECT_EQ(ChooseSceneDepthMode(true, false, SceneStage::Translucent), SceneDepthMode::GameBound);
    EXPECT_EQ(ChooseSceneDepthMode(true, true, SceneStage::Translucent), SceneDepthMode::GameReadOnly);
    EXPECT_EQ(ChooseSceneDepthMode(false, true, SceneStage::Translucent), SceneDepthMode::Own);
    EXPECT_STREQ(Engine::Render::Type::SceneDepthModeName(SceneDepthMode::GameReadOnly), "game, read only view");

    EXPECT_TRUE(IsReadOnlyDepth(D3D11_DSV_READ_ONLY_DEPTH));
    EXPECT_TRUE(IsReadOnlyDepth(D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL));
    EXPECT_FALSE(IsReadOnlyDepth(D3D11_DSV_READ_ONLY_STENCIL));
    EXPECT_FALSE(IsReadOnlyDepth(0));

    EXPECT_STREQ(Engine::Render::Type::SceneDepthModeName(SceneDepthMode::GameWritableView), "game, writable view");
}

TEST(GameDepthTests, RenderStoreKeepsTheModeOfTheLastFrameAndNoViewForAnyResource)
{
    Engine::Render::State::RenderStore store{};
    using Engine::Render::Type::SceneDepthMode;

    EXPECT_EQ(store.GetSceneDepthMode(), SceneDepthMode::Own);

    store.SetSceneDepthMode(SceneDepthMode::Failed, -5);
    EXPECT_EQ(store.GetSceneDepthMode(), SceneDepthMode::Failed);
    EXPECT_EQ(store.GetSceneDepthResult(), -5);

    // No view was made for any resource.
    EXPECT_EQ(store.GetGameDepthView(nullptr), nullptr);
}

TEST(GameDepthTests, ThePullIsBoundedByTheDistanceAndZeroIsTheIdentity)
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

    EXPECT_FLOAT_EQ(Engine::Render::Type::k_DepthPullObjects, 0.15f);
    EXPECT_FLOAT_EQ(Engine::Render::Type::k_DepthPullLines, 0.02f);
    EXPECT_LT(Engine::Render::Type::k_DepthPullLines, Engine::Render::Type::k_DepthPullObjects);
}

// The one rule that shares the surfaces between the two points of the frame (DA0414).
TEST(GameDepthTests, ASurfaceThatWritesDepthDrawsInTheOpaqueStageAndTheOthersInTheTranslucentOne)
{
    using Engine::Render::Type::DrawsInStage;
    using Engine::Render::Type::SceneStage;
    using Engine::Render::Type::SurfaceMode;

    for (const SurfaceMode surface : { SurfaceMode::Opaque, SurfaceMode::DepthOnly })
    {
        EXPECT_TRUE(DrawsInStage(SceneStage::Opaque, surface, true));
        EXPECT_FALSE(DrawsInStage(SceneStage::Translucent, surface, true));
    }

    for (const SurfaceMode surface : { SurfaceMode::Translucent, SurfaceMode::Overlay, SurfaceMode::Wireframe })
    {
        EXPECT_FALSE(DrawsInStage(SceneStage::Opaque, surface, true));
        EXPECT_TRUE(DrawsInStage(SceneStage::Translucent, surface, true));
    }
}

TEST(GameDepthTests, WithoutTheTranslucentStageTheOpaqueOneDrawsEverySurface)
{
    using Engine::Render::Type::DrawsInStage;
    using Engine::Render::Type::SceneStage;
    using Engine::Render::Type::SurfaceMode;

    for (const SurfaceMode surface : { SurfaceMode::Opaque, SurfaceMode::DepthOnly, SurfaceMode::Translucent, SurfaceMode::Overlay, SurfaceMode::Wireframe })
    {
        EXPECT_TRUE(DrawsInStage(SceneStage::Opaque, surface, false));
        EXPECT_FALSE(DrawsInStage(SceneStage::Translucent, surface, false));
    }
}