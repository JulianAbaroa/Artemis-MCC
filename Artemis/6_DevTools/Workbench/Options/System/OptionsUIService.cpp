module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Options.System;

import DevTools.Gui.Widget.System;
import std;

namespace
{
    using DevTools::Gui::Widget::System::RowGuiService;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Options::Type::FlagInfo;

    using DevTools::Viewer::Options::Type::k_Flags;
    using DevTools::Viewer::Options::Type::k_Scalars;
}

namespace DevTools::Workbench::Options::System
{
    auto OptionsUIService::DrawFlag(OptionsStore& store, Flag flag) -> void
    {
        const FlagInfo& info{ k_Flags[static_cast<std::size_t>(flag)] };

        bool value{ store.IsEnabled(info.Id) };
        if (ImGui::Checkbox(info.Label, &value)) store.SetEnabled(info.Id, value);

        StatusGuiService::ShowTooltip(info.Tooltip);
    }

    auto OptionsUIService::DrawScalars(OptionsStore& store, Group group, Layer owner) -> void
    {
        for (const ScalarInfo& info : k_Scalars)
        {
            if (info.Group == group && info.Owner == owner) OptionsUIService::DrawScalar(store, info);
        }
    }

    auto OptionsUIService::DrawScalar(OptionsStore& store, const ScalarInfo& info) -> void
    {
        RowGuiService::LabelBeforeItem(info.Label, info.Tooltip);
        ImGui::PushID(info.Key);

        float value{ store.GetScalar(info.Id) };
        const ImGuiSliderFlags sliderFlags{ info.IsLogarithmic ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None };
        if (ImGui::SliderFloat("##value", &value, info.Min, info.Max, info.Format, sliderFlags)) store.SetScalar(info.Id, value);

        if (info.IsLogarithmic)
        {
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) store.SetScalar(info.Id, info.Default);

            ImGui::TextDisabled("log2 %.2f", std::log2(store.GetScalar(info.Id)));
        }

        ImGui::PopID();
    }
}