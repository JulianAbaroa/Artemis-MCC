export module DevTools.Viewer.Recap.System:Ribbon;

import Common.Math.Type;
import DevTools.Viewer.Recap.Type;
import std;

export namespace DevTools::Viewer::Recap::System
{
    // Leaves out the points of a trail that are nearer than the distance to the last one kept. The first and the last always stay.
    // param minDistance: In pixels.
    auto ThinRibbon(std::span<const Recap::Type::RibbonPoint> points, float minDistance) -> std::vector<Recap::Type::RibbonPoint>;

    // return: The vertices of a line of that width through the points, k_RibbonSides per point from its left to its right, with an edge of a pixel that fades.
    // It is one strip, so a translucent trail is not darker at its joints. Empty with less than two points.
    // param width: In pixels, at the points whose Width is 1. Under one the line keeps a pixel and fades instead.
    auto MakeRibbon(std::span<const Recap::Type::RibbonPoint> points, float width) -> std::vector<Recap::Type::RibbonVertex>;

    // return: The strokes of a dashed line through the points, which go on around its corners. A dash with a corner is more than one stroke.
    // param on, off: How long a dash and the space after it are, in pixels, both over 0.
    auto MakeDashes(std::span<const Common::Math::Type::Vec2> points, float on, float off) -> std::vector<Recap::Type::RecapStroke>;
}