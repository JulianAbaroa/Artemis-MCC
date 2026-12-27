export module DevTools.Viewer.Recap.Type;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.Layout.MatchFile.Type;
import std;

namespace
{
    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using Blam::Layout::MatchFile::Type::k_NoValue;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;

    using Common::Engine::Type::k_NoHandle;
}

export namespace DevTools::Viewer::Recap::Type
{
    // Height of the picture the sizes in pixels of the recap are for.
    inline constexpr float k_RecapReferenceHeight{ 1080.0f };

    // Two samples of a player farther apart than this are not joined: what it did in between is not known.
    inline constexpr std::uint32_t k_MaxGapTicks{ 30 };

    // With samples missing between two, they are not joined either when they are farther apart than this (world units): the speed says little there.
    inline constexpr float k_MaxGapDistance{ 10.0f };

    // A step faster than this (world units per second) is a teleport. In a match of 72 minutes nobody moves between 150 and 400, the man cannons included.
    inline constexpr float k_TeleportSpeed{ 250.0f };

    // A step over k_JumpSpeed is a teleport too when the steps before and after it are slower than k_JumpNeighborFactor of it: what is thrown stays fast.
    inline constexpr float k_JumpSpeed{ 30.0f };
    inline constexpr float k_JumpNeighborFactor{ 0.25f };

    // Two players of a team in vehicles nearer than this (world units) are in the same one: the gunner of a turret is in the turret, another object than the
    // vehicle that carries it. In the films tried they are up to 1.5 apart, and two vehicles side by side are over 2.
    inline constexpr float k_SameVehicleDistance{ 1.75f };

    // The teams the scoreboard counts, 0 and 1 of the file.
    inline constexpr std::size_t k_RecapTeams{ 2 };

    // A player that is still in more than this part of its seconds is away from the keyboard: its kills and its deaths do not count. Still is moving less than
    // k_IdleDistance world units in a second, and with less than k_IdleLeastSeconds seconds nothing is said of it.
    inline constexpr float k_IdleFraction{ 0.8f };
    inline constexpr float k_IdleDistance{ 0.3f };
    inline constexpr std::size_t k_IdleLeastSeconds{ 60 };

    // A flag that was away of its stand is a route when somebody carried it in more samples than this. It is one with a capture when the capture came up to
    // k_CaptureSeconds after it was last carried.
    inline constexpr std::size_t k_RouteLeastSamples{ 10 };
    inline constexpr float k_CaptureSeconds{ 3.0f };
    // A step of a flag longer than this (world units) is not drawn as a line.
    inline constexpr float k_RouteCutDistance{ 15.0f };

    // The plays of a match: how many at most, how long each is, how far apart they start, and how far from the start and the end of the match (seconds).
    inline constexpr std::size_t k_MaxPlays{ 5 };
    inline constexpr float k_PlaySeconds{ 12.0f };
    inline constexpr float k_PlayGapSeconds{ 25.0f };
    inline constexpr float k_PlayFromStartSeconds{ 3.0f };
    inline constexpr float k_PlayFromEndSeconds{ 10.0f };
    // A play starts this long before a capture or the farthest point of a run with the flag, and before the first kill of a streak.
    inline constexpr float k_PlayFlagLeadSeconds{ 9.0f };
    inline constexpr float k_PlayStreakLeadSeconds{ 2.5f };
    // A streak is this many kills of a player in this long.
    inline constexpr std::size_t k_StreakLeastKills{ 3 };
    inline constexpr float k_StreakSeconds{ 9.0f };
    // What a play is worth to be chosen: a capture goes before anything else, then the world units a run took the flag and the kills of a streak.
    inline constexpr float k_CaptureWorth{ 100.0f };
    inline constexpr float k_RunWorthPerUnit{ 0.065f };
    inline constexpr float k_StreakWorthPerKill{ 1.6f };

    // A player with a body in a sample.
    struct RecapPlayerSample
    {
        std::uint8_t Slot{ k_NoSlot };
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        // Another biped is another life.
        std::uint32_t Biped{};
        Vec3 Position{};
        // Where it looks, a unit vector. Zero when it is not known.
        Vec3 Aim{};
        // The object it is seated in and its seat, k_NoHandle and k_NoValue on foot.
        std::uint32_t Vehicle{ k_NoHandle };
        std::uint16_t Seat{ k_NoValue };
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
        // As in the sample.
        Vec3 Aim{};
        std::uint32_t Vehicle{ k_NoHandle };
        std::uint16_t Seat{ k_NoValue };
        // Whether the player went from the point before to this one: not the first of a life, nor the end of a teleport.
        bool IsJoined{};
    };

    // Where a player was in the whole match, in order of tick.
    struct RecapTrack
    {
        std::uint8_t Slot{ k_NoSlot };
        std::vector<RecapPoint> Points{};
    };

    struct RecapFlagPoint
    {
        std::uint32_t Tick{};
        Common::Semantic::Type::FlagState State{ Common::Semantic::Type::FlagState::Home };
        std::uint8_t CarrierSlot{ k_NoSlot };
        Vec3 Position{};
    };

    // Where the flag of a team was in the whole match, in order of tick.
    struct RecapFlagTrack
    {
        Common::Team::Type::Team Owner{ Common::Team::Type::Team::Neutral };
        Vec3 Stand{};
        std::vector<RecapFlagPoint> Points{};
    };

    struct RecapDeath
    {
        std::uint32_t Tick{};
        Vec3 Position{};
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
    };

    struct RecapRoutePoint
    {
        Vec3 Position{};
        // Whether the flag was carried from the point before to this one.
        bool IsJoined{};
    };

    // The way somebody carried a flag, from when it left its stand until it was last carried before it went back.
    struct RecapRoute
    {
        std::uint32_t FirstTick{};
        std::uint32_t LastTick{};
        // The tick of its farthest point from the stand, and how far that was, in world units.
        std::uint32_t FarthestTick{};
        float Distance{};
        // The team that carried it.
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        // The tick of the capture it ended in.
        std::optional<std::uint32_t> CaptureTick{};
        std::vector<RecapRoutePoint> Points{};
    };

    // The scoreboard from a tick on, of teams 0 and 1.
    struct RecapScore
    {
        std::uint32_t Tick{};
        std::array<int, k_RecapTeams> Points{};
        std::array<int, k_RecapTeams> Kills{};
        std::array<int, k_RecapTeams> Deaths{};
    };

    // A stretch of the match worth to be seen slowly.
    struct RecapPlay
    {
        std::uint32_t FirstTick{};
        std::uint32_t LastTick{};
        std::string Label{};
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
        std::vector<RecapFlagTrack> Flags{};
        // These four in order of tick, the routes by their last one.
        std::vector<RecapDeath> Deaths{};
        std::vector<RecapRoute> Routes{};
        std::vector<RecapScore> Scores{};
        std::vector<RecapPlay> Plays{};
    };

    // A player, or a vehicle with everybody of its team in it.
    struct RecapDot
    {
        std::uint8_t Slot{ k_NoSlot };
        Vec3 Position{};
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        // The team of the flag somebody in it carries.
        std::optional<Common::Team::Type::Team> Flag{};
        // Where it looks, a unit vector, or zero.
        Vec3 Aim{};
        bool IsVehicle{};
    };

    // A flag, over its carrier when it has one.
    struct RecapFlag
    {
        Common::Team::Type::Team Owner{ Common::Team::Type::Team::Neutral };
        Vec3 Position{};
        bool IsHome{};
    };

    // The cross of a death that has just been. Age goes from 0 to 1 at its end.
    struct RecapCross
    {
        Vec3 Position{};
        Common::Team::Type::Team Team{ Common::Team::Type::Team::Neutral };
        float Age{};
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
        std::vector<RecapFlag> Flags{};
        std::vector<RecapCross> Crosses{};
        // How many of the deaths and of the routes of the match are over at the tick: the first ones.
        std::size_t Deaths{};
        std::size_t Routes{};
    };

    // A point of a trail on the screen, in pixels.
    struct RibbonPoint
    {
        Vec2 Position{};
        float Strength{};
        // The part of the width of the ribbon it has there.
        float Width{ 1.0f };
    };

    // A straight piece of a line on the screen, in pixels.
    struct RecapStroke
    {
        Vec2 From{};
        Vec2 To{};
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