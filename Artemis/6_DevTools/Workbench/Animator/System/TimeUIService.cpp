module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Animator.System;
import :Time;

import Animation.Clip.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

namespace
{
    using Animation::Clip::Type::AnimationClip;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ClipSection;

    using DevTools::Viewer::Animator::Type::k_MinSection;

    // The frames per second of a clip made of keys, which has none of its own.
    constexpr double k_KeyedFps{ 30.0 };
    constexpr float k_SectionDrag{ 0.05f };
}

namespace DevTools::Workbench::Animator::System
{
    auto TimeUIService::Draw(std::uint32_t actor, const std::string& gesture, const AnimationClip& clip, double now) -> void
    {
        // note: The end of a loop is its start, so the last second of one is its last frame.
        const double fps{ clip.Fps > 0.0 ? clip.Fps : k_KeyedFps };
        const double end{ clip.IsLooping ? (std::max)(clip.Duration - (1.0 / fps), 0.0) : clip.Duration };
        const std::optional<ActorHold> hold{ m_ClockStore.GetHold(actor) };
        const bool isHere{ hold && hold->Gesture == gesture };
        const double second{ isHere ? (std::min)(hold->Seconds, end) : now };
        const auto stopAt = [&](double seconds)
        {
            m_ClockStore.Stop(ActorHold{ .Actor = actor, .Gesture = gesture, .Seconds = std::clamp(seconds, 0.0, end) });
        };

        ImGui::PushID("Time");
        bool isHeld{ isHere };
        if (ImGui::Checkbox("Stop the time", &isHeld))
        {
            if (isHeld) stopAt(second);
            else m_ClockStore.GoOn(actor);
        }
        StatusGuiService::ShowTooltip("Holds the actor and its objects at one second. Untick it to go on from there. The actor needs a clip.");
        ImGui::SameLine();
        if (ImGui::Button("Back a frame")) stopAt((std::round(second * fps) - 1.0) / fps);
        ImGui::SameLine();
        if (ImGui::Button("On a frame")) stopAt((std::round(second * fps) + 1.0) / fps);

        auto shown{ static_cast<float>(second) };
        if (ImGui::SliderFloat("Second", &shown, 0.0f, static_cast<float>(end), "%.2f s", ImGuiSliderFlags_AlwaysClamp)) stopAt(shown);
        StatusGuiService::ShowTooltip("Moving it stops the time there. Ctrl and a click to write the second.");
        if (hold && !isHere)
        {
            ImGui::TextWrapped("Its time is stopped in %s.", hold->Gesture.empty() ? "its clip" : std::format("the gesture {}", hold->Gesture).c_str());
            ImGui::SameLine();
            if (ImGui::Button("Go on")) m_ClockStore.GoOn(actor);
        }

        if (gesture.empty()) this->DrawSection(actor, clip, second);
        ImGui::PopID();
    }

    auto TimeUIService::DrawSection(std::uint32_t actor, const AnimationClip& clip, double now) -> void
    {
        const std::optional<ClipSection> section{ m_ClockStore.GetSection(actor) };
        if (ImGui::Button("From the start"))
        {
            m_ClockStore.PlayFrom(actor, section ? section->First : 0.0);
            m_ClockStore.SetSection(actor, section);
        }
        StatusGuiService::ShowTooltip("Plays the clip from its start, or from the start of the part that is repeated.");
        ImGui::SameLine();

        bool isRepeating{ section.has_value() };
        {
            const DisabledScope blocked{ !section && clip.Duration < k_MinSection, "The clip is too short to repeat a part of it." };
            if (ImGui::Checkbox("Repeat a part", &isRepeating)) m_ClockStore.SetSection(actor, isRepeating ? std::optional{ ClipSection{ .Last = clip.Duration } } : std::nullopt);
            blocked.Tooltip("Plays only the seconds between two, again and again.");
        }
        if (!section) return;

        auto first{ static_cast<float>(section->First) };
        auto last{ static_cast<float>(section->Last) };
        bool isChanged{ ImGui::DragFloatRange2("Part", &first, &last, k_SectionDrag, 0.0f, static_cast<float>(clip.Duration), "from %.2f s", "to %.2f s", ImGuiSliderFlags_AlwaysClamp) };
        if (ImGui::Button("It starts here"))
        {
            first = static_cast<float>(now);
            if (last - first < k_MinSection) last = static_cast<float>(clip.Duration);
            isChanged = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("It ends here"))
        {
            last = static_cast<float>(now);
            if (last - first < k_MinSection) first = 0.0f;
            isChanged = true;
        }
        if (isChanged) m_ClockStore.SetSection(actor, ClipSection{ .First = first, .Last = last });
    }
}