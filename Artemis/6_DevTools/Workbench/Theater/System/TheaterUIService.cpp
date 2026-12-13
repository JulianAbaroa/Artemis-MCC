module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Theater.System;

import Common.Engine.Type;
import Common.Math.Type;
import Services.Settings.State;
import Engine.Base.Memory.Type;
import Engine.Base.MatchSetup.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import Blam.MapModel.Tag.Type;
import Blam.MapModel.Definitions.Type;
import Blam.Runtime.Theater.Type;
import Perception.Entities.Type;
import Perception.Players.Type;
import Perception.Details.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.System;
import DevTools.Workbench.TheaterPlan.System;
import std;

namespace
{
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Base::MatchSetup::Type::MatchSetup;
    using Engine::Base::MatchSetup::Type::MatchSetupOrigin;
    using Engine::Base::MatchSetup::Type::Roster;
    using Engine::Render::DrawCapture::Type::DrawCaptureFailure;
    using Engine::Render::DrawCapture::Type::DrawCaptureStatus;
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::System::DescribeCaptureFailure;
    using Engine::Render::DrawCapture::System::IsCaptureRunning;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Common::Math::Type::Vec3;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;
    using Blam::MapModel::Tag::Type::TagInfo;
    using Perception::Entities::Type::Entity;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Theater::Type::TheaterClass;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
    using DevTools::Viewer::Theater::System::ChooseMapVariant;
    using DevTools::Viewer::Theater::System::ChooseRecipeFlag;
    using DevTools::Viewer::Theater::System::ReadRunsMapVariant;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterClassName;
    using DevTools::Workbench::Theater::Type::TheaterClassObject;
    using DevTools::Workbench::Theater::Type::TheaterClassTry;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterPlay;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::ChooseClassObject;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::CountClassFailure;
    using DevTools::Workbench::TheaterPlan::System::DescribeClass;
    using DevTools::Workbench::TheaterPlan::System::ChooseRecipeTarget;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::DescribeTheaterStep;
    using DevTools::Workbench::TheaterPlan::System::FindMissingClasses;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::k_PosesFolderName;
    using DevTools::Workbench::Theater::Type::k_CaptureJudgeDelay;
    using DevTools::Workbench::Theater::Type::k_ClassRetryDelay;
    using DevTools::Workbench::Theater::Type::k_ClassScanDelay;
    using DevTools::Workbench::Theater::Type::k_MaxClassTries;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;
    using DevTools::Workbench::Theater::Type::k_SpawnSettleDelay;

    using std::chrono::steady_clock;

    // The bots of a launch: one on the team of the local player, to capture the recipe from.
    constexpr std::size_t k_RecipeBots{ 1 };

    // The map combo entry that launches nothing: the match the user started.
    constexpr const char* k_NoConfigLabel{ "(the match that runs now)" };

    // return: The training of that name, or null.
    auto FindTraining(const std::vector<TheaterTraining>& trainings, std::string_view name) -> const TheaterTraining*
    {
        const auto it{ std::ranges::find(trainings, name, &TheaterTraining::Name) };
        return it == trainings.end() ? nullptr : &*it;
    }

    // return: The player of a biped, or null.
    auto FindOwner(const Players& players, std::uint32_t biped) -> const Player*
    {
        if (biped == k_NoHandle) return nullptr;

        const auto it{ std::ranges::find(players.Rows, biped, &Player::BipedHandle) };
        return it == players.Rows.end() ? nullptr : &*it;
    }

    // return: Whether live objects of this kind can be the class of a run object (the pose of a run records bipeds, vehicles, weapons and equipment).
    auto IsClassKind(ObjectKind kind) -> bool
    {
        return kind == ObjectKind::Biped || kind == ObjectKind::Vehicle || kind == ObjectKind::Weapon || kind == ObjectKind::Equipment;
    }
}

namespace DevTools::Workbench::Theater::System
{
    TheaterUIService::TheaterUIService(Log& log, const ObservedPlayerStore& observedStore, const SettingsStore& settingsStore, TickStore& tickStore, MatchConfigStore& matchConfigStore,
        MatchConfigService& matchConfigService, MatchCycleStore& matchCycleStore, MatchSetupService& matchSetupService, DrawCaptureStore& drawCaptureStore,
        DrawRecipeStore& drawRecipeStore, GameCameraService& gameCameraService, RenderProbeService& renderProbeService, const TagResolverService& tagResolverService,
        const DirectorStore& directorStore, TheaterStore& theaterStore, TheaterUIStore& theaterUIStore) :
        m_Log(log), m_ObservedStore(observedStore), m_SettingsStore(settingsStore), m_TickStore(tickStore), m_MatchConfigStore(matchConfigStore), m_MatchConfigService(matchConfigService),
        m_MatchCycleStore(matchCycleStore), m_MatchSetupService(matchSetupService), m_DrawCaptureStore(drawCaptureStore), m_DrawRecipeStore(drawRecipeStore),
        m_GameCameraService(gameCameraService), m_RenderProbeService(renderProbeService), m_TagResolverService(tagResolverService),
        m_DirectorStore(directorStore), m_TheaterStore(theaterStore), m_TheaterUIStore(theaterUIStore)
    {
    }

    auto TheaterUIService::Update() -> void
    {
        TheaterPlay play{ m_TheaterUIStore.GetPlay() };
        if (!play.IsRequested) return;

        const std::string config{ play.Config };
        const bool isMatchRunning{ m_MatchCycleStore.GetEngineStarts() > m_MatchCycleStore.GetEngineDestroys() };
        const DrawCaptureStatus capture{ m_DrawCaptureStore.GetStatus() };
        const bool isCaptureRunning{ IsCaptureRunning(capture.State) };
        const DrawRecipeStatus recipe{ m_DrawRecipeStore.GetStatus() };
        const bool hasRecipe{ recipe.HasRecipe };
        const auto now{ steady_clock::now() };

        // A capture is judged once it had the time to start and is no longer running: no recipe after it is a failure.
        if (play.IsCaptureAsked && !isCaptureRunning && now - play.CaptureAskedAt >= k_CaptureJudgeDelay)
        {
            play.IsCaptureAsked = false;
            if (!hasRecipe) ++play.CaptureFailures;
        }

        // A class capture is judged the same way: the class not in the recipe after it is a failure (not drawn, the recipe full, the capture failed).
        if (play.ClassAsked != 0 && !isCaptureRunning && now - play.ClassAskedAt >= k_CaptureJudgeDelay)
        {
            if (std::ranges::find(recipe.OwnerTags, play.ClassAsked) == recipe.OwnerTags.end()) CountClassFailure(play.ClassTries, play.ClassAsked);
            play.ClassAsked = 0;
        }

        // The live objects are looked over for a missing class only while the ghosts play, no capture runs or waits and the last one is old enough.
        const bool isClassDue{ play.ClassAsked == 0 && now - play.ClassAskedAt >= k_ClassRetryDelay };
        std::optional<TheaterClassObject> classObject{};
        if (hasRecipe && isClassDue && !isCaptureRunning && m_DrawRecipeStore.IsEmitting() && now - play.ClassScanAt >= k_ClassScanDelay)
        {
            play.ClassScanAt = now;
            const std::vector<std::uint32_t> missing{ FindMissingClasses(m_TheaterStore.GetStatus().Summary.Classes, recipe.OwnerTags, play.ClassTries) };
            if (!missing.empty())
            {
                if (const std::optional<GameCamera> camera{ m_GameCameraService.Read() })
                {
                    classObject = ChooseClassObject(missing, this->ListClassObjects(missing), camera->Position, camera->Forward);
                }
            }
        }

        const auto tick{ m_TickStore.Acquire() };
        const Players* players{ tick && tick->Players ? tick->Players.get() : nullptr };
        const std::uint32_t target{ players ? ChooseRecipeTarget(*players, m_ObservedStore.Get()) : k_NoHandle };
        const Player* owner{ players ? FindOwner(*players, target) : nullptr };

        // The bot counts as there once it has been the same one for k_SpawnSettleDelay: a new bot (a spawn, a respawn) starts the wait again.
        if (target != play.TargetSeen)
        {
            play.TargetSeen = target;
            play.TargetSeenAt = now;
        }

        const bool isTargetSettled{ target != k_NoHandle && now - play.TargetSeenAt >= k_SpawnSettleDelay };
        const std::uint32_t flag{ tick && tick->ObjectiveDetails
            ? ChooseRecipeFlag(*tick->ObjectiveDetails, owner ? std::optional<Vec3>{ owner->CameraPosition } : std::nullopt) : k_NoHandle };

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
            .HasRecipe = hasRecipe,
            .IsCaptureRunning = isCaptureRunning,
            .IsCaptureDue = !play.IsCaptureAsked,
            .CaptureFailures = play.CaptureFailures,
            .HasTarget = isTargetSettled,
            .IsFlagTried = play.IsFlagTried,
            .HasFlag = flag != k_NoHandle,
            .IsEmitting = m_DrawRecipeStore.IsEmitting(),
            .HasClassObject = classObject.has_value(),
            .IsClassDue = isClassDue,
        };

        // The names come from the map of the training, once its runs are loaded.
        if (facts.IsMatchOnMap && facts.Runs == TheaterLoadState::Loaded) this->NameClasses(play, m_TheaterStore.GetStatus().Summary.Classes);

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
        case TheaterAction::CaptureRecipe:
            // note: Hide target is off until the recipe and the flag are captured, because the capture uses the same hide request of the engine.
            m_DrawRecipeStore.SetHideTarget(false);
            m_DrawCaptureStore.RequestRecipe(target);
            play.IsCaptureAsked = true;
            play.CaptureAskedAt = steady_clock::now();
            break;
        case TheaterAction::AddFlag:
            m_DrawCaptureStore.RequestRecipeAddition(flag);
            play.IsFlagTried = true;
            break;
        case TheaterAction::SkipFlag:
            play.IsFlagTried = true;
            break;
        case TheaterAction::StartEmission:
            m_DrawRecipeStore.SetInstanced(true);
            m_DrawRecipeStore.SetHideTarget(true);
            m_DrawRecipeStore.SetEmitting(true);
            break;
        case TheaterAction::AddClass:
            // note: The recipe service lets the hide of the bot go while the capture runs and pauses the ghosts for its few frames.
            m_DrawCaptureStore.RequestRecipeAddition(classObject->Handle);
            play.ClassAsked = classObject->DefinitionTag;
            play.ClassAskedAt = now;
            m_Log.Message("[TheaterUIService] INFO: Adding the class 0x{:08X} to the recipe from the object 0x{:08X}.", classObject->DefinitionTag, classObject->Handle);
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
        StatusGuiService::ShowTooltip("Every run of the filter, up to the most ghosts the recipe draws at once (256), best first.");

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
            none.Tooltip("Leaves the match that runs, launches the one of the training with a bot, loads the runs, captures the recipe from the bot and the flag "
                "pole, hides the bot and draws one ghost per run. It goes on with the menu closed.");
            return;
        }

        if (ImGui::Button("Stop")) this->Stop();
        StatusGuiService::ShowTooltip("Unloads the runs, stops drawing the ghosts and shows the bot again. The recipe stays for the next Play on this map.");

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
        case TheaterFailure::Recipe:
        {
            const DrawCaptureStatus capture{ m_DrawCaptureStore.GetStatus() };
            const std::string_view failure{ capture.Failure == DrawCaptureFailure::None ? std::string_view{ "no recipe came out" } : DescribeCaptureFailure(capture.Failure) };
            ImGui::TextDisabled("The recipe was not captured (%.*s). Keep the bot on screen and still, then Try again.", static_cast<int>(failure.size()), failure.data());
            break;
        }
        case TheaterFailure::None:
        default:
            break;
        }

        if (decision.Step == TheaterStep::Failed)
        {
            if (ImGui::Button("Try again")) this->Retry();
            StatusGuiService::ShowTooltip("Counts the launches and the captures again from 0 and goes on from where it stopped.");
        }
        else if (decision.Step == TheaterStep::WaitingForBot || (decision.Step == TheaterStep::CapturingRecipe && play.CaptureFailures > 0))
        {
            ImGui::TextDisabled("The recipe is captured from what the camera draws: keep a bot on screen (arrows change the player the camera follows).");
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

        const DrawRecipeStatus recipe{ m_DrawRecipeStore.GetStatus() };
        if (recipe.HasRecipe)
        {
            ImGui::TextDisabled("ghosts: %.0f per frame, %.0f ghost draws left out (no object of that definition in the recipe)", recipe.TheaterGhostsPerFrame,
                recipe.TheaterMissingPerFrame);
        }

        this->DrawClasses(m_TheaterUIStore.GetPlay());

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

    auto TheaterUIService::DrawClasses(const TheaterPlay& play) -> void
    {
        const TheaterStatus status{ m_TheaterStore.GetStatus() };
        const std::vector<TheaterClass>& classes{ status.Summary.Classes };
        if (classes.empty()) return;

        const DrawRecipeStatus recipe{ m_DrawRecipeStore.GetStatus() };
        std::size_t inRecipe{ 0 };
        std::size_t givenUp{ 0 };
        for (const TheaterClass& runClass : classes)
        {
            if (std::ranges::find(recipe.OwnerTags, runClass.DefinitionTag) != recipe.OwnerTags.end()) ++inRecipe;
            else
            {
                const auto tried{ std::ranges::find(play.ClassTries, runClass.DefinitionTag, &TheaterClassTry::DefinitionTag) };
                if (tried != play.ClassTries.end() && tried->Failures >= k_MaxClassTries) ++givenUp;
            }
        }

        ImGui::TextDisabled("classes of object: %zu of the %zu the runs draw are in the recipe, %zu given up", inRecipe, classes.size(), givenUp);
        StatusGuiService::ShowTooltip("One class per definition of object (an armor, a weapon, a vehicle, the flag). A class the recipe lacks is captured from a live "
            "object of it near the camera and in front of it, while the ghosts play (they pause for a few frames). A class is given up after 3 captures that add "
            "nothing, until the next Play. The ghosts of a class not in the recipe are not drawn.");

        if (!ImGui::TreeNode("Classes")) return;

        for (const TheaterClass& runClass : classes)
        {
            const bool isIn{ std::ranges::find(recipe.OwnerTags, runClass.DefinitionTag) != recipe.OwnerTags.end() };
            const auto tried{ std::ranges::find(play.ClassTries, runClass.DefinitionTag, &TheaterClassTry::DefinitionTag) };
            const std::uint32_t failures{ tried == play.ClassTries.end() ? 0u : tried->Failures };

            std::string state{};
            if (isIn) state = "in the recipe";
            else if (play.ClassAsked == runClass.DefinitionTag) state = "capturing";
            else if (failures >= k_MaxClassTries) state = "given up";
            else if (failures > 0) state = std::format("missing, {} captures added nothing", failures);
            else state = "missing, none in view yet";

            const std::string name{ DescribeClass(play.ClassNames, runClass.DefinitionTag) };
            ImGui::TextDisabled("%s (%u runs): %s", name.c_str(), runClass.Runs, state.c_str());
        }

        ImGui::TreePop();
    }

    auto TheaterUIService::NameClasses(TheaterPlay& play, std::span<const TheaterClass> classes) -> void
    {
        for (const TheaterClass& runClass : classes)
        {
            if (std::ranges::find(play.ClassNames, runClass.DefinitionTag, &TheaterClassName::DefinitionTag) != play.ClassNames.end()) continue;

            const TagInfo info{ m_TagResolverService.ResolveHandle(runClass.DefinitionTag) };
            play.ClassNames.push_back(TheaterClassName{ .DefinitionTag = runClass.DefinitionTag, .Name = info.IsValid ? info.TagName : std::string{} });
        }
    }

    auto TheaterUIService::ListClassObjects(std::span<const std::uint32_t> missing) -> std::vector<TheaterClassObject>
    {
        std::vector<TheaterClassObject> objects{};
        const auto tick{ m_TickStore.Acquire() };
        if (!tick || !tick->Entities) return objects;

        for (const Entity& entity : tick->Entities->Rows)
        {
            if (!IsClassKind(entity.Kind)) continue;

            const std::uint32_t tag{ m_RenderProbeService.ReadDefinitionTag(entity.Handle) };
            if (tag == 0 || std::ranges::find(missing, tag) == missing.end()) continue;

            objects.push_back(TheaterClassObject{ .Handle = entity.Handle, .DefinitionTag = tag, .Position = entity.WorldOrigin });
        }

        return objects;
    }

    auto TheaterUIService::Play() -> void
    {
        m_TheaterStore.RequestUnload();
        m_DrawRecipeStore.SetEmitting(false);
        m_DrawRecipeStore.SetHideTarget(false);

        TheaterControls controls{ m_TheaterStore.GetControls() };
        controls.IsShowGhosts = true;
        m_TheaterStore.SetControls(controls);

        const std::string training{ m_TheaterUIStore.GetTraining() };
        const TheaterTraining* chosen{ FindTraining(m_TheaterUIStore.GetTrainings(), training) };
        const std::string runsMapVariant{ chosen ? this->FindRunsMapVariant(*chosen) : std::string{} };
        const std::vector<std::string> configs{ m_MatchConfigService.ListConfigs() };
        const std::string config{ ChooseMapConfig(m_TheaterUIStore.GetMapConfig(training), runsMapVariant, configs) };

        // note: A recipe kept from the last Play already went through the flag step, and a second pole would be drawn twice.
        m_TheaterUIStore.SetPlay(TheaterPlay{ .IsRequested = true, .IsFlagTried = m_DrawRecipeStore.GetStatus().HasRecipe, .Config = config });
        m_Log.Message("[TheaterUIService] INFO: Play {} on {} (runs recorded on {}).", training, config.empty() ? std::string{ "the match that runs now" } : config,
            runsMapVariant.empty() ? std::string{ "an unknown map" } : runsMapVariant);
    }

    auto TheaterUIService::Stop() -> void
    {
        m_TheaterStore.RequestUnload();
        m_DrawRecipeStore.SetEmitting(false);
        m_DrawRecipeStore.SetHideTarget(false);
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
        play.CaptureFailures = 0;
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
        m_MatchSetupService.Request(MatchSetup{ .Bots = Roster{ .Auto = k_RecipeBots } }, MatchSetupOrigin::Ui);
        m_MatchConfigService.RequestLaunch();
        m_Log.Message("[TheaterUIService] INFO: Launching {} with {} bot.", config, k_RecipeBots);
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