#include <gtest/gtest.h>
#include <d3d11_1.h>

import Common.Engine.Type;
import Common.Log.System;
import Common.Log.Type;
import Control.Action.Type;
import Control.Client.Type;
import Services.Layer;
import Engine.Base.Layer;
import Engine.Capture.Layer;
import Engine.Control.Layer;
import Engine.Match.Layer;
import Engine.Render.Layer;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.Type;
import Engine.Render.State;
import Engine.Render.System;
import Engine.Render.Type;
import Bridge.Transport.Layer;
import Bridge.Transport.System;
import Bridge.Transport.Type;
import Engine.Control.Input.State;
import Engine.Control.Input.Hook;
import Engine.Control.Input.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Base.Memory.Hook;
import Engine.Base.Pov.Type;
import Engine.Base.Hook.System;
import Engine.Control.Simulation.State;
import Engine.Control.Simulation.System;
import Tests.Support.Log;
import std;

// The Layers of the engine projects and of Bridge.Transport (M8 C.2, DA0242, DA0243): owners with no callbacks, built over a Services::Layer
// and the Base, and the action source of PlayerActionDetour set by the one that composes them. No MCC in the process of the tests.

extern "C" auto MH_Initialize() -> int;
extern "C" auto MH_Uninitialize() -> int;

namespace
{
    using Common::Log::System::Log;
    using Common::Log::Type::LogLevel;
    using Bridge::Transport::System::BridgeEngine;
    using Engine::Control::Input::Hook::PlayerActionDetour;
    using Engine::Control::Input::State::AgentClientStore;
    using Engine::Control::Input::State::PlayerActionStore;
    using Engine::Control::Input::System::AgentClientService;
    using Engine::Base::Memory::System::AOBService;
    using Engine::Control::Simulation::State::BotStore;
    using Engine::Control::Simulation::System::BotService;
    using Tests::Support::Log::CollectingSink;

    volatile int s_HookSink{ 0 };

    // The four draw methods of a fake context, for the test of the draw hooks: each one counts its calls. Long enough for the trampoline of MinHook.
    volatile std::uint32_t s_FakeDrawCalls{ 0 };

    __declspec(noinline) auto __stdcall FakeDrawIndexed(ID3D11DeviceContext*, UINT indexCount, UINT, INT) -> void
    {
        s_FakeDrawCalls = s_FakeDrawCalls + 1;
        s_HookSink = static_cast<int>(indexCount);
        s_HookSink = s_HookSink + 1;
    }

    __declspec(noinline) auto __stdcall FakeDraw(ID3D11DeviceContext*, UINT vertexCount, UINT) -> void
    {
        s_FakeDrawCalls = s_FakeDrawCalls + 1;
        s_HookSink = static_cast<int>(vertexCount);
        s_HookSink = s_HookSink + 2;
    }

    __declspec(noinline) auto __stdcall FakeDrawIndexedInstanced(ID3D11DeviceContext*, UINT indexCount, UINT, UINT, INT, UINT) -> void
    {
        s_FakeDrawCalls = s_FakeDrawCalls + 1;
        s_HookSink = static_cast<int>(indexCount);
        s_HookSink = s_HookSink + 3;
    }

    __declspec(noinline) auto __stdcall FakeDrawInstanced(ID3D11DeviceContext*, UINT vertexCount, UINT, UINT, UINT) -> void
    {
        s_FakeDrawCalls = s_FakeDrawCalls + 1;
        s_HookSink = static_cast<int>(vertexCount);
        s_HookSink = s_HookSink + 4;
    }

    // A context that is only a vtable.
    struct FakeContext
    {
        void** Vtable{ nullptr };
    };

    // The write methods of the fake context (Map, Unmap, UpdateSubresource and UpdateSubresource1) and the IUnknown ones the hook needs to ask for the
    // second interface: each write method counts its calls.
    volatile std::uint32_t s_FakeWriteCalls{ 0 };

    __declspec(noinline) auto __stdcall FakeQueryInterface(FakeContext* self, const IID&, void** object) -> HRESULT
    {
        *object = self;
        s_HookSink = s_HookSink + 5;
        return S_OK;
    }

    __declspec(noinline) auto __stdcall FakeAddRef(FakeContext*) -> ULONG
    {
        s_HookSink = s_HookSink + 6;
        return 2;
    }

    __declspec(noinline) auto __stdcall FakeRelease(FakeContext*) -> ULONG
    {
        s_HookSink = s_HookSink + 7;
        return 1;
    }

    // The fake context has no device: the hook of the shader creation (IN.1 B) is not installed on it.
    __declspec(noinline) auto __stdcall FakeGetDevice(FakeContext*, ID3D11Device** device) -> void
    {
        *device = nullptr;
    }

    __declspec(noinline) auto __stdcall FakeMap(ID3D11DeviceContext*, ID3D11Resource*, UINT subresource, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE*) -> HRESULT
    {
        s_FakeWriteCalls = s_FakeWriteCalls + 1;
        s_HookSink = static_cast<int>(subresource);
        s_HookSink = s_HookSink + 8;
        return S_OK;
    }

    __declspec(noinline) auto __stdcall FakeUnmap(ID3D11DeviceContext*, ID3D11Resource*, UINT subresource) -> void
    {
        s_FakeWriteCalls = s_FakeWriteCalls + 1;
        s_HookSink = static_cast<int>(subresource);
        s_HookSink = s_HookSink + 9;
    }

    __declspec(noinline) auto __stdcall FakeUpdateSubresource(ID3D11DeviceContext*, ID3D11Resource*, UINT subresource, const D3D11_BOX*, const void*, UINT, UINT) -> void
    {
        s_FakeWriteCalls = s_FakeWriteCalls + 1;
        s_HookSink = static_cast<int>(subresource);
        s_HookSink = s_HookSink + 10;
    }

    __declspec(noinline) auto __stdcall FakeUpdateSubresource1(ID3D11DeviceContext1*, ID3D11Resource*, UINT subresource, const D3D11_BOX*, const void*, UINT, UINT, UINT) -> void
    {
        s_FakeWriteCalls = s_FakeWriteCalls + 1;
        s_HookSink = static_cast<int>(subresource);
        s_HookSink = s_HookSink + 11;
    }

    // Function the test hooks. Long enough for the trampoline of MinHook.
    __declspec(noinline) auto HookTarget(int value) -> int
    {
        s_HookSink = value;
        s_HookSink = s_HookSink + 1;
        s_HookSink = s_HookSink * 2;
        s_HookSink = s_HookSink - 3;
        return value + 1;
    }

    __declspec(noinline) auto HookReplacement(int value) -> int
    {
        return value + 100;
    }

    // Engine behind the port: it answers with idle values and keeps nothing.
    class IdleBridgeEngine : public BridgeEngine
    {
    private:
        using AgentInput = Control::Client::Type::AgentInput;

        using BridgePhase = Contract::Bridge::Type::BridgePhase;
        using BridgeActiveSetup = Bridge::Transport::Type::BridgeActiveSetup;
        using BridgeImitation = Bridge::Transport::Type::BridgeImitation;
        using BridgeSetupInfo = Bridge::Transport::Type::BridgeSetupInfo;
        using BridgeSetupRequest = Bridge::Transport::Type::BridgeSetupRequest;

    public:
        IdleBridgeEngine() = default;
        ~IdleBridgeEngine() override = default;

        auto GetPhase() const -> BridgePhase override { return BridgePhase::Idle; }
        auto GetEngineStarts() const -> std::uint64_t override { return 0; }
        auto GetPausedFrames() const -> std::uint64_t override { return 0; }
        auto GetRequestedTimeScale() const -> float override { return 1.0f; }
        auto SetRequestedTimeScale(float scale) -> void override { static_cast<void>(scale); }
        auto IsPauseRequested() const -> bool override { return false; }
        auto SetPauseRequested(bool value) -> void override { static_cast<void>(value); }
        auto SetEndRoundRequested(bool value) -> void override { static_cast<void>(value); }
        auto RequestSetup(const BridgeSetupRequest& request) -> void override { static_cast<void>(request); }
        auto CancelSetupRequest() -> void override {}
        auto GetSetupResult() const -> BridgeSetupInfo override { return BridgeSetupInfo{}; }
        auto GetActiveSetup() const -> BridgeActiveSetup override { return BridgeActiveSetup{}; }
        auto SetAgentInput(std::size_t playerIndex, std::uint32_t playerHandle, const AgentInput& input, std::uint32_t windowTicks,
            float turnLimit) -> void override
        {
            static_cast<void>(playerIndex);
            static_cast<void>(playerHandle);
            static_cast<void>(input);
            static_cast<void>(windowTicks);
            static_cast<void>(turnLimit);
        }

        auto ClearAgentInput(std::size_t playerIndex) -> void override { static_cast<void>(playerIndex); }
        auto CloseImitationWindow() -> void override {}
        auto GetImitation() const -> BridgeImitation override { return BridgeImitation{}; }
    };
}

TEST(EngineLayerTests, BuildsAndDestroysWithoutTheGame)
{
    Services::Layer service{};
    IdleBridgeEngine engine{};
    {
        Engine::Base::Layer base{ service };
        Engine::Capture::Layer capture{ service, base };
        Engine::Control::Layer control{ service, base };
        Engine::Match::Layer match{ service, base };
        Engine::Render::Layer render{ service, base };
        Bridge::Transport::Layer transport{ service, engine };

        // Nothing is installed or opened by building them: the lifecycle never ran.
        EXPECT_FALSE(base.m_LifecycleStore.IsRunning());
    }
    SUCCEED();
}

TEST(EngineLayerTests, DisableAndRemoveDetourIgnoreANullAddress)
{
    CollectingSink sink{};
    Log log{ sink };

    ASSERT_EQ(MH_Initialize(), 0);

    using TargetFunction = auto(*)(int) -> int;
    volatile TargetFunction target{ &HookTarget };
    TargetFunction original{ nullptr };

    ASSERT_TRUE(Engine::Base::Hook::System::InstallDetour(reinterpret_cast<void*>(&HookTarget), reinterpret_cast<void*>(&HookReplacement),
        reinterpret_cast<void**>(&original), "[Test]", log));
    EXPECT_EQ(target(1), 101);

    // A null address is MH_ALL_HOOKS for MinHook: the hook of the target must stay on.
    Engine::Base::Hook::System::DisableDetour(nullptr);
    Engine::Base::Hook::System::RemoveDetour(nullptr, "[Test]", log);
    EXPECT_EQ(target(1), 101);

    Engine::Base::Hook::System::DisableDetour(reinterpret_cast<void*>(&HookTarget));
    EXPECT_EQ(target(1), 2);

    Engine::Base::Hook::System::RemoveDetour(reinterpret_cast<void*>(&HookTarget), "[Test]", log);
    MH_Uninitialize();
}

TEST(EngineLayerTests, ChudDetourWithoutTheGameInstallsNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };
    Engine::Render::Layer render{ service, base };

    // No haloreach.dll in the process: no pass is found, nothing is hooked and the store says so.
    EXPECT_FALSE(render.m_ChudDetour.Install());
    render.m_ChudDetour.Uninstall();
}

TEST(EngineLayerTests, FirstPersonDetourWithoutTheGameInstallsNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };
    Engine::Render::Layer render{ service, base };

    // No haloreach.dll in the process: no function is found, nothing is hooked and the store says so.
    EXPECT_FALSE(render.m_FirstPersonDetour.Install());
    EXPECT_FALSE(render.m_RenderStore.IsFirstPersonModelHooked());
    EXPECT_FALSE(render.m_RenderStore.IsFirstPersonUnitHooked());
    EXPECT_FALSE(render.m_RenderStore.IsFirstPersonDepthPassHooked());
    EXPECT_FALSE(render.m_RenderStore.IsOpaquePassHooked());
    render.m_FirstPersonDetour.Uninstall();
}

TEST(EngineLayerTests, FirstPersonDecisionsOnlyChangeUserZero)
{
    using Engine::Render::Hook::FirstPersonDetour;

    // The model pass: skipped for user 0 with the flag or with Drive, never for another user.
    EXPECT_FALSE(FirstPersonDetour::IsFirstPersonModelSkipped(0, false, false));
    EXPECT_TRUE(FirstPersonDetour::IsFirstPersonModelSkipped(0, true, false));
    EXPECT_TRUE(FirstPersonDetour::IsFirstPersonModelSkipped(0, false, true));
    EXPECT_TRUE(FirstPersonDetour::IsFirstPersonModelSkipped(0, true, true));
    EXPECT_FALSE(FirstPersonDetour::IsFirstPersonModelSkipped(1, true, true));
    EXPECT_FALSE(FirstPersonDetour::IsFirstPersonModelSkipped(1, false, false));

    // The unit test: false only for user 0 with Drive when the game said true. The flag alone never changes it.
    EXPECT_TRUE(FirstPersonDetour::IsThirdPersonShown(0, true, true));
    EXPECT_FALSE(FirstPersonDetour::IsThirdPersonShown(0, true, false));
    EXPECT_FALSE(FirstPersonDetour::IsThirdPersonShown(0, false, true));
    EXPECT_FALSE(FirstPersonDetour::IsThirdPersonShown(1, true, true));
}

TEST(EngineLayerTests, RenderStoreFirstPersonFlagAndThirdPersonFrame)
{
    Engine::Render::State::RenderStore store{};

    EXPECT_FALSE(store.IsFirstPersonHidden());
    store.SetFirstPersonHidden(true);
    EXPECT_TRUE(store.IsFirstPersonHidden());

    // The third person count of a frame is read after the frame is closed, and starts again.
    EXPECT_FALSE(store.WasThirdPersonLastFrame());
    store.CountThirdPerson();
    EXPECT_FALSE(store.WasThirdPersonLastFrame());
    store.EndFrame();
    EXPECT_TRUE(store.WasThirdPersonLastFrame());
    store.EndFrame();
    EXPECT_FALSE(store.WasThirdPersonLastFrame());

    // The same for the true answers of the first person test for user 0 (VW.6b.1).
    EXPECT_FALSE(store.WasFirstPersonUnitLastFrame());
    EXPECT_EQ(store.GetFirstPersonUnitObjectLastFrame(), 0xFFFFFFFFu);
    store.CountFirstPersonUnit(0x00050007);
    store.CountFirstPersonUnit(0x00050009);
    EXPECT_FALSE(store.WasFirstPersonUnitLastFrame());
    EXPECT_EQ(store.GetFirstPersonUnitObjectLastFrame(), 0xFFFFFFFFu);
    store.EndFrame();
    EXPECT_TRUE(store.WasFirstPersonUnitLastFrame());

    // The object of the frame is the first one the game answered for (VW.9a: the unit of the watched player).
    EXPECT_EQ(store.GetFirstPersonUnitObjectLastFrame(), 0x00050007u);
    store.EndFrame();
    EXPECT_FALSE(store.WasFirstPersonUnitLastFrame());
    EXPECT_EQ(store.GetFirstPersonUnitObjectLastFrame(), 0xFFFFFFFFu);
}

TEST(EngineLayerTests, MaskPlanCreatesReplacesAndReleasesTheTexturesOnlyWhenNeeded)
{
    using Engine::Render::System::RenderService;
    using Engine::Render::Type::MaskPlan;

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 1920;
    desc.Height = 1080;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
    desc.SampleDesc.Count = 1;

    D3D11_TEXTURE2D_DESC other{ desc };
    other.Width = 1280;

    const std::optional<D3D11_TEXTURE2D_DESC> wanted{ desc };
    const std::optional<D3D11_TEXTURE2D_DESC> none{};

    // Not requested: nothing to do, or release what was made.
    EXPECT_EQ(RenderService::PlanMask(false, wanted, false, {}), MaskPlan::Keep);
    EXPECT_EQ(RenderService::PlanMask(false, wanted, true, desc), MaskPlan::Release);

    // Requested but the resource is not known yet.
    EXPECT_EQ(RenderService::PlanMask(true, none, false, {}), MaskPlan::Keep);

    // First creation, a change of size, and nothing when the textures are those of the description.
    EXPECT_EQ(RenderService::PlanMask(true, wanted, false, {}), MaskPlan::Create);
    EXPECT_EQ(RenderService::PlanMask(true, wanted, true, other), MaskPlan::Create);
    EXPECT_EQ(RenderService::PlanMask(true, wanted, true, desc), MaskPlan::Keep);

    D3D11_TEXTURE2D_DESC otherFormat{ desc };
    otherFormat.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    EXPECT_EQ(RenderService::PlanMask(true, std::optional<D3D11_TEXTURE2D_DESC>{ otherFormat }, true, desc), MaskPlan::Create);
}

TEST(EngineLayerTests, ScaleToMaskIsTheIdentityForEqualSizesAndStaysInsideTheMask)
{
    using Engine::Render::System::RenderService;

    EXPECT_EQ(RenderService::ScaleToMask(0, 1920, 1920), 0u);
    EXPECT_EQ(RenderService::ScaleToMask(1234, 1920, 1920), 1234u);
    EXPECT_EQ(RenderService::ScaleToMask(1919, 1920, 1920), 1919u);

    // The mask is half the target: two pixels per texel.
    EXPECT_EQ(RenderService::ScaleToMask(0, 1920, 960), 0u);
    EXPECT_EQ(RenderService::ScaleToMask(1, 1920, 960), 0u);
    EXPECT_EQ(RenderService::ScaleToMask(1919, 1920, 960), 959u);

    // The mask is larger than the target.
    EXPECT_EQ(RenderService::ScaleToMask(10, 100, 200), 20u);
    EXPECT_EQ(RenderService::ScaleToMask(99, 100, 200), 198u);

    // A pixel past the target stays inside the mask, a size of 0 gives 0.
    EXPECT_EQ(RenderService::ScaleToMask(5000, 1920, 960), 959u);
    EXPECT_EQ(RenderService::ScaleToMask(5, 0, 960), 0u);
    EXPECT_EQ(RenderService::ScaleToMask(5, 1920, 0), 0u);
}

TEST(EngineLayerTests, RenderStoreMaskCopyIsTakenOncePerFrameAndPairAndReportedForTheLastFrame)
{
    using Engine::Render::Type::MaskPairKind;

    Engine::Render::State::RenderStore store{};

    EXPECT_FALSE(store.IsFirstPersonMaskRequested());
    store.SetFirstPersonMaskRequested(true);
    EXPECT_TRUE(store.IsFirstPersonMaskRequested());

    // Only the first caller of a frame takes the copy of a pair, and the pairs are independent.
    EXPECT_TRUE(store.TakeMaskCopy(MaskPairKind::DepthB));
    EXPECT_FALSE(store.TakeMaskCopy(MaskPairKind::DepthB));
    EXPECT_TRUE(store.TakeMaskCopy(MaskPairKind::DepthZero));
    EXPECT_FALSE(store.IsMaskCopied(MaskPairKind::DepthB));

    store.MarkMaskCopied(MaskPairKind::DepthZero);
    EXPECT_TRUE(store.IsMaskCopied(MaskPairKind::DepthZero));
    EXPECT_FALSE(store.IsMaskCopied(MaskPairKind::DepthB));
    EXPECT_FALSE(store.WasMaskCopiedLastFrame(MaskPairKind::DepthZero));

    // Closing the frame moves the marks to the last frame and frees the copies for the next one.
    store.EndFrame();
    EXPECT_FALSE(store.IsMaskCopied(MaskPairKind::DepthZero));
    EXPECT_TRUE(store.WasMaskCopiedLastFrame(MaskPairKind::DepthZero));
    EXPECT_FALSE(store.WasMaskCopiedLastFrame(MaskPairKind::DepthB));
    EXPECT_TRUE(store.TakeMaskCopy(MaskPairKind::DepthB));
    EXPECT_TRUE(store.TakeMaskCopy(MaskPairKind::DepthZero));

    // A frame with no copy leaves no mask for the one after.
    store.EndFrame();
    EXPECT_FALSE(store.WasMaskCopiedLastFrame(MaskPairKind::DepthZero));

    // Without a device nothing is ready, and releasing is harmless.
    EXPECT_FALSE(store.AreMaskTexturesReady(MaskPairKind::DepthB));
    EXPECT_FALSE(store.IsMaskAttempted(MaskPairKind::DepthZero));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 64;
    store.NoteMaskDesc(MaskPairKind::DepthZero, desc);
    ASSERT_TRUE(store.GetMaskWantedDesc(MaskPairKind::DepthZero).has_value());
    EXPECT_EQ(store.GetMaskWantedDesc(MaskPairKind::DepthZero)->Width, 64u);
    EXPECT_FALSE(store.GetMaskWantedDesc(MaskPairKind::DepthB).has_value());
    store.SetMaskTextures(MaskPairKind::DepthZero, {}, {}, {}, {}, desc);
    EXPECT_TRUE(store.IsMaskAttempted(MaskPairKind::DepthZero));
    EXPECT_FALSE(store.IsMaskAttempted(MaskPairKind::DepthB));
    EXPECT_FALSE(store.AreMaskTexturesReady(MaskPairKind::DepthZero));
    store.ReleaseMaskTextures();
    EXPECT_FALSE(store.IsMaskAttempted(MaskPairKind::DepthZero));
    EXPECT_FALSE(store.GetMaskWantedDesc(MaskPairKind::DepthZero).has_value());
}

TEST(EngineLayerTests, ZeroPassMaskSourceIsTheBoundDepthThenTheSavedOneThenNone)
{
    using Engine::Render::Type::ChooseZeroMaskSource;
    using Engine::Render::Type::MaskSource;

    EXPECT_EQ(ChooseZeroMaskSource(true, true), MaskSource::Bound);
    EXPECT_EQ(ChooseZeroMaskSource(true, false), MaskSource::Bound);
    EXPECT_EQ(ChooseZeroMaskSource(false, true), MaskSource::Saved);
    EXPECT_EQ(ChooseZeroMaskSource(false, false), MaskSource::None);
}

TEST(EngineLayerTests, MaskConstantsFlagOnlyTheUsablePairsAndTakeTheirSizes)
{
    using Engine::Render::Type::MakeMaskConstants;
    using Engine::Render::Type::MaskContext;
    using Engine::Render::Type::MaskPairKind;
    using Engine::Render::Type::MaskPairView;

    // The views are never dereferenced: any non null pointer will do.
    auto* const view{ reinterpret_cast<ID3D11ShaderResourceView*>(static_cast<std::uintptr_t>(0x10)) };
    const auto pairIndex = [](MaskPairKind kind) { return static_cast<std::size_t>(kind); };

    // Nothing usable: no flags and the size 1 so a division never fails.
    MaskContext none{};
    const auto off{ MakeMaskConstants(none, 1920, 1080) };
    EXPECT_EQ(off.ValidFlags, 0u);
    EXPECT_EQ(off.DepthBWidth, 1u);
    EXPECT_EQ(off.TargetWidth, 1u);

    // Pair 0xB copied, the depth 0 pair not copied this frame.
    MaskContext mask{};
    mask.Pairs[pairIndex(MaskPairKind::DepthB)] = MaskPairView{ true, view, view, 1920, 1080 };
    mask.Pairs[pairIndex(MaskPairKind::DepthZero)] = MaskPairView{ false, view, view, 960, 540 };

    const auto constants{ MakeMaskConstants(mask, 1280, 720) };
    EXPECT_EQ(constants.ValidFlags, 0b01u);
    EXPECT_EQ(constants.DepthBWidth, 1920u);
    EXPECT_EQ(constants.DepthBHeight, 1080u);
    EXPECT_EQ(constants.DepthZeroWidth, 1u);
    EXPECT_EQ(constants.TargetWidth, 1280u);
    EXPECT_EQ(constants.TargetHeight, 720u);

    // A missing view, a size of 0 or a target of 0 leaves the pair out.
    mask.Pairs[pairIndex(MaskPairKind::DepthZero)] = MaskPairView{ true, view, nullptr, 960, 540 };
    EXPECT_EQ(MakeMaskConstants(mask, 1280, 720).ValidFlags, 0b01u);
    mask.Pairs[pairIndex(MaskPairKind::DepthZero)] = MaskPairView{ true, view, view, 960, 540 };
    EXPECT_EQ(MakeMaskConstants(mask, 1280, 720).ValidFlags, 0b11u);
    EXPECT_EQ(MakeMaskConstants(mask, 1280, 720).DepthZeroWidth, 960u);
    mask.Pairs[pairIndex(MaskPairKind::DepthZero)].Width = 0;
    EXPECT_EQ(MakeMaskConstants(mask, 1280, 720).ValidFlags, 0b01u);
    EXPECT_EQ(MakeMaskConstants(mask, 0, 720).ValidFlags, 0u);
}

TEST(EngineLayerTests, SceneColorScaleIsTheSliderAndAnInvalidSliderCountsAsOne)
{
    using Engine::Render::System::RenderService;

    constexpr float k_Infinity{ std::numeric_limits<float>::infinity() };

    EXPECT_FLOAT_EQ(RenderService::ComputeSceneColorScale(0.5f), 0.5f);
    EXPECT_FLOAT_EQ(RenderService::ComputeSceneColorScale(2.0f), 2.0f);
    EXPECT_FLOAT_EQ(RenderService::ComputeSceneColorScale(0.0f), 1.0f);
    EXPECT_FLOAT_EQ(RenderService::ComputeSceneColorScale(-1.0f), 1.0f);
    EXPECT_FLOAT_EQ(RenderService::ComputeSceneColorScale(k_Infinity), 1.0f);
    EXPECT_FLOAT_EQ(RenderService::ComputeSceneColorScale(std::numeric_limits<float>::quiet_NaN()), 1.0f);
}

TEST(EngineLayerTests, SceneColorStoreKeepsTheSliderAndTheScaleAndTheShaderGetsTheScale)
{
    using Engine::Render::State::RenderStore;
    using Engine::Render::Type::MakeMaskConstants;
    using Engine::Render::Type::MaskContext;

    RenderStore store{};

    // Before anything is set: the slider and the scale at 1.
    EXPECT_FLOAT_EQ(store.GetSceneColorSlider(), 1.0f);
    EXPECT_FLOAT_EQ(store.GetSceneColorScale(), 1.0f);

    store.SetSceneColorSlider(0.125f);
    EXPECT_FLOAT_EQ(store.GetSceneColorSlider(), 0.125f);

    store.SetSceneColorScale(0.5f);
    EXPECT_FLOAT_EQ(store.GetSceneColorScale(), 0.5f);

    // The shader constants carry the scale, with or without a mask, and 1 by default.
    EXPECT_FLOAT_EQ(MakeMaskConstants(MaskContext{}, 1920, 1080).ColorScale, 1.0f);
    EXPECT_FLOAT_EQ(MakeMaskConstants(MaskContext{}, 1920, 1080, 0.25f).ColorScale, 0.25f);
}

TEST(EngineLayerTests, PlayerSpawnDetourWithoutTheGameInstallsNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    // No haloreach.dll in the process: the function is not found and nothing is hooked, so the local player would spawn as in the game.
    EXPECT_FALSE(base.m_PlayerSpawnDetour.Install());
    base.m_PlayerSpawnDetour.Uninstall();
}

TEST(EngineLayerTests, LocalSpawnStoreKeepsTheOptionAndTheBenchApartAndCountsOnceAMatch)
{
    Engine::Base::Memory::State::LocalSpawnStore store{};

    EXPECT_FALSE(store.IsKeptOut());

    // The bench key is the one the bench gives back at the end of its match: the option the user set stays as it was.
    store.SetOptionOn(true);
    store.SetBenchOn(true);
    store.SetBenchOn(false);
    EXPECT_TRUE(store.IsKeptOut());
    store.SetOptionOn(false);
    EXPECT_FALSE(store.IsKeptOut());
    store.SetBenchOn(true);
    EXPECT_TRUE(store.IsKeptOut());
    store.SetBenchOn(false);

    // The one of the theater is apart from both, and it ends only its own.
    store.SetTheaterOn(true);
    EXPECT_TRUE(store.IsTheaterOn());
    EXPECT_TRUE(store.IsKeptOut());
    store.SetBenchOn(true);
    store.SetTheaterOn(false);
    EXPECT_TRUE(store.IsKeptOut());

    // Only the first refusal of a match asks for the log, and the cleanup of a match keeps the requests.
    EXPECT_TRUE(store.CountUnresolved());
    EXPECT_FALSE(store.CountUnresolved());
    EXPECT_EQ(store.GetUnresolvedCount(), 2u);
    EXPECT_TRUE(store.CountBlocked());
    EXPECT_FALSE(store.CountBlocked());
    EXPECT_EQ(store.GetBlockedCount(), 2u);
    store.Cleanup();
    EXPECT_EQ(store.GetBlockedCount(), 0u);
    EXPECT_EQ(store.GetUnresolvedCount(), 0u);
    EXPECT_TRUE(store.IsKeptOut());
    EXPECT_TRUE(store.CountBlocked());
}

TEST(EngineLayerTests, LocalSpawnIsRefusedOnlyForTheLocalPlayerWhenAsked)
{
    using Engine::Base::Memory::Hook::PlayerSpawnDetour;

    constexpr std::uint32_t k_NoHandle{ 0xFFFFFFFF };
    constexpr std::uint32_t k_Local{ 0x1234'0002 };

    EXPECT_TRUE(PlayerSpawnDetour::IsLocalSpawnRefused(true, true, k_Local, k_Local));

    // The caller can pass only the table index or the handle with another salt: the index decides.
    EXPECT_TRUE(PlayerSpawnDetour::IsLocalSpawnRefused(true, true, 0x0002, k_Local));
    EXPECT_TRUE(PlayerSpawnDetour::IsLocalSpawnRefused(true, true, 0x9999'0002, k_Local));

    // A bot, the option off, and a mapping or a caller without a player all go to the game.
    EXPECT_FALSE(PlayerSpawnDetour::IsLocalSpawnRefused(true, true, 0x1234'0003, k_Local));
    EXPECT_FALSE(PlayerSpawnDetour::IsLocalSpawnRefused(false, true, k_Local, k_Local));
    EXPECT_FALSE(PlayerSpawnDetour::IsLocalSpawnRefused(true, true, k_Local, k_NoHandle));
    EXPECT_FALSE(PlayerSpawnDetour::IsLocalSpawnRefused(true, true, k_NoHandle, k_NoHandle));

    // Campaign and firefight: the mode is not multiplayer, so the local player goes to the game.
    EXPECT_FALSE(PlayerSpawnDetour::IsLocalSpawnRefused(true, false, k_Local, k_Local));
}

TEST(EngineLayerTests, ObserverCameraDetourWithoutTheGameInstallsNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    // No haloreach.dll in the process: the function is not found and nothing is hooked. Uninstall of a hook that was never installed is a no-op.
    EXPECT_FALSE(base.m_ObserverCameraDetour.Install());
    base.m_ObserverCameraDetour.Uninstall();

    // The override still works without the hook: the store only carries the pose.
    EXPECT_TRUE(base.m_GameCameraService.SetOverride({ 1.0f, 2.0f, 3.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }));
    EXPECT_TRUE(base.m_CameraOverrideStore.IsActive());
    base.m_GameCameraService.ClearOverride();
    EXPECT_FALSE(base.m_CameraOverrideStore.IsActive());
}

TEST(EngineLayerTests, PovServiceWithoutTheGameInstallsNothingAndDoesNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    // No haloreach.dll in the process: the function is not found, the status says so, and Update and Restore do nothing.
    EXPECT_FALSE(base.m_PovService.Install());
    EXPECT_FALSE(base.m_PovStatusStore.Read().IsInstalled);

    base.m_PovRequestStore.Publish(0x00030001);
    base.m_PovService.Update(0);
    base.m_PovService.Update(1);
    base.m_PovService.Release(std::chrono::milliseconds{ 5 });
    base.m_PovService.Uninstall();

    const Engine::Base::Pov::Type::PovStatus status{ base.m_PovStatusStore.Read() };
    EXPECT_EQ(status.RequestedHandle, 0xFFFFFFFFu);
    EXPECT_EQ(status.Calls, 0u);
    EXPECT_EQ(status.Reasserts, 0u);
    EXPECT_EQ(status.Faults, 0u);
}

TEST(EngineLayerTests, OwnCameraWithoutTheGameInstallsNothingAndDoesNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    // No haloreach.dll in the process, so no function is found, and Update, Release and Uninstall do nothing.
    EXPECT_FALSE(base.m_OwnCameraService.Install());

    base.m_OwnCameraStore.Publish(true, Engine::Base::Memory::Type::OwnCamera::OwnCameraMode::Fly);
    base.m_OwnCameraService.Update(0);
    base.m_OwnCameraService.Release(std::chrono::milliseconds{ 5 });
    base.m_OwnCameraService.Uninstall();

    // Nothing was driven: the status is the one of a store that was never written.
    const Engine::Base::Memory::Type::OwnCamera::OwnCameraStatus status{ base.m_OwnCameraStore.GetStatus() };
    EXPECT_FALSE(status.IsOn);
    EXPECT_EQ(status.Reclaims, 0u);
    EXPECT_EQ(status.Faults, 0u);
}

TEST(EngineLayerTests, OwnCameraRequestCarriesTheModeAndWithdrawsIt)
{
    using Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;

    Engine::Base::Memory::State::PresentBeatStore beats{};
    Engine::Base::Memory::State::OwnCameraStore store{ beats };

    // Nothing was asked yet.
    EXPECT_FALSE(store.Read().has_value());

    store.Publish(true, OwnCameraMode::Fly);
    EXPECT_EQ(store.Read(), std::optional<OwnCameraMode>{ OwnCameraMode::Fly });

    store.Publish(true, OwnCameraMode::Static);
    EXPECT_EQ(store.Read(), std::optional<OwnCameraMode>{ OwnCameraMode::Static });

    // A request that is not active is none, whatever its mode.
    store.Publish(false, OwnCameraMode::Static);
    EXPECT_FALSE(store.Read().has_value());
}

TEST(EngineLayerTests, OwnCameraRequestHoldsWithASlowPresentAndEndsWithASilentViewer)
{
    using Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;

    Engine::Base::Memory::State::PresentBeatStore beats{};
    Engine::Base::Memory::State::OwnCameraStore store{ beats };

    // note: No read before the wait: a gap of more than 50 ms between two reads is a stall of the reader, which does not age the request.
    beats.Beat(1);
    store.Publish(true, OwnCameraMode::Fly);
    std::this_thread::sleep_for(std::chrono::milliseconds{ 120 });

    // The next frame of Present has not finished: the camera stays (DA0379).
    beats.Beat(1);
    EXPECT_TRUE(store.Read().has_value());

    // The frames go on and nobody asks: the own camera turns itself off.
    beats.Beat(1);
    beats.Beat(1);
    EXPECT_FALSE(store.Read().has_value());

    // Asking again brings it back.
    store.Publish(true, OwnCameraMode::Fly);
    EXPECT_TRUE(store.Read().has_value());
}

TEST(EngineLayerTests, SceneBlockerTakesTheHdrTargetOfTheGame)
{
    using Engine::Render::System::RenderService;
    using Engine::Render::Type::SceneStatus;
    using Engine::Render::Type::SceneTargetSample;

    SceneTargetSample sample{};
    sample.IsSameThread = true;
    sample.HasTarget = true;
    sample.IsSameDevice = true;
    sample.HasViewport = true;
    sample.Width = 1920;
    sample.Height = 1080;
    sample.SampleCount = 1;
    sample.ViewportWidth = 1920.0f;
    sample.ViewportHeight = 1080.0f;

    // The valid case: the target of the game is the HDR target, one sample and the size of the back buffer.
    EXPECT_FALSE(RenderService::FindSceneBlocker(sample, true, 1920, 1080).has_value());

    EXPECT_EQ(RenderService::FindSceneBlocker(sample, false, 1920, 1080), SceneStatus::NotReady);
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 1280, 720), SceneStatus::TargetMismatch);
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 0, 0), SceneStatus::TargetMismatch);

    sample.SampleCount = 4;
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 1920, 1080), SceneStatus::Multisampled);
    sample.SampleCount = 1;

    sample.IsSameDevice = false;
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 1920, 1080), SceneStatus::OtherDevice);
    sample.IsSameDevice = true;

    sample.ViewportWidth = 960.0f;
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 1920, 1080), SceneStatus::SplitViewport);
    sample.ViewportWidth = 1920.0f;
    sample.HasViewport = false;
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 1920, 1080), SceneStatus::SplitViewport);
    sample.HasViewport = true;

    sample.HasTarget = false;
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 1920, 1080), SceneStatus::TargetMismatch);
    sample.HasTarget = true;

    sample.IsSameThread = false;
    EXPECT_EQ(RenderService::FindSceneBlocker(sample, true, 1920, 1080), SceneStatus::OtherThread);
}

TEST(EngineLayerTests, SceneDrawPlaceAndStatusAreOfTheLastCompletedFrame)
{
    using Engine::Render::State::RenderStore;
    using Engine::Render::Type::SceneStatus;
    using Engine::Render::Type::DrawPlace;
    using Engine::Render::Type::SceneStage;

    RenderStore store{};

    // Only the first call of the Present frame takes the scene point of a stage.
    EXPECT_TRUE(store.TakeSceneCall(SceneStage::Opaque));
    EXPECT_FALSE(store.TakeSceneCall(SceneStage::Opaque));

    store.SetSceneStatus(SceneStage::Opaque, SceneStatus::Drawn);
    store.SetDrawPlace(DrawPlace::Scene);
    EXPECT_EQ(store.GetDrawPlace(), DrawPlace::None);
    EXPECT_EQ(store.GetSceneStatus(SceneStage::Opaque), SceneStatus::NoSceneCall);

    store.NextPresentFrame();
    EXPECT_EQ(store.GetDrawPlace(), DrawPlace::Scene);
    EXPECT_EQ(store.GetSceneStatus(SceneStage::Opaque), SceneStatus::Drawn);
    EXPECT_TRUE(store.TakeSceneCall(SceneStage::Opaque));

    // The next frame starts with no scene call and no place, and a blocked frame keeps its reason.
    store.SetSceneStatus(SceneStage::Opaque, SceneStatus::SplitViewport);
    store.NextPresentFrame();
    EXPECT_EQ(store.GetDrawPlace(), DrawPlace::None);
    EXPECT_EQ(store.GetSceneStatus(SceneStage::Opaque), SceneStatus::SplitViewport);
    store.NextPresentFrame();
    EXPECT_EQ(store.GetDrawPlace(), DrawPlace::None);
    EXPECT_EQ(store.GetSceneStatus(SceneStage::Opaque), SceneStatus::NoSceneCall);

    EXPECT_EQ(store.GetSceneFailures(), 0u);
    store.CountSceneFailure();
    EXPECT_EQ(store.GetSceneFailures(), 1u);
}

TEST(EngineLayerTests, SceneDrawRequestIsOffByDefaultAndFollowsTheViewer)
{
    using Engine::Render::State::RenderStore;

    RenderStore store{};
    EXPECT_FALSE(store.IsSceneDrawRequested());
    store.SetSceneDrawRequested(true);
    EXPECT_TRUE(store.IsSceneDrawRequested());
    store.SetSceneDrawRequested(false);
    EXPECT_FALSE(store.IsSceneDrawRequested());
}

TEST(EngineLayerTests, RenderStoreHudFlag)
{
    Engine::Render::State::RenderStore store{};

    EXPECT_FALSE(store.IsGameHudHidden());
    store.SetGameHudHidden(true);
    EXPECT_TRUE(store.IsGameHudHidden());
}

TEST(EngineLayerTests, PlayerActionWithoutSourceDoesNotInstall)
{
    CollectingSink sink{};
    Log log{ sink };
    AOBService aobService{ log };
    PlayerActionStore playerActionStore{};
    Services::Layer service{};
    Engine::Base::Layer base{ service };
    BotStore botStore{};
    BotService botService{ log, aobService, botStore, playerActionStore };
    AgentClientStore agentClientStore{};
    AgentClientService agentClientService{ log, botService, agentClientStore, playerActionStore };
    PlayerActionDetour detour{ log, aobService, base.m_MatchSetupService, playerActionStore, botService, agentClientService };

    EXPECT_FALSE(detour.Install());

    ASSERT_EQ(sink.CountOf(LogLevel::Error), 1u);
    const auto error{ std::ranges::find(sink.m_Messages, LogLevel::Error, &Common::Log::Type::LogMessage::Level) };
    ASSERT_NE(error, sink.m_Messages.end());
    EXPECT_EQ(error->Tag, "[PlayerActionDetour]");
    EXPECT_EQ(error->Message, "no action source, hook not installed.");
}


TEST(EngineLayerTests, ALineWidthScalesWithTheHeightOfTheTargetAndNeverGoesUnderOnePixel)
{
    using Engine::Render::Type::ScaledLineWidth;

    // The width is chosen at 1080 of height: the same at that height, double at 2160, half at 540.
    EXPECT_FLOAT_EQ(ScaledLineWidth(3.0f, 1080), 3.0f);
    EXPECT_FLOAT_EQ(ScaledLineWidth(3.0f, 2160), 6.0f);
    EXPECT_FLOAT_EQ(ScaledLineWidth(6.0f, 540), 3.0f);

    // A line is never thinner than one pixel, and a target without height gives one pixel.
    EXPECT_FLOAT_EQ(ScaledLineWidth(1.0f, 360), 1.0f);
    EXPECT_FLOAT_EQ(ScaledLineWidth(3.0f, 0), 1.0f);
}

TEST(EngineLayerTests, EachSceneStageTakesItsOwnPointOncePerFrameAndTheTranslucentOneNeedsTheOpaqueDraw)
{
    using Engine::Render::State::RenderStore;
    using Engine::Render::Type::SceneStage;
    using Engine::Render::Type::SceneStatus;

    RenderStore store{};

    EXPECT_TRUE(store.TakeSceneCall(SceneStage::Opaque));
    EXPECT_TRUE(store.TakeSceneCall(SceneStage::Translucent));
    EXPECT_FALSE(store.TakeSceneCall(SceneStage::Opaque));
    EXPECT_FALSE(store.TakeSceneCall(SceneStage::Translucent));

    store.SetSceneStatus(SceneStage::Translucent, SceneStatus::OpaqueNotDrawn);
    EXPECT_FALSE(store.IsOpaqueStageDrawn());
    store.SetOpaqueStageDrawn(true);
    EXPECT_TRUE(store.IsOpaqueStageDrawn());

    // The next frame has both points again, a status of its own per stage, and no Opaque draw yet.
    store.NextPresentFrame();
    EXPECT_EQ(store.GetSceneStatus(SceneStage::Translucent), SceneStatus::OpaqueNotDrawn);
    EXPECT_EQ(store.GetSceneStatus(SceneStage::Opaque), SceneStatus::NoSceneCall);
    EXPECT_FALSE(store.IsOpaqueStageDrawn());
    EXPECT_TRUE(store.TakeSceneCall(SceneStage::Opaque));
    EXPECT_TRUE(store.TakeSceneCall(SceneStage::Translucent));

    EXPECT_FALSE(store.IsTransparentPassHooked());
    store.SetTransparentPassHooked(true);
    EXPECT_TRUE(store.IsTransparentPassHooked());
}

TEST(EngineLayerTests, ABindOutsideTheStageOrWithoutAReadyPipelineBindsNothing)
{
    using Engine::Render::System::GpuPipeline;
    using Engine::Render::Type::SceneStage;
    using Engine::Render::Type::SurfaceMode;
    using Engine::Render::Type::VertexLayout;

    CollectingSink sink{};
    Log log{ sink };
    GpuPipeline pipeline{ log };

    pipeline.SetStage(SceneStage::Translucent, true);
    EXPECT_FALSE(pipeline.Bind(nullptr, VertexLayout::Colored, SurfaceMode::Opaque));
    EXPECT_FALSE(pipeline.Bind(nullptr, VertexLayout::Colored, SurfaceMode::Translucent));
    EXPECT_FALSE(pipeline.BindLines(nullptr, VertexLayout::Colored, SurfaceMode::Overlay));
}

TEST(EngineLayerTests, AStoppedDrawCaptureAsksForNoHideAndTurnsNoModeOnUntilItIsResumed)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };
    Engine::Render::Layer render{ service, base };

    base.m_PuppetRequestStore.SetHideAvailable(true);
    render.m_DrawCaptureService.Stop();
    render.m_DrawCaptureStore.Request(0x10005);
    render.m_DrawCaptureService.OnPresent();
    render.m_DrawCaptureService.OnPresent();
    EXPECT_EQ(render.m_DrawCaptureStore.GetMode(), Engine::Render::DrawCapture::Type::DrawCaptureMode::None);
    EXPECT_EQ(base.m_PuppetRequestStore.GetHideRequest().Handle, Common::Engine::Type::k_NoHandle);

    // Resumed, the capture that was in progress is gone and the request that was waiting starts one: frame A signs draws.
    render.m_DrawCaptureService.Resume();
    render.m_DrawCaptureStore.Request(0x10005);
    render.m_DrawCaptureService.OnPresent();
    EXPECT_EQ(render.m_DrawCaptureStore.GetMode(), Engine::Render::DrawCapture::Type::DrawCaptureMode::Signatures);
}

TEST(EngineLayerTests, TheDrawHooksReachTheOriginalOutsideAndInsideACaptureFrameAndCostLittleOutside)
{
    using Engine::Render::DrawCapture::State::DrawCaptureStore;
    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawFunction;
    using Engine::Render::DrawCapture::Type::DrawIndexedFunction;
    using Engine::Render::DrawCapture::Type::DrawIndexedInstancedFunction;
    using Engine::Render::DrawCapture::Type::DrawInstancedFunction;

    Services::Layer service{};
    Engine::Base::Layer base{ service };
    Engine::Render::Layer render{ service, base };

    ASSERT_EQ(MH_Initialize(), 0);

    std::array<void*, 117> vtable{};
    vtable[0] = reinterpret_cast<void*>(&FakeQueryInterface);
    vtable[1] = reinterpret_cast<void*>(&FakeAddRef);
    vtable[2] = reinterpret_cast<void*>(&FakeRelease);
    vtable[3] = reinterpret_cast<void*>(&FakeGetDevice);
    vtable[14] = reinterpret_cast<void*>(&FakeMap);
    vtable[15] = reinterpret_cast<void*>(&FakeUnmap);
    vtable[48] = reinterpret_cast<void*>(&FakeUpdateSubresource);
    vtable[116] = reinterpret_cast<void*>(&FakeUpdateSubresource1);
    vtable[12] = reinterpret_cast<void*>(&FakeDrawIndexed);
    vtable[13] = reinterpret_cast<void*>(&FakeDraw);
    vtable[20] = reinterpret_cast<void*>(&FakeDrawIndexedInstanced);
    vtable[21] = reinterpret_cast<void*>(&FakeDrawInstanced);
    FakeContext fake{ vtable.data() };
    ID3D11DeviceContext* context{ reinterpret_cast<ID3D11DeviceContext*>(&fake) };

    volatile DrawIndexedFunction drawIndexed{ reinterpret_cast<DrawIndexedFunction>(vtable[12]) };
    volatile DrawFunction draw{ reinterpret_cast<DrawFunction>(vtable[13]) };
    volatile DrawIndexedInstancedFunction drawIndexedInstanced{ reinterpret_cast<DrawIndexedInstancedFunction>(vtable[20]) };
    volatile DrawInstancedFunction drawInstanced{ reinterpret_cast<DrawInstancedFunction>(vtable[21]) };

    volatile auto map{ reinterpret_cast<Engine::Render::DrawCapture::Type::MapFunction>(vtable[14]) };
    volatile auto unmap{ reinterpret_cast<Engine::Render::DrawCapture::Type::UnmapFunction>(vtable[15]) };
    volatile auto update{ reinterpret_cast<Engine::Render::DrawCapture::Type::UpdateSubresourceFunction>(vtable[48]) };
    volatile auto update1{ reinterpret_cast<Engine::Render::DrawCapture::Type::UpdateSubresource1Function>(vtable[116]) };
    auto* context1{ reinterpret_cast<ID3D11DeviceContext1*>(&fake) };

    constexpr std::uint32_t k_Calls{ 5'000'000 };
    const auto measure = [&]
    {
        const auto start{ std::chrono::steady_clock::now() };
        for (std::uint32_t i{ 0 }; i < k_Calls; ++i) drawIndexed(context, 6, 0, 0);
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / k_Calls;
    };
    const auto measureMap = [&]
    {
        const auto start{ std::chrono::steady_clock::now() };
        for (std::uint32_t i{ 0 }; i < k_Calls; ++i) (void)map(context, nullptr, 0, D3D11_MAP_WRITE_DISCARD, 0, nullptr);
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / k_Calls;
    };
    const auto measureUnmap = [&]
    {
        const auto start{ std::chrono::steady_clock::now() };
        for (std::uint32_t i{ 0 }; i < k_Calls; ++i) unmap(context, nullptr, 0);
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / k_Calls;
    };
    const auto measureUpdate = [&]
    {
        const auto start{ std::chrono::steady_clock::now() };
        for (std::uint32_t i{ 0 }; i < k_Calls; ++i) update(context, nullptr, 0, nullptr, nullptr, 0, 0);
        return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / k_Calls;
    };

    const double unhookedNanoseconds{ measure() };
    const double unhookedMapNanoseconds{ measureMap() };
    const double unhookedUnmapNanoseconds{ measureUnmap() };
    const double unhookedUpdateNanoseconds{ measureUpdate() };

    ASSERT_TRUE(render.m_DrawContextDetour.Install(context));
    s_FakeDrawCalls = 0;

    // Outside a capture frame (mode None) and inside one (the fake context is not the one of the render store, so the capture takes nothing): every
    // call still reaches the original.
    for (const DrawCaptureMode mode : { DrawCaptureMode::None, DrawCaptureMode::Signatures, DrawCaptureMode::Full })
    {
        render.m_DrawCaptureStore.SetMode(mode);
        drawIndexed(context, 6, 0, 0);
        draw(context, 3, 0);
        drawIndexedInstanced(context, 6, 2, 0, 0, 0);
        drawInstanced(context, 3, 2, 0, 0);
    }
    EXPECT_EQ(s_FakeDrawCalls, 12u);

    // The write methods too (the capture hooks them): every call reaches the original and Map keeps its result.
    s_FakeWriteCalls = 0;
    for (int pass{ 0 }; pass < 3; ++pass)
    {
        EXPECT_EQ(map(context, nullptr, 0, D3D11_MAP_WRITE_DISCARD, 0, nullptr), S_OK);
        unmap(context, nullptr, 0);
        update(context, nullptr, 0, nullptr, nullptr, 0, 0);
        update1(context1, nullptr, 0, nullptr, nullptr, 0, 0, 0);
        drawIndexed(context, 6, 0, 0);
    }
    EXPECT_EQ(s_FakeWriteCalls, 12u);
    s_FakeDrawCalls = 0;

    render.m_DrawCaptureStore.SetMode(DrawCaptureMode::None);
    const double hookedNanoseconds{ measure() };
    const double hookedMapNanoseconds{ measureMap() };
    const double hookedUnmapNanoseconds{ measureUnmap() };
    const double hookedUpdateNanoseconds{ measureUpdate() };
    std::cout << "[ cost     ] draw call outside a capture: " << unhookedNanoseconds << " ns without the hook, " << hookedNanoseconds << " ns with it ("
              << (hookedNanoseconds - unhookedNanoseconds) << " ns more)\n";
    EXPECT_LT(hookedNanoseconds - unhookedNanoseconds, 200.0);
    std::cout << "[ cost     ] Map " << unhookedMapNanoseconds << " -> " << hookedMapNanoseconds << " ns, Unmap " << unhookedUnmapNanoseconds << " -> " << hookedUnmapNanoseconds
              << " ns, UpdateSubresource " << unhookedUpdateNanoseconds << " -> " << hookedUpdateNanoseconds << " ns, clone off\n";
    EXPECT_LT(hookedMapNanoseconds - unhookedMapNanoseconds, 200.0);
    EXPECT_LT(hookedUnmapNanoseconds - unhookedUnmapNanoseconds, 200.0);
    EXPECT_LT(hookedUpdateNanoseconds - unhookedUpdateNanoseconds, 200.0);

    render.m_DrawContextDetour.Uninstall();
    s_FakeDrawCalls = 0;
    drawIndexed(context, 6, 0, 0);
    EXPECT_EQ(s_FakeDrawCalls, 1u);
    s_FakeWriteCalls = 0;
    (void)map(context, nullptr, 0, D3D11_MAP_WRITE_DISCARD, 0, nullptr);
    EXPECT_EQ(s_FakeWriteCalls, 1u);

    MH_Uninitialize();
}