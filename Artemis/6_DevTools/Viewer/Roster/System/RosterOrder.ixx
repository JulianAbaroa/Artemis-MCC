export module DevTools.Viewer.Roster.System;

import Common.Engine.Type;
import Perception.Players.Type;
import DevTools.Viewer.Roster.Type;
import std;

export namespace DevTools::Viewer::Roster::System
{
    // Sorts the list by team (the enum value, so Red first and Neutral last), then the humans by name, then the bots by number. Ties go by handle.
    auto SortRoster(std::vector<Roster::Type::RosterEntry>& roster) -> void;

    // return: The position of the player with that handle, or nothing when it is not in the list.
    auto IndexOfPlayer(const std::vector<Roster::Type::RosterEntry>& roster, std::uint32_t handle) -> std::optional<std::size_t>;

    // return: The position reached from the current one by delta steps, wrapping at both ends. Without a current position, a positive delta gives the
    // first and a negative one the last. Nothing for an empty list or a zero delta without a current position.
    auto StepFrom(std::size_t count, std::optional<std::size_t> current, int delta) -> std::optional<std::size_t>;

    // return: The player the game must let the user possess, or nothing (VW.9c.2 B, DA0352). Only a bot, only with the option on and the Game camera:
    // the Free camera, a human selected, no player selected or the option off give nothing, which releases the bot. The caller runs it only while the
    // Viewer is active (an inactive Viewer withdraws the request in SceneService::Deactivate).
    // param observed: The player observed (the selected one), k_NoHandle when none.
    // param isObservedBot: The observed player is an Artemis bot of the roster. It stays true while the bot is dead: the selection follows the player.
    auto DecidePossession(bool isOptionOn, bool isGameMode, std::uint32_t observed, bool isObservedBot) -> std::optional<std::uint32_t>;

    // return: What the right (next) and left (previous) arrows act on (VW.24 B2, DA0343). Nothing while the Viewer is inactive or the menu is open, the shots
    // while the director playlist plays, else the watched player. The up and down arrows are not the Viewer's: the spectator of the game uses them.
    auto DecideArrowTarget(bool isViewerActive, bool isMenuVisible, bool isDirectorPlaying) -> Roster::Type::ArrowTarget;

    // Drops the rows that are not Artemis bots (no bot number), keeping the order of the rest.
    auto KeepAgents(std::vector<Roster::Type::RosterEntry>& roster) -> void;

    // return: The rows of Players that are Artemis bots of the roster (they have a bot number), in the order of Players. Every row is the row of its View in
    // the ViewTable of the tick. The human has no observation, so it is never in the list even when its View is computed (VW.17).
    auto AgentRowsOf(const std::vector<Roster::Type::RosterEntry>& roster, const Perception::Players::Type::Players& players) -> std::vector<std::size_t>;

    // return: The rows of Players (and of the ViewTable) the per player layers draw, by the focus rule (VW.17a, DA0385). With a focus, only its row, even
    // when it is not an agent (the selected local player shows its View). Without one, every agent row. Without agents either, the fallback row (the
    // local player of a match with no bots), else none.
    // param agentRows: The rows of the Artemis agents (AgentRowsOf).
    // param focusRow: The row of the player in focus (the selected one), nothing when there is no focus.
    // param fallbackRow: The row drawn when there is no focus and no agents, nothing when there is none.
    auto ShownRowsOf(const std::vector<std::size_t>& agentRows, std::optional<std::size_t> focusRow, std::optional<std::size_t> fallbackRow) -> std::vector<std::size_t>;

    // return: Whether the marks drawn over a player (the shield and health icons, the grenades) are drawn over this one (VW.26b, DA0411): never over the player the
    // POV watches (the game draws its own HUD, and the camera is in its head), and with selectedOnly only over the selected one. Every agent otherwise, with or
    // without a focus.
    // param bipedHandle: The biped of the agent.
    // param selectedBiped: The selected biped, k_NoHandle when nothing is selected (selectedOnly then shows none).
    // param isWatched: The biped is one the game hid for the first person view (SceneService::GetHiddenHandles).
    auto IsAgentMarkShown(std::uint32_t bipedHandle, std::uint32_t selectedBiped, bool isSelectedOnly, bool isWatched) -> bool;

    // return: The agent that holds the game view while the local player is kept out of the match (VW.22), or k_NoHandle when there is none. Sticky by player,
    // not by body: the current anchor stays while it is in the table, alive or dead (a dead one that spawned has the camera of its death). A new one is chosen
    // only when the current is not in the table: the last player of a POV of the director, the observed player when it is an agent, the first agent that has
    // a body (roster order), the first agent. Never a human, so never the local player.
    // param current: The anchor of the last frame, k_NoHandle when none.
    // param lastDirected: The last player a POV shot of the director showed, k_NoHandle when none.
    // param observed: The observed player (the selected one), k_NoHandle when none.
    auto PickPovAnchor(const std::vector<Roster::Type::RosterEntry>& roster, std::uint32_t current, std::uint32_t lastDirected, std::uint32_t observed) -> std::uint32_t;

    // return: The previous, current and next positions of the strip. One player has no neighbours. With two, the other one is shown only as the next.
    auto StripOf(std::size_t count, std::size_t current) -> Roster::Type::RosterStrip;
}