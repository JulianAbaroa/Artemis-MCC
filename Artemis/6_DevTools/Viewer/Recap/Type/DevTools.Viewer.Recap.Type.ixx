export module DevTools.Viewer.Recap.Type;

import Common.Math.Type;
import Common.Team.Type;
import Blam.Layout.MatchFile.Type;
import std;

namespace
{
    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
}

export namespace DevTools::Viewer::Recap::Type
{
    // Two samples of a player farther apart than this are not joined: what it did in between is not known.
    inline constexpr std::uint32_t k_MaxGapTicks{ 30 };

    // With samples missing between two, they are not joined either when they are farther apart than this (world units): the speed says little there.
    inline constexpr float k_MaxGapDistance{ 10.0f };

    // A step faster than this (world units per second) is a teleport. In a match of 72 minutes nobody moves between 150 and 400, the man cannons included.
    inline constexpr float k_TeleportSpeed{ 250.0f };

    // A step over k_JumpSpeed is a teleport too when the steps before and after it are slower than k_JumpNeighborFactor of it: what is thrown stays fast.
    inline constexpr float k_JumpSpeed{ 30.0f };
    inline constexpr float k_JumpNeighborFactor{ 0.25f };

    // A player with a body in a sample.
    struct RecapPlayerSample
    {
        std::uint8_t Slot{ k_NoSlot };
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        // Another biped is another life.
        std::uint32_t Biped{};
        Vec3 Position{};
    };

    struct RecapFlagSample
    {
        // The team the flag belongs to.
        Common::Team::Type::Team Owner{ Common::Team::Type::Team::Neutral };
        std::uint8_t CarrierSlot{ k_NoSlot };
    };

    // What a file of a match says of one tick. A dead player is not in it.
    struct RecapSample
    {
        std::uint32_t Tick{};
        std::vector<RecapPlayerSample> Players{};
        std::vector<RecapFlagSample> Flags{};
    };

    struct RecapPoint
    {
        std::uint32_t Tick{};
        Vec3 Position{};
        std::uint32_t Biped{};
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        // The team of the flag it carries.
        std::optional<Common::Team::Type::Team> Flag{};
        // Whether the player went from the point before to this one: not the first of a life, nor the end of a teleport.
        bool IsJoined{};
    };

    // Where a player was in the whole match, in order of tick.
    struct RecapTrack
    {
        std::uint8_t Slot{ k_NoSlot };
        std::vector<RecapPoint> Points{};
    };

    // A whole match as the recap draws it. It never changes once made.
    struct RecapMatch
    {
        // The file it was read from.
        std::filesystem::path Path{};
        std::string MapVariant{};
        std::string Film{};
        // What it is, for the panel: the map, how long it is and how many players.
        std::string Summary{};
        std::uint32_t FirstTick{};
        std::uint32_t LastTick{};
        std::vector<RecapTrack> Tracks{};
    };

    struct RecapDot
    {
        std::uint8_t Slot{ k_NoSlot };
        Vec3 Position{};
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        std::optional<Common::Team::Type::Team> Flag{};
    };

    // A point of a trail. Strength goes from 1 at the tick that is shown to 0 at the end of the trail.
    struct TrailPoint
    {
        Vec3 Position{};
        float Strength{};
    };

    // A piece of the way of a player with no cut in it, the oldest point first.
    struct RecapTrail
    {
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        bool IsCarrier{};
        std::vector<TrailPoint> Points{};
    };

    // What the recap shows at a tick, in the world.
    struct RecapFrame
    {
        std::vector<RecapDot> Dots{};
        std::vector<RecapTrail> Trails{};
    };

    // A point of a trail on the screen, in pixels.
    struct RibbonPoint
    {
        Vec2 Position{};
        float Strength{};
    };

    // Vertices across a ribbon at each of its points: the soft edge, the two sides of the core and the other soft edge.
    inline constexpr std::size_t k_RibbonSides{ 4 };

    struct RibbonVertex
    {
        Vec2 Position{};
        float Alpha{};
    };

    // A match file of the folder of the matches.
    struct RecapFile
    {
        // The name of the file without its extension.
        std::string Name{};
        std::filesystem::path Path{};
        std::uintmax_t Bytes{ 0 };
    };

    // What the panel shows of the files and of the last reading. What is loaded is said by the match itself.
    struct RecapStatus
    {
        // Whether the folder or a match is being read.
        bool IsBusy{ false };
        // The newest first.
        std::vector<RecapFile> Files{};
        std::string Message{};
        bool IsProblem{ false };
    };
}