module;

#include "External/imgui/imgui.h"

module DevTools.Viewer.Hud.System;
import :AgentInteractionLabels;

import Common.Engine.Type;
import Common.Math.Type;
import Blam.Runtime.Interaction.Type;
import Perception.Entities.Type;
import Views.View.Type;
import Views.View.System;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Format.System;
import DevTools.Viewer.Style.Type;
import DevTools.Viewer.Hud.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Blam::Runtime::Interaction::Type::Alive::InteractionDetail;
    using Views::View::Type::InteractionMark;
    using Views::View::Type::View;
    using Views::View::System::InteractionMarkOf;
    using Views::View::System::ViewPositionOf;
    using DevTools::Viewer::Format::System::InteractionFormater;
    using DevTools::Viewer::Hud::Type::LabelRow;
    using DevTools::Viewer::Style::Type::k_ViewInteraction;

    // Lower than the labels of the objects and of the observation: this one is a hint.
    constexpr float k_InteractionPriority{ 0.25f };
    // World units over the head of the agent (its eye) for a label without a target.
    constexpr float k_OverHeadLift{ 0.4f };

    // return: The packed color with its opacity multiplied by the factor.
    auto Dimmed(ImU32 packed, float factor) -> ImU32
    {
        const float alpha{ static_cast<float>((packed >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(factor, 0.0f, 1.0f) };
        return (packed & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);
    }
}

namespace DevTools::Viewer::Hud::System
{
    auto AgentInteractionLabels::Collect(LabelCanvas& canvas, const LabelContext& context, const std::vector<std::size_t>& rows, bool isFull, float dim) -> void
    {
        const auto& tick = context.Frame;
        if (!tick.Views) return;

        const ImU32 packed{ Dimmed(ToImColor(k_ViewInteraction), dim) };

        for (const std::size_t row : rows)
        {
            if (row >= tick.Views->size()) continue;

            const View& view{ (*tick.Views)[row] };
            const auto* target{ tick.Entities && view.Interaction.TargetHandle != k_NoHandle ? tick.Entities->Find(view.Interaction.TargetHandle) : nullptr };
            const InteractionMark mark{ InteractionMarkOf(view.Interaction, target != nullptr) };
            if (!mark.HasLabel) continue;

            std::vector<LabelRow> lines{};
            lines.push_back(LabelRow{ InteractionFormater::InteractionKindLabel(view.Interaction.Kind), packed });

            if (isFull && view.Interaction.Detail != InteractionDetail::None)
            {
                lines.push_back(LabelRow{ InteractionFormater::InteractionDetailToString(view.Interaction.Kind, view.Interaction.Detail), packed });
            }

            const Vec3 head{ ViewPositionOf(view) };
            const Vec3 at{ mark.HasTarget ? Vec3{ target->WorldOrigin.X, target->WorldOrigin.Y, target->WorldOrigin.Z }
                                          : Vec3{ head.X, head.Y, head.Z + k_OverHeadLift } };

            canvas.Add(at, std::move(lines), packed, packed, k_InteractionPriority, k_NoHandle);
        }
    }
}