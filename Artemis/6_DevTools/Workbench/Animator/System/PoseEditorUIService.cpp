module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Animator.System;
import :PoseEditor;

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Edit.Type;
import Animation.Edit.System;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.System;
import std;

namespace
{
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::NodePose;
    using Animation::Edit::Type::BoneAngles;
    using Animation::Edit::Type::BoneAxes;
    using Animation::Edit::Type::EditBone;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Animator::Type::Actor;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::EditedModel;
    using DevTools::Viewer::Animator::Type::PoseEdit;

    using Animation::Skeleton::System::FindSlot;
    using Animation::Player::System::ComposePose;
    using Animation::Edit::System::AnglesOf;
    using Animation::Edit::System::AxesOf;
    using Animation::Edit::System::MakePoseClip;
    using Animation::Edit::System::TurnOf;
    using DevTools::Viewer::Animator::System::FindClip;
    using DevTools::Viewer::Animator::System::PixelOf;
    using DevTools::Viewer::Animator::System::PoseNameOf;
    using DevTools::Viewer::Animator::System::PoseOfMoment;
    using DevTools::Viewer::Animator::System::SavedNameOf;
    using Animation::Skeleton::Type::k_NoNode;
    using Animation::Skeleton::Type::k_NoTurn;
    using Animation::Edit::Type::k_EditBones;
    using DevTools::Viewer::Animator::Type::k_SkeletonName;

    constexpr float k_MaxShownDegrees{ 180.0f };

    // The farthest the hips go from their rest with the sliders, in world units: down to the floor.
    constexpr float k_MaxShownHips{ 0.35f };

    // The mark of a bone, in pixels: a line with a dark edge and a point in its joint.
    constexpr ImU32 k_MarkColor{ IM_COL32(255, 170, 30, 255) };
    constexpr ImU32 k_EdgeColor{ IM_COL32(0, 0, 0, 200) };
    constexpr float k_MarkWidth{ 3.0f };
    constexpr float k_EdgeWidth{ 6.0f };
    constexpr float k_JointRadius{ 6.0f };

    // return: The place of a text that a slider or a combo shows, never null.
    auto TextOf(const std::string& text, const char* empty) -> const char*
    {
        return text.empty() ? empty : text.c_str();
    }

    // return: Whether one was picked, also the one there was.
    auto DrawClipCombo(const char* label, const char* none, const ClipLibrary& library, bool isLooping, std::string& picked) -> bool
    {
        bool isPicked{ false };
        if (!ImGui::BeginCombo(label, TextOf(picked, none))) return false;

        if (ImGui::Selectable(none, picked.empty()))
        {
            picked.clear();
            isPicked = true;
        }
        ImGui::PushID("Files");
        for (const ClipFile& file : library.Files)
        {
            if (!file.Clip || file.Clip->IsLooping != isLooping || !ImGui::Selectable(file.Name.c_str(), file.Name == picked)) continue;

            picked = file.Name;
            isPicked = true;
        }
        ImGui::PopID();
        ImGui::EndCombo();
        return isPicked;
    }
}

namespace DevTools::Workbench::Animator::System
{
    auto PoseEditorUIService::Draw(const Actor& actor, bool isDrawn) -> bool
    {
        const std::shared_ptr<const PoseEdit> edit{ m_Store.Share() };
        if (!edit || edit->Actor != actor.Id)
        {
            const bool isOther{ edit != nullptr };
            const DisabledScope blocked{ isOther || !isDrawn, isOther ? "Another actor is being edited. Press Stop editing on it first." : "The actor is not on the screen." };
            if (ImGui::Button("Edit pose"))
            {
                m_Store.Begin(actor.Id);
                m_Clip = actor.Motion == ActorMotion::Clip ? actor.Clip : std::string{};
            }
            blocked.Tooltip("Freezes the actor in the pose of its clip, or in its rest, and lets you turn its bones. What moves it goes on when you stop.");
            return false;
        }

        ImGui::SeparatorText("Pose");
        const bool isStopped{ ImGui::Button("Stop editing") };
        StatusGuiService::ShowTooltip("The actor goes back to its pose or clip. A pose that was not saved is lost.");
        if (isStopped)
        {
            m_Store.End();
            return false;
        }

        const EditedModel model{ m_Store.GetModel() };
        if (!edit->Pose || !model.Body || edit->Pose->Turns.size() != model.Body->Names.size())
        {
            ImGui::TextWrapped("Waiting for the actor to be drawn. The line under Show the actors says why it is not.");
            return true;
        }

        if (m_Serial != edit->Serial)
        {
            m_Serial = edit->Serial;
            m_History.Clear();
            m_Start = *edit->Pose;
            m_ClipSeconds = 0.0f;
            m_Gesture.clear();
            m_GestureSeconds = 0.0f;
        }
        if (!ImGui::IsAnyItemActive())
        {
            m_IsKept = false;
            m_HeldAngles.reset();
        }
        if (!isDrawn) ImGui::TextWrapped("The actor is not on the screen. Its pose is kept.");

        const std::shared_ptr<const ClipLibrary> library{ m_ClipStore.Share() };
        const Rig& rig{ *model.Body };
        NodePose pose{ *edit->Pose };
        ImGui::SameLine();
        const bool isUndone{ this->DrawHistory(pose) };
        bool isChanged{ this->DrawSource(rig, *library, pose) };
        isChanged |= this->DrawBones(rig, pose);

        // note: A slider that is held is one change in the history, from the pose there was when it was taken.
        if (isChanged && !std::exchange(m_IsKept, true)) m_History.Keep(*edit->Pose);
        this->DrawSave(rig, *library, pose);
        if (isDrawn) this->MarkBone(model, pose, k_EditBones[m_Bone]);
        if (isChanged || isUndone) m_Store.SetPose(std::move(pose));
        return true;
    }

    auto PoseEditorUIService::DrawHistory(NodePose& pose) -> bool
    {
        bool isChanged{ false };
        {
            const DisabledScope blocked{ !m_History.CanUndo(), "Nothing to undo." };
            if (ImGui::Button("Undo"))
            {
                m_History.Undo(pose);
                isChanged = true;
            }
        }
        ImGui::SameLine();
        {
            const DisabledScope blocked{ !m_History.CanRedo(), "Nothing to redo." };
            if (ImGui::Button("Redo"))
            {
                m_History.Redo(pose);
                isChanged = true;
            }
        }
        return isChanged;
    }

    auto PoseEditorUIService::DrawSource(const Rig& rig, const ClipLibrary& library, NodePose& pose) -> bool
    {
        if (!ImGui::TreeNode("Start from")) return false;

        bool isChanged{ DrawClipCombo("Clip or pose", "Rest", library, true, m_Clip) };
        StatusGuiService::ShowTooltip("Takes the whole pose from the rest, from a second of a clip or from a pose you saved. It replaces the one you have (Undo brings it back).");
        const std::shared_ptr<const AnimationClip> clip{ FindClip(library, m_Clip) };
        if (clip) isChanged |= ImGui::SliderFloat("Second", &m_ClipSeconds, 0.0f, static_cast<float>(clip->Duration), "%.2f s", ImGuiSliderFlags_AlwaysClamp);

        isChanged |= DrawClipCombo("Gesture", "None", library, false, m_Gesture);
        const std::shared_ptr<const AnimationClip> gesture{ FindClip(library, m_Gesture) };
        if (gesture)
        {
            isChanged |= ImGui::SliderFloat("Second of the gesture", &m_GestureSeconds, 0.0f, static_cast<float>(gesture->Duration), "%.2f s", ImGuiSliderFlags_AlwaysClamp);
            isChanged |= ImGui::Checkbox("Gesture only from the waist up", &m_IsWaistUp);
        }

        const bool isAsked{ ImGui::Button("Take it again") };
        StatusGuiService::ShowTooltip("Puts the pose of this moment again, without what you turned.");
        ImGui::SameLine();
        if (ImGui::Button("Back to the start"))
        {
            pose = m_Start;
            ImGui::TreePop();
            return true;
        }
        StatusGuiService::ShowTooltip("The pose the actor had when you pressed Edit pose.");

        if (isChanged || isAsked) pose = PoseOfMoment(rig, clip.get(), m_ClipSeconds, gesture.get(), m_GestureSeconds, m_IsWaistUp);
        ImGui::TreePop();
        return isChanged || isAsked;
    }

    auto PoseEditorUIService::DrawBones(const Rig& rig, NodePose& pose) -> bool
    {
        if (ImGui::BeginCombo("Bone", k_EditBones[m_Bone].Label.data(), ImGuiComboFlags_HeightLargest))
        {
            std::string_view group{};
            for (std::size_t index{ 0 }; index < k_EditBones.size(); ++index)
            {
                if (std::exchange(group, k_EditBones[index].Group) != k_EditBones[index].Group) ImGui::SeparatorText(k_EditBones[index].Group.data());
                if (ImGui::Selectable(k_EditBones[index].Label.data(), index == m_Bone)) m_Bone = index;
            }
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("It is marked in orange on the actor. What hangs from it goes with it.");

        const EditBone& bone{ k_EditBones[m_Bone] };
        const std::int16_t node{ FindSlot(rig, bone.Slot) };
        const std::optional<BoneAxes> axes{ AxesOf(rig, bone) };
        if (node == k_NoNode || !axes)
        {
            ImGui::TextWrapped("This model does not have the bone.");
            return false;
        }

        std::array<double, 4>& turn{ pose.Turns[static_cast<std::size_t>(node)] };
        const bool isMiddle{ !bone.Slot.starts_with("left_") && !bone.Slot.starts_with("right_") };
        BoneAngles angles{ m_HeldAngles.value_or(AnglesOf(*axes, turn)) };
        const char* sideways{ isMiddle ? "Left / right###Sideways" : "In / out###Sideways" };
        if (axes->IsAcross) sideways = "Down / up###Sideways";
        const auto drawAngle = [](const char* label, float& degrees) -> bool
        {
            return ImGui::SliderFloat(label, &degrees, -k_MaxShownDegrees, k_MaxShownDegrees, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
        };

        // note: The id does not change with the text, so the slider is the same one for every bone.
        bool isTurned{ drawAngle(axes->IsLevel ? "Down / up###Forward" : "Back / forward###Forward", angles.Forward) };
        isTurned |= drawAngle(sideways, angles.Sideways);
        StatusGuiService::ShowTooltip("Of the arms and the legs, toward the body or away from it.");
        isTurned |= drawAngle(isMiddle ? "Twist, left / right###Twist" : "Twist, in / out###Twist", angles.Twist);
        StatusGuiService::ShowTooltip("About the bone itself.");
        if (isTurned)
        {
            turn = TurnOf(*axes, angles);
            m_HeldAngles = angles;
        }

        const bool isHips{ bone.Slot == "hips" };
        bool isMoved{ false };
        if (isHips)
        {
            isMoved |= ImGui::SliderFloat("Hips back / forward", &pose.HipsOffset.X, -k_MaxShownHips, k_MaxShownHips, "%.3f", ImGuiSliderFlags_AlwaysClamp);
            isMoved |= ImGui::SliderFloat("Hips right / left", &pose.HipsOffset.Y, -k_MaxShownHips, k_MaxShownHips, "%.3f", ImGuiSliderFlags_AlwaysClamp);
            isMoved |= ImGui::SliderFloat("Hips down / up", &pose.HipsOffset.Z, -k_MaxShownHips, k_MaxShownHips, "%.3f", ImGuiSliderFlags_AlwaysClamp);
            StatusGuiService::ShowTooltip("In units of the game: 0.01 is 3 cm.");
        }

        if (ImGui::Button("Bone as it was"))
        {
            turn = m_Start.Turns[static_cast<std::size_t>(node)];
            if (isHips) pose.HipsOffset = m_Start.HipsOffset;
            isMoved = true;
        }
        StatusGuiService::ShowTooltip("The turn it had when you pressed Edit pose.");
        ImGui::SameLine();
        if (ImGui::Button("Bone to rest"))
        {
            turn = k_NoTurn;
            if (isHips) pose.HipsOffset = Vec3{};
            isMoved = true;
        }
        return isTurned || isMoved;
    }

    auto PoseEditorUIService::DrawSave(const Rig& rig, const ClipLibrary& library, const NodePose& pose) -> void
    {
        std::string name{ PoseNameOf(m_Name.data()) };
        const std::string saved{ SavedNameOf(library, name) };
        const bool isThere{ !saved.empty() };
        if (isThere) name = saved;
        ImGui::InputTextWithHint("##PoseName", "Name of the pose", m_Name.data(), m_Name.size());
        ImGui::SameLine();
        {
            const DisabledScope blocked{ name.empty(), "Write a name first." };
            if (ImGui::Button(isThere ? "Replace pose" : "Save pose")) m_Store.RequestSave(MakePoseClip(rig, pose, name, k_SkeletonName));
            blocked.Tooltip("Writes it to Animator\\Poses in the folder of Artemis. It is then in the list of clips of every actor, and in Start from to go on with it.");
        }

        const std::string note{ m_Store.GetNote() };
        if (!note.empty()) ImGui::TextDisabled("%s", note.c_str());
    }

    auto PoseEditorUIService::MarkBone(const EditedModel& model, const NodePose& pose, const EditBone& bone) -> void
    {
        const Rig& rig{ *model.Body };
        const std::int16_t node{ FindSlot(rig, bone.Slot) };
        const std::optional<GameCamera> camera{ m_GameCameraService.Read() };
        std::vector<BoneMatrix> nodes(rig.Names.size());
        if (node == k_NoNode || !camera || !ComposePose(rig, pose, model.Root, nodes)) return;

        const ImVec2 screen{ ImGui::GetIO().DisplaySize };
        const auto pixelOf = [&](std::int16_t index) -> std::optional<ImVec2>
        {
            const std::array<float, 3>& place{ nodes[static_cast<std::size_t>(index)].Translation };
            const std::optional<Vec2> pixel{ PixelOf(*camera, Vec2{ screen.x, screen.y }, Vec3{ place[0], place[1], place[2] }) };
            return pixel ? std::optional{ ImVec2{ pixel->X, pixel->Y } } : std::nullopt;
        };

        const std::optional<ImVec2> joint{ pixelOf(node) };
        if (!joint) return;

        // note: Behind the windows of the panel and over the game. The bones a check of collisions finds (AN.3f) are to be marked here too, in red.
        ImDrawList& canvas{ *ImGui::GetBackgroundDrawList() };
        const std::int16_t next{ FindSlot(rig, bone.Next) };
        const std::optional<ImVec2> end{ next != k_NoNode ? pixelOf(next) : std::nullopt };
        if (end)
        {
            canvas.AddLine(*joint, *end, k_EdgeColor, k_EdgeWidth);
            canvas.AddLine(*joint, *end, k_MarkColor, k_MarkWidth);
        }
        canvas.AddCircleFilled(*joint, k_JointRadius + 1.5f, k_EdgeColor);
        canvas.AddCircleFilled(*joint, k_JointRadius, k_MarkColor);
    }
}