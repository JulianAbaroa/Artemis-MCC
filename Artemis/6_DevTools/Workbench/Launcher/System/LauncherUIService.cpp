module;

#include "External/imgui/imgui.h"
#include "External/imgui/imgui_internal.h"

module DevTools.Workbench.Launcher.System;

import DevTools.Viewer.Geometry.Type;
import std;

namespace
{
    using DevTools::Workbench::Launcher::Type::Tab;
    using DevTools::Viewer::Geometry::Type::Icon;
    using DevTools::Viewer::Geometry::Type::IconId;

    using DevTools::Viewer::Geometry::Type::IconOf;

    using DevTools::Workbench::Launcher::Type::ToIndex;

    using DevTools::Workbench::Launcher::Type::k_TabCount;

    // Tabs in the order of the launcher buttons.
    constexpr std::array<Tab, k_TabCount> k_Tabs
    {
        Tab::Simulation,
        Tab::Viewer,
        Tab::Theater,
        Tab::Director,
        Tab::Animator,
        Tab::DefinitionsInspector,
        Tab::Settings,
        Tab::Logs,
    };

    // Texts and icon of a launcher button.
    struct TabInfo
    {
        const char* ShortLabel{};
        const char* Tooltip{};
        const Icon* Glyph{};
    };

    // Returns the texts and the icon of a tab.
    // note: A tab without an icon shows its short label.
    auto GetTabInfo(Tab tab) -> TabInfo
    {
        switch (tab)
        {
        case Tab::DefinitionsInspector: return { "Definitions", "Definitions Inspector", &IconOf(IconId::Definitions) };
        case Tab::Settings: return { "Settings", "Settings", &IconOf(IconId::Settings) };
        case Tab::Simulation: return { "Simulation", "Simulation", &IconOf(IconId::Simulation) };
        case Tab::Viewer: return { "Viewer", "Viewer", &IconOf(IconId::Viewer) };
        case Tab::Theater: return { "Theater", "Theater", &IconOf(IconId::Theater) };
        case Tab::Director: return { "Director", "Director", &IconOf(IconId::Director) };
        case Tab::Animator: return { "Animator", "Animator", nullptr };
        case Tab::Logs: return { "Logs", "Logs", &IconOf(IconId::Logs) };
        default: return { "?", "?", nullptr };
        }
    }

    // Fills the triangles of an icon in a square of the draw list (ICN.2, DA0412: the same table as the Viewer, no texture).
    // param center: The center of the square in screen pixels.
    // param side: The side of the square in pixels.
    auto DrawIcon(ImDrawList& drawList, const Icon& icon, ImVec2 center, float side, ImU32 color) -> void
    {
        const ImVec2 uv{ ImGui::GetFontTexUvWhitePixel() };

        for (std::size_t i{ 0 }; i + 2 < icon.Indices.size(); i += 3)
        {
            drawList.PrimReserve(3, 3);

            for (std::size_t k{ 0 }; k < 3; ++k)
            {
                const auto& v{ icon.Vertices[icon.Indices[i + k]] };
                drawList.PrimVtx(ImVec2(center.x + v.X * side, center.y - v.Y * side), uv, color);
            }
        }
    }

    const ImVec2 k_TabDefaultSize{ 1360.0f, 800.0f };
}

namespace DevTools::Workbench::Launcher::System
{
    auto LauncherUIService::OnInitialized() -> void
    {
        if (m_IsOpenOnStartHandled) return;
        m_IsOpenOnStartHandled = true;

        if (m_SettingsStore.IsOpenUIOnStartEnabled())
        {
            m_LauncherStore.SetVisible(true);
        }
    }

    auto LauncherUIService::Update() -> bool
    {
        if (m_LauncherStore.ConsumeToggleAllTabs()) this->ToggleAllTabs();

        if (m_SettingsStore.IsMenuResetPending())
        {
            m_SettingsStore.SetMenuResetPending(false);
            this->ResetTabs();
        }

        const bool isMenuVisible{ m_LauncherStore.IsVisible() ||
            m_LauncherStore.IsAnyTabVisible() };

        m_SettingsStore.SetMenuVisible(isMenuVisible);
        return isMenuVisible;
    }

    auto LauncherUIService::Draw(const FrameContext&) -> void
    {
        const bool isVisible{ m_LauncherStore.IsVisible() };
        const bool hasAppeared{ isVisible && !m_IsPreviouslyVisible };
        m_IsPreviouslyVisible = isVisible;

        if (!isVisible) return;

        const ImGuiViewport* viewport{ ImGui::GetMainViewport() };

        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always,
            ImVec2(0.5f, 0.5f));

        if (hasAppeared) ImGui::SetNextWindowFocus();

        const ImGuiWindowFlags flags{
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoDocking |
            ImGuiWindowFlags_AlwaysAutoResize };

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));

        if (ImGui::Begin("##launcher", nullptr, flags))
        {
            // Keep the launcher above the tabs without stealing keyboard focus.
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

            for (std::size_t i{ 0 }; i < k_Tabs.size(); ++i)
            {
                if (i > 0) ImGui::SameLine();

                ImGui::PushID(static_cast<int>(i));
                this->DrawToggleButton(k_Tabs[i]);
                ImGui::PopID();
            }
        }

        ImGui::End();

        ImGui::PopStyleVar();
    }

    auto LauncherUIService::DrawDockSpace() -> void
    {
        ImGuiViewport* viewport{ ImGui::GetMainViewport() };

        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::SetNextWindowViewport(viewport->ID);

        const ImGuiWindowFlags flags{
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoNavFocus |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoBackground };

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##dockspace", nullptr, flags);
        ImGui::PopStyleVar();

        const ImGuiID id{ ImGui::GetID("MainDockSpace") };
        ImGui::DockSpace(id, ImVec2(0, 0), ImGuiDockNodeFlags_PassthruCentralNode);

        ImGui::End();
    }

    auto LauncherUIService::DrawTab(Tab tab, const char* title, const TabContent& content) -> void
    {
        if (!m_LauncherStore.IsTabVisible(tab)) return;

        const ImGuiViewport* viewport{ ImGui::GetMainViewport() };

        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver,
            ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(k_TabDefaultSize, ImGuiCond_FirstUseEver);

        if (m_LauncherStore.ConsumeTabReset(tab))
        {
            ImGuiWindow* window{ ImGui::FindWindowByName(title) };
            if (window != nullptr && window->DockId != 0)
            {
                ImGui::SetWindowDock(window, 0, ImGuiCond_Always);
            }

            ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always,
                ImVec2(0.5f, 0.5f));
        }

        ImGuiWindowFlags flags{ ImGuiWindowFlags_None };
        if (m_SettingsStore.IsMenuLocked()) flags |= ImGuiWindowFlags_NoMove;

        bool isOpen{ true };

        if (ImGui::Begin(title, &isOpen, flags))
        {
            content();
        }

        ImGui::End();

        if (!isOpen) m_LauncherStore.SetTabVisible(tab, false);
    }

    auto LauncherUIService::DrawToggleButton(Tab tab) -> void
    {
        const TabInfo info{ GetTabInfo(tab) };
        const bool isActive{ m_LauncherStore.IsTabVisible(tab) };

        const float size{ ImGui::GetFontSize() * 2.2f };

        const ImVec4 tint{ isActive ?
            ImVec4(1.0f, 1.0f, 1.0f, 1.0f) :
            ImVec4(0.5f, 0.5f, 0.5f, 1.0f) };

        ImGui::PushStyleColor(ImGuiCol_Button, isActive ?
            ImVec4(0.2f, 0.55f, 0.2f, 1.0f) : ImVec4(0.25f, 0.25f, 0.25f, 1.0f));

        bool isPressed{ false };

        if (info.Glyph != nullptr)
        {
            const ImVec2 padding{ ImGui::GetStyle().FramePadding };
            isPressed = ImGui::Button("##icon", ImVec2(size + padding.x * 2.0f, size + padding.y * 2.0f));

            const ImVec2 min{ ImGui::GetItemRectMin() };
            const ImVec2 max{ ImGui::GetItemRectMax() };
            DrawIcon(*ImGui::GetWindowDrawList(), *info.Glyph, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f),
                size * 0.8f, ImGui::ColorConvertFloat4ToU32(tint));
        }
        else
        {
            ImGui::PushStyleColor(ImGuiCol_Text, tint);
            isPressed = ImGui::Button(info.ShortLabel, ImVec2(0.0f, size));
            ImGui::PopStyleColor();
        }

        ImGui::PopStyleColor();

        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", info.Tooltip);

        if (isPressed) m_LauncherStore.ToggleTab(tab);
    }

    auto LauncherUIService::ToggleAllTabs() -> void
    {
        if (m_LauncherStore.IsAnyTabVisible())
        {
            m_LauncherStore.SaveTabSnapshot();

            for (Tab tab : k_Tabs)
            {
                m_LauncherStore.SetTabVisible(tab, false);
            }

            return;
        }

        if (!m_LauncherStore.IsTabSnapshotSaved()) return;

        for (Tab tab : k_Tabs)
        {
            if (m_LauncherStore.WasTabVisible(tab))
            {
                m_LauncherStore.SetTabVisible(tab, true);
            }
        }
    }

    auto LauncherUIService::ResetTabs() -> void
    {
        for (Tab tab : k_Tabs)
        {
            const bool shouldBeVisible{ m_LauncherStore.IsTabVisible(tab) ||
                (m_LauncherStore.IsTabSnapshotSaved() && m_LauncherStore.WasTabVisible(tab)) };

            if (!shouldBeVisible) continue;

            m_LauncherStore.SetTabVisible(tab, true);
            m_LauncherStore.RequestTabReset(tab);
        }
    }
}