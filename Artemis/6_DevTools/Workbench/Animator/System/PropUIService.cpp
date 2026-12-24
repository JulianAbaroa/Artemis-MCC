module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Animator.System;
import :Props;

import Common.Math.Type;
import Common.Math.System;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.System;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::Type::ActorStatus;
    using Engine::Render::DrawCapture::Type::PropStatus;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::PlaceRequest;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropMoment;
    using DevTools::Viewer::Animator::Type::PropStretch;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Animator::Type::StretchKind;

    using Common::Math::System::Add;
    using Common::Math::System::Scale;
    using Engine::Render::DrawCapture::Type::k_MaxLookNameBytes;
    using DevTools::Viewer::Animator::System::FindClip;
    using DevTools::Viewer::Animator::System::GrabAt;
    using DevTools::Viewer::Animator::System::PutStretch;
    using DevTools::Viewer::Animator::System::StretchAt;
    using DevTools::Viewer::Animator::Type::k_MaxProps;
    using DevTools::Viewer::Animator::Type::k_MaxStretches;
    using DevTools::Viewer::Animator::Type::k_MaxStretchSeconds;

    // The nodes an object is held with most, before the rest of the ones of the model.
    constexpr std::array<std::pair<const char*, std::string_view>, 6> k_HoldNodes{ std::pair{ "Right hand", std::string_view{ "b_r_hand" } },
        std::pair{ "Left hand", std::string_view{ "b_l_hand" } }, std::pair{ "Hips", std::string_view{ "b_pelvis" } }, std::pair{ "Head", std::string_view{ "b_head" } },
        std::pair{ "Right foot", std::string_view{ "b_r_foot" } }, std::pair{ "Left foot", std::string_view{ "b_l_foot" } } };

    constexpr std::array<std::pair<StretchKind, const char*>, 5> k_KindLabels{ std::pair{ StretchKind::Loose, "At a place" }, std::pair{ StretchKind::Attached, "Held" },
        std::pair{ StretchKind::Stay, "Stays where it was left" }, std::pair{ StretchKind::Flight, "Flies" }, std::pair{ StretchKind::Hidden, "Not seen" } };

    // How far in front of the camera an object is brought, and how far a throw goes at first, in world units.
    constexpr float k_InFront{ 1.0f };
    constexpr float k_ThrowLength{ 2.0f };

    constexpr float k_PlaceDrag{ 0.005f };
    constexpr float k_TurnDrag{ 0.5f };
    constexpr float k_TimeDrag{ 0.01f };
    constexpr float k_MaxShownFlight{ 5.0f };
    constexpr float k_MaxShownArc{ 3.0f };
    constexpr float k_MaxShownSpin{ 5.0f };

    auto LabelOf(StretchKind kind) -> const char*
    {
        const auto named{ std::ranges::find(k_KindLabels, kind, [](const auto& entry) { return entry.first; }) };
        return named != k_KindLabels.end() ? named->second : k_KindLabels.front().second;
    }

    auto DescribeStretch(const PropStretch& stretch) -> std::string
    {
        if (stretch.Kind == StretchKind::Attached) return std::format("{:.2f} s  Held by {}", stretch.Start, stretch.Node);
        if (stretch.Kind == StretchKind::Flight) return std::format("{:.2f} s  Flies {}{:.2f} s", stretch.Start, stretch.IsToCamera ? "to the camera, " : "", stretch.Seconds);
        return std::format("{:.2f} s  {}", stretch.Start, LabelOf(stretch.Kind));
    }
}

namespace DevTools::Workbench::Animator::System
{
    auto PropUIService::Draw(const Scene& scene) -> void
    {
        ImGui::PushID("Props");
        ImGui::SeparatorText("Objects");
        ImGui::TextWrapped("Drawing an object for the first time can close the game: some materials ask the match for their object, and a copy is not in it. Artemis answers "
            "for it, but each kind of object has to be tried once.");

        if (scene.Props.size() > m_KnownProps) m_SelectedProp = scene.Props.back().Id;
        m_KnownProps = scene.Props.size();
        {
            const DisabledScope blocked{ scene.Props.size() >= k_MaxProps, "The scene is full." };
            if (ImGui::Button("Copy the object the camera looks at")) this->RequestCopy();
            blocked.Tooltip("Adds a copy beside it. The object of the match is not touched. What became of it is written under Scenes.");
        }

        const auto selected{ std::ranges::find(scene.Props, m_SelectedProp, &Prop::Id) };
        ImGui::SameLine();
        {
            const DisabledScope blocked{ selected == scene.Props.end(), "Pick an object first." };
            if (ImGui::Button("Delete object")) m_AnimatorStore.RemoveProp(m_SelectedProp);
        }

        this->DrawHeldTime(scene);
        for (const Prop& prop : scene.Props)
        {
            const std::string label{ std::format("{}{}##{}", prop.Name.empty() ? "(no name)" : prop.Name, prop.IsVisible ? "" : " (hidden)", prop.Id) };
            if (ImGui::Selectable(label.c_str(), prop.Id == m_SelectedProp)) m_SelectedProp = prop.Id;
        }

        if (selected != scene.Props.end()) this->DrawProp(scene, *selected);
        ImGui::PopID();
    }

    auto PropUIService::DrawHeldTime(const Scene& scene) -> void
    {
        const std::optional<ActorHold> hold{ m_PropStore.GetHold() };
        if (!hold) return;

        const auto actor{ std::ranges::find(scene.Actors, hold->Actor, &Actor::Id) };
        if (actor == scene.Actors.end())
        {
            m_PropStore.SetHold(std::nullopt);
            return;
        }

        ImGui::Text("The time of %s is stopped.", actor->Name.c_str());
        ImGui::SameLine();
        if (ImGui::Button("Go on")) m_PropStore.SetHold(std::nullopt);
    }

    auto PropUIService::DrawProp(const Scene& scene, Prop prop) -> void
    {
        ImGui::PushID(static_cast<int>(prop.Id));
        ImGui::Separator();
        ImGui::TextDisabled("%s.%s", prop.Tag.c_str(), prop.Group.c_str());
        this->DrawTry(prop);

        const std::shared_ptr<const ClipLibrary> library{ m_ClipStore.Share() };
        const std::optional<PropMoment> moment{ m_PropStore.GetMoment(prop.Id) };
        bool isChanged{ ImGui::Checkbox("Visible", &prop.IsVisible) };
        std::array<char, k_MaxLookNameBytes + 1> name{};
        std::ranges::copy(std::string_view{ prop.Name }.substr(0, k_MaxLookNameBytes), name.begin());
        if (ImGui::InputText("Name", name.data(), name.size()))
        {
            prop.Name = name.data();
            isChanged = true;
        }
        isChanged |= this->DrawPlace(prop);
        isChanged |= this->DrawActor(scene, *library, prop);
        if (prop.Actor != 0)
        {
            isChanged |= this->DrawTime(*library, moment, prop);
            isChanged |= this->DrawStretches(moment, prop);
        }

        if (isChanged) m_AnimatorStore.EditProp(prop);
        ImGui::PopID();
    }

    auto PropUIService::DrawTry(const Prop& prop) -> void
    {
        if (!m_AnimatorStore.IsTried(prop))
        {
            if (ImGui::Button("Try it")) m_AnimatorStore.TryProp(prop.Id);
            StatusGuiService::ShowTooltip("Draws this kind of object from now on, until Artemis is loaded again. Save the scene first: if the game closes, the scene loads without drawing it.");
            ImGui::SameLine();
            ImGui::TextWrapped("Not drawn yet: it has to be tried in each session.");
            return;
        }

        const ActorStatus status{ m_ActorStore.GetStatus() };
        const auto found{ std::ranges::find(status.Props, prop.Id, &PropStatus::Id) };
        if (!m_AnimatorStore.IsOnStage()) ImGui::TextDisabled("Tick Show the actors to see it.");
        else if (status.IsTheaterOn) ImGui::TextWrapped("Not drawn while the theater has runs loaded.");
        else if (found == status.Props.end()) ImGui::TextDisabled("Not on the screen.");
        else if (!found->Problem.empty()) ImGui::TextWrapped("Not drawn: %s.", found->Problem.c_str());
        else ImGui::TextDisabled("Drawn in %u frames of this match.", found->DrawnFrames);
    }

    auto PropUIService::DrawPlace(Prop& prop) -> bool
    {
        bool isChanged{ ImGui::DragFloat3("Position", &prop.Position.X, k_PlaceDrag, 0.0f, 0.0f, "%.3f") };
        StatusGuiService::ShowTooltip("Where it is before its first stretch.");
        isChanged |= ImGui::DragFloat3("Roll, pitch, yaw", &prop.Turn.X, k_TurnDrag, 0.0f, 0.0f, "%.1f");
        if (ImGui::Button("Bring it to the camera"))
        {
            if (const std::optional<GameCamera> camera{ m_GameCameraService.Read() })
            {
                prop.Position = Add(camera->Position, Scale(camera->Forward, k_InFront));
                isChanged = true;
            }
        }
        StatusGuiService::ShowTooltip("Puts it 3 meters in front of the camera.");
        return isChanged;
    }

    auto PropUIService::DrawActor(const Scene& scene, const ClipLibrary& library, Prop& prop) -> bool
    {
        bool isChanged{ false };
        const auto actor{ std::ranges::find(scene.Actors, prop.Actor, &Actor::Id) };
        if (ImGui::BeginCombo("Goes with", actor != scene.Actors.end() ? actor->Name.c_str() : "No actor"))
        {
            if (ImGui::Selectable("No actor", prop.Actor == 0))
            {
                prop.Actor = 0;
                isChanged = true;
            }
            for (const Actor& other : scene.Actors)
            {
                if (!ImGui::Selectable(std::format("{}##{}", other.Name, other.Id).c_str(), other.Id == prop.Actor)) continue;

                prop.Actor = other.Id;
                isChanged = true;
            }
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("The actor whose time it follows, and whose hands it can be in.");
        if (prop.Actor == 0) return isChanged;

        if (ImGui::BeginCombo("Follows", prop.Gesture.empty() ? "The clip in a loop" : prop.Gesture.c_str()))
        {
            if (ImGui::Selectable("The clip in a loop", prop.Gesture.empty()))
            {
                prop.Gesture.clear();
                isChanged = true;
            }
            ImGui::PushID("Files");
            for (const ClipFile& file : library.Files)
            {
                if (!file.Clip || file.Clip->IsLooping || !ImGui::Selectable(file.Name.c_str(), file.Name == prop.Gesture)) continue;

                prop.Gesture = file.Name;
                isChanged = true;
            }
            ImGui::PopID();
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("What starts the time of the object again: each turn of the clip, or each time the gesture is played.");
        return isChanged;
    }

    auto PropUIService::DrawTime(const ClipLibrary& library, const std::optional<PropMoment>& moment, Prop& prop) -> bool
    {
        if (!moment || !moment->Body)
        {
            ImGui::TextWrapped("Its time and the hands of the actor are read when both are drawn.");
            return false;
        }

        const auto gesture{ prop.Gesture.empty() ? nullptr : FindClip(library, prop.Gesture) };
        const auto length{ static_cast<float>(gesture ? gesture->Duration : moment->Clock.Length) };
        auto seconds{ static_cast<float>(moment->Clock.Seconds) };
        ImGui::Text("Now at %.2f of %.2f s", seconds, length);

        const std::optional<ActorHold> hold{ m_PropStore.GetHold() };
        bool isHeld{ hold && hold->Actor == prop.Actor && hold->Gesture == prop.Gesture };
        const auto holdAt = [this, &prop](float time) { m_PropStore.SetHold(ActorHold{ .Actor = prop.Actor, .Gesture = prop.Gesture, .Seconds = time }); };
        if (ImGui::Checkbox("Stop the time", &isHeld))
        {
            if (isHeld) holdAt(seconds);
            else m_PropStore.SetHold(std::nullopt);
        }
        StatusGuiService::ShowTooltip("Holds the actor and its objects at one second, to put the object in its place there. The actor needs a clip.");
        if (isHeld && ImGui::SliderFloat("Second", &seconds, 0.0f, length, "%.2f s", ImGuiSliderFlags_AlwaysClamp)) holdAt(seconds);

        return this->DrawActions(*moment, prop);
    }

    auto PropUIService::DrawActions(const PropMoment& moment, Prop& prop) -> bool
    {
        const auto common{ std::ranges::find(k_HoldNodes, std::string_view{ m_Node }, [](const auto& entry) { return entry.second; }) };
        if (ImGui::BeginCombo("Hold it with", common != k_HoldNodes.end() ? common->first : m_Node.c_str(), ImGuiComboFlags_HeightLarge))
        {
            for (const auto& [label, node] : k_HoldNodes)
            {
                if (ImGui::Selectable(label, node == m_Node)) m_Node = node;
            }
            ImGui::SeparatorText("Every node");
            for (const std::string& node : moment.Body->Names)
            {
                if (ImGui::Selectable(node.c_str(), node == m_Node)) m_Node = node;
            }
            ImGui::EndCombo();
        }

        std::optional<PropStretch> added{};
        const auto start{ static_cast<float>(moment.Clock.Seconds) };
        {
            const bool isFull{ prop.Stretches.size() >= k_MaxStretches };
            const bool isOver{ moment.Clock.Elapsed > moment.Clock.Seconds };
            const char* const reason{ isFull ? "The object has no room for more stretches." : isOver ? "The gesture is over. Tick Stop the time and pick a second." :
                "The object is not seen at this second." };
            const DisabledScope blocked{ !moment.Place || isFull || isOver, reason };
            if (ImGui::Button("Grab it here")) added = GrabAt(moment, m_Node);
            blocked.Tooltip("From this second on it goes with that part of the actor, just as it is now.");
            ImGui::SameLine();
            if (ImGui::Button("Let go")) added = PropStretch{ .Start = start, .Kind = StretchKind::Stay };
            blocked.Tooltip("From this second on it stays where it was.");
            ImGui::SameLine();
            if (ImGui::Button("Throw to the camera")) added = PropStretch{ .Start = start, .Kind = StretchKind::Flight, .IsToCamera = true, .IsGone = true };
            blocked.Tooltip("From this second on it flies to the camera, and is gone when it gets there. With the clip in a loop it has to get there before the loop ends.");

            if (ImGui::Button("Throw ahead") && moment.Place)
            {
                const std::array<float, 3>& place{ moment.Place->Translation };
                const std::optional<GameCamera> camera{ m_GameCameraService.Read() };
                const Vec3 way{ camera ? Scale(camera->Forward, k_ThrowLength) : Vec3{} };
                added = PropStretch{ .Start = start, .Kind = StretchKind::Flight, .Position = Add(Vec3{ place[0], place[1], place[2] }, way) };
            }
            blocked.Tooltip("From this second on it flies 6 meters the way the camera looks. The end can be changed below.");
            ImGui::SameLine();
            if (ImGui::Button("Hide")) added = PropStretch{ .Start = start, .Kind = StretchKind::Hidden };
            blocked.Tooltip("From this second on it is not seen.");
        }
        return added && PutStretch(prop, std::move(*added));
    }

    auto PropUIService::DrawStretches(const std::optional<PropMoment>& moment, Prop& prop) -> bool
    {
        bool isChanged{ false };
        std::optional<std::size_t> deleted{};
        const std::optional<std::size_t> current{ moment ? StretchAt(prop, moment->Clock.Elapsed) : std::nullopt };
        for (std::size_t index{ 0 }; index < prop.Stretches.size(); ++index)
        {
            // note: A start moves only between its neighbors, so the list keeps its order while it is dragged.
            const float first{ index > 0 ? prop.Stretches[index - 1].Start : 0.0f };
            const float last{ index + 1 < prop.Stretches.size() ? prop.Stretches[index + 1].Start : k_MaxStretchSeconds };
            bool isDeleted{ false };
            ImGui::PushID(static_cast<int>(index));
            isChanged |= this->DrawStretch(prop.Stretches[index], first, last, isDeleted);
            if (index == current)
            {
                ImGui::SameLine();
                ImGui::TextDisabled("(now)");
            }
            ImGui::PopID();
            if (isDeleted) deleted = index;
        }

        if (deleted) prop.Stretches.erase(prop.Stretches.begin() + static_cast<std::ptrdiff_t>(*deleted));
        return isChanged || deleted.has_value();
    }

    auto PropUIService::DrawStretch(PropStretch& stretch, float first, float last, bool& isDeleted) -> bool
    {
        if (!ImGui::TreeNode("Stretch", "%s", DescribeStretch(stretch).c_str())) return false;

        bool isChanged{ ImGui::DragFloat("Starts at", &stretch.Start, k_TimeDrag, first, last, "%.2f s", ImGuiSliderFlags_AlwaysClamp) };
        if (ImGui::BeginCombo("What it does", LabelOf(stretch.Kind)))
        {
            for (const auto& [kind, label] : k_KindLabels)
            {
                if (!ImGui::Selectable(label, kind == stretch.Kind)) continue;

                stretch.Kind = kind;
                isChanged = true;
            }
            ImGui::EndCombo();
        }

        if (stretch.Kind == StretchKind::Attached)
        {
            if (stretch.Node.empty()) stretch.Node = m_Node;
            ImGui::TextDisabled("%s", stretch.Node.c_str());
        }
        if (stretch.Kind == StretchKind::Attached || stretch.Kind == StretchKind::Loose)
        {
            isChanged |= ImGui::DragFloat3("Place", &stretch.Position.X, k_PlaceDrag, 0.0f, 0.0f, "%.3f");
            StatusGuiService::ShowTooltip("In the world, or from the part of the actor that holds it.");
            isChanged |= ImGui::DragFloat3("Roll, pitch, yaw", &stretch.Turn.X, k_TurnDrag, 0.0f, 0.0f, "%.1f");
        }
        if (stretch.Kind == StretchKind::Flight)
        {
            isChanged |= ImGui::Checkbox("To the camera", &stretch.IsToCamera);
            if (!stretch.IsToCamera) isChanged |= ImGui::DragFloat3("To", &stretch.Position.X, k_PlaceDrag, 0.0f, 0.0f, "%.3f");
            isChanged |= ImGui::SliderFloat("Takes", &stretch.Seconds, 0.0f, k_MaxShownFlight, "%.2f s");
            isChanged |= ImGui::SliderFloat("Arc", &stretch.Arc, 0.0f, k_MaxShownArc, "%.2f");
            StatusGuiService::ShowTooltip("How high it rises over the straight line, in units of the game: 0.33 is a meter.");
            isChanged |= ImGui::SliderFloat("Turns per second", &stretch.Spin, -k_MaxShownSpin, k_MaxShownSpin, "%.1f");
            isChanged |= ImGui::Checkbox("Gone when it arrives", &stretch.IsGone);
        }
        isDeleted = ImGui::Button("Delete stretch");
        ImGui::TreePop();
        return isChanged;
    }

    auto PropUIService::RequestCopy() -> void
    {
        const std::optional<GameCamera> camera{ m_GameCameraService.Read() };
        if (!camera)
        {
            m_AnimatorStore.SetNote("not copied, there is no camera of a match");
            return;
        }

        m_AnimatorStore.RequestPlace(PlaceRequest{ .IsCopy = true, .Origin = camera->Position, .Direction = camera->Forward, .Stamp = std::chrono::steady_clock::now() });
    }
}