export module Views.Raycast.Type:Constant;

import std;

export namespace Views::Raycast::Type::Constant
{
    constexpr float k_FallbackAimRange{ 50.0f };
    constexpr float k_MaxRayRange{ 150.0f };

    // Index in the perception pattern (Pattern, Data/Views/Rays.xml) of the first probe: the rays before it are the 14 of the body (8 horizontal, 4 diagonal
    // down, one down, one up), the two from it on are the probes forward at the height of a jump and of a crouch (DA0402).
    constexpr std::size_t k_FirstProbeRay{ 14 };

    // Horizontal speed in wu/s (LinearVelocity is wu/s, 60 x the displacement per tick) below which the probes follow the movement input, not the velocity (DA0404).
    // note: 0.1 x the speed of walking upright, 3.93 wu/s (99th percentile of grounded, upright players in the ctf_c and suelo films).
    constexpr float k_ProbeLowSpeed{ 0.4f };

    // Horizontal speed in wu/s from which the probes follow the velocity alone (DA0404). Between the two speeds they blend (smoothstep).
    // note: 0.3 x the speed of walking upright.
    constexpr float k_ProbeHighSpeed{ 1.2f };

    // Length of the movement input (each axis from -1 to 1) below which there is no requested direction and the probes fall back to the frame (DA0404).
    constexpr float k_ProbeMinInput{ 0.1f };

    // Gathers in a row with the same key before an object counts as at rest and may go to the fixed tree (DA0300).
    // note: Counted in gathers. Today Self gathers every tick, with RS.2 it will be every decision.
    constexpr std::size_t k_RestGathers{ 8 };

    // Gathers since the last build before the fixed tree is built again for new objects at rest or for objects that left it (DA0300).
    // note: Counted in gathers. It stays as the least spacing between two builds (DA0301). Today Self gathers every tick, with RS.2 it will be every decision.
    constexpr std::size_t k_FixedRebuildGathers{ 32 };

    // Objects waiting (at rest and not in the fixed tree, plus handles filtered out of it) that make a build due once the spacing passed (DA0301).
    constexpr std::size_t k_FixedRebuildPending{ 16 };

    // Gathers that any waiting object may wait before a build is due, once the spacing passed (DA0301).
    constexpr std::size_t k_FixedRebuildMaxGathers{ 512 };

    // Largest ratio between the area of the inner nodes of the MOBILE tree after a refit and the area it had when it was built.
    // A refit that ends above it is thrown away and the tree is built again (DA0302).
    // note: The sweep of RS.1d over three films (R of 1.25 to infinity) gave the same rays and the same cost per ray for all of them: the
    // area only jumps when objects are replaced or teleported, and then it is far above any R. 2 builds again those few times and
    // never in between. The tree is refitted at every gather with the same pieces: with RS.2 (a gather per decision) the objects move
    // more between gathers, so recalibrate it.
    constexpr float k_MobileRebuildArea{ 2.0f };
}