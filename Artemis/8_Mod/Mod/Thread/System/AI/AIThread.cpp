module Mod.Thread.System;
import :AI;

import Common.Engine.Type;
import Services.Observed.State;
import Services.Telemetry.Type;
import Services.Telemetry.System;
import Contract.Bridge.Type;
import Control.Lockstep.Type;
import Engine.Base.Lifecycle.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Game.System;
import Blam.Runtime.Player.Type;
import Blam.Runtime.Pose.System;
import Views.View.System;
import Bridge.Codec.Flat.Type;
import std;

using namespace std::chrono_literals;

namespace
{
    using Engine::Base::Lifecycle::Type::Status;
    using Contract::Bridge::Type::BridgeOwner;
    using Control::Lockstep::Type::BridgeControlState;
    using Bridge::Codec::Flat::Type::FlatRequest;
    using Common::Engine::Type::k_PrimaryLocalUser;
    using Views::View::System::AgentSetOf;
    using Services::Telemetry::System::OtherStageNs;
    using Services::Telemetry::Type::k_MaxStages;
    using Common::Engine::Type::k_NoHandle;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::k_SampleEveryTicks;
    using Blam::Layout::Snapshot::Type::RegionId;

    using std::chrono::steady_clock;
    using std::chrono::nanoseconds;

    // Sweeps at or above this are logged with the time of each stage.
    constexpr nanoseconds k_SlowSweep{ 50'000'000 };
    // Stages below this are left out of the slow sweep log.
    constexpr std::uint64_t k_MinReportedStageNs{ 100'000 };
}

namespace Mod::Thread::System
{
    auto AIThread::AddObserver(std::function<void(const ObservedTick&)> observer) -> void
    {
        m_Observers.push_back(std::move(observer));
    }

    auto AIThread::Run() -> void
    {
        auto& logs{ m_Service.m_Log };
        auto& telemetry{ m_Service.m_TelemetryStore };
        auto& lifecycle{ m_Base.m_LifecycleStore };

        static_assert(k_StageNames.size() <= k_MaxStages, "The telemetry store keeps the time of up to k_MaxStages stages.");

        logs.Message("[AIThread] INFO: Started.");
        telemetry.SetStageNames(k_StageNames);

        while (lifecycle.IsRunning())
        {
            // A teardown happened since the last reset: the state of the previous map goes, even if this thread never saw TearingDown
            // (a tick that outlasted the whole teardown sees Destroyed, and one that overslept can wake in the next Initialized).
            if (const std::uint64_t epoch{ lifecycle.GetTeardownEpoch() }; epoch != m_ResetEpoch)
            {
                this->Reset();
                m_ResetEpoch = epoch;
            }

            const Status status{ lifecycle.GetStatus() };

            // The game thread queues ticks only while this thread consumes them, and only once the resources of the map are loaded.
            this->SetConsuming(status == Status::Running && m_IsLoaded);

            switch (status)
            {
            case Status::Waiting:
            case Status::Destroyed:
                lifecycle.WaitForBlam();
                break;

            case Status::Initialized:
                if (m_Map.m_FileStore.IsLoaded() && !m_IsLoaded)
                {
                    const std::uint64_t loadEpoch{ lifecycle.GetTeardownEpoch() };

                    lifecycle.BeginLoad();
                    if (!this->IsStable())
                    {
                        lifecycle.EndLoad();
                        break;
                    }

                    this->LoadResources();
                    lifecycle.EndLoad();

                    // From here the game thread may queue ticks. The first one it queues is the first after the load (DA0207).
                    lifecycle.MarkLoaded(loadEpoch);
                    m_IsLoaded = true;
                }
                else
                {
                    std::this_thread::sleep_for(2ms);
                }
                break;

            case Status::Running:
            {
                std::optional<CapturedTick> tick{ m_TickQueue.WaitPop(k_PopTimeout) };
                if (tick.has_value())
                {
                    tick->Clock.AiStartQpc = m_Transport.m_BridgeService.ReadQpc();
                    this->ProcessTick(*tick);
                }

                // The engine does not end the match of a film at its last frame, and no tick says it: the writer thread looks at the film and says it here.
                if (m_MatchRecorder.EndMarkedFilm(steady_clock::now()))
                {
                    m_IsFilmRecorded = true;
                    m_FilmDemand.Reset();
                }
                break;
            }

            case Status::TearingDown:
                this->Reset();
                lifecycle.WaitForBlam();
                break;
            }
        }

        this->SetConsuming(false);
        m_MatchRecorder.End("shutdown", false, k_LastEndTimeout);
        m_FilmDemand.Reset();
        m_PoseDemand.Reset();

        logs.Message("[AIThread] INFO: Stopped.");
    }

    auto AIThread::LoadResources() -> void
    {
        m_Map.m_MapBuilderService.LoadForMap();
        m_Resolved.m_DefinitionsBuilder.BuildForMap();
        m_Resolved.m_WorldBuilder.BuildForMap();
        m_Resolved.m_VitalityBuilder.BuildForMap();
    }

    auto AIThread::SetConsuming(bool value) -> void
    {
        if (m_IsConsuming == value) return;

        m_IsConsuming = value;
        m_TickQueue.SetOpen(value);
    }

    auto AIThread::ProcessTick(const CapturedTick& tick) -> void
    {
        auto& logs{ m_Service.m_Log };
        auto& telemetry{ m_Service.m_TelemetryStore };
        auto& lifecycle{ m_Base.m_LifecycleStore };

        m_Last = tick.Generation;
        m_TickEpoch = tick.Epoch;

        // The game thread waits for the tick in progress when the teardown starts, not for the ones still queued. The flag goes up before the
        // state is read, so a teardown that starts after the pop either sees the flag or is seen here (LifecycleStore::BeginTick).
        lifecycle.BeginTick();
        if (!this->IsStable() || tick.Epoch != lifecycle.GetTeardownEpoch())
        {
            this->DiscardTick(tick.Generation);
            lifecycle.EndTick();
            return;
        }

        if (tick.DroppedBefore > 0)
        {
            logs.Message("[AIThread] WARNING: Dropped {} ticks before tick {}.", tick.DroppedBefore, tick.Generation);
        }

        const auto tickStart{ steady_clock::now() };
        m_StageNs.fill(0);
        m_Stage = 0;
        m_StageStart = tickStart;

        // Sparse mode (Q101): the game thread chose a light capture for a tick that is not a decision.
        if (tick.IsLight)
        {
            if (!this->ExecuteLightTick(tick))
            {
                this->DiscardTick(tick.Generation);
                lifecycle.EndTick();
                return;
            }

            // A light tick is no decision: nothing waits for it. It stays before EndTick because the Cleanup of the game thread empties the light tables
            // once the tick ends.
            this->RecordPose(tick);
            // The light ticks captured before the demand of the film reached the game thread are lost ticks, not jumps of the film.
            m_UnrecordedTicks += tick.DroppedBefore + (m_FilmDemand.IsHeld() ? 1 : 0);

            const auto lightEnd{ steady_clock::now() };
            lifecycle.EndTick();
            telemetry.RecordLightTick(static_cast<std::uint64_t>(
                std::chrono::duration_cast<nanoseconds>(lightEnd - tickStart).count()));
            return;
        }

        // The engine can start tearing down while the tick runs: the Cleanup empties the stores it writes, and the game thread waits
        // for this tick at most 1 s (C.9). The state is read again here, before anything is published, not only when the tick began.
        if (!this->ExecuteTick(tick) || !this->IsCurrent())
        {
            this->DiscardTick(tick.Generation);
            lifecycle.EndTick();
            return;
        }

        if (tick.Clock.IsDecision)
        {
            FlatRequest request{ .Snapshot = m_Export.m_TickStore.Acquire(), .Clock = tick.Clock };
            request.Clock.AiEndQpc = m_Transport.m_BridgeService.ReadQpc();
            m_Export.m_FlatStore.Push(std::move(request));
        }
        this->EndStage();

        if (!m_Observers.empty())
        {
            const ObservedTick observed{ .Tick = m_Export.m_TickStore.Acquire(), .Snapshot = tick.Snapshot, .Generation = tick.Generation,
                .DroppedBefore = tick.DroppedBefore, .IsFirstAfterLoad = tick.IsFirstAfterLoad };
            for (const auto& observer : m_Observers) observer(observed);
        }
        this->EndStage();

        // After the decision went to the FlatStore and the observers ran, so building and quantizing the poses adds nothing to the lockstep latency.
        // The tick is still in progress (EndTick is below), so the tables it reads are not cleaned.
        this->RecordMatch(tick);
        this->RecordPose(tick);

        const auto tickEnd{ steady_clock::now() };
        lifecycle.EndTick();

        const auto sweepNs{ static_cast<std::uint64_t>(
            std::chrono::duration_cast<nanoseconds>(tickEnd - tickStart).count()) };

        // Time not covered by a stage (the telemetry) goes to the last one.
        m_StageNs.back() = OtherStageNs(sweepNs, std::span<const std::uint64_t>{ m_StageNs }.first(m_StageNs.size() - 1));
        telemetry.RecordSweep(sweepNs, m_StageNs);
        if (sweepNs >= static_cast<std::uint64_t>(k_SlowSweep.count())) this->ReportSlowSweep(sweepNs);
    }

    auto AIThread::RecordMatch(const CapturedTick& tick) -> void
    {
        // A snapshot without the clock has the game tick of another one: the tick is lost, not repeated.
        m_UnrecordedTicks += tick.DroppedBefore;
        if (!tick.Snapshot->HasThreadContext || !tick.Snapshot->IsCaptured(RegionId::TimeGlobals))
        {
            ++m_UnrecordedTicks;
            return;
        }

        if (!m_Description) m_Description = Blam::Runtime::Game::System::DescribeMatch(*tick.Snapshot);
        if (!m_Description || !m_MatchRecorder.IsConfigured() || m_IsFilmRecorded) return;

        auto& settings{ m_Service.m_SettingsStore };
        if (!settings.IsAppDataEnabled() || !settings.IsMatchRecordingActive(m_Description->IsFilm))
        {
            this->EndMatchRecording("off");
            return;
        }

        const auto assembled{ m_Export.m_TickStore.Acquire() };
        if (!assembled) return;

        if (!m_MatchRecorder.IsRecording())
        {
            m_MatchRecorder.Begin({ .IsFilm = m_Description->IsFilm, .Map = std::filesystem::path{ m_Map.m_FileStore.GetMapFilePath() }.stem().string(),
                .MapVariant = m_Description->MapVariant, .GameType = m_Description->GameType });
            if (m_Description->IsFilm) m_FilmDemand = settings.RaiseEveryTickDemand();
        }
        m_MatchRecorder.Record(*assembled, std::exchange(m_UnrecordedTicks, 0));
    }

    auto AIThread::EndMatchRecording(std::string_view reason) -> void
    {
        m_MatchRecorder.End(reason, false);
        m_FilmDemand.Reset();
    }

    auto AIThread::RecordPose(const CapturedTick& tick) -> void
    {
        auto& settings{ m_Service.m_SettingsStore };
        const bool isFilm{ m_Description && m_Description->IsFilm };
        const bool isRecorded{ m_Pose.IsConfigured() && settings.IsPoseRecordingActive() && (!isFilm || settings.IsPoseRecordingInFilmsEnabled()) };

        // Not left to the match recorder, which may be off and lets its demand go at the end of the film.
        if (!isFilm || !isRecorded) m_PoseDemand.Reset();
        else if (!m_PoseDemand.IsHeld()) m_PoseDemand = settings.RaiseEveryTickDemand();
        if (!isRecorded) return;

        const Snapshot& snapshot{ *tick.Snapshot };
        if (snapshot.IsLight && !snapshot.IsPoseSample) return;
        // A light sample has not the objects without a player: in a film they would vanish for that sample.
        if (snapshot.IsLight && isFilm) return;
        // Without the placements the fixed crates of the map would be taken for loose ones.
        if (isFilm && !snapshot.IsCaptured(RegionId::Placements)) return;

        const auto objects{ snapshot.IsLight ? m_Tables.m_LightObjectStore.Acquire() : m_Tables.m_ObjectStore.Acquire() };
        const auto players{ snapshot.IsLight ? m_Tables.m_LightPlayerStore.Acquire() : m_Tables.m_PlayerStore.Acquire() };
        const auto game{ snapshot.IsLight ? m_Tables.m_LightGameStore.Acquire() : m_Tables.m_GameStore.Acquire() };
        if (!objects || !players || !game || game->EngineTick % k_SampleEveryTicks != 0) return;

        const auto& bones{ snapshot.IsLight ? m_Tables.m_LightBoneMatricesStore : m_Tables.m_BoneMatricesStore };
        const std::uint32_t matchId{ m_Transport.m_BridgeService.GetMatchId() };
        PoseFrame frame{ Blam::Runtime::Pose::System::BuildPoseFrame(snapshot, *objects, bones, *players, *game, matchId,
            static_cast<std::uint32_t>(m_Resolved.m_DefinitionsStore.GetMapId()), isFilm) };

        // The identity of the map variant: chosen when the match changes and when a setup writes another map variant between rounds (DA0486), the hash from
        // the first full snapshot after that. The name is chosen again once the hash is known, so a match the training starts again with no configuration
        // keeps the name of the last one on the same map variant.
        // note: The start config name is set before the start is counted (MatchConfigService::Transplant), so a new match id reads the name of its start.
        const std::string setupName{ m_Transport.m_BridgeService.GetActiveMapName() };
        if (m_PoseVariantMatch != matchId || m_PoseVariantSetup != setupName)
        {
            m_PoseVariantReplaced = m_PoseVariantMatch == matchId ? m_PoseVariantHash : 0;
            m_PoseVariantSamples = 0;
            m_PoseVariantMatch = matchId;
            m_PoseVariantSetup = setupName;
            m_PoseVariantName = Blam::Runtime::Pose::System::ChooseMapVariantName(setupName,
                m_Match.m_MatchConfigStore.GetStartConfigName(), 0, m_LastVariantName, m_LastVariantHash);
            m_PoseVariantHash = 0;
        }
        if (m_PoseVariantHash == 0)
        {
            if (const auto hash{ Blam::Runtime::Pose::System::HashMapVariant(snapshot) })
            {
                m_PoseVariantHash = Blam::Runtime::Pose::System::ChooseMapVariantHash(*hash, m_PoseVariantReplaced, m_PoseVariantSamples++);
            }
            if (m_PoseVariantHash != 0)
            {
                if (m_PoseVariantName.empty())
                {
                    m_PoseVariantName = Blam::Runtime::Pose::System::ChooseMapVariantName({}, {}, m_PoseVariantHash, m_LastVariantName, m_LastVariantHash);
                }
                if (!m_PoseVariantName.empty())
                {
                    m_LastVariantName = m_PoseVariantName;
                    m_LastVariantHash = m_PoseVariantHash;
                }
            }
        }

        frame.MapVariantName = m_PoseVariantName;
        frame.MapVariantHash = m_PoseVariantHash;
        m_Pose.Submit(frame);
    }

    auto AIThread::ExecuteTick(const CapturedTick& tick) -> bool
    {
        // A teardown that began after the copy: the pipeline would only write stores the Cleanup is emptying.
        if (!this->IsCurrent()) return false;

        m_Export.m_PipelineService.Run(*tick.Snapshot, tick.Generation, m_EndStage, m_CanPublish, this->BuildAgentSet());

        // The pipeline stops between stages when the teardown starts: what it left is not a tick to publish.
        return this->IsCurrent();
    }

    auto AIThread::BuildAgentSet() const -> AgentSet
    {
        // note: Without a Python client that owns the instance, the Viewer may ask for the Views of every player (DA0385): its layers draw every agent when
        // nothing is selected. The bridge does not see rows the client did not ask for, and with a client the flag is ignored. The cost is the one of the
        // Views of 16 players, about 0.3 to 1.9 ms per tick (F4.4).
        const BridgeControlState control{ m_Transport.m_BridgeStore.GetControl() };
        const bool isClientOwner{ control.IsClientConnected && control.Owner == BridgeOwner::Python };
        AgentSet agents{ AgentSetOf(isClientOwner, control.AgentMask, m_Service.m_ObservedPlayerStore.IsAllViewsWanted()) };

        const std::uint32_t observed{ m_Service.m_ObservedPlayerStore.Get() };
        if (observed != k_NoHandle) agents.Add(observed);

        const auto players{ m_Tables.m_PlayerStore.Acquire() };
        if (!players) return agents;

        for (const auto& [handle, player] : *players)
        {
            if (player.LocalIndex == k_PrimaryLocalUser) agents.Add(player.Handle);
        }
        return agents;
    }

    auto AIThread::ExecuteLightTick(const CapturedTick& tick) -> bool
    {
        if (!this->IsCurrent()) return false;

        m_Export.m_PipelineService.RunLight(*tick.Snapshot);

        return this->IsCurrent();
    }

    auto AIThread::DiscardTick(std::uint64_t generation) -> void
    {
        m_Base.m_LifecycleStore.AddDiscardedTick();
        m_Service.m_Log.Message("[AIThread] INFO: Tick {} discarded: the engine is tearing down.", generation);
    }

    auto AIThread::DiscardPending() -> void
    {
        const std::size_t discarded{ m_TickQueue.Clear() };
        if (discarded == 0) return;

        for (std::size_t i{ 0 }; i < discarded; ++i) m_Base.m_LifecycleStore.AddDiscardedTick();
        m_Service.m_Log.Message("[AIThread] INFO: {} queued ticks discarded: the engine is tearing down.", discarded);
    }

    auto AIThread::EndStage() -> void
    {
        auto now{ steady_clock::now() };

        if (m_Stage < m_StageNs.size())
        {
            m_StageNs[m_Stage] = static_cast<std::uint64_t>(std::chrono::duration_cast<nanoseconds>(now - m_StageStart).count());
            m_Stage++;
        }

        m_StageStart = now;
    }

    auto AIThread::ReportSlowSweep(std::uint64_t sweepNs) -> void
    {
        std::string stages{};
        for (std::size_t i{ 0 }; i < m_StageNs.size(); i++)
        {
            if (m_StageNs[i] < k_MinReportedStageNs) continue;
            stages += std::format("{}{} {:.1f} ms", stages.empty() ? "" : ", ", k_StageNames[i], m_StageNs[i] / 1e6);
        }

        m_Service.m_Log.Message("[AIThread] WARNING: Slow sweep of {:.1f} ms at tick {}: {}.", sweepNs / 1e6, m_Last, stages);
    }

    auto AIThread::IsCurrent() const -> bool
    {
        return m_Base.m_LifecycleStore.CanPublish() && m_TickEpoch == m_Base.m_LifecycleStore.GetTeardownEpoch();
    }

    auto AIThread::IsStable() -> bool
    {
        auto& lifecycle{ m_Base.m_LifecycleStore };

        return lifecycle.IsRunning() &&
            lifecycle.GetStatus() != Status::TearingDown;
    }

    auto AIThread::Reset() -> void
    {
        this->SetConsuming(false);
        this->DiscardPending();
        m_Pose.EndMatch();
        m_PoseDemand.Reset();
        this->EndMatchRecording("unload");
        m_UnrecordedTicks = 0;
        m_Description.reset();
        m_IsFilmRecorded = false;
        m_IsLoaded = false;
        m_Last = 0;
    }
}