module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Animator.System;

import Common.Engine.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.System;
import Animation.Clip.Type;
import Perception.Players.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Animator.System;
import std;

namespace
{
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorStatus;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using Engine::Render::DrawCapture::Type::GhostLookRequest;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using Animation::Clip::Type::AnimationClip;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::ActorClock;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::PlaceRequest;
    using DevTools::Viewer::Animator::Type::Scene;

    using Common::Engine::Type::k_NoHandle;
    using Engine::Render::DrawCapture::System::CleanLookName;
    using Engine::Render::DrawCapture::Type::k_MaxLookNameBytes;
    using Engine::Render::DrawCapture::Type::k_NoLook;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using DevTools::Viewer::Animator::System::FindClip;
    using DevTools::Viewer::Animator::System::FirstLoopOf;
    using DevTools::Viewer::Animator::System::YawToward;
    using DevTools::Viewer::Animator::Type::k_MaxActors;

    // The teams whose color is measured (k_TeamColors), after the actor that keeps the colors of its look.
    constexpr std::array<std::pair<std::uint8_t, const char*>, 3> k_Teams{ std::pair{ k_NoTeam, "None (its own colors)" }, std::pair{ std::uint8_t{ 0 }, "Red" },
        std::pair{ std::uint8_t{ 1 }, "Blue" } };
    constexpr const char* k_DefaultLook{ "None (any Spartan)" };

    // The slider of the speed of a clip and the ones of the blend of the gestures, in seconds.
    constexpr float k_MaxShownSpeed{ 3.0f };
    constexpr float k_MaxShownBlend{ 2.0f };

    // Copies a text to the buffer of an input, cut where it ends.
    template <std::size_t N>
    auto FillInput(std::array<char, N>& buffer, std::string_view text) -> void
    {
        buffer.fill('\0');
        std::ranges::copy(text.substr(0, N - 1), buffer.begin());
    }

    // return: The biped of the first local player, or k_NoHandle.
    auto FindLocalBiped(const Players* players) -> std::uint32_t
    {
        if (!players) return k_NoHandle;

        const auto local{ std::ranges::find_if(players->Rows, [](const Player& player) { return player.LocalIndex == 0; }) };
        return local != players->Rows.end() ? local->BipedHandle : k_NoHandle;
    }
}

namespace DevTools::Workbench::Animator::System
{
    AnimatorUIService::AnimatorUIService(GhostLookStore& lookStore, const TickStore& tickStore, AnimatorStore& animatorStore,
        ActorFrameStore& actorStore, const ClipStore& clipStore, PoseEditStore& poseEditStore, PropStore& propStore, ClockStore& clockStore, CorrectionStore& correctionStore,
        const ActorModelStore& modelStore, GameCameraService& gameCameraService) :
        m_LookStore(lookStore), m_TickStore(tickStore), m_AnimatorStore(animatorStore), m_ActorStore(actorStore), m_ClipStore(clipStore),
        m_GameCameraService(gameCameraService), m_ClockStore(clockStore), m_PoseEditorUIService(poseEditStore, clipStore, gameCameraService), m_TimeUIService(clockStore),
        m_CorrectionUIService(correctionStore, poseEditStore, clockStore, clipStore, modelStore),
        m_PropUIService(animatorStore, propStore, clockStore, actorStore, clipStore, gameCameraService)
    {
    }

    auto AnimatorUIService::Draw() -> void
    {
        const Scene scene{ m_AnimatorStore.CopyScene() };

        this->DrawLooks();
        this->DrawScenes();
        this->DrawStage(scene);
        this->DrawActors(scene);
        m_PropUIService.Draw(scene);
    }

    auto AnimatorUIService::DrawScenes() -> void
    {
        ImGui::SeparatorText("Scenes");

        const std::string name{ CleanLookName(m_SceneName.data()) };
        ImGui::InputTextWithHint("##SceneName", "Name of the scene", m_SceneName.data(), m_SceneName.size());
        ImGui::SameLine();
        {
            const DisabledScope blocked{ name.empty(), "Write a name first." };
            if (ImGui::Button("Save scene")) m_AnimatorStore.RequestSave(name);
            blocked.Tooltip("Keeps the actors with this name. A name already used is replaced. A scene does not belong to a map.");
        }

        const std::vector<std::string> names{ m_AnimatorStore.GetSceneNames() };
        if (ImGui::BeginCombo("##Scenes", names.empty() ? "No scenes saved yet" : "Load a scene"))
        {
            for (const std::string& saved : names)
            {
                if (!ImGui::Selectable(saved.c_str())) continue;

                m_AnimatorStore.RequestLoad(saved);
                FillInput(m_SceneName, saved);
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Refresh")) m_AnimatorStore.RequestList();

        const std::string note{ m_AnimatorStore.GetNote() };
        if (!note.empty()) ImGui::TextDisabled("%s", note.c_str());
    }

    auto AnimatorUIService::DrawStage(const Scene& scene) -> void
    {
        ImGui::SeparatorText("Actors");

        bool isOnStage{ m_AnimatorStore.IsOnStage() };
        if (ImGui::Checkbox("Show the actors", &isOnStage)) m_AnimatorStore.SetOnStage(isOnStage);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Also the objects. Turned off when a match ends, and they stay in the list.");
        this->DrawSkeletonLog(scene);
        if (!isOnStage || (scene.Actors.empty() && scene.Props.empty())) return;

        const ActorStatus status{ m_ActorStore.GetStatus() };
        if (status.IsTheaterOn) ImGui::TextWrapped("The actors are not drawn while the theater has runs loaded. Stop the theater to see them.");
        if (status.WithoutModel > 0) ImGui::TextWrapped("%u actors have no Spartan to stand with: give them a look of this map, or spawn once as a Spartan.", status.WithoutModel);
        if (status.WithoutLook > 0) ImGui::TextWrapped("%u actors have a look of another model and are drawn with the one of the game.", status.WithoutLook);
        if (status.WithoutDatum > 0) ImGui::TextWrapped("%u actors wait for a Spartan to copy: give them a look, or see a Spartan in the match once.", status.WithoutDatum);
        if (status.IsFaulted) ImGui::TextWrapped("The engine failed while it drew the actors. Untick and tick Show the actors to try again.");
        if (!status.PoseNote.empty()) ImGui::TextDisabled("%s", status.PoseNote.c_str());
    }

    auto AnimatorUIService::DrawSkeletonLog(const Scene& scene) -> void
    {
        const DisabledScope blocked{ !this->IsDrawn(scene), "No actor is on the screen." };
        if (ImGui::Button("Log skeleton")) m_ActorStore.RequestSkeletonLog();
        blocked.Tooltip("Writes the nodes of the first actor to the log, in any pose: parent, children, name, rest position and the joint the rig gave it.");
        if (!m_ActorStore.GetStatus().IsSkeletonLogged) return;

        ImGui::SameLine();
        ImGui::TextDisabled("written to the log");
    }

    auto AnimatorUIService::IsDrawn(const Scene& scene) const -> bool
    {
        const ActorStatus status{ m_ActorStore.GetStatus() };
        return m_AnimatorStore.IsOnStage() && !scene.Actors.empty() && !status.IsTheaterOn && !status.IsFaulted && status.Placed > status.WithoutDatum;
    }

    auto AnimatorUIService::DrawActors(const Scene& scene) -> void
    {
        {
            const DisabledScope blocked{ scene.Actors.size() >= k_MaxActors, "The scene is full." };
            if (ImGui::Button("Add actor"))
            {
                m_SelectedActor = m_AnimatorStore.AddActor(Actor{ .Name = std::format("Actor {}", scene.Actors.size() + 1) });
                this->RequestPlace(m_SelectedActor);
            }
            blocked.Tooltip("Adds an actor where the camera looks.");
        }

        const auto selected{ std::ranges::find(scene.Actors, m_SelectedActor, &Actor::Id) };
        ImGui::SameLine();
        {
            const DisabledScope blocked{ selected == scene.Actors.end(), "Pick an actor first." };
            if (ImGui::Button("Delete actor")) m_AnimatorStore.RemoveActor(m_SelectedActor);
        }

        for (const Actor& actor : scene.Actors)
        {
            const std::string label{ std::format("{}{}{}##{}", actor.Name.empty() ? "(no name)" : actor.Name, actor.IsVisible ? "" : " (hidden)",
                m_ClockStore.GetHold(actor.Id) ? " (time stopped)" : "", actor.Id) };
            if (ImGui::Selectable(label.c_str(), actor.Id == m_SelectedActor)) m_SelectedActor = actor.Id;
        }

        if (selected != scene.Actors.end()) this->DrawActor(*selected);
    }

    auto AnimatorUIService::DrawActor(Actor actor) -> void
    {
        ImGui::PushID(static_cast<int>(actor.Id));
        ImGui::Separator();
        bool isChanged{ false };

        std::array<char, k_MaxLookNameBytes + 1> name{};
        FillInput(name, actor.Name);
        if (ImGui::InputText("Name", name.data(), name.size()))
        {
            actor.Name = name.data();
            isChanged = true;
        }

        if (ImGui::BeginCombo("Look", actor.Look.empty() ? k_DefaultLook : actor.Look.c_str()))
        {
            if (ImGui::Selectable(k_DefaultLook, actor.Look.empty()))
            {
                actor.Look.clear();
                isChanged = true;
            }
            for (const std::string& look : m_LookStore.ListNames())
            {
                if (!ImGui::Selectable(look.c_str(), look == actor.Look)) continue;

                actor.Look = look;
                isChanged = true;
            }
            ImGui::EndCombo();
        }
        if (!actor.Look.empty() && m_LookStore.FindId(actor.Look) == k_NoLook) ImGui::TextWrapped("This look is gone: the actor is drawn with the one of the game.");

        if (ImGui::DragFloat3("Position", &actor.Position.X, 0.01f, 0.0f, 0.0f, "%.3f")) m_AnimatorStore.MoveActor(actor.Id, actor.Position);
        if (ImGui::Button("Place at the camera ray")) this->RequestPlace(actor.Id);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Puts its feet on the floor where the camera looks.");

        isChanged |= ImGui::SliderFloat("Turn", &actor.YawDegrees, -180.0f, 180.0f, "%.0f deg");
        if (ImGui::Button("Face the camera"))
        {
            const std::optional<GameCamera> camera{ m_GameCameraService.Read() };
            const std::optional<float> yaw{ camera ? YawToward(actor.Position, camera->Position) : std::nullopt };
            if (yaw) actor.YawDegrees = *yaw;
            isChanged |= yaw.has_value();
        }

        const auto team{ std::ranges::find(k_Teams, actor.Team, [](const auto& entry) { return entry.first; }) };
        if (ImGui::BeginCombo("Team", team != k_Teams.end() ? team->second : "Other"))
        {
            for (const auto& [value, label] : k_Teams)
            {
                if (!ImGui::Selectable(label, value == actor.Team)) continue;

                actor.Team = value;
                isChanged = true;
            }
            ImGui::EndCombo();
        }

        isChanged |= ImGui::Checkbox("Visible", &actor.IsVisible);
        if (m_PoseEditorUIService.Draw(actor, actor.IsVisible && this->IsDrawn(m_AnimatorStore.CopyScene()))) m_CorrectionUIService.DrawCapture(actor.Id);
        else isChanged |= this->DrawMotion(actor);

        if (isChanged) m_AnimatorStore.EditActor(actor);
        ImGui::PopID();
    }

    auto AnimatorUIService::DrawMotion(Actor& actor) -> bool
    {
        const std::shared_ptr<const ClipLibrary> library{ m_ClipStore.Share() };
        bool isChanged{ false };
        const auto drawPoseButton = [&actor, &isChanged](const char* label, PoseKind kind, const char* text)
        {
            if (ImGui::RadioButton(label, actor.Motion == ActorMotion::Pose && actor.Pose.Kind == kind))
            {
                actor.Motion = ActorMotion::Pose;
                actor.Pose.Kind = kind;
                isChanged = true;
            }
            StatusGuiService::ShowTooltip(text);
            ImGui::SameLine();
        };
        drawPoseButton("Rest", PoseKind::None, "The rest pose of the model, still.");
        drawPoseButton("Braids", PoseKind::Braids,
            "Both hands up beside the head pulling the hair up, the elbows out and the head tilted up (Apocalypse Hotel, the football celebration).");
        drawPoseButton("67", PoseKind::SixSeven, "The 67 meme: both hands in front at the waist, palms up, going up and down in turns.");
        if (ImGui::RadioButton("Clip", actor.Motion == ActorMotion::Clip))
        {
            actor.Motion = ActorMotion::Clip;
            isChanged = true;
        }
        StatusGuiService::ShowTooltip("An animation, with gestures over it. The clips are the .gclip files of Animator\\Clips in the folder of Artemis, and the "
            "poses you saved the ones of Animator\\Poses.");

        if (actor.Motion == ActorMotion::Clip) isChanged |= this->DrawClip(actor, *library);
        else if (actor.Pose.Kind != PoseKind::None) isChanged |= this->DrawPose(actor);
        return isChanged;
    }

    auto AnimatorUIService::DrawClip(Actor& actor, const ClipLibrary& library) -> bool
    {
        bool isChanged{ false };
        if (actor.Clip.empty())
        {
            actor.Clip = FirstLoopOf(library);
            isChanged = !actor.Clip.empty();
        }
        if (ImGui::BeginCombo("Clip##Name", actor.Clip.empty() ? "Pick a clip" : actor.Clip.c_str()))
        {
            for (const ClipFile& file : library.Files)
            {
                const std::string label{ std::format("{}{}###{}", file.Name, file.Clip && !file.Clip->IsLooping ? " (once)" : "", file.Name) };
                if (!file.Clip || !ImGui::Selectable(label.c_str(), file.Name == actor.Clip)) continue;

                // note: The part that was repeated is of the clip there was, and so is the second that is held.
                m_ClockStore.PlayFrom(actor.Id, 0.0, file.Name);
                actor.Clip = file.Name;
                isChanged = true;
            }
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("One in a loop starts again at its end. One that plays once stays at its end.");
        isChanged |= ImGui::SliderFloat("Speed", &actor.ClipSpeed, 0.0f, k_MaxShownSpeed, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        StatusGuiService::ShowTooltip("Of the clip. The gestures always go at their own speed.");

        if (const std::shared_ptr<const AnimationClip> clip{ FindClip(library, actor.Clip) })
        {
            const double now{ m_ClockStore.GetClock(actor.Id).value_or(ActorClock{}).Seconds };
            m_TimeUIService.Draw(actor.Id, {}, *clip, now);
            m_CorrectionUIService.DrawList(actor.Id, actor.Clip, *clip, now);
        }
        this->DrawGestures(actor, library);

        if (library.Version == 0) ImGui::TextWrapped("The clips are read when the actors are shown.");
        else if (library.Files.empty()) ImGui::TextWrapped("There are no clips in Animator\\Clips of the folder of Artemis.");
        if (!library.SkeletonProblem.empty()) ImGui::TextWrapped("The skeleton of the clips: %s.", library.SkeletonProblem.c_str());
        for (const ClipFile& file : library.Files)
        {
            if (!file.Problem.empty()) ImGui::TextWrapped("%s.gclip: %s%s", file.Name.c_str(), file.Problem.c_str(), file.Clip ? " (the last good one is still used)" : "");
        }
        return isChanged;
    }

    auto AnimatorUIService::DrawGestures(const Actor& actor, const ClipLibrary& library) -> void
    {
        {
            const bool isReady{ actor.IsVisible && this->IsDrawn(m_AnimatorStore.CopyScene()) };
            const DisabledScope blocked{ !isReady, "The actor is not on the screen." };
            // note: A file can have the name of another control.
            ImGui::PushID("Gestures");
            const float right{ ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x };
            bool isFirst{ true };
            for (const ClipFile& file : library.Files)
            {
                if (!file.Clip || file.Clip->IsLooping) continue;

                const ImGuiStyle& style{ ImGui::GetStyle() };
                const float width{ ImGui::CalcTextSize(file.Name.c_str(), nullptr, true).x + style.FramePadding.x * 2.0f };
                if (!std::exchange(isFirst, false) && ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right) ImGui::SameLine();
                if (ImGui::Button(file.Name.c_str())) m_AnimatorStore.PlayGesture(actor.Id, file.Name);
                blocked.Tooltip(file.Clip->Description.empty() ? "Plays this gesture once over the clip." : file.Clip->Description.c_str());
            }
            ImGui::PopID();
        }

        GestureBlend blend{ m_AnimatorStore.GetBlend() };
        bool isChanged{ ImGui::SliderFloat("Gesture in", &blend.EnterSeconds, 0.0f, k_MaxShownBlend, "%.2f s", ImGuiSliderFlags_AlwaysClamp) };
        StatusGuiService::ShowTooltip("The seconds a gesture takes to come in. For every actor, and not saved in the scene.");
        isChanged |= ImGui::SliderFloat("Gesture out", &blend.ExitSeconds, 0.0f, k_MaxShownBlend, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
        StatusGuiService::ShowTooltip("The seconds before its end in which a gesture goes back to the clip. For every actor, and not saved in the scene.");
        isChanged |= ImGui::Checkbox("Only from the waist up", &blend.IsWaistUp);
        StatusGuiService::ShowTooltip("The legs follow the clip while a gesture runs.");
        if (isChanged) m_AnimatorStore.SetBlend(blend);
    }

    auto AnimatorUIService::DrawPose(Actor& actor) -> bool
    {
        GhostPoseOptions& pose{ actor.Pose };
        bool isChanged{ false };
        isChanged |= ImGui::SliderFloat("Hand height", &pose.HandHeight, -1.0f, 1.0f, "%.2f");
        StatusGuiService::ShowTooltip("Moves the wrists up from the place of the pose, in forearm lengths.");
        isChanged |= ImGui::SliderFloat("Hand width", &pose.HandWidth, -1.0f, 1.0f, "%.2f");
        StatusGuiService::ShowTooltip("Moves the wrists out from the place of the pose, in half shoulder widths.");
        isChanged |= ImGui::SliderFloat("Hand forward", &pose.HandForward, -1.0f, 1.0f, "%.2f");
        StatusGuiService::ShowTooltip("Moves the wrists forward from the place of the pose, in forearm lengths.");
        isChanged |= ImGui::SliderFloat("Hand roll", &pose.HandRollDegrees, -180.0f, 180.0f, "%.0f deg");
        StatusGuiService::ShowTooltip("Turns each palm about its fingers, mirrored on both hands.");
        isChanged |= ImGui::SliderFloat("Hand bend", &pose.HandBendDegrees, -90.0f, 90.0f, "%.0f deg");
        StatusGuiService::ShowTooltip("Bends each hand at the wrist, after the roll: positive toward the palm, negative toward the back of the hand.");
        isChanged |= ImGui::SliderFloat("Hand side", &pose.HandSideDegrees, -60.0f, 60.0f, "%.0f deg");
        StatusGuiService::ShowTooltip("Tilts each hand at the wrist, after the bend: positive toward the thumb, negative toward the little finger.");
        isChanged |= ImGui::SliderFloat("Head tilt", &pose.HeadTiltDegrees, -45.0f, 45.0f, "%.0f deg");
        StatusGuiService::ShowTooltip("Added to the head tilt of the pose, up positive.");
        isChanged |= ImGui::SliderFloat("Shoulders", &pose.ClavicleShare, 0.0f, 0.6f, "%.2f");
        StatusGuiService::ShowTooltip("The share of the turn of each arm the clavicle takes: the shoulders rise with the arms.");
        if (pose.Kind == PoseKind::SixSeven)
        {
            isChanged |= ImGui::SliderFloat("Cycle", &pose.CycleSeconds, 0.2f, 2.0f, "%.2f s");
            StatusGuiService::ShowTooltip("The seconds of one up and down of both hands.");
            isChanged |= ImGui::SliderFloat("Amplitude", &pose.Amplitude, 0.0f, 1.0f, "%.2f");
            StatusGuiService::ShowTooltip("How far each hand goes up and down, in forearm lengths.");
        }

        if (ImGui::Button("Reset pose"))
        {
            pose = GhostPoseOptions{ .Kind = pose.Kind };
            isChanged = true;
        }
        StatusGuiService::ShowTooltip("Puts every value of this pose back to its start.");
        return isChanged;
    }

    auto AnimatorUIService::RequestPlace(std::uint32_t actor) -> void
    {
        const std::optional<GameCamera> camera{ m_GameCameraService.Read() };
        if (actor == 0) return;
        if (!camera)
        {
            m_AnimatorStore.SetNote("not placed, there is no camera of a match");
            return;
        }

        m_AnimatorStore.RequestPlace(PlaceRequest{ .Actor = actor, .Origin = camera->Position, .Direction = camera->Forward, .Stamp = std::chrono::steady_clock::now() });
    }

    auto AnimatorUIService::DrawLooks() -> void
    {
        ImGui::SeparatorText("Looks");

        const auto tick{ m_TickStore.Acquire() };
        const std::uint32_t biped{ FindLocalBiped(tick ? tick->Players.get() : nullptr) };
        const std::string name{ CleanLookName(m_LookName.data()) };

        ImGui::InputTextWithHint("##LookName", "Name of the look", m_LookName.data(), m_LookName.size());
        ImGui::SameLine();
        {
            const DisabledScope blocked{ name.empty() || biped == k_NoHandle, name.empty() ? "Write a name first." : "You need to be alive in a match." };
            if (ImGui::Button("Save my Spartan")) m_LookStore.RequestSave(GhostLookRequest{ .Name = name, .Biped = biped });
            blocked.Tooltip("Keeps your armor, visor and colors with this name, also in first person. In a match with teams the colors are the ones of the "
                "team. A name already used is replaced.");
        }

        const std::string note{ m_LookStore.GetNote() };
        if (!note.empty()) ImGui::TextDisabled("%s", note.c_str());

        const std::vector<std::string> names{ m_LookStore.ListNames() };
        if (names.empty()) ImGui::TextDisabled("No looks yet. The saved ones are read when a match is drawn.");
        for (const std::string& look : names) ImGui::BulletText("%s", look.c_str());
    }
}