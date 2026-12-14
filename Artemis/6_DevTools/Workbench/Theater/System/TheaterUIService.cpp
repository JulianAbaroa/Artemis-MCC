module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Theater.System;

import Services.Settings.State;
import Engine.Base.MatchSetup.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Runtime.Theater.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.System;
import DevTools.Workbench.TheaterPlan.System;
import std;

namespace
{
    using Engine::Base::MatchSetup::Type::MatchSetup;
    using Engine::Base::MatchSetup::Type::MatchSetupOrigin;
    using Engine::Base::MatchSetup::Type::Roster;
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
    using DevTools::Viewer::Theater::System::ChooseMapVariant;
    using DevTools::Viewer::Theater::System::ReadRunsMapVariant;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterPlay;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::DescribeTheaterStep;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;

    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::k_PosesFolderName;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;

    // The bots of a launch: one on the team of the local player, a live spartan the templates of the ghosts are taken from.
    constexpr std::size_t k_TheaterBots{ 1 };

    // The map combo entry that launches nothing: the match the user started.
    constexpr const char* k_NoConfigLabel{ "(the match that runs now)" };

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
        TheaterStore& theaterStore, TheaterUIStore& theaterUIStore) :
        m_Log(log), m_SettingsStore(settingsStore), m_MatchConfigStore(matchConfigStore), m_MatchConfigService(matchConfigService),
        m_MatchCycleStore(matchCycleStore), m_MatchSetupService(matchSetupService), m_EntryInjectionStore(entryInjectionStore), m_DirectorStore(directorStore),
        m_TheaterStore(theaterStore), m_TheaterUIStore(theaterUIStore)
    {
    }

    auto TheaterUIService::Update() -> void
    {
        TheaterPlay play{ m_TheaterUIStore.GetPlay() };
        if (!play.IsRequested) return;

        const std::string config{ play.Config };
        const bool isMatchRunning{ m_MatchCycleStore.GetEngineStarts() > m_MatchCycleStore.GetEngineDestroys() };

        const TheaterFacts facts{
            .IsPlayRequested = true,
            .HasMapConfig = !config.empty(),
            .IsMatchRunning = isMatchRunning,
            .IsMatchOnMap = isMatchRunning && (config.empty() || m_MatchConfigStore.GetStartConfigName() == config),
            .IsLobbyOpen = m_MatchCycleStore.IsLobbyOpen(),
            .IsLaunchPending = m_MatchConfigStore.IsLaunchRequested(),
            .IsLeaveAsked = play.IsLeaveAsked,
            .LaunchTries = play.LaunchTries,
            .Runs = m_TheaterStore.GetStatus().State,
            .IsRunsAsked = play.IsRunsAsked,
            .IsDrawingGhosts = m_EntryInjectionStore.IsDrawingGhosts(),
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
            this->LoadRuns();
            play.IsRunsAsked = true;
            break;
        case TheaterAction::DrawGhosts:
            m_EntryInjectionStore.SetDrawingGhosts(true);
            break;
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
            m_TheaterUIStore.SetTrainings(ListTrainings(std::filesystem::path{ m_TheaterUIStore.GetRunsFolder() }));
            m_TheaterUIStore.SetTrainingsListed(true);
        }

        const std::vector<TheaterTraining>& trainings{ m_TheaterUIStore.GetTrainings() };
        const std::string training{ m_TheaterUIStore.GetTraining() };
        const bool isPlaying{ m_TheaterUIStore.GetPlay().IsRequested };

        {
            DisabledScope playing{ isPlaying, "Stop first to change the training." };

            const std::string preview{ training.empty() ? std::string{ "(none)" } : training };
            if (ImGui::BeginCombo("Training", preview.c_str()))
            {
                for (const TheaterTraining& entry : trainings)
                {
                    if (ImGui::Selectable(entry.Name.c_str(), entry.Name == training)) m_TheaterUIStore.SetTraining(entry.Name);
                }

                ImGui::EndCombo();
            }
            playing.Tooltip("The trainings of the runs folder. Saved.");

            ImGui::SameLine();
            if (ImGui::Button("Refresh")) m_TheaterUIStore.SetTrainingsListed(false);
            StatusGuiService::ShowTooltip("Reads the runs folder again, for a training made meanwhile.");

            if (!training.empty() && !FindTraining(trainings, training)) ImGui::TextDisabled("%s has no .gidx in the runs folder.", training.c_str());
            if (trainings.empty()) ImGui::TextDisabled("No training in the runs folder.");

            const TheaterTraining* chosen{ FindTraining(trainings, training) };
            const std::string runsMapVariant{ chosen ? this->FindRunsMapVariant(*chosen) : std::string{} };
            const std::vector<std::string>& configNames{ m_TheaterUIStore.GetConfigNames() };
            const bool isRunsConfig{ !runsMapVariant.empty() && std::ranges::find(configNames, runsMapVariant) != configNames.end() };
            if (isRunsConfig)
            {
                ImGui::Text("Map: %s", runsMapVariant.c_str());
                playing.Tooltip("The map the runs were recorded on. Play leaves another match and launches the recorded configuration of that name from the "
                    "custom games lobby.");
            }
            else
            {
                if (!runsMapVariant.empty()) ImGui::TextDisabled("The runs were recorded on %s, and no recorded configuration has that name.", runsMapVariant.c_str());

                const std::string config{ m_TheaterUIStore.GetMapConfig(training) };
                const bool isRunning{ config.empty() || config == k_RunningMatchConfig };
                const bool isComboOpen{ ImGui::BeginCombo("Map", isRunning ? k_NoConfigLabel : config.c_str()) };

                // The folder is read each time the list opens, as the Simulation tab does.
                if (isComboOpen && !m_TheaterUIStore.IsConfigComboOpen()) m_TheaterUIStore.SetConfigNames(m_MatchConfigService.ListConfigs());
                m_TheaterUIStore.SetConfigComboOpen(isComboOpen);

                if (isComboOpen)
                {
                    if (ImGui::Selectable(k_NoConfigLabel, isRunning)) m_TheaterUIStore.SetMapConfig(training, {});

                    for (const std::string& name : m_TheaterUIStore.GetConfigNames())
                    {
                        if (ImGui::Selectable(name.c_str(), name == config)) m_TheaterUIStore.SetMapConfig(training, name);
                    }

                    ImGui::EndCombo();
                }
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
        if (ImGui::SliderInt("Best runs", &best, 1, static_cast<int>(k_MaxGhostRuns)))
        {
            request.Best = static_cast<std::uint32_t>(best);
            isChanged = true;
        }
        StatusGuiService::ShowTooltip("The best this many runs by return, after the outcome and the updates. Ctrl+click to type a number.");
        ImGui::SameLine();
        if (ImGui::Button("All"))
        {
            request.Best = k_MaxGhostRuns;
            isChanged = true;
        }
        StatusGuiService::ShowTooltip("Every run of the filter, up to the most ghosts drawn at once (256), best first.");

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

    auto TheaterUIService::DrawPlay() -> void
    {
        ImGui::SeparatorText("Play");

        const TheaterPlay& play{ m_TheaterUIStore.GetPlay() };
        const std::string training{ m_TheaterUIStore.GetTraining() };
        const bool hasTraining{ FindTraining(m_TheaterUIStore.GetTrainings(), training) != nullptr };

        if (!play.IsRequested)
        {
            DisabledScope none{ !hasTraining, "Pick a training of the runs folder first." };
            if (ImGui::Button("Play")) this->Play();
            none.Tooltip("Leaves the match that runs, launches the one of the training with a bot, loads the runs and draws one ghost per run as objects of "
                "the engine. The bot gives the engine the models of a spartan the first time. It goes on with the menu closed.");
            return;
        }

        if (ImGui::Button("Stop")) this->Stop();
        StatusGuiService::ShowTooltip("Unloads the runs and stops drawing the ghosts. The templates of the models stay for the next Play on this map.");

        const TheaterDecision& decision{ play.Decision };
        const std::string_view step{ DescribeTheaterStep(decision.Step) };
        ImGui::SameLine();
        ImGui::TextDisabled("%.*s", static_cast<int>(step.size()), step.data());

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
        default:
            break;
        }

        if (decision.Step == TheaterStep::Failed)
        {
            if (ImGui::Button("Try again")) this->Retry();
            StatusGuiService::ShowTooltip("Counts the launches again from 0 and goes on from where it stopped.");
        }
    }

    auto TheaterUIService::DrawPlayback() -> void
    {
        const TheaterStatus status{ m_TheaterStore.GetStatus() };
        if (status.State != TheaterLoadState::Loaded) return;

        ImGui::SeparatorText("Playback");

        TheaterControls controls{ m_TheaterStore.GetControls() };
        bool isChanged{ false };
        isChanged |= ImGui::Checkbox("Pause", &controls.IsPaused);
        ImGui::SameLine();
        isChanged |= ImGui::Checkbox("Loop", &controls.IsLoop);
        ImGui::SameLine();
        isChanged |= ImGui::Checkbox("Real time", &controls.IsRealTime);
        StatusGuiService::ShowTooltip("Each run starts when it started in the training: the game processes side by side, the matches of each one after the other. "
            "Off: every run starts at 0.");
        isChanged |= ImGui::SliderFloat("Speed", &controls.Speed, k_MinSpeed, k_MaxSpeed, "%.2fx");
        if (isChanged) m_TheaterStore.SetControls(controls);

        const TheaterPlayback playback{ m_TheaterStore.GetPlayback() };
        float seconds{ static_cast<float>(playback.Seconds) };
        if (ImGui::SliderFloat("Time (s)", &seconds, 0.0f, static_cast<float>(playback.Length), "%.1f")) m_TheaterStore.RequestSeek(seconds);

        ImGui::TextDisabled("runs: %u playing, %u in a hole, %u ended, %u not started yet", playback.Playing, playback.Missing, playback.Ended, playback.Waiting);

        const EntryInjectionStatus ghosts{ m_EntryInjectionStore.GetStatus() };
        ImGui::TextDisabled("ghosts: %u with %u objects, %u objects drawn in a pass, %u objects without a template", ghosts.TheaterGhosts, ghosts.TheaterObjects,
            ghosts.TheaterObjectsDrawn, ghosts.ObjectsWithoutTemplate);
        StatusGuiService::ShowTooltip("The ghosts as objects of the engine (the Render entries part of the Viewer tab has the details). An object without a template "
            "is drawn with the datum of its model saved on disk, when there is one. Its template is taken the first time an object of that model is in view.");

        const auto& summary{ status.Summary };
        ImGui::TextDisabled("training %s: %zu runs loaded, %zu left out by the filter, %zu without poses, %zu on another map variant", summary.TrainingName.c_str(),
            summary.Runs.size(), summary.Filtered, summary.WithoutPoses, summary.OtherMapVariant);
        if (!summary.DroppedMapVariant.empty())
        {
            ImGui::TextDisabled("no run has the map variant of the game (%s), so every run is shown", summary.DroppedMapVariant.c_str());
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
        m_TheaterStore.RequestUnload();

        TheaterControls controls{ m_TheaterStore.GetControls() };
        controls.IsShowGhosts = true;
        m_TheaterStore.SetControls(controls);

        const std::string training{ m_TheaterUIStore.GetTraining() };
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), training) };
        const std::string runsMapVariant{ chosen ? this->FindRunsMapVariant(*chosen) : std::string{} };
        const std::vector<std::string> configs{ m_MatchConfigService.ListConfigs() };
        const std::string config{ ChooseMapConfig(m_TheaterUIStore.GetMapConfig(training), runsMapVariant, configs) };

        m_TheaterUIStore.SetPlay(TheaterPlay{ .IsRequested = true, .Config = config });
        m_Log.Message("[TheaterUIService] INFO: Play {} on {} (runs recorded on {}).", training, config.empty() ? std::string{ "the match that runs now" } : config,
            runsMapVariant.empty() ? std::string{ "an unknown map" } : runsMapVariant);
    }

    auto TheaterUIService::Stop() -> void
    {
        m_TheaterStore.RequestUnload();
        m_EntryInjectionStore.SetDrawingGhosts(false);
        m_TheaterUIStore.SetPlay(TheaterPlay{});
    }

    auto TheaterUIService::Retry() -> void
    {
        TheaterPlay play{ m_TheaterUIStore.GetPlay() };

        if (play.Decision.Failure == TheaterFailure::Runs)
        {
            m_TheaterStore.RequestUnload();
            play.IsRunsAsked = false;
        }

        play.LaunchTries = 0;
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
        m_MatchSetupService.Request(MatchSetup{ .Bots = Roster{ .Auto = k_TheaterBots } }, MatchSetupOrigin::Ui);
        m_MatchConfigService.RequestLaunch();
        m_Log.Message("[TheaterUIService] INFO: Launching {} with {} bot.", config, k_TheaterBots);
        return true;
    }

    auto TheaterUIService::FindRunsMapVariant(const TheaterTraining& training) -> std::string
    {
        if (const std::optional<std::string> known{ m_TheaterUIStore.GetRunsMapVariant(training.Name) }) return *known;

        const std::filesystem::path poses{ std::filesystem::path{ m_SettingsStore.GetAppDataDirectory() } / k_PosesFolderName };
        std::string name{ ReadRunsMapVariant(training.IndexPath, poses) };
        m_TheaterUIStore.SetRunsMapVariant(training.Name, name);

        // The combo shows whether a configuration has the name before it is opened.
        m_TheaterUIStore.SetConfigNames(m_MatchConfigService.ListConfigs());
        m_Log.Message("[TheaterUIService] INFO: The runs of {} were recorded on {}.", training.Name, name.empty() ? std::string{ "a map without name" } : name);
        return name;
    }

    auto TheaterUIService::LoadRuns() -> void
    {
        const TheaterTraining* training{ FindTraining(m_TheaterUIStore.GetTrainings(), m_TheaterUIStore.GetTraining()) };
        if (!training) return;

        TheaterLoadRequest request{ m_TheaterUIStore.GetRequest() };
        request.IndexPath = training->IndexPath.string();
        request.PosesFolder = {};
        request.MapVariantName = ChooseMapVariant(true, m_DirectorStore.GetMapName(), {});
        request.IsMapVariantFromGame = true;
        m_TheaterStore.RequestLoad(std::move(request));
    }
}