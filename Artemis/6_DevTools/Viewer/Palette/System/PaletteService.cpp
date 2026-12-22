module DevTools.Viewer.Palette.System;

import Common.Semantic.Type;
import DevTools.Viewer.Style.Type;
import std;

// TODO: Draw respawn/safe/death zones.

namespace
{
    using DevTools::Viewer::Style::Type::k_Health;
    using DevTools::Viewer::Style::Type::k_Fixture;
    using DevTools::Viewer::Style::Type::k_Affordance;
    using DevTools::Viewer::Style::Type::k_Collidable;
    using Common::Semantic::Type::Function;
}

namespace DevTools::Viewer::Palette::System
{
    auto PaletteService::Build(const std::shared_ptr<const Tick>& tick) -> void
    {
        if (!tick)
        {
            this->Reset();
            return;
        }

        if (m_IsGenerationSet && tick->Generation == m_LastGeneration) return;

        m_LastGeneration = tick->Generation;
        m_IsGenerationSet = true;

        m_Entries.clear();

        std::uint32_t rank{ 0 };
        auto add = [this, &rank](std::uint32_t handle, const Color& color)
        {
            m_Entries.push_back(Entry{ handle, rank++, color });
        };

        if (tick->VitalityDetails)
        {
            for (const auto& entry : *tick->VitalityDetails) add(entry.first, k_Health);
        }

        // note: Zones, objective spawns, spawn points and objective items take the team of their entity (DA0088, DA0092).
        // Teleporters, lifts, barriers and props keep the fixture color (DA0090, DA0091, DA0092).
        if (tick->Entities)
        {
            for (const auto& entity : tick->Entities->Rows)
            {
                const bool hasZone{ tick->ZoneDetails && tick->ZoneDetails->contains(entity.Handle) };
                const bool isFixture{ entity.Function == Function::Teleporter || entity.Function == Function::Lift
                    || entity.Function == Function::Barrier || entity.Function == Function::Prop };
                const bool isByTeam{ entity.Function == Function::SpawnPoint || entity.Function == Function::ObjectiveItem };
                const bool isObjectiveSpawn{ entity.Function == Function::ObjectiveSpawn };

                if (isFixture) add(entity.Handle, k_Fixture);
                else if (hasZone || isObjectiveSpawn || isByTeam) add(entity.Handle, DevTools::Viewer::Style::Type::ColorOfTeam(entity.Team));
            }
        }

        if (tick->Affordances)
        {
            for (const auto& affordance : *tick->Affordances) add(affordance.Handle, k_Affordance);
        }

        std::sort(m_Entries.begin(), m_Entries.end(), [](const Entry& a, const Entry& b) {
            if (a.Handle != b.Handle) return a.Handle < b.Handle;
            return a.Rank > b.Rank;
        });
    }

    auto PaletteService::Reset() -> void
    {
        m_Entries.clear();

        m_LastGeneration = 0;
        m_IsGenerationSet = false;
    }

    auto PaletteService::ColorOf(std::uint32_t handle) const -> Color
    {
        const auto it = std::lower_bound(m_Entries.begin(), m_Entries.end(), handle,
            [](const Entry& entry, std::uint32_t value) { return entry.Handle < value; });

        if (it != m_Entries.end() && it->Handle == handle) return it->Value;

        return k_Collidable;
    }
}