module;

#include "External/imgui/imgui.h"

export module DevTools.Viewer.Hud.System:RecapBoard;

import Common.Math.Type;
import DevTools.Viewer.Recap.Type;
import std;

export namespace DevTools::Viewer::Hud::System
{
    // Draws the scoreboard of the recap at the top of the picture: the score, the kills and the deaths of each team, the clock of the match and how fast it goes.
    // param size: The picture, in pixels, here and below.
    // param speed: Seconds of the match per second of the video. None when it is not known.
    // param isFinal: The match is over: it says so instead of the speed.
    auto DrawRecapBoard(ImDrawList& drawList, const Common::Math::Type::Vec2& size, const Recap::Type::RecapScore& score, std::uint32_t tick, const std::optional<double>& speed, bool isFinal) -> void;

    // Draws the bar of the match at the bottom of the picture, with a dot at each play, and over it the name of the play that goes on.
    // param play: Null for no name.
    auto DrawRecapTimeline(ImDrawList& drawList, const Common::Math::Type::Vec2& size, const Recap::Type::RecapMatch& match, std::uint32_t tick, const Recap::Type::RecapPlay* play) -> void;
}