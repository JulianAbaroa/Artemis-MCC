module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Animator.System;

import Common.Engine.Type;
import Engine.Render.DrawCapture.System;
import Perception.Players.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Gui.Widget.System;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostLookRequest;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Gui::Widget::System::DisabledScope;

    using Common::Engine::Type::k_NoHandle;
    using Engine::Render::DrawCapture::System::CleanLookName;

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
    AnimatorUIService::AnimatorUIService(GhostLookStore& lookStore, const TickStore& tickStore) : m_LookStore(lookStore), m_TickStore(tickStore) {}

    auto AnimatorUIService::Draw() -> void
    {
        this->DrawLooks();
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