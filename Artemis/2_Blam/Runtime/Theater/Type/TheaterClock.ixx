export module Blam.Runtime.Theater.Type:Clock;

import std;

export namespace Blam::Runtime::Theater::Type::Clock
{
    // The clock of the player: the seconds since the start of the episode (t = 0 at its first tick), its speed and whether it is paused.
    // note: The caller owns it and moves it on with the time it measured, so the player itself never reads a clock.
    struct TheaterClock
    {
        double Seconds{};
        // Seconds of episode per second of real time (1 = as played, 0.5 = half speed). Negative plays backwards.
        double Speed{ 1.0 };
        bool IsPaused{};
    };
}