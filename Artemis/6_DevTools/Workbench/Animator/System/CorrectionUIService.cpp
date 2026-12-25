module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Animator.System;
import :Correction;

import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Correction.Type;
import Animation.Correction.System;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import std;

namespace
{
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::NodePose;
    using Animation::Correction::Type::ClipCorrection;
    using Animation::Correction::Type::ContactLimb;
    using Animation::Correction::Type::ContactPlace;
    using Animation::Correction::Type::CorrectionKey;
    using Animation::Correction::Type::CorrectionKind;
    using Animation::Correction::Type::CorrectionList;
    using Animation::Correction::Type::CorrectionSpan;
    using Animation::Correction::Type::NodeTurn;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ActorModel;
    using DevTools::Viewer::Animator::Type::CorrectionFile;
    using DevTools::Viewer::Animator::Type::CorrectionLibrary;
    using DevTools::Viewer::Animator::Type::EditedModel;
    using DevTools::Viewer::Animator::Type::PoseEdit;

    using Animation::Correction::System::AddCorrection;
    using Animation::Correction::System::AddKey;
    using Animation::Correction::System::FindMiss;
    using Animation::Correction::System::MomentOf;
    using Animation::Correction::System::PlaceOf;
    using DevTools::Viewer::Animator::System::FindClip;
    using DevTools::Viewer::Animator::System::PoseOfClip;
    using Animation::Correction::Type::k_ContactLimbs;
    using Animation::Correction::Type::k_MaxCorrectionKeys;
    using Animation::Correction::Type::k_MaxCorrections;
    using Animation::Correction::Type::k_MaxCorrectionSeconds;
    using DevTools::Viewer::Animator::Type::k_MaxPoseName;
    using DevTools::Viewer::Animator::Type::k_SkeletonName;

    constexpr float k_CorrectionDrag{ 0.01f };

    // The hands and the feet, in the order of k_ContactLimbs.
    constexpr std::array<const char*, k_ContactLimbs.size()> k_LimbLabels{ "Right hand", "Left hand", "Right foot", "Left foot" };

    // The centimeters of a world unit (10 feet), and the farthest from its place a contact is not told, in centimeters.
    constexpr float k_CentimetersPerUnit{ 304.8f };
    constexpr float k_SmallMiss{ 0.5f };
    constexpr float k_PlaceDrag{ 0.001f };

    // The farthest a contact is put from the actor by hand, in world units.
    constexpr float k_MaxPlace{ 10.0f };

    // The bones of a correction that are named, before only counting the rest.
    constexpr std::size_t k_ShownBones{ 6 };

    // Draws a field for a short text. return: Whether it changed.
    auto DrawField(const char* label, const char* hint, std::string& text) -> bool
    {
        std::array<char, k_MaxPoseName + 1> buffer{};
        std::ranges::copy(text.substr(0, k_MaxPoseName), buffer.begin());
        if (!ImGui::InputTextWithHint(label, hint, buffer.data(), buffer.size())) return false;

        text = buffer.data();
        return true;
    }

    auto BonesOf(const ClipCorrection& item) -> std::string
    {
        std::vector<std::string> bones{};
        for (const CorrectionKey& key : item.Keys)
        {
            for (const NodeTurn& turn : key.Turns)
            {
                if (!std::ranges::contains(bones, turn.Node)) bones.push_back(turn.Node);
            }
        }

        std::string text{};
        for (const std::string& bone : bones | std::views::take(k_ShownBones)) text += std::format("{}{}", text.empty() ? "" : ", ", bone);
        if (bones.size() > k_ShownBones) text += std::format(" and {} more", bones.size() - k_ShownBones);
        return text.empty() ? "only the place of the hips" : text;
    }

    auto KindText(CorrectionKind kind) -> std::string_view
    {
        if (kind == CorrectionKind::Contact) return "holds";
        return kind == CorrectionKind::Add ? "adds" : "replaces";
    }
}

namespace DevTools::Workbench::Animator::System
{
    auto CorrectionUIService::TakeList(const std::string& name) -> std::optional<CorrectionList>
    {
        if (std::exchange(m_Clip, name) != name)
        {
            m_Selected = 0;
            m_Deleted.reset();
            m_Note.clear();
        }

        m_Base.reset();
        const std::shared_ptr<const CorrectionLibrary> library{ m_Store.Share() };
        if (library->Version == 0)
        {
            ImGui::TextWrapped("The corrections are read when the actors are shown.");
            return std::nullopt;
        }

        const auto file{ std::ranges::find(library->Files, name, &CorrectionFile::Clip) };
        if (file != library->Files.end() && !file->Problem.empty())
        {
            ImGui::TextWrapped("Animator\\Corrections\\%s.json is not used: %s. Fix it or take it away to correct this clip.", name.c_str(), file->Problem.c_str());
            return std::nullopt;
        }
        if (file == library->Files.end() || !file->List) return CorrectionList{ .Clip = name, .Skeleton = std::string{ k_SkeletonName } };
        m_Base = file->List;
        return *m_Base;
    }

    auto CorrectionUIService::DrawList(std::uint32_t actor, const std::string& name, const AnimationClip& clip, double now) -> void
    {
        if (!ImGui::TreeNodeEx("Corrections", ImGuiTreeNodeFlags_DefaultOpen)) return;

        ImGui::PushID("Corrections");
        if (std::optional<CorrectionList> list{ this->TakeList(name) })
        {
            bool isChanged{ false };
            if (list->Items.empty()) ImGui::TextWrapped("None. Stop the time where the clip is wrong, press Edit pose, and keep what you turn as a correction.");
            for (std::size_t index{ 0 }; index < list->Items.size(); ++index)
            {
                ClipCorrection& item{ list->Items[index] };
                ImGui::PushID(static_cast<int>(index));
                isChanged |= ImGui::Checkbox("##On", &item.IsOn);
                StatusGuiService::ShowTooltip("Whether it is used.");
                ImGui::SameLine();
                const std::string label{ std::format("{:.2f} s  {}  {}###Item", item.Span.At, KindText(item.Kind), item.Name.empty() ? "(no name)" : item.Name) };
                if (ImGui::Selectable(label.c_str(), index == m_Selected)) m_Selected = index;
                ImGui::PopID();
            }

            if (m_Selected < list->Items.size())
            {
                isChanged |= this->DrawItem(actor, list->Items[m_Selected], clip);
                if (ImGui::Button("Delete"))
                {
                    const auto place{ list->Items.begin() + static_cast<std::ptrdiff_t>(m_Selected) };
                    m_Deleted.emplace(m_Selected, std::move(*place));
                    list->Items.erase(place);
                    if (m_Selected > 0) --m_Selected;
                    isChanged = true;
                }
            }
            if (m_Deleted && list->Items.size() < k_MaxCorrections)
            {
                if (m_Selected < list->Items.size()) ImGui::SameLine();
                if (ImGui::Button("Undo the delete"))
                {
                    m_Selected = (std::min)(m_Deleted->first, list->Items.size());
                    list->Items.insert(list->Items.begin() + static_cast<std::ptrdiff_t>(m_Selected), std::move(m_Deleted->second));
                    m_Deleted.reset();
                    isChanged = true;
                }
            }

            // note: The clip of the model is the one of the last frame, which can be another one just after it is picked.
            const std::shared_ptr<const ActorModel> model{ m_ModelStore.Find(actor) };
            if (model && model->Clip.Clip.get() == &clip)
            {
                const std::optional<ActorHold> hold{ m_ClockStore.GetHold(actor) };
                const ClipCorrection contact{ .Kind = CorrectionKind::Contact, .Span = CorrectionSpan{ .At = now } };
                if (std::optional<CorrectionList> held{ this->DrawNewContact(*list, *model->Body, PoseOfClip(*model->Body, model->Clip, now), contact, hold && hold->Gesture.empty()) })
                {
                    list = std::move(held);
                    isChanged = true;
                }
            }
            if (isChanged) m_Store.Edit(name, m_Base, std::move(*list));
        }
        if (const std::string note{ m_Store.GetNote(name) }; !note.empty()) ImGui::TextWrapped("The corrections: %s.", note.c_str());
        ImGui::PopID();
        ImGui::TreePop();
    }

    auto CorrectionUIService::DrawItem(std::uint32_t actor, ClipCorrection& item, const AnimationClip& clip) -> bool
    {
        const auto goTo = [&](double seconds)
        {
            m_ClockStore.Stop(ActorHold{ .Actor = actor, .Seconds = std::clamp(seconds, 0.0, clip.Duration) });
        };

        ImGui::Indent();
        if (ImGui::Button("Go to it")) goTo(item.Span.At);
        StatusGuiService::ShowTooltip("Stops the time where it is all in.");
        bool isChanged{ DrawField("Name", "What it is for", item.Name) };
        isChanged |= this->DrawSeconds("At", item.Span.At, clip.Duration, "The second of the clip where it is all in. Its keys go with it.");
        isChanged |= this->DrawSeconds("Enter", item.Span.Enter, k_MaxCorrectionSeconds, "How long it takes to come in, before that second.");
        isChanged |= this->DrawSeconds("Hold", item.Span.Hold, k_MaxCorrectionSeconds, "How long it stays all in.");
        isChanged |= this->DrawSeconds("Exit", item.Span.Exit, k_MaxCorrectionSeconds, "How long it takes to go out, after that.");

        std::optional<std::size_t> gone{};
        for (std::size_t index{ 0 }; item.Keys.size() > 1 && index < item.Keys.size(); ++index)
        {
            ImGui::PushID(static_cast<int>(index));
            ImGui::Text("Key at %.2f s", item.Span.At + item.Keys[index].At);
            ImGui::SameLine();
            if (ImGui::Button("Go")) goTo(item.Span.At + item.Keys[index].At);
            ImGui::SameLine();
            if (ImGui::Button("Delete the key")) gone = index;
            if (item.Keys[index].At > item.Span.Hold)
            {
                ImGui::SameLine();
                ImGui::TextDisabled("after the hold, not reached");
            }
            ImGui::PopID();
        }
        if (gone)
        {
            item.Keys.erase(item.Keys.begin() + static_cast<std::ptrdiff_t>(*gone));
            isChanged = true;
        }

        const std::shared_ptr<const ActorModel> model{ m_ModelStore.Find(actor) };
        if (item.Kind == CorrectionKind::Contact) isChanged |= this->DrawContact(item, model.get());
        else ImGui::TextWrapped("Bones: %s.", BonesOf(item).c_str());
        if (item.Span.At > clip.Duration) ImGui::TextWrapped("It is after the end of the clip, which lasts %.2f s.", clip.Duration);
        if (model && model->Clip.Corrections && m_Selected < model->Clip.Corrections->Items.size())
        {
            const std::vector<std::string>& missing{ model->Clip.Corrections->Items[m_Selected].Missing };
            if (!missing.empty()) ImGui::TextWrapped("The model does not have %s%s.", missing.front().c_str(), missing.size() > 1 ? " and others" : "");
        }
        ImGui::Unindent();
        return isChanged;
    }

    auto CorrectionUIService::DrawContact(ClipCorrection& item, const ActorModel* model) -> bool
    {
        const auto limb{ std::ranges::find(k_ContactLimbs, item.Contact.Limb, &ContactLimb::Name) };
        if (limb != k_ContactLimbs.end()) ImGui::Text("%s", k_LimbLabels[static_cast<std::size_t>(limb - k_ContactLimbs.begin())]);

        ContactPlace moved{ item.Contact };
        bool isChanged{ ImGui::DragFloat3("Place", &moved.Position.X, k_PlaceDrag, -k_MaxPlace, k_MaxPlace, "%.3f", ImGuiSliderFlags_AlwaysClamp) };
        StatusGuiService::ShowTooltip("Of the wrist or the ankle, from the feet of the actor: ahead, to its left and up. It goes with the actor when you move it.");
        isChanged = isChanged && std::isfinite(moved.Position.X) && std::isfinite(moved.Position.Y) && std::isfinite(moved.Position.Z);
        if (isChanged) item.Contact = std::move(moved);

        if (model == nullptr || !model->Clip.Corrections || !model->Clip.Binding) return isChanged;
        if (std::exchange(m_MissStamp, model->Stamp) != model->Stamp || std::exchange(m_MissIndex, m_Selected) != m_Selected)
        {
            m_MissIndex = m_Selected;
            m_Miss = FindMiss(*model->Body, *model->Clip.Corrections, m_Selected, *model->Clip.Clip, *model->Clip.Binding);
        }
        const float missing{ m_Miss ? m_Miss->Distance * k_CentimetersPerUnit : 0.0f };
        if (missing > k_SmallMiss) ImGui::TextWrapped("It does not reach: %.1f cm are missing at %.2f s. Bring the body nearer with a correction, or move the place.", missing, m_Miss->Seconds);
        return isChanged;
    }

    auto CorrectionUIService::DrawNewContact(const CorrectionList& list, const Rig& rig, const NodePose& pose, ClipCorrection contact, bool isStill)
        -> std::optional<CorrectionList>
    {
        ImGui::PushID("Contact");
        std::optional<CorrectionList> held{};
        if (ImGui::BeginCombo("Hand or foot", k_LimbLabels[m_Limb]))
        {
            for (std::size_t index{ 0 }; index < k_LimbLabels.size(); ++index)
            {
                if (ImGui::Selectable(k_LimbLabels[index], index == m_Limb)) m_Limb = index;
            }
            ImGui::EndCombo();
        }
        {
            const bool isFull{ list.Items.size() >= k_MaxCorrections };
            const DisabledScope blocked{ isFull || !isStill, isFull ? "The clip has all the corrections it can have." : "Stop the time of the clip first." };
            const bool isAsked{ ImGui::Button("Keep it where it is") };
            blocked.Tooltip("From this second on, the hand or the foot stays at the place it has now, and the arm or the leg follows it. Set how long with Hold. Only its place is kept, "
                "not the rest of the pose.");
            const std::optional<ContactPlace> place{ isAsked ? PlaceOf(rig, pose, k_ContactLimbs[m_Limb].Name, m_IsTurnHeld) : std::nullopt };
            if (place)
            {
                contact.Contact = *place;
                held = list;
                held->Items.push_back(std::move(contact));
                m_Selected = held->Items.size() - 1;
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox("Also its turn", &m_IsTurnHeld);
        StatusGuiService::ShowTooltip("Keeps the palm or the sole turned as it is now too.");
        ImGui::PopID();
        return held;
    }

    auto CorrectionUIService::DrawSeconds(const char* label, double& seconds, double last, const char* tooltip) -> bool
    {
        auto shown{ static_cast<float>(seconds) };
        const bool isChanged{ ImGui::DragFloat(label, &shown, k_CorrectionDrag, 0.0f, static_cast<float>(last), "%.2f s", ImGuiSliderFlags_AlwaysClamp) };
        StatusGuiService::ShowTooltip(tooltip);
        if (isChanged && std::isfinite(shown)) seconds = std::clamp(static_cast<double>(shown), 0.0, k_MaxCorrectionSeconds);
        return isChanged;
    }

    auto CorrectionUIService::DrawCapture(std::uint32_t actor) -> void
    {
        const std::shared_ptr<const PoseEdit> edit{ m_EditStore.Share() };
        const EditedModel model{ m_EditStore.GetModel() };
        if (!edit || edit->Actor != actor || !edit->Pose || !model.Body) return;

        ImGui::SeparatorText("Correct the clip");
        ImGui::PushID("Capture");
        const std::shared_ptr<const AnimationClip> clip{ edit->Moment ? FindClip(*m_ClipStore.Share(), edit->Moment->Clip) : nullptr };
        if (!clip) ImGui::TextWrapped("Only the pose of a clip with no gesture over it can be kept as a correction. Stop editing, stop the time of the clip and edit it there.");
        else if (const std::optional<CorrectionList> list{ this->TakeList(edit->Moment->Clip) })
        {
            const Rig& rig{ *model.Body };
            const double seconds{ edit->Moment->Seconds };
            ImGui::Text("Second %.2f of %s", seconds, edit->Moment->Clip.c_str());
            DrawField("Name", "What it is for", m_Name);
            this->DrawSeconds("Enter", m_Span.Enter, k_MaxCorrectionSeconds, "How long it takes to come in, before this second.");
            this->DrawSeconds("Hold", m_Span.Hold, k_MaxCorrectionSeconds, "How long it stays all in, from this second on.");
            this->DrawSeconds("Exit", m_Span.Exit, k_MaxCorrectionSeconds, "How long it takes to go out, after that.");

            // note: What a contact holds goes on being held over the pose that is kept.
            for (const ClipCorrection& item : list->Items)
            {
                const auto limb{ std::ranges::find(k_ContactLimbs, item.Contact.Limb, &ContactLimb::Name) };
                if (item.Kind != CorrectionKind::Contact || !item.IsOn || limb == k_ContactLimbs.end() || MomentOf(item.Span, *clip, seconds).Weight <= 0.0) continue;

                ImGui::TextWrapped("%s: a contact holds its place%s here, whatever you move.", k_LimbLabels[static_cast<std::size_t>(limb - k_ContactLimbs.begin())],
                    item.Contact.Turn ? " and its turn" : "");
            }

            const auto add = [&](CorrectionKind kind)
            {
                std::optional<CorrectionList> added{ AddCorrection(*list, ClipCorrection{ .Kind = kind, .Name = m_Name, .Span = m_Span }, *clip, rig, seconds, *edit->Pose) };
                if (!added) m_Note = "Nothing was turned, so there is nothing to keep.";
                else m_Selected = added->Items.size() - 1;
                this->Finish(*edit, std::move(added));
            };
            {
                const DisabledScope blocked{ list->Items.size() >= k_MaxCorrections, "The clip has all the corrections it can have." };
                if (ImGui::Button("Add as a correction")) add(CorrectionKind::Add);
                blocked.Tooltip("Keeps only what you turned, over what the clip does. The rest of the clip goes on under it.");
                ImGui::SameLine();
                if (ImGui::Button("Replace the clip here")) add(CorrectionKind::Replace);
                blocked.Tooltip("Keeps the whole pose, in place of the clip while it holds.");
            }
            ClipCorrection contact{ .Kind = CorrectionKind::Contact, .Name = m_Name, .Span = m_Span };
            contact.Span.At = seconds;
            if (std::optional<CorrectionList> held{ this->DrawNewContact(*list, rig, *edit->Pose, std::move(contact), true) }) this->Finish(*edit, std::move(held));
            if (m_Selected < list->Items.size() && list->Items[m_Selected].Kind == CorrectionKind::Contact)
            {
                const ContactPlace& contact{ list->Items[m_Selected].Contact };
                const std::string label{ std::format("Move the contact at {:.2f} s to here###Move", list->Items[m_Selected].Span.At) };
                const bool isAsked{ ImGui::Button(label.c_str()) };
                StatusGuiService::ShowTooltip("The contact picked in the list takes the place its hand or foot has in this pose.");
                if (const std::optional<ContactPlace> place{ isAsked ? PlaceOf(rig, *edit->Pose, contact.Limb, contact.Turn.has_value()) : std::nullopt })
                {
                    CorrectionList moved{ *list };
                    moved.Items[m_Selected].Contact = *place;
                    moved.Items[m_Selected].IsOn = true;
                    this->Finish(*edit, std::move(moved));
                }
            }
            else if (m_Selected < list->Items.size())
            {
                const ClipCorrection& item{ list->Items[m_Selected] };
                const DisabledScope blocked{ item.Keys.size() >= k_MaxCorrectionKeys, "It has all the keys it can have." };
                const std::string label{ std::format("Add a key to the one at {:.2f} s###Key", item.Span.At) };
                if (ImGui::Button(label.c_str()))
                {
                    std::optional<CorrectionList> changed{ AddKey(*list, m_Selected, *clip, rig, seconds, *edit->Pose) };
                    if (!changed) m_Note = "The key was not kept: another one that replaces the clip is over it at this second, or it would hold too long.";
                    this->Finish(*edit, std::move(changed));
                }
                blocked.Tooltip("The one picked in the list has this pose at this second, and goes to it from its other keys. It holds up to here when it did not.");
            }
            if (!m_Note.empty()) ImGui::TextWrapped("%s", m_Note.c_str());
        }
        ImGui::PopID();
    }

    auto CorrectionUIService::Finish(const PoseEdit& edit, std::optional<CorrectionList> list) -> void
    {
        if (!list) return;
        if (!m_Store.Edit(edit.Moment->Clip, m_Base, std::move(*list)))
        {
            m_Note = "The file of the corrections changed just now. Press it again.";
            return;
        }

        m_Name.clear();
        m_Note.clear();
        m_ClockStore.Stop(ActorHold{ .Actor = edit.Actor, .Seconds = edit.Moment->Seconds });
        m_EditStore.End();
    }
}