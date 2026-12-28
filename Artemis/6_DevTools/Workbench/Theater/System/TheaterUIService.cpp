module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Theater.System;

import Common.Engine.Type;
import Common.Semantic.Type;
import Services.Settings.State;
import Engine.Base.MapVariant.Type;
import Engine.Base.MatchSetup.Type;
import Engine.Base.Preset.Type;
import Engine.Base.Puppet.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import Bridge.Transport.Type;
import Contract.Bridge.Type;
import Blam.Layout.Game.Type;
import Blam.Layout.MatchFile.Type;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Theater.Type;
import Perception.Match.Type;
import Perception.Players.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.System;
import DevTools.Workbench.TheaterPlan.System;
import std;

namespace
{
    using std::chrono::duration;
    using std::chrono::steady_clock;
    using Common::Semantic::Type::MatchPhase;
    using Common::Semantic::Type::RoundState;
    using Engine::Base::MapVariant::Type::ActiveMapVariant;
    using Engine::Base::MatchSetup::Type::MatchSetup;
    using Engine::Base::MatchSetup::Type::MatchSetupOrigin;
    using Engine::Base::MatchSetup::Type::MatchSetupOutcome;
    using Engine::Base::MatchSetup::Type::MatchSetupResult;
    using Engine::Base::MatchSetup::Type::Roster;
    using Engine::Base::Preset::Type::PresetPick;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Render::DrawCapture::Type::DrawCaptureState;
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::WantedBiped;
    using Engine::Render::DrawCapture::System::EntryInjectionService;
    using Bridge::Transport::Type::BridgeStatus;
    using Contract::Bridge::Type::BridgeOwner;
    using Blam::Layout::Game::Type::VariantPreset::IsMegaloVariant;
    using Blam::Runtime::Object::Type::Alive::ObjectTable;
    using Perception::Match::Type::MatchStatus;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Director::System::ResolveMapName;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::RunsMap;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterSpeedStep;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
    using DevTools::Viewer::Theater::System::ChooseMapVariant;
    using DevTools::Viewer::Theater::System::ChooseRunsMap;
    using DevTools::Viewer::Theater::System::IsMatchFile;
    using DevTools::Viewer::Theater::System::ListFilms;
    using DevTools::Viewer::Theater::System::ParseGhostCounts;
    using DevTools::Viewer::Theater::System::ReadRunsMaps;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterAutoStartFacts;
    using DevTools::Workbench::Theater::Type::TheaterBotFacts;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterEliteFacts;
    using DevTools::Workbench::Theater::Type::TheaterEliteNote;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterLaunchState;
    using DevTools::Workbench::Theater::Type::TheaterLaunchWait;
    using DevTools::Workbench::Theater::Type::TheaterLocalFacts;
    using DevTools::Workbench::Theater::Type::TheaterMapChange;
    using DevTools::Workbench::Theater::Type::TheaterMapCleanup;
    using DevTools::Workbench::Theater::Type::TheaterMapFacts;
    using DevTools::Workbench::Theater::Type::TheaterMapNote;
    using DevTools::Workbench::Theater::Type::TheaterMapNoteFacts;
    using DevTools::Workbench::Theater::Type::TheaterMapRequest;
    using DevTools::Workbench::Theater::Type::TheaterMeasureInput;
    using DevTools::Workbench::Theater::Type::TheaterPlay;
    using DevTools::Workbench::Theater::Type::TheaterRound;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::ChooseFilmConfig;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::DecideBotHide;
    using DevTools::Workbench::TheaterPlan::System::DecideMapChange;
    using DevTools::Workbench::TheaterPlan::System::DecideMapCleanup;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::DescribeMapFailure;
    using DevTools::Workbench::TheaterPlan::System::DescribeTheaterStep;
    using DevTools::Workbench::TheaterPlan::System::IsRoundOfMap;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;
    using DevTools::Workbench::TheaterPlan::System::MakeElitesPreset;
    using DevTools::Workbench::TheaterPlan::System::ShouldKeepLocalOut;
    using DevTools::Workbench::TheaterPlan::System::ShouldLaunchElites;
    using DevTools::Workbench::TheaterPlan::System::StepLaunchWait;
    using DevTools::Workbench::TheaterPlan::System::ShouldStartWithEngine;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Engine::Base::Preset::Type::k_ConfigurationVariantOffset;
    using Engine::Render::DrawCapture::Type::k_EliteNodes;
    using Engine::Render::DrawCapture::Type::k_SpartanNodes;
    using Blam::Layout::MatchFile::Type::k_MatchesFolderName;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_MaxCopySpacing;
    using DevTools::Viewer::Theater::Type::k_MaxFilmSpeed;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinCopySpacing;
    using DevTools::Viewer::Theater::Type::k_MaxVideoSeconds;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::k_MinVideoSeconds;
    using DevTools::Viewer::Theater::Type::k_PosesFolderName;
    using DevTools::Viewer::Theater::Type::k_VideoClosingSeconds;
    using DevTools::Viewer::Theater::Type::k_VideoRate;
    using DevTools::Workbench::Theater::Type::k_ElitesPreset;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_MapWaitSeconds;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;

    // The bots of a launch: one on the team of the local player, a live spartan the templates of the ghosts are taken from.
    constexpr std::size_t k_TheaterBots{ 1 };

    // The speeds a film is measured at (BOT6): the ones a video needs, with the real time and then frame by frame.
    constexpr std::array<TheaterSpeedStep, 6> k_FilmSpeedSteps{ {
        { .Speed = 50.0f },
        { .Speed = 100.0f },
        { .Speed = 200.0f },
        { .Speed = 50.0f, .VideoRate = k_VideoRate },
        { .Speed = 100.0f, .VideoRate = k_VideoRate },
        { .Speed = 200.0f, .VideoRate = k_VideoRate },
    } };

    // The time to close the panel and start the recording before a video goes.
    constexpr std::chrono::seconds k_VideoWait{ 5 };

    // A video this much longer than asked, in seconds, is said.
    constexpr double k_VideoLengthSlack{ 0.5 };

    // The map combo entry that launches nothing: the match the user started.
    constexpr const char* k_NoConfigLabel{ "(the match that runs now)" };

    // Why the training and the maps that need a launch cannot change while a Play runs.
    constexpr const char* k_PlayingReason{ "Stop first to change the training." };

    // With no new tick for this long the panel says the game is paused.
    constexpr double k_PausedSeconds{ 1.0 };

    // return: The biped of the bot of a launch (alive or a corpse): the first player that is not local, or k_NoHandle. A launch of the theater has one bot and
    // the local players (DA0436).
    auto FindBotBiped(const Players* players) -> std::uint32_t
    {
        if (!players) return k_NoHandle;

        for (const Player& player : players->Rows)
        {
            if (!player.LocalIndex) return player.BipedHandle;
        }

        return k_NoHandle;
    }

    // return: The definition of a live object, 0 without it.
    auto FindDefinition(const ObjectTable* objects, std::uint32_t handle) -> std::uint32_t
    {
        if (!objects || handle == k_NoHandle) return 0;

        const auto found{ objects->find(handle) };
        return found != objects->end() ? found->second.DatumIndex : 0;
    }

    // return: Whether a draw capture is between its frame A and its frame C, when it hides and shows its own object.
    auto IsCaptureBusy(DrawCaptureState state) -> bool
    {
        return state != DrawCaptureState::Idle && state != DrawCaptureState::Done && state != DrawCaptureState::Failed;
    }

    // return: What the result of the setup service says of a request, 0 for none.
    auto ReadMapRequest(const MatchSetupResult& result, std::uint64_t sequence) -> TheaterMapRequest
    {
        // note: A request taken back leaves an empty result.
        if (sequence == 0 || result.Sequence == 0) return TheaterMapRequest::None;
        if (result.Sequence != sequence) return TheaterMapRequest::Replaced;

        switch (result.Outcome)
        {
        case MatchSetupOutcome::Pending: return TheaterMapRequest::Pending;
        case MatchSetupOutcome::AtLoad:
        case MatchSetupOutcome::Applied: return TheaterMapRequest::Applied;
        case MatchSetupOutcome::Rejected: return TheaterMapRequest::Rejected;
        case MatchSetupOutcome::None:
        default: return TheaterMapRequest::None;
        }
    }

    // return: The training of that name, or null.
    auto FindTraining(const std::vector<TheaterTraining>& trainings, std::string_view name) -> const TheaterTraining*
    {
        const auto it{ std::ranges::find(trainings, name, &TheaterTraining::Name) };
        return it == trainings.end() ? nullptr : &*it;
    }
}

namespace DevTools::Workbench::Theater::System
{
    TheaterUIService::TheaterUIService(Log& log, const SettingsStore& settingsStore, MatchConfigStore& matchConfigStore, MatchConfigService& matchConfigService,
        MatchCycleStore& matchCycleStore, MatchSetupService& matchSetupService, EntryInjectionStore& entryInjectionStore, const DirectorStore& directorStore,
        TheaterStore& theaterStore, TheaterUIStore& theaterUIStore, const TickStore& tickStore, PuppetRequestStore& puppetRequestStore,
        const DrawCaptureStore& drawCaptureStore, LifecycleStore& lifecycleStore, MapVariantService& mapVariantService, const BridgeService& bridgeService,
        const BenchUIStore& benchUIStore, PresetService& presetService, LocalSpawnStore& localSpawnStore, CameraStore& cameraStore) :
        m_Log(log), m_SettingsStore(settingsStore), m_MatchConfigStore(matchConfigStore), m_MatchConfigService(matchConfigService),
        m_MatchCycleStore(matchCycleStore), m_MatchSetupService(matchSetupService), m_EntryInjectionStore(entryInjectionStore), m_DirectorStore(directorStore),
        m_TheaterStore(theaterStore), m_TheaterUIStore(theaterUIStore), m_TickStore(tickStore), m_PuppetRequestStore(puppetRequestStore),
        m_DrawCaptureStore(drawCaptureStore), m_LifecycleStore(lifecycleStore), m_MapVariantService(mapVariantService), m_BridgeService(bridgeService),
        m_BenchUIStore(benchUIStore), m_PresetService(presetService), m_LocalSpawnStore(localSpawnStore), m_CameraStore(cameraStore)
    {
    }

    auto TheaterUIService::Update() -> void
    {
        this->StepVideo();

        const std::uint64_t engineStarts{ m_MatchCycleStore.GetEngineStarts() };
        const std::uint64_t engineDestroys{ m_MatchCycleStore.GetEngineDestroys() };
        const bool isMatchRunning{ engineStarts > engineDestroys };

        // note: First and without a Play too: the map of the theater never reaches the next match (DA0544).
        this->UpdateMapNote(engineDestroys);
        this->UpdateElites();
        this->UpdateLaunchWait(engineStarts);

        // note: Before the step of this frame, so a Play that ended in the last one shows the bot again.
        this->UpdateBotHide(m_TheaterUIStore.GetPlay());

        if (!m_TheaterUIStore.GetPlay().IsRequested) this->StartWithEngine(engineStarts, isMatchRunning);

        TheaterPlay play{ m_TheaterUIStore.GetPlay() };
        const bool isLocalOut{ ShouldKeepLocalOut(TheaterLocalFacts{
            .IsOptionOn = m_TheaterUIStore.IsPlayerKeptOut(),
            .IsLaunchAwaited = m_LaunchWait.has_value(),
            .LaunchedStart = m_LaunchedStart,
            .RunningStart = isMatchRunning ? engineStarts : 0,
        }) };
        m_LocalSpawnStore.SetTheaterOn(isLocalOut);
        this->UpdateViewer(isLocalOut && isMatchRunning, isMatchRunning);
        if (!play.IsRequested) return;

        // note: Match N (the Nth start) is destroyed once the destroys reach N.
        const bool isMatchEnded{ play.MatchStart != 0 && engineDestroys >= play.MatchStart };

        if (play.Change && !isMatchEnded)
        {
            this->StepMapChange(play);
            m_TheaterUIStore.SetPlay(play);
            return;
        }

        const std::string config{ play.Config };
        const auto now{ steady_clock::now() };
        const bool isLaunchPending{ m_MatchConfigStore.IsLaunchRequested() };
        if (isLaunchPending) play.LastLaunchPending = now;

        // note: The match the runs were loaded on stays the one of the Play when its map changes.
        const bool isPlayMatch{ play.MatchStart != 0 && play.MatchStart == engineStarts };
        const bool isOnMap{ isPlayMatch || config.empty() || this->GetMapName() == config };
        const bool isMapNoted{ m_MapNote.MatchStart != 0 && m_MapNote.MatchStart == engineStarts };

        // A film is not loaded on another map, so it waits until the number of this one is known, but not forever.
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), m_TheaterUIStore.GetTraining()) };
        const auto tick{ m_TickStore.Acquire() };
        const bool isMapKnown{ !chosen || !IsMatchFile(chosen->IndexPath) || (tick && tick->MapId != 0) };
        if (isMapKnown || !isMatchRunning) play.MapNumberWait.reset();
        else if (!play.MapNumberWait) play.MapNumberWait = now;
        const bool isMapWaited{ play.MapNumberWait && duration<double>(now - *play.MapNumberWait).count() >= k_MapWaitSeconds };

        const TheaterFacts facts{
            .IsPlayRequested = true,
            .HasMapConfig = !config.empty(),
            .IsMatchRunning = isMatchRunning,
            .IsMatchOnMap = isMatchRunning && engineStarts > play.LeftStart && isOnMap,
            .IsLobbyOpen = m_MatchCycleStore.IsLobbyOpen(),
            .IsLaunchPending = isLaunchPending,
            .IsLeaveAsked = play.IsLeaveAsked,
            .LaunchTries = play.LaunchTries,
            .SecondsSinceStart = play.LaunchRequest ? std::optional{ duration<double>(now - play.LastLaunchPending).count() } : std::nullopt,
            .Runs = m_TheaterStore.GetStatus().State,
            .IsRunsAsked = play.IsRunsAsked,
            .IsDrawingGhosts = m_EntryInjectionStore.IsDrawingGhosts(),
            .IsMatchEnded = isMatchEnded,
            .IsMapReady = (isMapKnown || isMapWaited) && (!isMapNoted || IsRoundOfMap(m_MapNote.Round, this->ReadRound())),
        };

        const TheaterDecision decision{ DecideTheater(facts) };
        play.Decision = decision;

        switch (decision.Action)
        {
        case TheaterAction::Leave:
            m_MatchCycleStore.RequestLeave();
            play.IsLeaveAsked = true;
            break;
        case TheaterAction::Launch:
            if (!this->Launch(play, config)) play.Decision = TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::Launch };
            break;
        case TheaterAction::LoadRuns:
            // note: The match of the Play runs, so a second launch still waiting would start another one when it ends.
            this->WithdrawLaunch(play);
            this->LoadRuns(play.Map);
            play.IsRunsAsked = true;
            play.MatchStart = engineStarts;
            if (play.IsBotLaunched) m_LaunchedStart = engineStarts;
            break;
        case TheaterAction::DrawGhosts:
            m_EntryInjectionStore.SetDrawingGhosts(true);
            break;
        case TheaterAction::Stop:
            m_Log.Message("[TheaterUIService] INFO: The match of the Play ended, so the theater stops.");
            this->Stop(play.MatchStart);
            return;
        case TheaterAction::None:
        default:
            break;
        }

        m_TheaterUIStore.SetPlay(play);
    }

    auto TheaterUIService::Draw() -> void
    {
        this->DrawTraining();
        this->DrawPlay();
        this->DrawPlayback();
    }

    auto TheaterUIService::DrawTraining() -> void
    {
        ImGui::SeparatorText("Training");

        const std::span<char> folder{ m_TheaterUIStore.GetRunsFolderBuffer() };
        ImGui::InputText("Runs folder", folder.data(), folder.size());
        if (ImGui::IsItemDeactivatedAfterEdit()) m_TheaterUIStore.SetTrainingsListed(false);
        StatusGuiService::ShowTooltip("The runs folder of the Agent folder of the repo, with one folder per training. A training is listed when its folder has a .gidx "
            "(made with: python -m artemis.theater.index runs\\<name>, from the Agent folder). Saved.");

        if (!m_TheaterUIStore.IsTrainingsListed())
        {
            m_TheaterUIStore.SetTrainings(this->ListRecordings());
            m_TheaterUIStore.SetTrainingsListed(true);
        }

        const std::vector<TheaterTraining>& trainings{ m_TheaterUIStore.GetTrainings() };
        const std::string training{ m_TheaterUIStore.GetTraining() };
        const bool isPlaying{ m_TheaterUIStore.GetPlay().IsRequested };

        {
            DisabledScope playing{ isPlaying, k_PlayingReason };

            const std::string preview{ training.empty() ? std::string{ "(none)" } : training };
            if (ImGui::BeginCombo("Training", preview.c_str()))
            {
                for (const TheaterTraining& entry : trainings)
                {
                    if (ImGui::Selectable(entry.Name.c_str(), entry.Name == training)) m_TheaterUIStore.SetTraining(entry.Name);
                }

                ImGui::EndCombo();
            }
            playing.Tooltip("The trainings of the runs folder, then the films this PC has the match (.gmatch) and the poses (.gpose) of. Saved.");

            ImGui::SameLine();
            if (ImGui::Button("Refresh")) m_TheaterUIStore.SetTrainingsListed(false);
            StatusGuiService::ShowTooltip("Reads the folders again, for a training, a film or a map made meanwhile.");

            if (!training.empty() && !FindTraining(trainings, training)) ImGui::TextDisabled("%s is no longer in its folder.", training.c_str());
            if (trainings.empty()) ImGui::TextDisabled("No training in the runs folder, and no film with its poses on this PC.");
        }

        {
            const TheaterTraining* chosen{ FindTraining(trainings, training) };
            const std::string runsMapVariant{ chosen ? this->FindRunsMapVariant(*chosen) : std::string{} };
            const std::vector<std::string>& configNames{ m_TheaterUIStore.GetConfigNames() };
            const bool isFilm{ chosen && IsMatchFile(chosen->IndexPath) };
            const bool isRunsConfig{ !runsMapVariant.empty() && std::ranges::find(configNames, runsMapVariant) != configNames.end() };
            const std::vector<RunsMap> runsMaps{ chosen ? this->FindRunsMaps(*chosen) : std::vector<RunsMap>{} };
            if (isFilm)
            {
                this->DrawFilmMap(training, runsMapVariant);
                return;
            }

            if (runsMaps.size() > 1)
            {
                this->DrawRunsMap(training, runsMaps, runsMapVariant);

                if (!isRunsConfig) ImGui::TextDisabled("No recorded configuration is named %s: start a match on it, then Play.", runsMapVariant.c_str());
            }
            else if (isRunsConfig)
            {
                DisabledScope playing{ isPlaying, k_PlayingReason };
                ImGui::Text("Map: %s", runsMapVariant.c_str());
                playing.Tooltip("The map the runs were recorded on. Play leaves another match and launches the recorded configuration of that name from the "
                    "custom games lobby.");
            }
            else
            {
                if (!runsMapVariant.empty()) ImGui::TextDisabled("The runs were recorded on %s, and no recorded configuration has that name.", runsMapVariant.c_str());

                DisabledScope playing{ isPlaying, k_PlayingReason };
                this->DrawConfigCombo(training);
                playing.Tooltip("Only for runs recorded before the recorder saved the map name, or on a map no recorded configuration is named as: the "
                    "recorded configuration the match of this training is launched with. Play leaves another match and launches this one from the custom "
                    "games lobby. (the match that runs now): nothing is launched. Saved for each training.");
            }
        }

        if (!ImGui::TreeNode("Runs filter")) return;

        TheaterLoadRequest request{ m_TheaterUIStore.GetRequest() };
        bool isChanged{ false };

        const std::array<const char*, 3> outcomes{ "any", "took a flag", "captured" };
        int outcome{ static_cast<int>(request.Outcome) };
        if (ImGui::Combo("Outcome", &outcome, outcomes.data(), static_cast<int>(outcomes.size())))
        {
            request.Outcome = static_cast<RunOutcome>(outcome);
            isChanged = true;
        }

        int best{ static_cast<int>(request.Best) };
        if (ImGui::SliderInt("Best runs", &best, 1, static_cast<int>(k_MaxGhostRuns), "%d", ImGuiSliderFlags_AlwaysClamp))
        {
            request.Best = static_cast<std::uint32_t>(best);
            isChanged = true;
        }
        StatusGuiService::ShowTooltip("The best this many runs by return, after the outcome and the updates. Ctrl+click to type a number (up to the most ghosts drawn at "
            "once). A load whose poses do not fit in half of the memory is refused and says how many runs would.");
        ImGui::SameLine();
        if (ImGui::Button("All"))
        {
            request.Best = k_MaxGhostRuns;
            isChanged = true;
        }
        StatusGuiService::ShowTooltip("Every run of the filter, up to the most ghosts drawn at once (4096), best first.");

        std::array<int, 2> updates{ static_cast<int>(request.FirstUpdate), static_cast<int>(request.LastUpdate) };
        if (ImGui::InputInt2("Updates (0 = no limit)", updates.data()))
        {
            request.FirstUpdate = static_cast<std::uint64_t>((std::max)(updates[0], 0));
            request.LastUpdate = static_cast<std::uint64_t>((std::max)(updates[1], 0));
            isChanged = true;
        }

        ImGui::TextDisabled("A change applies at the next Play.");
        if (isChanged) m_TheaterUIStore.SetRequest(request);

        ImGui::TreePop();
    }

    auto TheaterUIService::ListRecordings() const -> std::vector<TheaterTraining>
    {
        std::vector<TheaterTraining> recordings{ ListTrainings(std::filesystem::path{ m_TheaterUIStore.GetRunsFolder() }) };
        const std::filesystem::path storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty()) return recordings;

        for (const std::filesystem::path& film : ListFilms(storage / k_MatchesFolderName, storage / k_PosesFolderName))
        {
            recordings.push_back(TheaterTraining{ .Name = film.filename().string(), .IndexPath = film });
        }

        return recordings;
    }

    auto TheaterUIService::DrawConfigCombo(const std::string& training) -> void
    {
        const std::string config{ m_TheaterUIStore.GetMapConfig(training) };
        const bool isRunning{ config.empty() || config == k_RunningMatchConfig };
        const bool isComboOpen{ ImGui::BeginCombo("Map", isRunning ? k_NoConfigLabel : config.c_str()) };

        // The folder is read each time the list opens, as the Simulation tab does.
        if (isComboOpen && !m_TheaterUIStore.IsConfigComboOpen()) m_TheaterUIStore.SetConfigNames(m_MatchConfigService.ListConfigs());
        m_TheaterUIStore.SetConfigComboOpen(isComboOpen);

        if (isComboOpen)
        {
            if (ImGui::Selectable(k_NoConfigLabel, isRunning)) m_TheaterUIStore.SetMapConfig(training, std::string{ k_RunningMatchConfig });

            for (const std::string& name : m_TheaterUIStore.GetConfigNames())
            {
                if (ImGui::Selectable(name.c_str(), name == config)) m_TheaterUIStore.SetMapConfig(training, name);
            }

            ImGui::EndCombo();
        }
    }

    auto TheaterUIService::DrawFilmMap(const std::string& training, const std::string& mapVariant) -> void
    {
        ImGui::TextDisabled("A film played on %s.", mapVariant.empty() ? "a map without name" : mapVariant.c_str());
        if (const std::string config{ m_TheaterUIStore.GetMapConfig(training) }; config.empty() || config == k_RunningMatchConfig)
        {
            ImGui::TextWrapped("No configuration is chosen, so the film plays on the match that runs. If none has its map, make one from the film in the Simulation tab, then Refresh.");
        }

        DisabledScope playing{ m_TheaterUIStore.GetPlay().IsRequested, k_PlayingReason };
        this->DrawConfigCombo(training);
        playing.Tooltip("The recorded configuration the film is played on. The one made from the film without movable objects is chosen by itself, because the "
            "vehicles, the weapons and the flags come from the film. A model with no copy on disk yet is not drawn there: play the film once on the "
            "configuration with every object, which leaves the copies. Saved for each film.");
    }

    auto TheaterUIService::DrawRunsMap(const std::string& training, const std::vector<RunsMap>& runsMaps, const std::string& chosen) -> void
    {
        const TheaterPlay& play{ m_TheaterUIStore.GetPlay() };
        const bool isPlaying{ play.IsRequested };
        const bool isRuled{ isPlaying && this->IsMatchRuled() };
        const bool isWaiting{ isPlaying && play.MatchStart == 0 };

        // note: The choice is taken after the combo is drawn.
        std::string picked{};
        {
            DisabledScope busy{ isRuled || isWaiting, isRuled ? "A Python client or a bench scenario rules the match: the theater does not change its map."
                                                              : "Wait for the match of the Play, or stop first." };

            if (ImGui::BeginCombo("Runs map", chosen.c_str()))
            {
                const std::vector<std::string>& configs{ m_TheaterUIStore.GetConfigNames() };

                for (const RunsMap& map : runsMaps)
                {
                    // The change reads the map from its recorded configuration.
                    const bool isMissing{ isPlaying && std::ranges::find(configs, map.Name) == configs.end() };
                    const std::string label{ std::format("{} ({} runs){}", map.Name, map.Runs, isMissing ? ", no recorded configuration" : "") };
                    if (ImGui::Selectable(label.c_str(), map.Name == chosen, isMissing ? ImGuiSelectableFlags_Disabled : ImGuiSelectableFlags_None)) picked = map.Name;
                }

                ImGui::EndCombo();
            }
            busy.Tooltip("The training changed the map between rounds. Play launches the recorded configuration of this map and shows only the runs played on it. "
                "While it plays, another map ends the round and the match goes on with it, without the lobby. Saved for each training.");
        }

        if (picked.empty()) return;

        m_TheaterUIStore.SetMapConfig(training, picked);
        if (isPlaying) this->ChangeMap(picked);
    }

    auto TheaterUIService::DrawPlay() -> void
    {
        ImGui::SeparatorText("Play");

        const TheaterPlay& play{ m_TheaterUIStore.GetPlay() };
        const std::string training{ m_TheaterUIStore.GetTraining() };
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), training) };

        bool isStartWithEngine{ m_TheaterUIStore.IsStartWithEngine() };
        if (ImGui::Checkbox("Start when game engine starts", &isStartWithEngine)) m_TheaterUIStore.SetStartWithEngine(isStartWithEngine);
        StatusGuiService::ShowTooltip("Every match that starts on the map of the runs plays the runs of the training by itself, as Auto-play on match start does "
            "for the director. It never leaves or launches a match. Stop leaves the match that runs alone. Saved.");

        bool isPlayerKeptOut{ m_TheaterUIStore.IsPlayerKeptOut() };
        if (ImGui::Checkbox("Keep my player out", &isPlayerKeptOut)) m_TheaterUIStore.SetPlayerKeptOut(isPlayerKeptOut);
        StatusGuiService::ShowTooltip("Your player does not spawn in the match Play launches, until it ends, and the Viewer is made active in it, for the frame is black without his "
            "camera. Untick it to come in. In a match you started yourself "
            "nothing changes. Saved.");

        if (!play.IsRequested)
        {
            DisabledScope none{ chosen == nullptr, "Pick a training of the runs folder first." };
            if (ImGui::Button("Play")) this->Play();
            none.Tooltip("Leaves the match that runs, launches the one of the training with a bot, loads the runs and draws one ghost per run as objects of "
                "the engine. The bot gives the engine the models of a spartan the first time, and is hidden once the ghosts have them. It goes on with the menu "
                "closed and ends with the match.");

            if (isStartWithEngine && chosen)
            {
                const std::string map{ IsMatchFile(chosen->IndexPath) ? m_TheaterUIStore.GetMapConfig(training) : this->FindRunsMapVariant(*chosen) };
                const bool isWithoutMap{ IsMatchFile(chosen->IndexPath) && (map.empty() || map == k_RunningMatchConfig) };
                ImGui::SameLine();
                if (isWithoutMap) ImGui::TextDisabled("does not start by itself: choose a configuration");
                else ImGui::TextDisabled("starts with the next match on %s", map.empty() ? "any map" : map.c_str());
            }
            return;
        }

        if (ImGui::Button("Stop")) this->Stop(m_MatchCycleStore.GetEngineStarts());
        StatusGuiService::ShowTooltip("Unloads the runs and stops drawing the ghosts. The templates of the models stay for the next Play on this map. The Play also "
            "stops by itself when its match ends.");

        const TheaterDecision& decision{ play.Decision };
        const std::string_view step{ DescribeTheaterStep(decision.Step) };
        ImGui::SameLine();
        ImGui::TextDisabled("%.*s", static_cast<int>(step.size()), step.data());

        if (play.IsElites) ImGui::TextDisabled("this match has Elites, once, to take their model");
        else if (m_BipedMissing.contains(play.Config) && !m_EliteTried.contains(play.Config))
        {
            ImGui::TextWrapped("A player of the film has no model here yet. Leave the match and press Play again: it starts once with Elites and takes it.");
        }

        if (play.Change && decision.Step != TheaterStep::Failed)
        {
            const bool isPaused{ duration<double>(steady_clock::now() - play.Change->LastAdvance).count() > k_PausedSeconds };
            ImGui::TextDisabled("to %s%s", play.Change->Map.c_str(), isPaused ? " (the game is paused: this waits for it)" : "");
        }

        switch (decision.Failure)
        {
        case TheaterFailure::Launch:
        {
            const std::string last{ m_MatchConfigStore.GetLastLaunch() };
            ImGui::TextDisabled("The match of the training did not launch: %s", last.empty() ? "the configuration cannot be read." : last.c_str());
            break;
        }
        case TheaterFailure::Runs:
        {
            const TheaterStatus status{ m_TheaterStore.GetStatus() };
            ImGui::TextDisabled("The runs did not load: %s", status.Message.c_str());
            break;
        }
        case TheaterFailure::None:
            break;
        default:
        {
            const std::string_view reason{ DescribeMapFailure(decision.Failure) };
            const std::string detail{ play.Change && !play.Change->Reason.empty() ? std::format(": {}", play.Change->Reason) : std::string{} };
            ImGui::TextWrapped("The map did not change to %s: %.*s%s.", play.Change ? play.Change->Map.c_str() : "", static_cast<int>(reason.size()), reason.data(), detail.c_str());
            break;
        }
        }

        if (decision.Step == TheaterStep::Failed)
        {
            const bool isMapFailure{ play.Change.has_value() };
            const bool isTryAgain{ ImGui::Button("Try again") };
            StatusGuiService::ShowTooltip("Counts the launches again from 0 and goes on from where it stopped.");

            bool isLeave{ false };
            if (isMapFailure)
            {
                ImGui::SameLine();
                DisabledScope ruled{ this->IsMatchRuled(), "A Python client or a bench scenario rules the match." };
                isLeave = ImGui::Button("Leave and launch");
                ruled.Tooltip("Leaves the match that runs and launches the recorded configuration of the map from the custom games lobby.");
            }

            // note: Last, because both replace the Play drawn here.
            if (isTryAgain) this->Retry();
            else if (isLeave) this->LeaveAndLaunch();
        }
    }

    auto TheaterUIService::DrawVideo() -> void
    {
        const TheaterControls controls{ m_TheaterStore.GetControls() };
        if (controls.VideoSeconds <= 0.0f)
        {
            const DisabledScope measuring{ m_TheaterStore.GetPlayback().MeasurementSteps > 0, "Stop the measurement first." };
            if (ImGui::Button("Play the video"))
            {
                m_VideoRateBefore = controls.VideoRate;
                // note: The film waits at its start with its poses in memory. The switches of the loop and the speed stay as they are for later.
                m_TheaterStore.ChangeControls([seconds = m_VideoSeconds](TheaterControls& each) {
                    each.VideoSeconds = seconds;
                    each.VideoRate = k_VideoRate;
                    each.IsPaused = true;
                    each.IsShowGhosts = true;
                });
                m_TheaterStore.RequestSeek(0.0);
                m_VideoStart = steady_clock::now() + k_VideoWait;
                m_VideoWent.reset();
                m_VideoTook.reset();
            }
            measuring.Tooltip("The whole match in a video of this length, frame by frame: fast where little happens and slow in its best plays. It starts after a few seconds, so "
                "the panel can be closed and the recording started, and at the end its last image stays and the map of its time, "
                "for the music, is written next to the .gmatch (.timeline.json). Use it with the layer Match recap and the top-down shot.");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
            ImGui::SliderFloat("Video length", &m_VideoSeconds, k_MinVideoSeconds, k_MaxVideoSeconds, "%.0f s", ImGuiSliderFlags_AlwaysClamp);
            return;
        }

        if (ImGui::Button("Stop the video"))
        {
            m_TheaterStore.ChangeControls([this](TheaterControls& each) { this->LeaveVideo(each); });
            m_VideoStart.reset();
        }
        ImGui::SameLine();

        const TheaterPlayback playback{ m_TheaterStore.GetPlayback() };
        if (playback.IsWaitingForPlan) ImGui::TextDisabled("reading the match");
        else if (m_VideoStart) ImGui::TextDisabled("%.1f s long, starts in %.0f s", playback.VideoLength, std::ceil(duration<double>(*m_VideoStart - steady_clock::now()).count()));
        else if (m_VideoTook) ImGui::TextDisabled("over, %.1f s of recording with its last image", duration<double>(*m_VideoTook).count() + k_VideoClosingSeconds);
        else ImGui::TextDisabled("%.1f of %.1f s", playback.VideoSeconds, playback.VideoLength);

        if (playback.VideoLength > static_cast<double>(controls.VideoSeconds) + k_VideoLengthSlack)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "longer than asked: a film goes at x%.0f at most", k_MaxFilmSpeed);
        }
    }

    auto TheaterUIService::LeaveVideo(TheaterControls& controls) const -> void
    {
        if (controls.VideoSeconds <= 0.0f) return;

        controls.VideoSeconds = 0.0f;
        controls.VideoRate = m_VideoRateBefore;
        // A video that had not started had the film paused.
        if (m_VideoStart) controls.IsPaused = false;
    }

    auto TheaterUIService::StepVideo() -> void
    {
        const auto now{ steady_clock::now() };
        if (m_VideoWent && !m_VideoTook)
        {
            const TheaterPlayback playback{ m_TheaterStore.GetPlayback() };
            if (playback.Length > 0.0 && playback.Seconds >= playback.Length) m_VideoTook = now - *m_VideoWent;
        }
        if (!m_VideoStart || now < *m_VideoStart) return;

        m_VideoStart.reset();
        m_VideoWent = now;
        m_VideoTook.reset();
        m_TheaterStore.ChangeControls([](TheaterControls& each) {
            if (each.VideoSeconds > 0.0f) each.IsPaused = false;
        });
    }

    auto TheaterUIService::DrawPlayback() -> void
    {
        const TheaterStatus status{ m_TheaterStore.GetStatus() };
        if (status.State != TheaterLoadState::Loaded) return;

        ImGui::SeparatorText("Playback");
        if (m_TheaterStore.GetHold()) ImGui::TextDisabled("the director has the clock: these switches rule again when it stops (F7)");

        TheaterControls controls{ m_TheaterStore.GetControls() };
        if (ImGui::Checkbox("Pause", &controls.IsPaused)) m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.IsPaused = controls.IsPaused; });
        ImGui::SameLine();
        if (ImGui::Checkbox("Loop", &controls.IsLoop)) m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.IsLoop = controls.IsLoop; });
        ImGui::SameLine();
        if (ImGui::Checkbox("Real time", &controls.IsRealTime)) m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.IsRealTime = controls.IsRealTime; });
        StatusGuiService::ShowTooltip("Each run starts when it started in the training: the game processes side by side, the matches of each one after the other. "
            "Off: every run starts at 0.");
        ImGui::SameLine();
        if (ImGui::Checkbox("Ghosts", &controls.IsShowGhosts)) m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.IsShowGhosts = controls.IsShowGhosts; });
        StatusGuiService::ShowTooltip("Off: the runs keep playing and no ghost is drawn. Play turns it on.");
        // A film goes much faster than a training. The speed of a film left for a training reads as the one it plays at.
        const bool isFilm{ status.Summary.Film.has_value() };
        const float maxSpeed{ isFilm ? k_MaxFilmSpeed : k_MaxSpeed };
        controls.Speed = (std::min)(controls.Speed, maxSpeed);
        if (ImGui::SliderFloat("Speed", &controls.Speed, k_MinSpeed, maxSpeed, "%.2fx", isFilm ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None))
        {
            m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.Speed = controls.Speed; });
        }
        if (isFilm)
        {
            bool isFrameByFrame{ controls.VideoRate != 0 };
            if (ImGui::Checkbox("Frame by frame", &isFrameByFrame))
            {
                m_TheaterStore.ChangeControls([isFrameByFrame](TheaterControls& each) { each.VideoRate = isFrameByFrame ? k_VideoRate : 0; });
            }
            StatusGuiService::ShowTooltip("To record a video at 60 images per second: each image of the game moves the film by one image of the video, however long it took, and waits for its "
                "players. A faster game shows each image more than once. A slower one makes the film slower too, and the video longer. Cap the game at 60 images per second to record: at "
                "75, 90 or 144 the recorder misses some.");
        }

        if (isFilm) this->DrawVideo();

        const TheaterPlayback playback{ m_TheaterStore.GetPlayback() };
        std::array<int, 2> updates{ static_cast<int>(controls.Updates.First), static_cast<int>(controls.Updates.Last) };
        if (ImGui::InputInt2("Updates shown (0 = no limit)", updates.data()))
        {
            m_TheaterStore.ChangeControls([&updates](TheaterControls& each) {
                each.Updates = UpdateRange{ .First = static_cast<std::uint64_t>((std::max)(updates[0], 0)), .Last = static_cast<std::uint64_t>((std::max)(updates[1], 0)) };
            });
        }
        StatusGuiService::ShowTooltip("Of the runs loaded, only the ones of these updates play and are drawn, with no new load. The clock keeps the length of all of them. "
            "Play sets it to every update.");
        const std::size_t loadedRuns{ status.Summary.Runs.size() };
        if (playback.Hidden != 0 && playback.Hidden >= loadedRuns)
        {
            const auto [first, last]{ std::ranges::minmax(status.Summary.Runs | std::views::transform(&TheaterRunInfo::Update)) };
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "no run loaded is of those updates (they go from %llu to %llu)", first, last);
        }

        // The length goes in the format of the slider, so the slider reads "12.3 of 95.0 s".
        const std::string timeFormat{ std::format("%.1f of {:.1f} s", playback.Length) };
        float seconds{ static_cast<float>(playback.Seconds) };
        if (ImGui::SliderFloat("Time", &seconds, 0.0f, static_cast<float>(playback.Length), timeFormat.c_str())) m_TheaterStore.RequestSeek(seconds);
        StatusGuiService::ShowTooltip("The clock of the runs. It moves while the game advances its ticks: it waits on the loading screen and in a pause. Ctrl+click to "
            "type a time.");

        const auto& summary{ status.Summary };
        if (playback.IsWaitingForGame) ImGui::TextDisabled("waiting for the game: the clock moves from the first tick of the match");
        if (playback.Pending != 0)
        {
            const std::uint32_t inTime{ playback.Playing + playback.Missing + playback.Pending };
            ImGui::TextDisabled("waiting for poses: %u runs (poses ready %u / %u)", playback.Pending, inTime - playback.Pending, inTime);
            StatusGuiService::ShowTooltip("The poses of a run are read from the .gpose in blocks while it plays. The clock waits until every run that plays has the "
                "block of the clock in memory, so a video never shows a ghost missing.");
        }
        ImGui::TextDisabled("%zu runs of %s: %u playing, %u not started yet, %u ended, %u of other updates", summary.Runs.size(), summary.TrainingName.c_str(),
            playback.Playing, playback.Waiting, playback.Ended, playback.Hidden);
        if (!summary.DroppedMapVariant.empty())
        {
            ImGui::TextDisabled("no run has the map variant of the game (%s), so every run is shown", summary.DroppedMapVariant.c_str());
        }

        if (ImGui::TreeNode("Details"))
        {
            ImGui::TextDisabled("runs: %u in a hole of the recording, %zu left out by the filter, %zu without poses, %zu on another map variant", playback.Missing,
                summary.Filtered, summary.WithoutPoses, summary.OtherMapVariant);
            ImGui::TextDisabled("poses in memory: %.0f MB, blocks waiting or being decoded: %u, decoded: %.1f blocks/s", static_cast<double>(playback.PoseBytes) / 1048576.0,
                playback.BlocksWanted, static_cast<double>(playback.BlocksPerSecond));
            StatusGuiService::ShowTooltip("The window of each run: the block of its clock and the next one. At x1 the night of 2876 runs asks about 39 blocks per "
                "second: if the clock waits at a higher speed, the workers (a quarter of the cores) do not keep up.");

            const EntryInjectionStatus ghosts{ m_EntryInjectionStore.GetStatus() };
            ImGui::TextDisabled("ghosts: %u with %u objects, %u objects drawn in a pass, %u objects without a template", ghosts.TheaterGhosts, ghosts.TheaterObjects,
                ghosts.TheaterObjectsDrawn, ghosts.ObjectsWithoutTemplate);
            StatusGuiService::ShowTooltip("The ghosts as objects of the engine (the Render entries part of the Viewer tab has the details). An object without a "
                "template is drawn with the datum of its model saved on disk, when there is one. Its template is taken the first time an object of that model is "
                "in view.");

            ImGui::TreePop();
        }

        if (ImGui::TreeNode("Performance test"))
        {
            int copies{ static_cast<int>(controls.Copies) };
            if (ImGui::SliderInt("Copies of the runs", &copies, 1, static_cast<int>(k_MaxCopies)))
            {
                controls.Copies = static_cast<std::uint32_t>(copies);
                m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.Copies = controls.Copies; });
            }
            StatusGuiService::ShowTooltip("Draws the runs this many times, each copy moved on a grid around the runs as recorded, to measure many ghosts. With the "
                "32 runs of a training: 16 copies are 512 ghosts, 64 are 2048 and 128 are 4096. Ctrl+click to type a number. Not saved.");

            if (ImGui::SliderFloat("Copy spacing", &controls.CopySpacing, k_MinCopySpacing, k_MaxCopySpacing, "%.1f wu", ImGuiSliderFlags_Logarithmic))
            {
                m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.CopySpacing = controls.CopySpacing; });
            }
            StatusGuiService::ShowTooltip("The world units between two copies. Small keeps every copy of a run in view, large spreads them over the map so the "
                "culling leaves the ones out of view.");

            const EntryInjectionStatus ghosts{ m_EntryInjectionStore.GetStatus() };
            const auto& average{ ghosts.Averages };
            ImGui::TextDisabled("%u ghosts made in %.0f us", playback.Ghosts, playback.MakeMicroseconds);
            ImGui::TextDisabled("per frame over the last second: frame %.2f ms, datums %.2f ms, engine preparation %.2f ms, draw %.2f ms", average.FrameMilliseconds,
                average.DatumMilliseconds, average.EngineMilliseconds, average.DrawMilliseconds);
            ImGui::TextDisabled("%.0f objects built by the engine, %u refused, %u not visible, %u waiting for the queue, %.0f model renders",
                average.BuiltObjects, ghosts.RefusedObjects, ghosts.HiddenObjects, ghosts.WaitingObjects, average.ModelCalls);
            StatusGuiService::ShowTooltip("The Render entries part of the Viewer tab has the switches of the ghosts: the shared palette slot, the passes, the "
                "culling and the log of these times.");

            ImGui::SeparatorText("Measurement");
            TheaterMeasureInput& measure{ m_TheaterUIStore.GetMeasureInput() };
            const bool isMeasuring{ playback.MeasurementSteps > 0 };
            const bool isVideo{ isFilm && controls.VideoSeconds > 0.0f };
            if (isFilm && !isMeasuring)
            {
                const DisabledScope playing{ isVideo, "Stop the video first." };
                if (ImGui::Button("Measure film speeds"))
                {
                    m_EntryInjectionStore.SetLoggingTimings(true);
                    m_TheaterStore.RequestMeasurement(TheaterMeasurement{
                        .Speeds = std::vector<TheaterSpeedStep>{ k_FilmSpeedSteps.begin(), k_FilmSpeedSteps.end() },
                        .SettleSeconds = measure.SettleSeconds,
                        .HoldSeconds = measure.HoldSeconds,
                    });
                }
                playing.Tooltip("Plays the start of the film at x50, x100 and x200, first with the real time and then frame by frame, with the camera where it is, and writes "
                    "to the log what each one gave: read it with python Tools/read_timings.py and the log file. The speed goes back to the one of now.");
            }
            {
                const DisabledScope running{ isMeasuring, "Stop the measurement first to change it." };
                ImGui::InputText("Ghost counts", measure.Ghosts.data(), measure.Ghosts.size());
                running.Tooltip("The numbers of ghosts to measure, one step each, in order, separated by spaces. Each step sets the copies that come closest to "
                    "the number with the runs loaded.");
                ImGui::InputText("Label", measure.Label.data(), measure.Label.size());
                running.Tooltip("A name written with each step in the log, like far or near, to tell the measurements apart.");
                ImGui::SliderFloat("Settle", &measure.SettleSeconds, 1.0f, 10.0f, "%.1f s");
                running.Tooltip("The seconds each step waits after its copies change before measuring, so the times are not those of the change.");
                ImGui::SliderFloat("Hold", &measure.HoldSeconds, 2.0f, 30.0f, "%.1f s");
                running.Tooltip("The seconds each step is measured. The log writes the times every second.");

            }

            if (!isMeasuring)
            {
                if (ImGui::Button("Measure"))
                {
                    m_EntryInjectionStore.SetLoggingTimings(true);
                    m_TheaterStore.RequestMeasurement(TheaterMeasurement{
                        .Ghosts = ParseGhostCounts(measure.Ghosts.data()),
                        .SettleSeconds = measure.SettleSeconds,
                        .HoldSeconds = measure.HoldSeconds,
                        .Label = std::string{ measure.Label.data() },
                    });
                }
                StatusGuiService::ShowTooltip("Turns on the log of the times and goes through the ghost counts with the camera where it is. Everything the "
                    "measurement needs goes to the log: read it with python Tools/read_timings.py and the log file.");
            }
            else
            {
                if (ImGui::Button("Stop measurement")) m_TheaterStore.RequestMeasurementStop();
                ImGui::SameLine();
                ImGui::TextDisabled("step %zu of %zu, %s", playback.MeasurementStep + 1, playback.MeasurementSteps,
                    playback.StepPhase == MeasurementPhase::Settling ? "settling" : "measuring");
            }

            ImGui::TreePop();

        }

        if (!ImGui::TreeNode("Runs")) return;

        for (const TheaterRunInfo& run : summary.Runs)
        {
            ImGui::TextDisabled("episode %llu, update %llu: return %.2f%s%s, starts at %.1f s, %.1f s long%s", static_cast<unsigned long long>(run.Episode),
                static_cast<unsigned long long>(run.Update), run.Return, run.Took ? ", took" : "", run.Captured ? ", captured" : "", run.StartSeconds, run.Seconds,
                run.IsComplete ? "" : ", incomplete");
        }

        ImGui::TreePop();
    }

    auto TheaterUIService::Play() -> void
    {
        const std::string training{ m_TheaterUIStore.GetTraining() };
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), training) };
        const std::string runsMapVariant{ chosen ? this->FindRunsMapVariant(*chosen) : std::string{} };
        const std::vector<std::string> configs{ m_MatchConfigService.ListConfigs() };

        // note: A map played on a film may be named as a configuration that is not of it, so the one chosen for the film rules.
        const bool isFilm{ chosen && IsMatchFile(chosen->IndexPath) };
        std::string config{ ChooseMapConfig(m_TheaterUIStore.GetMapConfig(training), isFilm ? std::string{} : runsMapVariant, configs) };

        // note: The map chosen among the runs may have no recorded configuration: then the match the user starts on it is played.
        if (!isFilm && config == runsMapVariant && std::ranges::find(configs, config) == configs.end()) config.clear();

        this->BeginPlay(std::move(config));
    }

    auto TheaterUIService::BeginPlay(std::string config) -> void
    {
        m_TheaterStore.RequestUnload();

        m_TheaterStore.ChangeControls([this](TheaterControls& controls) {
            controls.IsShowGhosts = true;
            controls.Updates = {};
            this->LeaveVideo(controls);
        });
        m_VideoStart.reset();

        const std::string training{ m_TheaterUIStore.GetTraining() };
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), training) };
        const std::string runsMapVariant{ chosen ? this->FindRunsMapVariant(*chosen) : std::string{} };
        m_Log.Message("[TheaterUIService] INFO: Play {} on {} (runs recorded on {}).", training, config.empty() ? std::string{ "the match that runs now" } : config,
            runsMapVariant.empty() ? std::string{ "an unknown map" } : runsMapVariant);

        // note: A match an earlier Play launched has its bot still, which is hidden again. One the user started has none.
        const std::uint64_t engineStarts{ m_MatchCycleStore.GetEngineStarts() };
        const bool isBotThere{ m_LaunchedStart != 0 && m_LaunchedStart == engineStarts && engineStarts > m_MatchCycleStore.GetEngineDestroys() };
        m_TheaterUIStore.SetPlay(TheaterPlay{ .IsRequested = true, .IsBotLaunched = isBotThere, .Config = std::move(config) });
    }

    auto TheaterUIService::StartWithEngine(std::uint64_t engineStarts, bool isMatchRunning) -> void
    {
        // Cheap checks first: the map variant of the runs is read from disk the first time.
        if (!m_TheaterUIStore.IsStartWithEngine() || !isMatchRunning || engineStarts == m_TheaterUIStore.GetHandledStart()) return;

        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), m_TheaterUIStore.GetTraining()) };
        // note: The map of a film is the one of its configuration, which is not named as the map variant.
        const bool isFilm{ chosen && IsMatchFile(chosen->IndexPath) };
        const std::string runsMap{ chosen ? ChooseRunsMap(this->FindRunsMaps(*chosen), m_DirectorStore.GetMapName()) : std::string{} };
        const std::string filmMap{ isFilm ? m_TheaterUIStore.GetMapConfig(chosen->Name) : std::string{} };
        const TheaterAutoStartFacts facts{
            .IsOptionOn = true,
            .HasTraining = chosen != nullptr && (!isFilm || (!filmMap.empty() && filmMap != k_RunningMatchConfig)),
            .IsMatchRunning = true,
            .EngineStarts = engineStarts,
            .HandledStart = m_TheaterUIStore.GetHandledStart(),
            .IsGameMapKnown = m_DirectorStore.GetMatchId() == engineStarts,
            // note: A match on any map of the runs starts them: the load keeps the runs of the map of the game.
            .RunsMapVariant = isFilm ? filmMap : runsMap,
            .GameMapVariant = m_DirectorStore.GetMapName(),
        };

        if (!ShouldStartWithEngine(facts)) return;

        // note: The match that runs is played, never left or launched: the option follows the matches, Play chooses one.
        m_TheaterUIStore.SetHandledStart(engineStarts);
        m_Log.Message("[TheaterUIService] INFO: A match started on {}: the theater starts with it.", facts.GameMapVariant.empty() ? std::string{ "a map without name" } :
            facts.GameMapVariant);
        this->BeginPlay({});
    }

    auto TheaterUIService::Stop(std::uint64_t handledStart) -> void
    {
        m_TheaterStore.RequestUnload();
        m_EntryInjectionStore.SetDrawingGhosts(false);
        this->WithdrawLaunch(m_TheaterUIStore.GetPlay());
        m_TheaterUIStore.SetPlay(TheaterPlay{});
        m_TheaterUIStore.SetHandledStart(handledStart);
    }

    auto TheaterUIService::UpdateLaunchWait(std::uint64_t engineStarts) -> void
    {
        if (!m_LaunchWait) return;

        const auto now{ steady_clock::now() };
        // note: While the Play waits for its match it decides how long, and launches again. The wait ends by itself only without it.
        const TheaterPlay& play{ m_TheaterUIStore.GetPlay() };
        if (play.IsRequested && play.IsBotLaunched && play.MatchStart == 0 && play.Decision.Step != TheaterStep::Failed) m_LaunchWait->LastPending = now;

        const TheaterLaunchState state{ StepLaunchWait(*m_LaunchWait, engineStarts, now) };
        if (state == TheaterLaunchState::Waiting) return;

        m_LaunchWait.reset();
        if (state == TheaterLaunchState::Started) m_LaunchedStart = engineStarts;
    }

    auto TheaterUIService::UpdateViewer(bool isLocalOut, bool isMatchRunning) -> void
    {
        const bool wasLocalOut{ std::exchange(m_IsLocalOut, isLocalOut) };
        if (isLocalOut && !wasLocalOut && !m_CameraStore.IsActive())
        {
            m_CameraStore.SetActive(true);
            m_IsViewerActivated = true;
        }

        // note: Not when the option is turned off: he has no camera until he spawns.
        if (isMatchRunning || !m_IsViewerActivated) return;

        m_CameraStore.SetActive(false);
        m_IsViewerActivated = false;
    }

    auto TheaterUIService::WithdrawLaunch(const TheaterPlay& play) -> void
    {
        // note: A launch MCC took already goes on, and its match is still the one of the theater.
        if (play.LaunchRequest && m_MatchConfigService.CancelLaunch(*play.LaunchRequest)) m_LaunchWait.reset();
    }

    auto TheaterUIService::ChangeMap(const std::string& map) -> void
    {
        TheaterPlay play{ m_TheaterUIStore.GetPlay() };
        if (!play.IsRequested) return;

        const bool isSame{ play.Change ? play.Change->Map == map && play.Change->Failure == TheaterFailure::None
                                       : this->GetMapName() == map && (play.Map.empty() || play.Map == map) };
        if (isSame) return;

        const bool isNew{ !play.Change || play.Change->Failure != TheaterFailure::None };
        if (isNew) play.Change = TheaterMapChange{ .LastAdvance = steady_clock::now() };

        play.Change->Map = map;
        play.Change->WaitSeconds = 0.0;
        play.Decision = TheaterDecision{ .Step = TheaterStep::ReleasingRuns };
        m_TheaterUIStore.SetPlay(play);
        m_Log.Message("[TheaterUIService] INFO: Changing the map of the match from {} to {}.", this->GetMapName(), map);
    }

    auto TheaterUIService::StepMapChange(TheaterPlay& play) -> void
    {
        TheaterMapChange& change{ *play.Change };
        const std::optional<TheaterRound> round{ this->ReadRound() };

        // The time is the one of the ticks, so a paused game does not run out of it.
        if (const auto tick{ m_TickStore.Acquire() }; tick && tick->Match)
        {
            const std::uint32_t gameTick{ tick->Match->GameTick };
            if (change.LastTick && gameTick > *change.LastTick) change.WaitSeconds += static_cast<double>(gameTick - *change.LastTick) / k_TicksPerSecond;
            if (change.LastTick != gameTick) change.LastAdvance = steady_clock::now();
            change.LastTick = gameTick;
        }

        // note: In this order: the engine makes the map active before it gives the result, so an applied one is always seen as active below.
        const bool isPending{ change.Sequence != 0 && change.Sequence == m_MapNote.Sequence && this->IsMapPending() };
        const MatchSetupResult result{ m_MatchSetupService.GetResult() };
        const std::shared_ptr<const ActiveMapVariant> active{ m_MapVariantService.GetActive() };
        const bool isUnnoted{ !isPending && active && active == m_MapNote.Last && !m_MapNote.IsLastApplied };

        const TheaterMapFacts facts{
            .Failure = change.Failure,
            .IsReleaseAsked = change.IsReleaseAsked,
            .Runs = m_TheaterStore.GetStatus().State,
            .Request = isPending ? TheaterMapRequest::Pending : ReadMapRequest(result, change.Sequence),
            .IsRequestOfMap = change.AskedMap == change.Map,
            .IsMapActive = this->GetMapName() == change.Map,
            .MapRound = m_MapNote.Round,
            .IsMapNoted = !isUnnoted,
            .Round = round,
            .EndedRound = change.EndedRound,
            .IsRuled = this->IsMatchRuled(),
            .IsOthersPending = m_MatchSetupService.GetPendingOrigin().has_value() && !this->IsMapPending(),
            .WaitSeconds = change.WaitSeconds,
        };

        const TheaterDecision decision{ DecideMapChange(facts) };
        play.Decision = decision;

        if (decision.Failure != TheaterFailure::None && change.Failure == TheaterFailure::None)
        {
            if (decision.Failure == TheaterFailure::MapRejected) change.Reason = result.Reason;
            change.Failure = decision.Failure;
            this->WithdrawMap();
            m_Log.Message("[TheaterUIService] WARNING: The map did not change to {}: {}{}{}.", change.Map, DescribeMapFailure(change.Failure),
                change.Reason.empty() ? "" : ": ", change.Reason);
            return;
        }

        switch (decision.Action)
        {
        case TheaterAction::ReleaseRuns:
            m_TheaterStore.RequestUnload();
            change.IsReleaseAsked = true;
            break;
        case TheaterAction::WithdrawMap:
            this->WithdrawMap();
            change.EndedRound.reset();
            break;
        case TheaterAction::RequestMap:
            this->RequestMap(play);
            break;
        case TheaterAction::EndRound:
            m_LifecycleStore.SetEndRoundRequested(true);
            change.EndedRound = round->Index;
            break;
        case TheaterAction::FinishMap:
            m_Log.Message("[TheaterUIService] INFO: The match goes on with {}: loading its runs.", change.Map);
            play.Map = change.Map;
            play.Change.reset();
            play.IsRunsAsked = true;
            this->LoadRuns(play.Map);
            break;
        default:
            break;
        }
    }

    auto TheaterUIService::RequestMap(TheaterPlay& play) -> void
    {
        TheaterMapChange& change{ *play.Change };
        change.AskedMap = change.Map;
        change.EndedRound.reset();
        change.WaitSeconds = 0.0;

        auto mapVariant{ m_MapVariantService.Resolve(change.Map, m_MatchConfigService.ReadMapVariant(change.Map)) };
        if (!mapVariant)
        {
            change.Sequence = m_MatchSetupService.Reject(mapVariant.error());
            return;
        }

        // note: The map asked before may be the active one, and it is let go with the match too.
        const std::shared_ptr<const ActiveMapVariant> active{ m_MapVariantService.GetActive() };
        if (m_MapNote.Last && m_MapNote.Last == active) m_MapNote.Previous = m_MapNote.Last;

        m_MapNote.MatchStart = play.MatchStart;
        m_MapNote.Last = *mapVariant;
        m_MapNote.IsLastApplied = false;
        change.Sequence = m_MatchSetupService.Request(MatchSetup{ .Map = std::move(*mapVariant) }, MatchSetupOrigin::Ui);
        m_MapNote.Sequence = change.Sequence;
    }

    auto TheaterUIService::WithdrawMap() -> void
    {
        if (!this->IsMapPending()) return;

        m_MatchSetupService.Withdraw(m_MapNote.Sequence);

        // note: A client that owns the instance now may have asked for an end of round of its own.
        if (!this->IsMatchRuled()) m_LifecycleStore.SetEndRoundRequested(false);
    }

    auto TheaterUIService::UpdateMapNote(std::uint64_t engineDestroys) -> void
    {
        if (m_MapNote.MatchStart == 0) return;

        const std::shared_ptr<const ActiveMapVariant> active{ m_MapVariantService.GetActive() };
        const bool isPending{ this->IsMapPending() };

        // note: The engine makes the map the active one just before it gives the result, so a pending one is read in a later frame.
        if (!m_MapNote.IsLastApplied && !isPending && active && active == m_MapNote.Last)
        {
            const MatchSetupResult result{ m_MatchSetupService.GetResult() };
            const std::optional<TheaterRound> round{ this->ReadRound() };
            const bool isResultKnown{ result.Sequence == m_MapNote.Sequence && result.Round >= 0 };

            if (isResultKnown) m_MapNote.Round = result.Round;
            else if (round)    m_MapNote.Round = round->Index;
            m_MapNote.IsLastApplied = true;
        }

        const std::optional<TheaterMapChange>& change{ m_TheaterUIStore.GetPlay().Change };
        const TheaterMapCleanup cleanup{ DecideMapCleanup(TheaterMapNoteFacts{
            .HasNote = true,
            .IsMatchEnded = engineDestroys >= m_MapNote.MatchStart,
            .IsOwnActive = active && (active == m_MapNote.Last || active == m_MapNote.Previous),
            .IsOwnPending = isPending,
            .IsChanging = change && change->Failure == TheaterFailure::None,
        }) };

        if (cleanup.IsWithdraw) this->WithdrawMap();

        if (cleanup.IsRelease && m_MapVariantService.Release(active))
        {
            m_Log.Message("[TheaterUIService] INFO: The match ended: {} is let go, the next match has its own map.", active->Name);
        }

        if (cleanup.IsForget) m_MapNote = TheaterMapNote{};
    }

    auto TheaterUIService::UpdateElites() -> void
    {
        if (m_EliteNote.Sequence == 0) return;

        if (m_MatchSetupService.GetPendingSequence() == m_EliteNote.Sequence)
        {
            // note: The start may take it at this very moment, so the next frame looks at what became of it.
            if (!m_TheaterUIStore.GetPlay().IsRequested) m_MatchSetupService.Withdraw(m_EliteNote.Sequence);
            return;
        }

        // note: In this order: a request the start took stays without a result until its preset is the active one.
        const MatchSetupResult result{ m_MatchSetupService.GetResult() };
        const bool isActive{ m_PresetService.GetActiveName() == k_ElitesPreset };
        const bool isOwnResult{ result.Sequence == m_EliteNote.Sequence };
        if (!isActive && isOwnResult && result.Outcome == MatchSetupOutcome::Pending) return;

        if (isActive)
        {
            // note: The match keeps what its start wrote, and every later start has the preset of before.
            m_PresetService.Adopt(m_EliteNote.Previous);
            m_Log.Message("[TheaterUIService] INFO: The match of {} started with Elites, the next ones do not.", m_EliteNote.Config);
        }

        if (isActive || (isOwnResult && result.Outcome == MatchSetupOutcome::Rejected)) m_EliteTried.insert(m_EliteNote.Config);
        m_EliteNote = TheaterEliteNote{};
    }

    auto TheaterUIService::IsElitesLaunch(const std::string& config) const -> bool
    {
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), m_TheaterUIStore.GetTraining()) };
        TheaterEliteFacts facts{ .IsFilm = chosen && IsMatchFile(chosen->IndexPath), .IsTried = m_EliteTried.contains(config), .IsBipedMissing = m_BipedMissing.contains(config) };
        if (!facts.IsFilm || facts.IsTried) return false;

        const std::vector<std::byte> bytes{ m_MatchConfigService.ReadConfigBytes(config) };
        if (bytes.size() > k_ConfigurationVariantOffset)
        {
            facts.IsMegalo = IsMegaloVariant(std::span{ reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size() }.subspan(k_ConfigurationVariantOffset));
        }

        if (const std::string storage{ m_SettingsStore.GetAppDataDirectory() }; !storage.empty())
        {
            const std::vector<std::uint32_t> nodes{ EntryInjectionService::ReadSavedNodeCounts(storage) };
            facts.HasSpartan = std::ranges::contains(nodes, k_SpartanNodes);
            facts.HasElite = std::ranges::contains(nodes, k_EliteNodes);
        }

        return ShouldLaunchElites(facts);
    }

    auto TheaterUIService::LeaveAndLaunch() -> void
    {
        TheaterPlay play{ m_TheaterUIStore.GetPlay() };
        if (!play.Change) return;

        m_TheaterStore.RequestUnload();
        m_Log.Message("[TheaterUIService] INFO: Leaving the match to launch {}.", play.Change->Map);

        m_TheaterUIStore.SetPlay(TheaterPlay{ .IsRequested = true, .IsBotLaunched = play.IsBotLaunched, .Config = play.Change->Map,
            .LeftStart = m_MatchCycleStore.GetEngineStarts() });
    }

    auto TheaterUIService::IsMapPending() const -> bool
    {
        if (m_MapNote.Sequence == 0) return false;

        // note: Another setup refused meanwhile holds the result while this one still waits. One the engine is applying no longer waits and has no result yet.
        if (m_MatchSetupService.GetPendingSequence() == m_MapNote.Sequence) return true;

        const MatchSetupResult result{ m_MatchSetupService.GetResult() };
        return result.Sequence == m_MapNote.Sequence && result.Outcome == MatchSetupOutcome::Pending;
    }

    auto TheaterUIService::IsMatchRuled() const -> bool
    {
        BridgeStatus bridge{};
        m_BridgeService.CopyStatus(bridge);
        return bridge.Control.Owner == BridgeOwner::Python || m_BenchUIStore.IsScenarioRunning();
    }

    auto TheaterUIService::GetMapName() const -> std::string
    {
        return ResolveMapName(m_MapVariantService.GetActiveName(), m_MatchConfigStore.GetStartConfigName());
    }

    auto TheaterUIService::ReadRound() const -> std::optional<TheaterRound>
    {
        const auto tick{ m_TickStore.Acquire() };
        if (!tick || !tick->Match) return std::nullopt;

        const MatchStatus& match{ *tick->Match };
        return TheaterRound{ .Index = match.RoundIndex, .IsInPlay = match.RoundState == RoundState::InPlay, .IsMatchInGame = match.Phase == MatchPhase::InGame,
            .RoundLimit = match.RoundLimit, .RoundsToWin = match.RoundsToWin };
    }

    auto TheaterUIService::UpdateBotHide(const TheaterPlay& play) -> void
    {
        // On a film the bot gives the template of its own model, whether the film has it or not, so the bot does not wait for the models it cannot give.
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), m_TheaterUIStore.GetTraining()) };
        const bool isFilmBot{ play.IsRequested && play.IsBotLaunched && chosen && IsMatchFile(chosen->IndexPath) };
        if (!isFilmBot && m_BotDefinition != 0)
        {
            m_EntryInjectionStore.SetWantedBiped(WantedBiped{});
            m_BotDefinition = 0;
        }
        if (!play.IsBotLaunched && !m_BotHide.IsHidden) return;

        // note: The hides end with the match (the hook goes and the request is cleared), and the next bot is not hidden for the one of before.
        const ObjectHide request{ m_PuppetRequestStore.GetHideRequest() };
        if (!m_PuppetRequestStore.IsHideAvailable() || request.Handle == k_NoHandle) m_BotHide = ObjectHide{};
        if (!m_PuppetRequestStore.IsHideAvailable()) return;

        const EntryInjectionStatus ghosts{ m_EntryInjectionStore.GetStatus() };
        const auto tick{ m_TickStore.Acquire() };
        const std::uint32_t biped{ FindBotBiped(tick ? tick->Players.get() : nullptr) };

        std::optional<bool> isBotTemplateReady{};
        if (isFilmBot)
        {
            if (const std::uint32_t definition{ FindDefinition(tick ? tick->ObjectTable.get() : nullptr, biped) }; definition != 0) m_BotDefinition = definition;

            m_EntryInjectionStore.SetWantedBiped(WantedBiped{ .Handle = biped, .Definition = m_BotDefinition });
            isBotTemplateReady = m_BotDefinition != 0 && ghosts.Wanted.Definition == m_BotDefinition && ghosts.IsWantedReady;

            const bool isMissing{ *isBotTemplateReady && m_EntryInjectionStore.IsDrawingGhosts() && ghosts.BipedsWithoutDatum > 0 };
            if (isMissing && m_BipedMissing.insert(play.Config).second)
            {
                m_Log.Message("[TheaterUIService] WARNING: The film has a biped with no model on {}, and the bot is not of it.", play.Config);
            }
        }

        const TheaterBotFacts facts{
            .IsBotLaunched = play.IsRequested && play.IsBotLaunched,
            .IsDrawingGhosts = m_EntryInjectionStore.IsDrawingGhosts(),
            .GhostObjects = ghosts.TheaterObjects,
            .BipedsWithoutTemplate = ghosts.BipedsWithoutTemplate,
            .IsBotTemplateReady = isBotTemplateReady,
            .BotBiped = biped,
            .IsCaptureBusy = IsCaptureBusy(m_DrawCaptureStore.GetStatus().State),
            .Request = request,
            .Own = m_BotHide,
        };

        const std::optional<ObjectHide> hide{ DecideBotHide(facts) };
        if (!hide) return;

        m_PuppetRequestStore.SetHideRequest(*hide);
        m_BotHide = *hide;
        m_Log.Message("[TheaterUIService] INFO: The bot of the launch is {}.", hide->IsHidden ? "hidden, the ghost bipeds have their template" : "shown again");
    }

    auto TheaterUIService::Retry() -> void
    {
        TheaterPlay play{ m_TheaterUIStore.GetPlay() };

        // note: A change of map begins again: the runs are already let go and the map may be the active one by now.
        if (play.Change)
        {
            play.Change = TheaterMapChange{ .Map = play.Change->Map, .LastAdvance = steady_clock::now() };
            play.Decision = TheaterDecision{ .Step = TheaterStep::ReleasingRuns };
            m_TheaterUIStore.SetPlay(play);
            return;
        }

        if (play.Decision.Failure == TheaterFailure::Runs)
        {
            m_TheaterStore.RequestUnload();
            play.IsRunsAsked = false;
        }

        play.LaunchTries = 0;
        play.LaunchRequest.reset();
        play.IsLeaveAsked = false;
        play.Decision = TheaterDecision{};
        m_TheaterUIStore.SetPlay(play);
    }

    auto TheaterUIService::Launch(TheaterPlay& play, const std::string& config) -> bool
    {
        ++play.LaunchTries;
        play.IsLeaveAsked = false;

        if (!m_MatchConfigService.LoadPending(config))
        {
            m_Log.Message("[TheaterUIService] WARNING: The configuration {} cannot be read.", config);
            play.LaunchTries = k_MaxLaunchTries;
            return false;
        }

        // note: The setup stays active for the next starts, as one asked from the Simulation tab does.
        // note: No map variant: the match has the map of its configuration, not the one another setup left active.
        MatchSetup setup{ .Map = std::shared_ptr<const ActiveMapVariant>{}, .Bots = Roster{ .Auto = k_TheaterBots } };
        play.IsElites = this->IsElitesLaunch(config);
        if (play.IsElites) setup.Preset = MakeElitesPreset();

        // note: Another launch with Elites whose match did not start is replaced. The preset of before is still the active one, unless that start has just taken it.
        PresetPick previous{ m_PresetService.GetActive() };
        if (previous.Name == k_ElitesPreset) previous = m_EliteNote.Previous;
        const std::uint64_t sequence{ m_MatchSetupService.Request(std::move(setup), MatchSetupOrigin::Ui) };
        if (play.IsElites) m_EliteNote = TheaterEliteNote{ .Sequence = sequence, .Config = config, .Previous = previous };
        play.LaunchRequest = m_MatchConfigService.RequestLaunch();
        play.LastLaunchPending = *play.LaunchRequest;
        play.IsBotLaunched = true;
        m_LaunchWait = TheaterLaunchWait{ .EngineStarts = m_MatchCycleStore.GetEngineStarts(), .LastPending = *play.LaunchRequest };
        m_Log.Message("[TheaterUIService] INFO: Launching {} with {} bot{}.", config, k_TheaterBots, play.IsElites ? ", all Elites this time to take their model" : "");
        return true;
    }

    auto TheaterUIService::FindRunsMapVariant(const TheaterTraining& training) -> std::string
    {
        return ChooseRunsMap(this->FindRunsMaps(training), m_TheaterUIStore.GetMapConfig(training.Name));
    }

    auto TheaterUIService::FindRunsMaps(const TheaterTraining& training) -> const std::vector<RunsMap>&
    {
        if (const std::vector<RunsMap>* known{ m_TheaterUIStore.GetRunsMaps(training.Name) }) return *known;

        const std::filesystem::path poses{ std::filesystem::path{ m_SettingsStore.GetAppDataDirectory() } / k_PosesFolderName };
        m_TheaterUIStore.SetRunsMaps(training.Name, ReadRunsMaps(training.IndexPath, poses));
        const std::vector<RunsMap>& maps{ *m_TheaterUIStore.GetRunsMaps(training.Name) };

        // The combo shows whether a configuration has the name before it is opened.
        m_TheaterUIStore.SetConfigNames(m_MatchConfigService.ListConfigs());

        // note: A configuration that was deleted since is chosen again, and the match that runs is a choice too.
        const std::string saved{ m_TheaterUIStore.GetMapConfig(training.Name) };
        if (IsMatchFile(training.IndexPath) && !maps.empty() && saved != k_RunningMatchConfig && !std::ranges::contains(m_TheaterUIStore.GetConfigNames(), saved))
        {
            m_TheaterUIStore.SetMapConfig(training.Name, ChooseFilmConfig(maps.front().Name, m_MatchConfigService.ListConfigMaps()));
        }
        m_Log.Message("[TheaterUIService] INFO: The runs of {} were recorded on {} maps, most of them on {}.", training.Name, maps.size(),
            maps.empty() ? std::string{ "a map without name" } : maps.front().Name);
        return maps;
    }

    auto TheaterUIService::LoadRuns(const std::string& map) -> void
    {
        const TheaterTraining* training{ FindTraining(m_TheaterUIStore.GetTrainings(), m_TheaterUIStore.GetTraining()) };
        if (!training) return;

        TheaterLoadRequest request{ m_TheaterUIStore.GetRequest() };
        request.IndexPath = training->IndexPath.string();
        request.PosesFolder = {};
        request.MapVariantName = ChooseMapVariant(map.empty(), m_DirectorStore.GetMapName(), map);
        request.IsMapVariantFromGame = map.empty();
        // note: The same number the .gpose has.
        if (const auto tick{ m_TickStore.Acquire() }) request.MapId = static_cast<std::uint32_t>(tick->MapId);
        m_TheaterStore.RequestLoad(std::move(request));
    }
}