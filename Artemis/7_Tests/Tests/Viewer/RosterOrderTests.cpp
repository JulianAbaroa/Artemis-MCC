#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Team.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Roster.System;
import std;

// The pure ordering and stepping of the arrow roster of the Viewer (VW.9b), built from its own source.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Team::Type::Team;
    using DevTools::Viewer::Roster::System::IsAgentMarkShown;
    using DevTools::Viewer::Roster::System::DecideArrowTarget;
    using DevTools::Viewer::Roster::System::IndexOfPlayer;
    using DevTools::Viewer::Roster::System::KeepAgents;
    using DevTools::Viewer::Roster::System::PickPovAnchor;
    using DevTools::Viewer::Roster::System::ShownRowsOf;
    using DevTools::Viewer::Roster::System::SortRoster;
    using DevTools::Viewer::Roster::System::StepFrom;
    using DevTools::Viewer::Roster::System::StripOf;
    using DevTools::Viewer::Roster::Type::ArrowTarget;
    using DevTools::Viewer::Roster::Type::RosterEntry;

    auto Human(std::uint32_t handle, std::string name, Team team) -> RosterEntry
    {
        return RosterEntry{ .Handle = handle, .Name = std::move(name), .Team = team };
    }

    auto Bot(std::uint32_t handle, std::size_t number, Team team) -> RosterEntry
    {
        return RosterEntry{ .Handle = handle, .Name = std::format("Mini-Place {}", number), .Team = team, .BotNumber = number };
    }

    auto Agent(std::uint32_t handle, std::size_t number, bool isAlive) -> RosterEntry
    {
        RosterEntry entry{ Bot(handle, number, Team::Red) };
        entry.IsAlive = isAlive;
        return entry;
    }

    auto HandlesOf(const std::vector<RosterEntry>& roster) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> handles{};
        for (const RosterEntry& entry : roster) handles.push_back(entry.Handle);
        return handles;
    }
}

TEST(RosterOrderTests, TeamsGoInEnumOrderWithNeutralLast)
{
    std::vector<RosterEntry> roster{ Human(1, "a", Team::Neutral), Human(2, "a", Team::Blue), Human(3, "a", Team::Red) };
    SortRoster(roster);
    EXPECT_EQ(HandlesOf(roster), (std::vector<std::uint32_t>{ 3, 2, 1 }));
}

TEST(RosterOrderTests, InsideATeamHumansGoByNameThenBotsByNumber)
{
    std::vector<RosterEntry> roster{ Bot(1, 10, Team::Red), Bot(2, 2, Team::Red), Human(3, "Zed", Team::Red), Human(4, "Amy", Team::Red),
        Bot(5, 1, Team::Blue), Human(6, "Bob", Team::Blue) };
    SortRoster(roster);
    EXPECT_EQ(HandlesOf(roster), (std::vector<std::uint32_t>{ 4, 3, 2, 1, 6, 5 }));
}

TEST(RosterOrderTests, TiesGoByHandle)
{
    std::vector<RosterEntry> roster{ Human(9, "Same", Team::Red), Human(4, "Same", Team::Red), Bot(8, 1, Team::Red), Bot(3, 1, Team::Red) };
    SortRoster(roster);
    EXPECT_EQ(HandlesOf(roster), (std::vector<std::uint32_t>{ 4, 9, 3, 8 }));
}

TEST(RosterOrderTests, IndexOfPlayerFindsTheHandleOrNothing)
{
    const std::vector<RosterEntry> roster{ Human(5, "a", Team::Red), Human(7, "b", Team::Red) };
    EXPECT_EQ(IndexOfPlayer(roster, 7), std::optional<std::size_t>{ 1 });
    EXPECT_FALSE(IndexOfPlayer(roster, 99).has_value());
}

TEST(RosterOrderTests, StepWrapsAtBothEnds)
{
    EXPECT_EQ(StepFrom(3, 0, 1), std::optional<std::size_t>{ 1 });
    EXPECT_EQ(StepFrom(3, 2, 1), std::optional<std::size_t>{ 0 });
    EXPECT_EQ(StepFrom(3, 0, -1), std::optional<std::size_t>{ 2 });
    EXPECT_EQ(StepFrom(3, 1, -1), std::optional<std::size_t>{ 0 });
    EXPECT_EQ(StepFrom(3, 1, 4), std::optional<std::size_t>{ 2 });
    EXPECT_EQ(StepFrom(3, 1, -5), std::optional<std::size_t>{ 2 });
}

TEST(RosterOrderTests, WithoutACurrentPlayerRightGoesFirstAndLeftGoesLast)
{
    EXPECT_EQ(StepFrom(4, std::nullopt, 1), std::optional<std::size_t>{ 0 });
    EXPECT_EQ(StepFrom(4, std::nullopt, -1), std::optional<std::size_t>{ 3 });
}

TEST(RosterOrderTests, AnEmptyRosterOrAZeroStepGivesNothingNew)
{
    EXPECT_FALSE(StepFrom(0, std::nullopt, 1).has_value());
    EXPECT_FALSE(StepFrom(0, 0, -1).has_value());
    EXPECT_FALSE(StepFrom(3, std::nullopt, 0).has_value());
    EXPECT_EQ(StepFrom(3, 2, 0), std::optional<std::size_t>{ 2 });
}

TEST(RosterOrderTests, OnePlayerHasNoNeighboursAndStepsOntoItself)
{
    const auto strip{ StripOf(1, 0) };
    EXPECT_FALSE(strip.Previous.has_value());
    EXPECT_FALSE(strip.Next.has_value());
    EXPECT_EQ(strip.Current, 0u);
    EXPECT_EQ(StepFrom(1, 0, 1), std::optional<std::size_t>{ 0 });
}

TEST(RosterOrderTests, TwoPlayersShowTheOtherOnlyAsTheNext)
{
    const auto strip{ StripOf(2, 1) };
    EXPECT_FALSE(strip.Previous.has_value());
    EXPECT_EQ(strip.Next, std::optional<std::size_t>{ 0 });
}

TEST(RosterOrderTests, ThreeOrMorePlayersShowBothNeighboursWrapping)
{
    const auto first{ StripOf(3, 0) };
    EXPECT_EQ(first.Previous, std::optional<std::size_t>{ 2 });
    EXPECT_EQ(first.Next, std::optional<std::size_t>{ 1 });

    const auto last{ StripOf(3, 2) };
    EXPECT_EQ(last.Previous, std::optional<std::size_t>{ 1 });
    EXPECT_EQ(last.Next, std::optional<std::size_t>{ 0 });
}

TEST(RosterOrderTests, KeepAgentsDropsHumansAndKeepsTheOrder)
{
    std::vector<RosterEntry> roster{ Human(1, "a", Team::Green), Bot(2, 0, Team::Red), Human(3, "b", Team::Blue), Bot(4, 1, Team::Blue) };
    KeepAgents(roster);
    EXPECT_EQ(HandlesOf(roster), (std::vector<std::uint32_t>{ 2, 4 }));

    // Nobody left: an empty roster, and the arrows have nothing to do.
    std::vector<RosterEntry> humans{ Human(1, "a", Team::Green) };
    KeepAgents(humans);
    EXPECT_TRUE(humans.empty());
    EXPECT_EQ(StepFrom(humans.size(), std::nullopt, 1), std::nullopt);

    // A selected human is not in the roster: right gives the first agent and left the last.
    EXPECT_EQ(StepFrom(roster.size(), IndexOfPlayer(roster, 1), 1), std::optional<std::size_t>{ 0 });
    EXPECT_EQ(StepFrom(roster.size(), IndexOfPlayer(roster, 1), -1), std::optional<std::size_t>{ 1 });
}

TEST(RosterOrderTests, ShownRowsFollowTheFocusRule)
{
    const std::vector<std::size_t> agents{ 1, 3 };

    // A focus on an agent shows only it. A focus on a non-agent (the local player selected) shows its row too.
    EXPECT_EQ(ShownRowsOf(agents, 3, 0), (std::vector<std::size_t>{ 3 }));
    EXPECT_EQ(ShownRowsOf(agents, 0, 0), (std::vector<std::size_t>{ 0 }));

    // No focus: every agent, and the fallback is not added.
    EXPECT_EQ(ShownRowsOf(agents, std::nullopt, 0), agents);

    // No focus and no agents: the fallback (the local player of a match without bots), else nothing.
    EXPECT_EQ(ShownRowsOf({}, std::nullopt, 2), (std::vector<std::size_t>{ 2 }));
    EXPECT_TRUE(ShownRowsOf({}, std::nullopt, std::nullopt).empty());

    // The focus wins even without agents.
    EXPECT_EQ(ShownRowsOf({}, 4, 2), (std::vector<std::size_t>{ 4 }));
}

TEST(RosterOrderTests, TheAnchorIsTheFirstAgentWithABodyThenTheFirstAgent)
{
    constexpr std::uint32_t k_None{ 0xFFFFFFFF };

    // No agents, or only humans: no anchor, and never the local player.
    EXPECT_EQ(PickPovAnchor({}, k_None, k_None, k_None), k_None);
    const std::vector<RosterEntry> humans{ Human(1, "a", Team::Red) };
    EXPECT_EQ(PickPovAnchor(humans, k_None, k_None, 1), k_None);

    // The first agent with a body, in the order of the roster, skipping humans and dead agents.
    const std::vector<RosterEntry> roster{ Human(1, "a", Team::Red), Agent(10, 0, false), Agent(11, 1, true), Agent(12, 2, true) };
    EXPECT_EQ(PickPovAnchor(roster, k_None, k_None, k_None), 11u);

    // Without a body anywhere the first agent.
    const std::vector<RosterEntry> dead{ Human(1, "a", Team::Red), Agent(10, 0, false), Agent(11, 1, false) };
    EXPECT_EQ(PickPovAnchor(dead, k_None, k_None, k_None), 10u);
}

TEST(RosterOrderTests, TheAnchorFirstChoiceFollowsTheDirectorThenTheObservedAgent)
{
    constexpr std::uint32_t k_None{ 0xFFFFFFFF };
    const std::vector<RosterEntry> roster{ Human(1, "a", Team::Red), Agent(10, 0, true), Agent(11, 1, true), Agent(12, 2, true) };

    // The last player of a POV of the director wins over the observed agent, which wins over the order.
    EXPECT_EQ(PickPovAnchor(roster, k_None, 12, 11), 12u);
    EXPECT_EQ(PickPovAnchor(roster, k_None, k_None, 11), 11u);

    // A human is never taken, observed or not: the rule falls through to the next one.
    EXPECT_EQ(PickPovAnchor(roster, k_None, k_None, 1), 10u);

    // A player that is not in the table is skipped.
    EXPECT_EQ(PickPovAnchor(roster, k_None, 99, 98), 10u);
}

TEST(RosterOrderTests, TheAnchorIsStickyByPlayerUntilItLeavesTheTable)
{
    constexpr std::uint32_t k_None{ 0xFFFFFFFF };
    std::vector<RosterEntry> roster{ Agent(10, 0, true), Agent(11, 1, true), Agent(12, 2, true) };

    // The current stays while in the table, whatever the director and the selection do, even dead.
    EXPECT_EQ(PickPovAnchor(roster, 11, 12, 10), 11u);
    roster[1].IsAlive = false;
    EXPECT_EQ(PickPovAnchor(roster, 11, 12, 10), 11u);

    // It is chosen again only when it leaves the table.
    roster.erase(roster.begin() + 1);
    EXPECT_EQ(PickPovAnchor(roster, 11, 12, 10), 12u);
    EXPECT_EQ(PickPovAnchor(roster, 11, k_None, k_None), 10u);
}

TEST(DecideArrowTargetTests, WithoutAPlaylistTheArrowsChangeThePlayer)
{
    EXPECT_EQ(DecideArrowTarget(true, false, false), ArrowTarget::Player);
}

TEST(DecideArrowTargetTests, WhileTheDirectorPlaysTheArrowsStepTheShotsAndNotThePlayer)
{
    EXPECT_EQ(DecideArrowTarget(true, false, true), ArrowTarget::Shot);
}

TEST(DecideArrowTargetTests, AnInactiveViewerOrAnOpenMenuLeavesTheArrowsToTheGame)
{
    EXPECT_EQ(DecideArrowTarget(false, false, false), ArrowTarget::None);
    EXPECT_EQ(DecideArrowTarget(false, false, true), ArrowTarget::None);
    EXPECT_EQ(DecideArrowTarget(true, true, false), ArrowTarget::None);
    EXPECT_EQ(DecideArrowTarget(true, true, true), ArrowTarget::None);
}

TEST(IsAgentMarkShownTests, WithNoSelectionEveryAgentHasItsMarksSoAFocusDoesNotHideTheOthers)
{
    // The icons over the head are for all the agents of the scene, whoever is selected or in focus.
    EXPECT_TRUE(IsAgentMarkShown(10, k_NoHandle, false, false));
    EXPECT_TRUE(IsAgentMarkShown(10, 20, false, false));
    EXPECT_TRUE(IsAgentMarkShown(20, 20, false, false));
}

TEST(IsAgentMarkShownTests, SelectedOnlyLeavesTheMarksOfTheSelectedAgent)
{
    EXPECT_TRUE(IsAgentMarkShown(20, 20, true, false));
    EXPECT_FALSE(IsAgentMarkShown(10, 20, true, false));
    EXPECT_FALSE(IsAgentMarkShown(10, k_NoHandle, true, false));
}

TEST(IsAgentMarkShownTests, TheWatchedBipedOfTheWatchPovHasNoMarks)
{
    EXPECT_FALSE(IsAgentMarkShown(20, 20, false, true));
    EXPECT_FALSE(IsAgentMarkShown(20, 20, true, true));
    EXPECT_FALSE(IsAgentMarkShown(10, 20, false, true));
}

TEST(IsAgentMarkShownTests, ARowWithoutABodyHasNoMarks)
{
    EXPECT_FALSE(IsAgentMarkShown(k_NoHandle, k_NoHandle, false, false));
    EXPECT_FALSE(IsAgentMarkShown(k_NoHandle, 20, false, false));
}
