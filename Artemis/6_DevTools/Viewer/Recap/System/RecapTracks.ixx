export module DevTools.Viewer.Recap.System:Tracks;

import DevTools.Viewer.Recap.Type;
import std;

export namespace DevTools::Viewer::Recap::System
{
    // return: The tracks of the players, with each cut of their way marked: a death, a new life, a teleport or a gap in the samples.
    // note: A sample whose tick is not after the one before is left out (a film that went back).
    auto MakeRecapTracks(std::span<const Recap::Type::RecapSample> samples) -> std::vector<Recap::Type::RecapTrack>;

    // return: What the recap shows at the tick. It depends on nothing else, so a pause, another speed or a seek need no care.
    // param trailTicks: How far back the trails go. 0 gives none.
    // param crossTicks: How long the cross of a death is there. 0 gives none.
    auto MakeRecapFrame(const Recap::Type::RecapMatch& match, std::uint32_t tick, float trailTicks, float crossTicks = 0.0f) -> Recap::Type::RecapFrame;
}