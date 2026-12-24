export module Animation.Clip.Type;

import std;

export namespace Animation::Clip::Type
{
    // The version of the .gclip files this code writes and the only one it reads.
    inline constexpr std::uint32_t k_ClipVersion{ 1 };

    // How a track goes from one key to the next.
    enum class TrackCurve : std::uint8_t
    {
        // At a constant pace.
        Linear,

        // Slow at both keys, it stops at each one.
        Smooth,

        // Through every key without stopping (Catmull-Rom).
        Cubic
    };

    // Values over time: keys (Times has one per value) or, when sampled, one value per frame of the clip (Times is empty).
    template <std::size_t N>
    struct ClipTrack
    {
        TrackCurve Curve{ TrackCurve::Smooth };
        bool IsSampled{ false };
        std::vector<double> Times{};
        std::vector<std::array<double, N>> Values{};
    };

    // The turn of a bone from its rest, relative to its parent, as unit quaternions (x, y, z, w) in the axes of the model (x forward, y left, z up).
    struct BoneTrack
    {
        std::string Node{};
        ClipTrack<4> Turns{};
    };

    // An animation of a whole body, by the names of the nodes. A node without a track stays at rest.
    struct AnimationClip
    {
        std::string Name{};
        std::string Description{};

        // The name of the skeleton file it was made for.
        std::string Skeleton{};
        bool IsLooping{ false };

        // Seconds. In a loop, the time from a value to the same value.
        double Duration{ 0.0 };

        // Frames per second of the sampled tracks, 0 without any.
        double Fps{ 0.0 };
        std::vector<BoneTrack> Bones{};

        // How far the hips are from their rest, in world units and in the axes of the model. Without values they stay.
        ClipTrack<3> Hips{};
    };

    struct ClipReading
    {
        std::optional<AnimationClip> Clip{};
        std::string Problem{};
    };
}