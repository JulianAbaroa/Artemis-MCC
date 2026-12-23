export module DevTools.Viewer.Director.System:Ghosts;

import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: The word of the pick in the shot file: turn, best, first or random.
    auto GhostPickName(Director::Type::GhostPick pick) -> std::string_view;

    // return: Whether a shot of the kind can have the choice: a range of updates that is not backwards, and only a Follow shot has one that is not the default.
    auto IsGhostChoiceValid(Director::Type::ShotKind kind, const Director::Type::GhostChoice& choice) -> bool;

    // return: The choice with a range of updates that is not backwards and no seed out of Random.
    auto FitGhostChoice(const Director::Type::GhostChoice& choice) -> Director::Type::GhostChoice;

    // return: Whether the shot chooses its ghost whatever the clock says (every pick but Turn): its mark counts from the start of the run, and it takes the clock there.
    auto IsGhostChosen(const Director::Type::Shot& shot) -> bool;

    // return: The second of the clock the run starts at.
    auto GhostStartSeconds(const Theater::Type::TheaterLibrary& runs, std::size_t run, bool isRealTime) -> double;

    // return: The second of the clock the run ends at.
    auto GhostEndSeconds(const Theater::Type::TheaterLibrary& runs, std::size_t run, bool isRealTime) -> double;

    // return: Where the clock has to be for a shot of a chosen ghost to start with it on screen: its mark, or where the clock is, when the run plays there and has
    // k_GhostEndSeconds left, else the start of the run.
    auto StartOfGhost(const Theater::Type::TheaterLibrary& runs, std::size_t run, const Director::Type::Shot& shot, const Director::Type::GhostScope& scope) -> Director::Type::GhostStart;

    // return: Whether the shot frames a flag or a stand, so it needs to know which ones are of its ghost.
    auto DoesShotNeedFlags(const Director::Type::Shot& shot) -> bool;

    // param mapId: The map of the match, 0 for any.
    // return: What the theater shows when the shot starts: its mark says it, and what the mark does not say is the clock and the panel.
    auto GhostScopeOf(const Director::Type::Shot& shot, const Theater::Type::TheaterControls& panel, double clockSeconds, std::uint32_t mapId = 0)
        -> Director::Type::GhostScope;

    // return: The place in the loaded runs of the ghost with the key, none when it is not there.
    auto FindGhost(const Theater::Type::TheaterLibrary& runs, const Director::Type::SubjectKey& key) -> std::optional<std::size_t>;

    // return: The seconds the run has at a second of the clock, none before it starts. After its end they go on.
    auto GhostSecondsAt(const Theater::Type::TheaterLibrary& runs, std::size_t run, double clockSeconds, bool isRealTime) -> std::optional<double>;

    // return: Whether the choice may take the run: it is of the map, shown and of the updates of the choice, it captured for First, and it plays in that second for Turn. The
    // others are taken whenever they play, because their shot takes the clock to them.
    auto CanPickGhost(const Theater::Type::TheaterLibrary& runs, std::size_t run, const Director::Type::GhostChoice& choice, const Director::Type::GhostScope& scope) -> bool;

    // return: The place in the loaded runs of the one the choice takes, none when no run fits. Two runs with the best return are the first one of the training
    // (its update, then its episode). Random gives the same run for a seed while that run is loaded, whatever else is and in any order.
    // param last: The ghost Turn goes on from, in the order of the load and wrapping. One that is not loaded starts at the first.
    auto PickGhost(const Theater::Type::TheaterLibrary& runs, const Director::Type::GhostChoice& choice, const Director::Type::GhostScope& scope,
        const Director::Type::SubjectKey& last) -> std::optional<std::size_t>;

    // return: The words of the ghost for the panel and the telemetry, and why the camera does not have it.
    auto DescribeGhost(const Director::Type::GhostStatus& ghost) -> std::string;
}