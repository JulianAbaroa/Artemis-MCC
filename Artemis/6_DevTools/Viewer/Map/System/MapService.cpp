module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :MapService;

import Common.Engine.Type;
import Common.Semantic.Type;
import Common.Math.Type;
import Common.State.Type;
import Engine.Base.Memory.Type;
import Engine.Render.Type;
import Engine.Render.DrawCapture.Type;
import Perception.Players.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Collidable.Type;
import DevTools.Viewer.Interpolation.System;
import DevTools.Viewer.Latency.Type;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Profiler.Type;
import DevTools.Viewer.Roster.System;
import DevTools.Viewer.Profiler.System;
import DevTools.Viewer.Map.Type;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Common::Math::Type::PoseSource;
    using Common::State::Type::PickKind;
    using Engine::Base::Memory::Type::FrameClock::ClockSource;
    using Engine::Base::Memory::Type::FrameClock::FrameClock;
    using Engine::Base::Memory::Type::FrameClock::InterpolationState;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;

    using Engine::Render::Type::SceneStage;

    using Engine::Render::Type::k_DepthPullLines;
    using Engine::Render::Type::k_DepthPullObjects;

    using DevTools::Viewer::Camera::Type::Viewport;
    using DevTools::Viewer::Collidable::Type::SceneTickOf;
    using DevTools::Viewer::Collidable::Type::ShareObjects;
    using DevTools::Viewer::Interpolation::System::InterpolationService;
    using DevTools::Viewer::Latency::Type::LatencyInput;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::IsAnyLineLayerOn;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::ScenePasses;
    using DevTools::Viewer::Options::Type::Level;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Profiler::Type::Cpu;
    using DevTools::Viewer::Profiler::Type::Gpu;
    using DevTools::Viewer::Profiler::Type::Counter;
    using DevTools::Viewer::Profiler::System::CpuTimer;
    using DevTools::Viewer::Profiler::System::FrameProfiler;
    using DevTools::Viewer::Map::Type::FixturePassOptions;
    using Engine::Render::DrawCapture::Type::GhostBoxDrawn;
    using DevTools::Viewer::Map::Type::FrameScenePick;
    using DevTools::Viewer::Map::Type::LimitsPassOptions;
    using DevTools::Viewer::Map::Type::ViewBlocks;
    using DevTools::Viewer::Map::Type::ViewDim;
    using DevTools::Viewer::Map::Type::AgentIconOptions;
    using DevTools::Viewer::Map::Type::AgentMarkOptions;
    using DevTools::Viewer::Options::Type::ViewBlockFactorOf;
    using DevTools::Viewer::Options::Type::ViewFocus;
    using DevTools::Viewer::Style::Type::k_ViewDimFactor;
    using Common::Semantic::Type::Function;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Viewer::Map::Type::k_FrameSceneWaitLimit;

    // Ends the GPU timing of the frame when it goes out of scope.
    class GpuTimingScope
    {
    public:
        GpuTimingScope(FrameProfiler& profiler, ID3D11DeviceContext* context) : m_Profiler(profiler), m_Context(context) {}
        ~GpuTimingScope() { m_Profiler.EndGpu(m_Context); }

        GpuTimingScope(const GpuTimingScope&) = delete;
        auto operator=(const GpuTimingScope&) -> GpuTimingScope& = delete;

    private:
        FrameProfiler& m_Profiler;
        ID3D11DeviceContext* m_Context{ nullptr };
    };
}

namespace DevTools::Viewer::Map::System
{
    auto MapService::RenderScene(const FrameContext& frame) -> bool
    {
        std::lock_guard<std::mutex> lock(m_Mutex);

        // note: The Translucent stage only draws what the Opaque stage of the frame prepared, with the same camera and uploads (D414).
        if (frame.Stage == SceneStage::Translucent) return this->DrawTranslucentStage(frame);

        m_IsOpaqueStageDrawn = false;

        if (m_IsSuspended) return false;

        if (!frame.Device || !frame.Context ||
            !frame.RenderTarget || !frame.DepthStencil) return false;

        if (frame.Device != m_Device)
        {
            this->ReleaseAll();
            m_Device = frame.Device;
        }

        if (m_IsMapResetPending)
        {
            this->ReleaseMap();
            m_IsMapResetPending = false;
        }

        if (!m_SceneService.IsActive())
        {
            m_SceneService.Deactivate();
            return false;
        }

        // The camera takes the depth row of the game when the overlay draws in the depth of the game.
        m_SceneService.SetGameDepth(frame.IsGameDepth);

        // note: One choice for the whole frame. The camera, the passes, the labels, the selection and the meshes all come from the same scene (D294).
        // The clock is read before it, so the scene is chosen for the very tick that is measured.
        const FrameClock clock{ m_LatencyService.ReadClock() };
        const FrameScenePick pick{ this->AcquireFrameScene(clock) };
        const auto& scene = pick.Scene;

        Viewport viewport{};
        viewport.Size.X = static_cast<float>(frame.Width);
        viewport.Size.Y = static_cast<float>(frame.Height);

        // note: The director may already play with no Tick (a match that just loaded): it takes the camera before the game shows the local player.
        if (!scene || !scene->Tick)
        {
            m_SceneService.PreRoll(viewport);
            return false;
        }

        const auto& tick = scene->Tick;

        if (!m_GpuPipeline.Initialize(frame.Device)) return false;

        if (tick->Map && !m_MapPass.IsUploaded())
        {
            m_MapPass.Upload(frame.Device, *tick->Map);
        }

        if (!m_MapPass.HasBuffer()) return false;

        m_Profiler.BeginFrame(frame.Device, frame.Context);

        {
            CpuTimer frameTimer{ m_Profiler, Cpu::Frame };

            // note: The render poses go first: the director of the scene follows the body as it is drawn in this frame (VW.14c).
            this->UpdateFramePoses(*scene, clock, pick);

            {
                CpuTimer timer{ m_Profiler, Cpu::Scene };
                m_SceneService.Update(scene, viewport);
            }

            this->RecordLatency(*scene, clock, pick);

            // note: Without a pose to draw (Game mode with no valid camera of the game) nothing is drawn, and the labels of the frame are not drawn either.
            if (!m_SceneService.HasFrameUpdate()) return false;

            // note: The master switch (VW.14f, D387) skips every upload and the draw, the observation layer included. With it off nothing is drawn and the GPU
            // state is not touched at all: no depth clear, no mask update. The scene update above ran, so the camera, the director, the override and the selection go on.
            // With it on every pass runs by the level of its layer, and the depth of the map is always drawn (it hides the arrows behind walls).
            const ScenePasses passes{ m_SceneService.GetScenePasses() };
            if (!passes.DrawScene) return false;

            {
                const auto& palette = m_SceneService.GetPalette();
                const std::uint32_t selected = m_SceneService.GetSelected();
                const auto& hidden = m_SceneService.GetHiddenHandles();

                {
                    CpuTimer timer{ m_Profiler, Cpu::Dynamic };
                    std::unordered_set<std::uint32_t> translucentHandles{};

                    // note: Every Barrier entity, drop shield bubbles and portable shields included (D91).
                    if (tick->Entities && m_OptionsStore.IsEnabled(Flag::FixtureShieldTranslucent))
                    {
                        for (const auto& entity : tick->Entities->Rows)
                        {
                            if (entity.Function == Function::Barrier) translucentHandles.insert(entity.Handle);
                        }
                    }

                    // note: The debug collidables are not part of the Tick. They come with it in the scene.
                    // note: The bodies of the players are the layer Players, every other object the layer Objects (D387). The shields are Fixtures.
                    std::unordered_set<std::uint32_t> bodyHandles{};
                    if (tick->Players)
                    {
                        for (const auto& player : tick->Players->Rows)
                        {
                            if (player.BipedHandle != k_NoHandle) bodyHandles.insert(player.BipedHandle);
                        }
                    }

                    m_DynamicPass.Upload(frame.Device, frame.Context, ShareObjects(scene),
                        palette, selected, translucentHandles, hidden, m_FramePoses,
                        bodyHandles, m_OptionsStore.IsEnabled(Flag::ObjectModels), m_OptionsStore.IsEnabled(Flag::PlayerBodies),
                        IsAnyLineLayerOn(m_OptionsStore.GetLevel(Layer::Perception), m_OptionsStore.GetLevel(Layer::EngineInteraction), m_OptionsStore.GetLevel(Layer::Fixtures),
                            m_OptionsStore.GetLevel(Layer::World), m_OptionsStore.GetLevel(Layer::Players)));
                }

                {
                    CpuTimer timer{ m_Profiler, Cpu::Zone };
                    m_ZonePass.Upload(frame.Device, frame.Context, m_OptionsStore.IsEnabled(Flag::FixtureZones) ? tick : nullptr, palette);
                }

                {
                    CpuTimer timer{ m_Profiler, Cpu::Raycast };

                    // note: Every shown View is drawn (VW.17a, D385): the player in focus, else every agent. The eye of each one moves with its biped, so its
                    // View and its rays start from where the overlay draws that biped (the poses of the frame).
                    const auto& shownRows{ m_SceneService.GetShownRows() };
                    // note: One checkbox per block of the View layer (D402): the passes draw only the blocks that are on, and their gate includes them.
                    ViewBlocks blocks{};
                    blocks.Navigation = m_OptionsStore.IsEnabled(Flag::ViewNavigation);
                    blocks.Probes = m_OptionsStore.IsEnabled(Flag::ViewProbes);
                    blocks.Sight = m_OptionsStore.IsEnabled(Flag::ViewSight);
                    blocks.AimHit = m_OptionsStore.IsEnabled(Flag::ViewAimHit);
                    blocks.Seen = m_OptionsStore.IsEnabled(Flag::ViewSeen);
                    blocks.Unknown = m_OptionsStore.IsEnabled(Flag::ViewUnknown);
                    blocks.Sounds = m_OptionsStore.IsEnabled(Flag::ViewSounds);
                    blocks.Interaction = m_OptionsStore.IsEnabled(Flag::ViewInteraction);

                    // note: The focus (D403) draws its block as usual and dims the others. A block that is off is not drawn, so its factor does not matter.
                    const ViewFocus focus{ m_OptionsStore.GetViewFocus() };
                    ViewDim dim{};
                    dim.Navigation = ViewBlockFactorOf(focus, ViewFocus::Navigation, k_ViewDimFactor);
                    dim.Probes = ViewBlockFactorOf(focus, ViewFocus::Probes, k_ViewDimFactor);
                    dim.Sight = ViewBlockFactorOf(focus, ViewFocus::Sight, k_ViewDimFactor);
                    dim.AimHit = ViewBlockFactorOf(focus, ViewFocus::AimHit, k_ViewDimFactor);
                    dim.Seen = ViewBlockFactorOf(focus, ViewFocus::Seen, k_ViewDimFactor);
                    dim.Unknown = ViewBlockFactorOf(focus, ViewFocus::Unknown, k_ViewDimFactor);
                    dim.Sounds = ViewBlockFactorOf(focus, ViewFocus::Sounds, k_ViewDimFactor);
                    dim.Interaction = ViewBlockFactorOf(focus, ViewFocus::Interaction, k_ViewDimFactor);

                    m_RaycastPass.Upload(frame.Device, frame.Context, tick->Views.get(), shownRows, blocks, dim, tick.get(), tick->Generation, m_FramePoses);
                    m_ViewPass.Upload(frame.Device, frame.Context, tick->Views.get(), shownRows, blocks, dim, tick.get(), tick->Generation, m_FramePoses);
                }

                {
                    FixturePassOptions fixtureOptions{};
                    fixtureOptions.TeleportLinks = m_OptionsStore.IsEnabled(Flag::FixtureTeleportLinks);
                    fixtureOptions.LiftArrows = m_OptionsStore.IsEnabled(Flag::FixtureLiftArrows);
                    fixtureOptions.ShieldArrows = m_OptionsStore.IsEnabled(Flag::FixtureShieldArrows);
                    fixtureOptions.ArrowLength = m_OptionsStore.GetScalar(Scalar::FixtureArrowLength);

                    m_FixturePass.Upload(frame.Device, frame.Context, tick, fixtureOptions);
                }

                {
                    LimitsPassOptions limitsOptions{};
                    limitsOptions.KillVolumes = m_OptionsStore.IsEnabled(Flag::LimitKillVolumes);
                    limitsOptions.SafeVolumes = m_OptionsStore.IsEnabled(Flag::LimitSafeVolumes);
                    limitsOptions.SoftCeilings = m_OptionsStore.IsEnabled(Flag::LimitSoftCeilings);
                    limitsOptions.Opacity = m_OptionsStore.GetScalar(Scalar::LimitOpacity);

                    m_LimitsPass.Upload(frame.Device, frame.Context, tick->Limits, tick->Designs, limitsOptions);
                }

                {
                    CpuTimer timer{ m_Profiler, Cpu::Aim };
                    // note: With the option off the pass gets no aims and draws nothing.
                    m_AimPass.Upload(frame.Device, frame.Context,
                        m_OptionsStore.IsEnabled(Flag::AimSpheres) ? tick->Aims : nullptr, tick->VitalityDetails,
                        m_OptionsStore.IsEnabled(Flag::HealthTintSpheres),
                        selected, hidden, tick->Generation, m_FramePoses);
                }

                {
                    // note: The boxes of the parts of the nearest ghosts (GR9a D) come from the render thread of the engine. With the option off the pass has none.
                    const std::vector<GhostBoxDrawn> ghostBoxes{ m_EntryInjectionStore.IsShowingPartBoxes() ? m_EntryInjectionStore.GetPartBoxes() : std::vector<GhostBoxDrawn>{} };
                    m_GhostBoxPass.Upload(frame.Device, frame.Context, ghostBoxes);
                }

                m_Profiler.SetCounter(Counter::DynamicInstances,
                    m_DynamicPass.GetInstanceCount());
                m_Profiler.SetCounter(Counter::DynamicDraws,
                    m_DynamicPass.GetDrawCount());
                m_Profiler.SetCounter(Counter::AimInstances,
                    m_AimPass.GetInstanceCount());
            }

            {
                // note: The arrows of the observation (VW.17) are those of the agents the focus rule shows (every agent, or the one in focus), not of the watched
                // player, so the pass gets their rows and the poses of the frame. The Objectives block and its focus dimming (D405) are part of the draw.
                const float objectivesDim{ ViewBlockFactorOf(m_OptionsStore.GetViewFocus(), ViewFocus::Objectives, k_ViewDimFactor) };
                m_ObsPass.Upload(frame.Device, frame.Context, tick.get(), m_SceneService.GetObsRows(), m_OptionsStore.IsEnabled(Flag::ViewObjectives),
                    m_OptionsStore.GetObsArrowStyle(), objectivesDim, m_FramePoses);
            }

            {
                // note: The icons of the viewer (ICN.1, D413) are billboards of the 3D pipeline, placed by the camera of this frame, so they are rebuilt every
                // frame: the kind of the interaction of each agent (the Agent interaction block), and over the head of the agents the shield and health (the
                // Shield and health block) and the grenades (layer Agent). Each block has its focus dimming.
                m_IconInstances.clear();

                if (m_OptionsStore.IsEnabled(Flag::ViewInteraction))
                {
                    const float interactionDim{ ViewBlockFactorOf(m_OptionsStore.GetViewFocus(), ViewFocus::Interaction, k_ViewDimFactor) };
                    AppendInteractionIcons(m_IconInstances, *tick, m_SceneService.GetObsRows(), m_FramePoses, m_OptionsStore.GetScalar(Scalar::IconSize), interactionDim);
                }

                {
                    const ViewFocus focus{ m_OptionsStore.GetViewFocus() };
                    AgentIconOptions icons{};
                    icons.IsVitalityOn = m_OptionsStore.IsEnabled(Flag::ViewVitality);
                    icons.IsGrenadesOn = m_OptionsStore.IsEnabled(Flag::AgentGrenades);
                    icons.IsSelectedOnly = m_OptionsStore.IsEnabled(Flag::VitalitySelectedOnly);
                    icons.Selected = m_SceneService.GetSelected();
                    icons.SizePx = m_OptionsStore.GetScalar(Scalar::IconSize);
                    icons.VitalityDim = ViewBlockFactorOf(focus, ViewFocus::Vitality, k_ViewDimFactor);
                    AppendAgentIcons(m_IconInstances, *tick, m_SceneService.GetAgentRows(), m_SceneService.GetHiddenHandles(), m_FramePoses, icons);
                }

                if (m_OptionsStore.IsEnabled(Flag::IconTestRow))
                {
                    const double seconds{ std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() };
                    AppendIconTestRow(m_IconInstances, m_SceneService.GetCameraFrame(), seconds, m_OptionsStore.GetScalar(Scalar::IconSize));
                }

                m_IconPass.Upload(frame.Device, frame.Context, m_IconInstances, m_SceneService.GetCameraFrame(), frame.Height);
            }

            {
                // note: The ring of the selected player and the velocity arrows are lines on the floor. The arrows follow the focus rule of the observation (GetObsRows).
                AgentMarkOptions marks{};
                marks.IsRingOn = m_OptionsStore.IsEnabled(Flag::AgentRing);
                marks.IsVelocityOn = m_OptionsStore.IsEnabled(Flag::ViewVelocity);
                marks.Selected = m_SceneService.GetSelected();
                marks.VelocitySeconds = m_OptionsStore.GetScalar(Scalar::VelocityArrowSeconds);
                marks.VelocityDim = ViewBlockFactorOf(m_OptionsStore.GetViewFocus(), ViewFocus::Velocity, k_ViewDimFactor);
                m_AgentPass.Upload(frame.Device, frame.Context, tick.get(), m_SceneService.GetObsRows(), m_SceneService.GetHiddenHandles(), marks, m_FramePoses);
            }

            {
                CpuTimer timer{ m_Profiler, Cpu::Draw };
                this->Draw(frame);
            }
        }

        m_Profiler.Report(m_Log);
        return true;
    }

    auto MapService::AcquireFrameScene(const FrameClock& clock) -> FrameScenePick
    {
        FrameScenePick result{};

        const bool hasClock{ clock.Source != ClockSource::None };
        const bool isAdvanced{ !m_IsLastClockTickKnown || m_LastClockTick != clock.Tick };
        if (hasClock)
        {
            m_IsLastClockTickKnown = true;
            m_LastClockTick = clock.Tick;
        }

        const auto keyOf = [](const std::shared_ptr<const CollidableScene>& scene) -> std::optional<std::uint32_t>
        {
            return scene ? SceneTickOf{}(*scene) : std::nullopt;
        };

        if (!hasClock || clock.Tick == 0)
        {
            result.Scene = m_CollidableStore.Acquire();
            return result;
        }

        // note: The game frame shows the state of the tick before the one its clock reads (VW.5c, on foot, 60 fps).
        const std::uint32_t target{ clock.Tick - 1 };

        const std::optional<std::uint32_t> newest{ keyOf(m_CollidableStore.Acquire()) };

        // note: Not while paused (the tick does not advance, nothing new will come), nor while the pipeline stops, nor in sparse mode (scenes only
        // on decision ticks: the history does not arrive one tick at a time and waiting would never help).
        const bool shouldWait{ isAdvanced && newest && *newest < target &&
            m_LifecycleStore.CanPublish() && m_CollidableStore.IsConsecutive() };

        if (shouldWait) m_CollidableStore.WaitForKey(target, k_FrameSceneWaitLimit);

        const auto picked{ m_CollidableStore.PickFor(target) };
        result.Scene = picked.Snapshot;
        result.Kind = picked.Kind;
        return result;
    }

    auto MapService::UpdateFramePoses(const CollidableScene& scene, const FrameClock& clock, const FrameScenePick& pick) -> void
    {
        const std::optional<std::uint32_t> drawn{ SceneTickOf{}(scene) };

        const bool isInterpolated{ clock.Source != ClockSource::None &&
            clock.Interpolation == InterpolationState::On && pick.Kind == PickKind::Exact && drawn };

        if (isInterpolated)
        {
            // note: The next tick is taken only if it is already published (no wait). Without it the pose goes on from the two before.
            const auto newer{ m_CollidableStore.FindKey(*drawn + 1) };
            const auto older{ *drawn > 0 ? m_CollidableStore.FindKey(*drawn - 1) : nullptr };
            InterpolationService::Build(scene, newer, older, std::clamp(clock.Fraction, 0.0f, 1.0f), m_FramePoses);
        }
        else
        {
            m_FramePoses.Objects.clear();
            m_FramePoses.Revision = 0;
            m_FramePoses.Source = PoseSource::None;
        }

        m_SceneService.SetFramePoses(m_FramePoses);
    }

    auto MapService::RecordLatency(const CollidableScene& scene, const FrameClock& clock, const FrameScenePick& pick) -> void
    {
        const std::optional<GameCamera>& camera{ m_SceneService.GetGameCamera() };

        LatencyInput input{};
        input.Clock = clock;
        input.Pick = pick.Kind;
        input.IsGameMode = m_SceneService.IsGameMode();
        if (camera) input.Camera = camera->Position;
        if (scene.Tick->Match) input.SceneTick = scene.Tick->Match->GameTick;
        input.Eye = m_SceneService.GetLocalEye(*scene.Tick);
        input.Interp = m_FramePoses.Source;

        m_LatencyService.Record(input);
    }

    auto MapService::Draw(const FrameContext& frame) -> void
    {
        ID3D11DeviceContext* context = frame.Context;

        GpuStateGuard guard(context);

        m_Profiler.BeginGpu(context);

        // Closes the GPU timing even if a draw throws, so the next frame does not begin a query that is still open.
        const GpuTimingScope gpuTiming{ m_Profiler, context };

        // note: The frame of the game stays under what the Viewer draws, so the color is never cleared. The depth is the Viewer's own and is
        // cleared to 0, the far value of the reversed depth, unless it is the depth of the game (D414): that one already has
        // the world, the real bipeds and the sky, so it is neither cleared nor filled with the depth only passes. The depth of the overlay is the fallback.
        if (!frame.IsGameDepth)
        {
            context->ClearDepthStencilView(frame.DepthStencil, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.0f, 0);
        }

        this->BindFrameState(frame);

        m_Profiler.MarkGpu(context, Gpu::Clear);

        this->DrawPasses(frame, true);

        m_GpuPipeline.ClearMask(context);

        m_IsOpaqueStageDrawn = true;
        m_IsOpaqueStageGameDepth = frame.IsGameDepth;
    }

    auto MapService::DrawTranslucentStage(const FrameContext& frame) -> bool
    {
        if (m_IsSuspended || !m_IsOpaqueStageDrawn || !frame.Device || !frame.Context || !frame.RenderTarget || !frame.DepthStencil ||
            frame.Device != m_Device)
        {
            return false;
        }

        // note: The camera of the frame was made for the depth the Opaque stage drew in. Another depth (the fallback in one stage only) draws nothing.
        if (frame.IsGameDepth != m_IsOpaqueStageGameDepth) return false;

        ID3D11DeviceContext* context = frame.Context;

        GpuStateGuard guard(context);

        this->BindFrameState(frame);

        this->DrawPasses(frame, false);

        m_GpuPipeline.ClearMask(context);
        return true;
    }

    auto MapService::BindFrameState(const FrameContext& frame) -> void
    {
        ID3D11DeviceContext* context = frame.Context;

        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(frame.Width);
        viewport.Height = static_cast<float>(frame.Height);
        viewport.MaxDepth = 1.0f;

        ID3D11RenderTargetView* renderTarget = frame.RenderTarget;
        context->OMSetRenderTargets(1, &renderTarget, frame.DepthStencil);
        context->RSSetViewports(1, &viewport);

        m_GpuPipeline.UpdateCamera(context, m_SceneService.GetViewProjection(), m_SceneService.GetCameraFrame().Eye);

        m_GpuPipeline.UpdateMask(context, frame.Mask, frame.Width, frame.Height, frame.ColorScale);
        m_GpuPipeline.SetLineWidth(m_OptionsStore.GetScalar(Scalar::LineWidth));
        m_GpuPipeline.SetStage(frame.Stage, frame.HasTranslucentStage);
    }

    auto MapService::DrawPasses(const FrameContext& frame, bool isMeasured) -> void
    {
        ID3D11DeviceContext* context = frame.Context;

        // The stage the Bind of each pass checks (D414): a pass skips the surfaces that are not of this stage, so every pass is called in both stages.
        // The GPU profiler measures the Opaque stage only.
        const auto mark = [&](Gpu gpu) { if (isMeasured) m_Profiler.MarkGpu(context, gpu); };

        // The overlay is pulled toward the camera in the depth of the game, so it wins the ties with the real geometry (D414). The pull is in world
        // units, a rasterizer bias is not uniform in that depth. The models of the objects get the big one, everything else the small one.
        const float pullObjects{ frame.IsGameDepth ? k_DepthPullObjects : 0.0f };
        const float pullLines{ frame.IsGameDepth ? k_DepthPullLines : 0.0f };
        m_GpuPipeline.SetDepthPull(pullLines);

        m_MapPass.Draw(context, m_GpuPipeline, m_OptionsStore.IsEnabled(Flag::OverlayWireframe), !frame.IsGameDepth);
        mark(Gpu::Map);

        m_GpuPipeline.SetDepthPull(pullObjects);
        m_DynamicPass.Draw(context, m_GpuPipeline);
        m_GpuPipeline.SetDepthPull(pullLines);
        if (!frame.IsGameDepth) m_DynamicPass.DrawDepthOnly(context, m_GpuPipeline);
        mark(Gpu::Dynamic);

        m_ZonePass.Draw(context, m_GpuPipeline);
        mark(Gpu::Zone);

        m_RaycastPass.Draw(context, m_GpuPipeline);
        mark(Gpu::Raycast);

        m_ViewPass.Draw(context, m_GpuPipeline);

        m_ObsPass.Draw(context, m_GpuPipeline);

        m_FixturePass.Draw(context, m_GpuPipeline);

        m_GhostBoxPass.Draw(context, m_GpuPipeline);

        m_AimPass.Draw(context, m_GpuPipeline);
        mark(Gpu::Aim);

        m_LimitsPass.Draw(context, m_GpuPipeline);

        m_DynamicPass.DrawTranslucent(context, m_GpuPipeline,
            m_OptionsStore.GetScalar(Scalar::ShieldOpacity));

        m_AgentPass.Draw(context, m_GpuPipeline);

        m_IconPass.Draw(context, m_GpuPipeline);
    }

    auto MapService::Suspend() -> void
    {
        std::lock_guard<std::mutex> lock(m_Mutex);

        m_IsSuspended = true;
        m_IsMapResetPending = true;

        m_SceneService.ClearSelection();
    }

    auto MapService::Resume() -> void
    {
        std::lock_guard<std::mutex> lock(m_Mutex);

        m_IsSuspended = false;
    }

    auto MapService::Release() -> void
    {
        std::lock_guard<std::mutex> lock(m_Mutex);

        this->ReleaseAll();
        m_Device = nullptr;
    }

    auto MapService::ReleaseMap() -> void
    {
        m_MapPass.Release();
        m_DynamicPass.Release();
        m_ZonePass.Release();
        m_RaycastPass.Release();
        m_ViewPass.Release();
        m_ObsPass.Release();
        m_IconPass.Release();
        m_AgentPass.Release();
        m_FixturePass.Release();
        m_GhostBoxPass.Release();
        m_LimitsPass.Release();
        m_AimPass.Release();
        m_SceneService.Reset();
    }

    auto MapService::ReleaseAll() -> void
    {
        this->ReleaseMap();
        m_Profiler.Release();
        m_GpuPipeline.Release();
    }
}