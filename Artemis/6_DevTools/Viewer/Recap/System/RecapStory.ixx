export module DevTools.Viewer.Recap.System:Story;

import Common.Team.Type;
import Blam.Layout.MatchFile.Type;
import DevTools.Viewer.Recap.Type;
import std;

export namespace DevTools::Viewer::Recap::System
{
    // return: Whether the player of a row is in the map: alive, with a body and still in the match.
    auto IsInMap(const Blam::Layout::MatchFile::Type::MatchPlayerRow& row) -> bool;

    // return: The team of a row of the file, Neutral for a number that is no team.
    auto TeamOfRow(std::uint8_t team) -> Common::Team::Type::Team;

    // Adds what happened in the recording to the match: the way of the flags, the deaths, the routes of the flags, the scoreboard and the plays.
    // note: A death is a player that stops living and is still in the match with its team. The events of the file only say some of them.
    auto AddRecapStory(Recap::Type::RecapMatch& match, const Blam::Layout::MatchFile::Type::MatchRecording& recording) -> void;

    // return: The scoreboard at the tick, zeros before the first one.
    auto ScoreAt(const Recap::Type::RecapMatch& match, std::uint32_t tick) -> Recap::Type::RecapScore;

    // return: The play that goes on at the tick, null without one.
    auto PlayAt(const Recap::Type::RecapMatch& match, std::uint32_t tick) -> const Recap::Type::RecapPlay*;
}