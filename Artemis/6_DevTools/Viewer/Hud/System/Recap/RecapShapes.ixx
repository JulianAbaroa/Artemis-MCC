module;

#include "External/imgui/imgui.h"

export module DevTools.Viewer.Hud.System:RecapShapes;

import Common.Math.Type;
import Common.Team.Type;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Style.Type;
import std;

// What the recap draws a match with (BOT6), in pixels of the frame. The scale of each is pixels of the frame per pixel at 1080 of height.
export namespace DevTools::Viewer::Hud::System
{
    // Draws one strip through the points, of that width where their Width is 1.
    auto DrawRibbon(ImDrawList& drawList, std::span<const Recap::Type::RibbonPoint> points, float width, ImU32 color) -> void;

    // Draws a player as an arrow, or a vehicle as its hull, that points along the direction.
    // param direction: On the screen, a unit vector.
    auto DrawMarker(ImDrawList& drawList, const Common::Math::Type::Vec2& at, const Common::Math::Type::Vec2& direction, bool isVehicle, const Style::Type::Color& color, float alpha,
        float scale) -> void;

    // Draws a flag in its hexagon. One that is not home is bigger and stands over its place, with a line down to it.
    auto DrawFlag(ImDrawList& drawList, const Common::Math::Type::Vec2& at, bool isHome, const Style::Type::Color& color, float scale) -> void;

    // Draws the cross of a death.
    // param age: From 0 to 1. It gets smaller and fades.
    auto DrawCross(ImDrawList& drawList, const Common::Math::Type::Vec2& at, float age, const Style::Type::Color& color, float scale) -> void;

    // Draws the small dot a death leaves.
    auto DrawDeath(ImDrawList& drawList, const Common::Math::Type::Vec2& at, const Style::Type::Color& color, float scale) -> void;

    // Draws a dashed line through the points.
    auto DrawDashes(ImDrawList& drawList, std::span<const Common::Math::Type::Vec2> points, const Style::Type::Color& color, float alpha, float scale) -> void;
}