module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Theater.System;

import Common.Engine.Type;
import Services.Settings.State;
import Engine.Base.MatchSetup.Type;
import Engine.Base.Puppet.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Runtime.Theater.Type;
import Perception.Players.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.System;
import DevTools.Workbench.TheaterPlan.System;
import std;

namespace
{
    using std::chrono::duration;
    using std::chrono::steady_clock;
    using Engine::Base::MatchSetup::Type::MatchSetup;
    using Engine::Base::MatchSetup::Type::MatchSetupOrigin;
    using Engine::Base::MatchSetup::Type::Roster;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Render::DrawCapture::Type::DrawCaptureState;
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::RunsMap;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
    using DevTools::Viewer::Theater::System::ChooseMapVariant;
    using DevTools::Viewer::Theater::System::ChooseRunsMap;
    using DevTools::Viewer::Theater::System::ParseGhostCounts;
    using DevTools::Viewer::Theater::System::ReadRunsMaps;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterAutoStartFacts;
    using DevTools::Workbench::Theater::Type::TheaterBotFacts;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterMeasureInput;
    using DevTools::Workbench::Theater::Type::TheaterPlay;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::DecideBotHide;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::DescribeTheaterStep;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;
    using DevTools::Workbench::TheaterPlan::System::ShouldStartWithEngine;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_MaxCopySpacing;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinCopySpacing;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::k_PosesFolderName;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;

    // The bots of a launch: one on the team of the local player, a live spartan the templates of the ghosts are taken from.
    constexpr std::size_t k_TheaterBots{ 1 };

    // The map combo entry that launches nothing: the match the user started.
    constexpr const char* k_NoConfigLabel{ "(the match that runs now)" };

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

    // return: Whether a draw capture is between its frame A and its frame C, when it hides and shows its own object.
    auto IsCaptureBusy(DrawCaptureState state) -> bool
    {
        return state != DrawCaptureState::Idle && state != DrawCaptureState::Done && state != DrawCaptureState::Failed;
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
        const DrawCaptureStore& drawCaptureStore) :
        m_Log(log), m_SettingsStore(settingsStore), m_MatchConfigStore(matchConfigStore), m_MatchConfigService(matchConfigService),
        m_MatchCycleStore(matchCycleStore), m_MatchSetupService(matchSetupService), m_EntryInjectionStore(entryInjectionStore), m_DirectorStore(directorStore),
        m_TheaterStore(theaterStore), m_TheaterUIStore(theaterUIStore), m_TickStore(tickStore), m_PuppetRequestStore(puppetRequestStore),
        m_DrawCaptureStore(drawCaptureStore)
    {
    }

    auto TheaterUIService::Update() -> void
    {
        const std::uint64_t engineStarts{ m_MatchCycleStore.GetEngineStarts() };
        const std::uint64_t engineDestroys{ m_MatchCycleStore.GetEngineDestroys() };
        const bool isMatchRunning{ engineStarts > engineDestroys };

        // note: Before the step of this frame, so a Play that ended in the last one shows the bot again.
        this->UpdateBotHide(m_TheaterUIStore.GetPlay());

        if (!m_TheaterUIStore.GetPlay().IsRequested) this->StartWithEngine(engineStarts, isMatchRunning);

        TheaterPlay play{ m_TheaterUIStore.GetPlay() };
        if (!play.IsRequested) return;

        const std::string config{ play.Config };
        const auto now{ steady_clock::now() };
        const bool isLaunchPending{ m_MatchConfigStore.IsLaunchRequested() };
        if (isLaunchPending) play.LastLaunchPending = now;

        const TheaterFacts facts{
            .IsPlayRequested = true,
            .HasMapConfig = !config.empty(),
            .IsMatchRunning = isMatchRunning,
            .IsMatchOnMap = isMatchRunning && (config.empty() || m_MatchConfigStore.GetStartConfigName() == config),
            .IsLobbyOpen = m_MatchCycleStore.IsLobbyOpen(),
            .IsLaunchPending = isLaunchPending,
            .IsLeaveAsked = play.IsLeaveAsked,
            .LaunchTries = play.LaunchTries,
            .SecondsSinceStart = play.LaunchRequest ? std::optional{ duration<double>(now - play.LastLaunchPending).count() } : std::nullopt,
            .Runs = m_TheaterStore.GetStatus().State,
            .IsRunsAsked = play.IsRunsAsked,
            .IsDrawingGhosts = m_EntryInjectionStore.IsDrawingGhosts(),
            // note: Match N (the Nth start) is destroyed once the destroys reach N.
            .IsMatchEnded = play.MatchStart != 0 && engineDestroys >= play.MatchStart,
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
            this->LoadRuns();
            play.IsRunsAsked = true;
            play.MatchStart = engineStarts;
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
            const std::vector<RunsMap> runsMaps{ chosen ? this->FindRunsMaps(*chosen) : std::vector<RunsMap>{} };
            if (runsMaps.size() > 1)
            {
                if (ImGui::BeginCombo("Runs map", runsMapVariant.c_str()))
                {
                    for (const RunsMap& map : runsMaps)
                    {
                        const std::string label{ std::format("{} ({} runs)", map.Name, map.Runs) };
                        if (ImGui::Selectable(label.c_str(), map.Name == runsMapVariant)) m_TheaterUIStore.SetMapConfig(training, map.Name);
                    }

                    ImGui::EndCombo();
                }
                playing.Tooltip("The training changed the map between rounds. Play launches the recorded configuration of this map and shows only the runs "
                    "played on it. Saved for each training.");

                if (!isRunsConfig) ImGui::TextDisabled("No recorded configuration is named %s: start a match on it, then Play.", runsMapVariant.c_str());
            }
            else if (isRunsConfig)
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

        if (!play.IsRequested)
        {
            DisabledScope none{ chosen == nullptr, "Pick a training of the runs folder first." };
            if (ImGui::Button("Play")) this->Play();
            none.Tooltip("Leaves the match that runs, launches the one of the training with a bot, loads the runs and draws one ghost per run as objects of "
                "the engine. The bot gives the engine the models of a spartan the first time, and is hidden once the ghosts have them. It goes on with the menu "
                "closed and ends with the match.");

            if (isStartWithEngine && chosen)
            {
                const std::string map{ this->FindRunsMapVariant(*chosen) };
                ImGui::SameLine();
                ImGui::TextDisabled("starts with the next match on %s", map.empty() ? "any map" : map.c_str());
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
        if (ImGui::SliderFloat("Speed", &controls.Speed, k_MinSpeed, k_MaxSpeed, "%.2fx"))
        {
            m_TheaterStore.ChangeControls([&controls](TheaterControls& each) { each.Speed = controls.Speed; });
        }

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

        if (ImGui::TreeNode("Custom pose"))
        {
            GhostPoseOptions pose{ m_EntryInjectionStore.GetGhostPoseOptions() };
            bool isPoseChanged{ false };
            int kind{ static_cast<int>(pose.Kind) };
            isPoseChanged |= ImGui::RadioButton("Recorded", &kind, static_cast<int>(PoseKind::None));
            ImGui::SameLine();
            isPoseChanged |= ImGui::RadioButton("Braids", &kind, static_cast<int>(PoseKind::Braids));
            StatusGuiService::ShowTooltip("Both hands up beside the head pulling the hair up, the elbows out and the head tilted up (Apocalypse Hotel, the football "
                "celebration).");
            ImGui::SameLine();
            isPoseChanged |= ImGui::RadioButton("67", &kind, static_cast<int>(PoseKind::SixSeven));
            StatusGuiService::ShowTooltip("The 67 meme: both hands in front at the waist, palms up, going up and down in turns. Timed by the clock of the theater.");
            pose.Kind = static_cast<PoseKind>(kind);

            isPoseChanged |= ImGui::Checkbox("From rest pose", &pose.IsFromRest);
            StatusGuiService::ShowTooltip("The pose starts from the rest pose of the model at the place of the ghost (legs straight). Off: from the recorded pose, "
                "so the arms do the pose while the legs keep running.");
            ImGui::SameLine();
            isPoseChanged |= ImGui::Checkbox("Hide held weapon", &pose.IsHidingHeldWeapon);
            ImGui::SameLine();
            isPoseChanged |= ImGui::Checkbox("Animate while paused", &pose.IsAnimatingWhilePaused);
            StatusGuiService::ShowTooltip("The 67 moves with the frames of the game, so it plays with the theater paused. Off: it follows the clock of the theater "
                "(paused, slowed and sought with it).");

            isPoseChanged |= ImGui::SliderFloat("Hand height", &pose.HandHeight, -1.0f, 1.0f, "%.2f");
            StatusGuiService::ShowTooltip("Moves the wrists up from the place of the pose, in forearm lengths.");
            isPoseChanged |= ImGui::SliderFloat("Hand width", &pose.HandWidth, -1.0f, 1.0f, "%.2f");
            StatusGuiService::ShowTooltip("Moves the wrists out from the place of the pose, in half shoulder widths.");
            isPoseChanged |= ImGui::SliderFloat("Hand forward", &pose.HandForward, -1.0f, 1.0f, "%.2f");
            StatusGuiService::ShowTooltip("Moves the wrists forward from the place of the pose, in forearm lengths.");
            isPoseChanged |= ImGui::SliderFloat("Hand roll", &pose.HandRollDegrees, -180.0f, 180.0f, "%.0f deg");
            StatusGuiService::ShowTooltip("Turns each palm about its fingers, mirrored on both hands.");
            isPoseChanged |= ImGui::SliderFloat("Head tilt", &pose.HeadTiltDegrees, -45.0f, 45.0f, "%.0f deg");
            StatusGuiService::ShowTooltip("Added to the head tilt of the pose, up positive.");
            isPoseChanged |= ImGui::SliderFloat("Shoulders", &pose.ClavicleShare, 0.0f, 0.6f, "%.2f");
            StatusGuiService::ShowTooltip("The share of the turn of each arm the clavicle takes: the shoulders rise with the arms.");
            isPoseChanged |= ImGui::SliderFloat("Cycle", &pose.CycleSeconds, 0.2f, 2.0f, "%.2f s");
            StatusGuiService::ShowTooltip("The 67: the seconds of one up and down of both hands.");
            isPoseChanged |= ImGui::SliderFloat("Amplitude", &pose.Amplitude, 0.0f, 1.0f, "%.2f");
            StatusGuiService::ShowTooltip("The 67: how far each hand goes up and down, in forearm lengths.");
            isPoseChanged |= ImGui::InputScalarN("Forced nodes", ImGuiDataType_S16, pose.Nodes.data(), static_cast<int>(pose.Nodes.size()));
            StatusGuiService::ShowTooltip("The node of each joint when the rig finds a wrong one, -1 to let it find it: left upper arm, left forearm, left hand, right "
                "upper arm, right forearm, right hand, neck, head. Log skeleton lists the nodes.");
            if (isPoseChanged) m_EntryInjectionStore.SetGhostPoseOptions(pose);

            if (ImGui::Button("Log skeleton")) m_EntryInjectionStore.RequestSkeletonLog();
            StatusGuiService::ShowTooltip("Writes the nodes of the first biped of the theater to the log: parent, children, name id, rest position and the joint "
                "the rig gave it. The ghosts must be shown.");
            ImGui::SameLine();
            if (ImGui::Button("Reset")) m_EntryInjectionStore.SetGhostPoseOptions(GhostPoseOptions{ .Kind = pose.Kind });

            const EntryInjectionStatus ghosts{ m_EntryInjectionStore.GetStatus() };
            if (!ghosts.PoseNote.empty()) ImGui::TextDisabled("%s", ghosts.PoseNote.c_str());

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

        std::string config{ ChooseMapConfig(m_TheaterUIStore.GetMapConfig(training), runsMapVariant, configs) };

        // note: The map chosen among the runs may have no recorded configuration: then the match the user starts on it is played.
        if (config == runsMapVariant && std::ranges::find(configs, config) == configs.end()) config.clear();

        this->BeginPlay(std::move(config));
    }

    auto TheaterUIService::BeginPlay(std::string config) -> void
    {
        m_TheaterStore.RequestUnload();

        m_TheaterStore.ChangeControls([](TheaterControls& controls) {
            controls.IsShowGhosts = true;
            controls.Updates = {};
        });

        const std::string training{ m_TheaterUIStore.GetTraining() };
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), training) };
        const std::string runsMapVariant{ chosen ? this->FindRunsMapVariant(*chosen) : std::string{} };
        m_Log.Message("[TheaterUIService] INFO: Play {} on {} (runs recorded on {}).", training, config.empty() ? std::string{ "the match that runs now" } : config,
            runsMapVariant.empty() ? std::string{ "an unknown map" } : runsMapVariant);

        m_TheaterUIStore.SetPlay(TheaterPlay{ .IsRequested = true, .Config = std::move(config) });
    }

    auto TheaterUIService::StartWithEngine(std::uint64_t engineStarts, bool isMatchRunning) -> void
    {
        // Cheap checks first: the map variant of the runs is read from disk the first time.
        if (!m_TheaterUIStore.IsStartWithEngine() || !isMatchRunning || engineStarts == m_TheaterUIStore.GetHandledStart()) return;

        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), m_TheaterUIStore.GetTraining()) };
        const TheaterAutoStartFacts facts{
            .IsOptionOn = true,
            .HasTraining = chosen != nullptr,
            .IsMatchRunning = true,
            .EngineStarts = engineStarts,
            .HandledStart = m_TheaterUIStore.GetHandledStart(),
            .IsGameMapKnown = m_DirectorStore.GetMatchId() == engineStarts,
            // note: A match on any map of the runs starts them: the load keeps the runs of the map of the game.
            .RunsMapVariant = chosen ? ChooseRunsMap(this->FindRunsMaps(*chosen), m_DirectorStore.GetMapName()) : std::string{},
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

    auto TheaterUIService::WithdrawLaunch(const TheaterPlay& play) -> void
    {
        if (play.LaunchRequest) m_MatchConfigService.CancelLaunch(*play.LaunchRequest);
    }

    auto TheaterUIService::UpdateBotHide(const TheaterPlay& play) -> void
    {
        if (!play.IsBotLaunched && !m_BotHide.IsHidden) return;
        if (!m_PuppetRequestStore.IsHideAvailable()) return;

        const EntryInjectionStatus ghosts{ m_EntryInjectionStore.GetStatus() };
        const auto tick{ m_TickStore.Acquire() };

        const TheaterBotFacts facts{
            .IsBotLaunched = play.IsRequested && play.IsBotLaunched,
            .IsDrawingGhosts = m_EntryInjectionStore.IsDrawingGhosts(),
            .GhostObjects = ghosts.TheaterObjects,
            .BipedsWithoutTemplate = ghosts.BipedsWithoutTemplate,
            .BotBiped = FindBotBiped(tick ? tick->Players.get() : nullptr),
            .IsCaptureBusy = IsCaptureBusy(m_DrawCaptureStore.GetStatus().State),
            .Request = m_PuppetRequestStore.GetHideRequest(),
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
        m_MatchSetupService.Request(MatchSetup{ .Bots = Roster{ .Auto = k_TheaterBots } }, MatchSetupOrigin::Ui);
        play.LaunchRequest = m_MatchConfigService.RequestLaunch();
        play.LastLaunchPending = *play.LaunchRequest;
        play.IsBotLaunched = true;
        m_Log.Message("[TheaterUIService] INFO: Launching {} with {} bot.", config, k_TheaterBots);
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
        m_Log.Message("[TheaterUIService] INFO: The runs of {} were recorded on {} maps, most of them on {}.", training.Name, maps.size(),
            maps.empty() ? std::string{ "a map without name" } : maps.front().Name);
        return maps;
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