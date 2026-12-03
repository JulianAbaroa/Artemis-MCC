module;

#include "External/imgui/imgui.h"

module DevTools.Viewer.Hud.System;
import :ObsLabels;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Common.Team.Type;
import Views.View.Type;
import Views.View.System;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Style.Type;
import DevTools.Viewer.Hud.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Common::Team::Type::Team;
    using Views::View::Type::ObsTargets;
    using Views::View::Type::View;
    using Views::View::System::ObsArrowEnd;
    using Views::View::System::ObsTargetsOf;
    using Views::View::System::RivalTeamOf;
    using DevTools::Viewer::Style::Type::Color;
    using DevTools::Viewer::Style::Type::ColorOfTeam;
    using DevTools::Viewer::Hud::Type::LabelRow;

    constexpr float k_ObsPriority{ 0.5f };

    // Adds the label of one arrow: the real distance to its target, in the color of the arrow, at the tip of the arrow as drawn (ObsArrowEnd).
    auto AddDistance(DevTools::Viewer::Hud::System::LabelCanvas& canvas, const Vec3& from, const Vec3& to, const Color& color, float arrowLength) -> void
    {
        const ImU32 packed{ DevTools::Viewer::Hud::System::ToImColor(color) };

        std::vector<LabelRow> rows{};
        rows.push_back(LabelRow{ std::format("{:.1f} wu", Common::Math::System::Distance(from, to)), packed });

        canvas.Add(ObsArrowEnd(from, to, arrowLength), std::move(rows), packed, packed, k_ObsPriority, k_NoHandle);
    }
}

namespace DevTools::Viewer::Hud::System
{
    auto ObsLabels::Collect(LabelCanvas& canvas, const LabelContext& context, const std::vector<std::size_t>& rows, float arrowLength) -> void
    {
        const auto& tick = context.Frame;
        if (!tick.Views) return;

        for (const std::size_t row : rows)
        {
            if (row >= tick.Views->size()) continue;

            const View& view{ (*tick.Views)[row] };
            const ObsTargets targets{ ObsTargetsOf(view) };

            const Team rival{ tick.ObjectiveDetails ? RivalTeamOf(*tick.ObjectiveDetails, view.Head.Team) : Team::Neutral };
            const auto own{ ColorOfTeam(view.Head.Team) };
            const auto enemy{ ColorOfTeam(rival) };

            if (targets.HasEnemyFlag) AddDistance(canvas, targets.From, targets.EnemyFlag, enemy, arrowLength);
            if (targets.HasOwnStand) AddDistance(canvas, targets.From, targets.OwnStand, own, arrowLength);
            if (targets.HasOwnFlag) AddDistance(canvas, targets.From, targets.OwnFlag, own, arrowLength);
            if (targets.HasEnemyStand) AddDistance(canvas, targets.From, targets.EnemyStand, enemy, arrowLength);
        }
    }
}