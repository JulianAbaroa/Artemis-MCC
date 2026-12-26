export module DevTools.Viewer.Director.Type;

export import :Moves;

import Common.Engine.Type;
import Common.Math.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Roster::Type::RosterEntry;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using DevTools::Viewer::Theater::Type::UpdateRange;
}

export namespace DevTools::Viewer::Director::Type
{
    // What a shot of the director does with the camera (VW.14). Fixed holds a saved pose, Orbit turns around a point, Pov shows the next Artemis bot in first
    // person and Follow chases the next Artemis bot from behind (VW.14c, DA0417).
    // note: New kinds go at the end, the number is not stored (the file has words) but the order of the panel follows it.
    enum class ShotKind : std::uint8_t
    {
        Fixed,
        Orbit,
        Pov,
        Follow
    };

    // The frame a Follow shot measures its azimuth in (DA0419): the horizontal "forward" the azimuth turns from. Aim is the horizontal of the aim of the agent,
    // Motion the horizontal of its velocity (the last one when it is slower than k_FollowMotionMinSpeed) and World a fixed +X, so the shot does not turn with
    // anybody. New values go at the end.
    enum class FollowFrame : std::uint8_t
    {
        Aim,
        Motion,
        World
    };

    // What a Follow shot frames (DA0419): the agent of the rotation, or an objective as the team of that agent sees it. A role is resolved every frame, never kept as
    // the handle of an object, so it survives the engine recreating a flag. New values go at the end.
    enum class FollowRole : std::uint8_t
    {
        Agent,
        OwnFlag,
        EnemyFlag,
        OwnStand,
        EnemyStand
    };

    // When a shot ends by itself (VW.16). Seconds cuts only by the clock of the director (the theater with runs loaded, else real time), Rounds at the N-th round change since the shot started and Hold never.
    enum class ShotEndKind : std::uint8_t
    {
        Seconds,
        Rounds,
        Hold
    };

    // Seconds a shot lasts when nothing says otherwise.
    inline constexpr float k_DefaultShotSeconds{ 20.0f };

    // Round changes a shot with an end by rounds waits for when nothing says otherwise.
    inline constexpr float k_DefaultShotRounds{ 1.0f };

    // Degrees per second of a new orbit: one turn per minute.
    inline constexpr float k_DefaultDegreesPerSecond{ 6.0f };

    // A round change that comes less than this many real seconds after a shot started is not counted for its end, because the new round usually arrives
    // right after a cut by the end of the shot before.
    inline constexpr double k_NoDoubleCutSeconds{ 3.0 };

    // Real seconds between two tries to find a playable shot when none is (a list of POV shots without bots).
    inline constexpr double k_RetrySeconds{ 1.0 };

    // With the clock of the theater the next shot of a playlist starts at the second the last one ended, when the clock is no farther past it than this (a frame of
    // the game at the fastest speed is less). Farther it was a scrub, and the next shot starts where the clock is.
    inline constexpr double k_MaxCarrySeconds{ 0.5 };

    // The clock of the theater that goes from this close to its end to this close to 0 in a frame did its loop.
    inline constexpr double k_LoopMarginSeconds{ 1.0 };

    // Real seconds a shot with a mark, or a retake, stays still at its start before it runs, so the video has where to be cut.
    inline constexpr double k_CueStillSeconds{ 1.0 };
    // A cue that waits this long for the theater is said in the log.
    inline constexpr double k_LongCueSeconds{ 3.0 };

    // The camera that follows a ghost moves in steps of the clock of the theater counted from the start of the shot, so a take is the same at any frame rate. A
    // scrub works out again up to this many of them (a minute), farther the camera starts from where the ghost is.
    inline constexpr double k_GhostStepsPerSecond{ 60.0 };
    inline constexpr std::int64_t k_MaxGhostSteps{ 3600 };

    // More steps than this in a frame are a scrub and not the pace of the theater: the walls answered so far are of another place.
    inline constexpr std::int64_t k_GhostScrubSteps{ 60 };

    // Seconds the camera stays still when the run of its ghost ends, and then its shot is over. A shot of a chosen ghost does not start in the last ones of its run.
    inline constexpr double k_GhostEndSeconds{ 1.5 };

    // The shot from above of a whole map: its name, the shape of the picture it fits the map in, the room it leaves around it (a fraction) and how far down it
    // looks. A camera cannot look exactly along Z.
    inline constexpr std::string_view k_TopDownName{ "Top-down" };
    inline constexpr float k_TopDownAspect{ 16.0f / 9.0f };
    inline constexpr float k_TopDownMargin{ 0.03f };
    inline constexpr float k_TopDownPitchDegrees{ 89.0f };

    // The box of all of Forge World, the same in every map variant: the collision of the part players can reach, without the mountains and the sea around it.
    inline constexpr Vec3 k_ForgeWorldMin{ -194.0f, -350.0f, -47.0f };
    inline constexpr Vec3 k_ForgeWorldMax{ 273.0f, 298.0f, 102.0f };

    // The key of a map without a name, whose file every such map shares.
    inline constexpr std::string_view k_DefaultMapKey{ "default" };

    // Orbit made from a camera that looks at nothing: the center is where the view line meets the plane this far below the eye, or this far ahead of the eye
    // when the camera does not look down. The center is never farther than the maximum distance.
    inline constexpr float k_NoHitDrop{ 5.0f };
    inline constexpr float k_NoHitDistance{ 10.0f };
    inline constexpr float k_MaxCenterDistance{ 100.0f };

    // Follow shot defaults (DA0417, DA0419): the chase of the first version, 3.6 wu behind and 13 degrees up. Azimuth and elevation are degrees, distance, side and
    // look ahead world units, the spin degrees per second and the lag the half life of the spring in real seconds.
    inline constexpr float k_DefaultFollowAzimuth{ 180.0f };
    inline constexpr float k_DefaultFollowElevation{ 13.0f };
    inline constexpr float k_DefaultFollowDistance{ 3.6f };
    inline constexpr float k_DefaultFollowSide{ 0.0f };
    inline constexpr float k_DefaultFollowLookAhead{ 2.0f };
    inline constexpr float k_DefaultFollowSpin{ 0.0f };
    inline constexpr float k_DefaultFollowLagSeconds{ 0.3f };

    // The elevation of a follow shot is held to this (the camera never looks exactly along Z), and above k_FollowTopDownElevation the yaw of the camera is the
    // one of the frame instead of the one of the look vector, which is nothing when the camera is over its subject (DA0419).
    inline constexpr float k_FollowMaxElevation{ 89.5f };
    inline constexpr float k_FollowTopDownElevation{ 80.0f };

    // The pivot of an objective role sits this high over it (wu), so the camera frames the flag and not the floor.
    inline constexpr float k_FollowObjectLift{ 0.5f };

    // With a second subject the camera frames both (DA0419): the distance grows by this much per wu between them, up to k_FollowMaxDistance.
    inline constexpr float k_FollowLineSpread{ 0.6f };
    inline constexpr float k_FollowMaxDistance{ 40.0f };

    // The frame Motion (DA0419): it takes the velocity in the plane as its heading only above k_FollowMotionEnterSpeed and lets it go under k_FollowMotionMinSpeed
    // (wu per second), and a new heading more than 120 degrees from the one it has (cosine under k_FollowMotionFlipCosine) has to last k_FollowMotionFlipSeconds
    // to count, so an agent stuck against a corner, whose velocity flips sign, does not turn the camera.
    inline constexpr float k_FollowMotionEnterSpeed{ 1.0f };
    inline constexpr float k_FollowMotionMinSpeed{ 0.5f };
    inline constexpr float k_FollowMotionFlipCosine{ -0.5f };
    inline constexpr double k_FollowMotionFlipSeconds{ 0.3 };

    // The forward of the frame goes through its own angular spring (the half life in real seconds, the short way round, FollowFrameLagSeconds of the shot) before
    // the pose is made, so a heading that jumps or oscillates does not throw the camera around the subject. 0 is no spring.
    inline constexpr float k_DefaultFollowFrameLagSeconds{ 0.3f };

    // What the frame Motion remembers between frames: whether the agent counts as moving, the heading it has, and the opposite heading waiting to count.
    struct FollowMotionState
    {
        bool IsMoving{ false };
        std::optional<Vec3> Heading{};
        double FlipSeconds{ 0.0 };
    };

    // How far the camera stays in front of a wall. A wall closer than this to the head leaves the camera at the head, never behind the wall (DA0418).
    inline constexpr float k_FollowWallMargin{ 0.3f };

    // The crane of the follow camera (A4): when the free distance behind the agent is below k_FollowMinDistance the eye rises instead of going into the body,
    // up to k_FollowCraneHeight above the clamped eye when the wall touches the head (nothing at the minimum). A ray straight up from the head limits the lift
    // to the ceiling (it is as long as the height times the slack of the wall rays).
    inline constexpr float k_FollowMinDistance{ 1.0f };
    inline constexpr float k_FollowCraneHeight{ 1.5f };

    // Fraction of the lag of the shot the crane rises with (it goes down with the whole lag).
    inline constexpr float k_FollowCraneRiseFactor{ 0.25f };

    // The wall ray of the follow camera (DA0418): the AI thread casts it one tick after the render asked for it. The ray asked for is this much longer than
    // the distance to the camera, so a camera that moves a little still lies inside the answer. An answer is used only for the same agent, when the
    // direction it was cast along and the one the camera has now are this close (cosine), and when it is not older than the seconds below. A request that is
    // older than its seconds is not answered, so nothing is armed or spent while no Follow shot plays.
    inline constexpr float k_FollowWallLengthSlack{ 1.25f };
    inline constexpr float k_FollowWallMinCosine{ 0.9f };
    inline constexpr double k_FollowWallResultSeconds{ 0.5 };
    inline constexpr double k_FollowWallRequestSeconds{ 0.5 };

    // A jump of the followed point between two frames longer than this is a respawn or a teleport: the camera jumps too, without the spring.
    inline constexpr float k_FollowSnapDistance{ 15.0f };

    // The longest step of real time the spring takes in one frame, so a stall of the render thread does not throw the camera.
    inline constexpr float k_FollowMaxDeltaSeconds{ 0.1f };

    // The end of a shot. Value is the seconds of Seconds (above zero) and the round changes of Rounds (a whole number, one or more). Hold has no value.
    struct ShotEnd
    {
        ShotEndKind Kind{ ShotEndKind::Seconds };
        float Value{ k_DefaultShotSeconds };
    };

    // A named set of the fields of a Follow shot that the panel applies at once (DA0419). The lag is the default one.
    struct FollowPreset
    {
        std::string_view Name{};
        FollowFrame Frame{ FollowFrame::Aim };
        float Azimuth{ 0.0f };
        float Elevation{ 0.0f };
        float Distance{ 0.0f };
        float Side{ 0.0f };
        float LookAhead{ 0.0f };
        float Spin{ 0.0f };
        FollowRole Subject{ FollowRole::Agent };
        std::optional<FollowRole> Second{};
    };

    // The presets of the follow shot, the one table of the panel and of the tests. The first is the default shot. The values are adjusted in game.
    inline constexpr std::array<FollowPreset, 21> k_FollowPresets{ {
        { "Chase", FollowFrame::Motion, 180.0f, 13.0f, 3.6f, 0.0f, 2.0f, 0.0f },
        { "Shoulder right", FollowFrame::Motion, 180.0f, 10.0f, 2.6f, 0.7f, 2.0f, 0.0f },
        { "Shoulder left", FollowFrame::Motion, 180.0f, 10.0f, 2.6f, -0.7f, 2.0f, 0.0f },
        { "Front", FollowFrame::Motion, 0.0f, 10.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Left side", FollowFrame::Motion, 90.0f, 0.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Right side", FollowFrame::Motion, -90.0f, 0.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Front left high", FollowFrame::Motion, 45.0f, 35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Front left low", FollowFrame::Motion, 45.0f, -35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Front right high", FollowFrame::Motion, -45.0f, 35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Front right low", FollowFrame::Motion, -45.0f, -35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Back left high", FollowFrame::Motion, 135.0f, 35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Back left low", FollowFrame::Motion, 135.0f, -35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Back right high", FollowFrame::Motion, -135.0f, 35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Back right low", FollowFrame::Motion, -135.0f, -35.0f, 4.0f, 0.0f, 0.0f, 0.0f },
        { "Top", FollowFrame::World, 0.0f, 89.5f, 8.0f, 0.0f, 0.0f, 0.0f },
        { "Top follow", FollowFrame::Motion, 0.0f, 89.5f, 8.0f, 0.0f, 0.0f, 0.0f },
        { "Bottom", FollowFrame::Motion, 0.0f, -89.5f, 6.0f, 0.0f, 0.0f, 0.0f },
        { "Orbit", FollowFrame::World, 0.0f, 20.0f, 5.0f, 0.0f, 0.0f, 20.0f },
        { "Run to flag", FollowFrame::Motion, 180.0f, 20.0f, 4.0f, 0.0f, 0.0f, 0.0f, FollowRole::Agent, FollowRole::EnemyFlag },
        { "Profile to flag", FollowFrame::Motion, 90.0f, 5.0f, 4.0f, 0.0f, 0.0f, 0.0f, FollowRole::Agent, FollowRole::EnemyFlag },
        { "Flag carrier chase", FollowFrame::Motion, 180.0f, 13.0f, 3.6f, 0.0f, 2.0f, 0.0f, FollowRole::EnemyFlag, std::nullopt },
    } };

    // Where a shot starts in the clock of the theater and how the runs play in it (TV4 D4a). Only used with runs loaded, but for IsRealClock.
    struct ShotMark
    {
        // The second of the clock the shot starts at, or of the run of its ghost for a Follow that chooses one (IsGhostChosen). None: it goes on from where the clock
        // is, and the speed and the real time are the ones of the panel.
        std::optional<double> StartSeconds{};
        // The speed of the theater while the shot plays. 0 keeps the ghosts frozen, only with IsRealClock (the shot would never end).
        float Speed{ 1.0f };
        // Each run when it started in the training (the Real time of the theater), else all together from 0.
        bool IsRealTime{ true };
        // Orbit only: the turn and the length go in real seconds since the start of the shot, also with the theater paused.
        bool IsRealClock{ false };
        // Only the runs of these updates are shown while the shot plays. None: the ones of the panel.
        std::optional<UpdateRange> Updates{};

        friend auto operator==(const ShotMark&, const ShotMark&) -> bool = default;
    };

    // Which run a Follow shot takes with runs loaded (TV4 D2). New values go at the end.
    enum class GhostPick : std::uint8_t
    {
        // The next one after the last that a shot in turn followed, of the ones that play when the shot starts.
        Turn,
        // The highest return.
        Best,
        // The first one of the training that captured.
        First,
        // Always the same one for a seed.
        Random,
        // The capture that took the fewest ticks.
        Fastest
    };

    // Who a Follow shot follows with runs loaded, apart from what it frames of it (FollowRole). It is chosen when the shot starts and does not change in it. Without
    // runs it is not used: the shot follows the next bot.
    struct GhostChoice
    {
        GhostPick Pick{ GhostPick::Turn };
        // Only of Random.
        std::uint32_t Seed{ 0 };
        // Only the runs of these updates are looked at, of the ones that are loaded and shown.
        UpdateRange Updates{};

        friend auto operator==(const GhostChoice&, const GhostChoice&) -> bool = default;
    };

    // What the theater shows when a shot starts: the runs a GhostChoice may take.
    struct GhostScope
    {
        double Seconds{ 0.0 };
        bool IsRealTime{ true };
        UpdateRange Updates{};
        // The map the match is on. The ghosts of another one have no track. 0: any.
        std::uint32_t MapId{ 0 };
    };

    // Where a shot with a mark, or a retake, is. The camera is in place from the first one.
    enum class CuePhase : std::uint8_t
    {
        // The shot plays with no cue.
        None,
        // The clock of the theater goes to the start and waits for the poses there.
        Jumping,
        // Still for k_CueStillSeconds.
        Still,
        Running,
        // A retake that ended: the clock and the camera stay at the last frame until the user does something.
        Done
    };

    // One shot of the library. Fields of the other kinds are ignored.
    struct Shot
    {
        // Unique in the file. It is given when the shot is created (the store, never reused in the session) and the sequences refer to it.
        std::uint32_t Id{ 0 };
        ShotKind Kind{ ShotKind::Fixed };
        std::string Name{};

        // A shot that is not enabled stays in the library and in the sequences, but is not played.
        bool IsEnabled{ true };
        ShotEnd End{};
        ShotMark Mark{};

        // Fixed: the pose of the free camera. Yaw and pitch are in radians, as CameraService has them.
        Vec3 Eye{};
        float Yaw{ 0.0f };
        float Pitch{ 0.0f };

        // Orbit: the camera turns around Center at Radius (horizontal) and Height above it (eye.z - center.z), always looking at Center.
        // StartDegrees is the angle around Z at the start and DegreesPerSecond the turn speed (negative turns the other way).
        Vec3 Center{};
        float Radius{ 0.0f };
        float Height{ 0.0f };
        float StartDegrees{ 0.0f };
        float DegreesPerSecond{ k_DefaultDegreesPerSecond };

        // Follow (DA0419): the camera is on a sphere around the eye of the agent. FollowAzimuth turns around Z from the forward of FollowFrame (degrees, positive
        // to the left like the yaw of the engine, 0 is in front of the subject looking back at it, 180 behind), FollowElevation goes up from the horizon
        // (degrees, 90 over the subject, held to k_FollowMaxElevation) and FollowDistance is the radius. FollowSide moves the camera to the right of its own
        // view (negative to the left), FollowLookAhead is how far along the forward of the frame from the subject the camera looks, FollowSpin adds degrees per
        // second of real time to the azimuth (an orbit) and the spring takes FollowLagSeconds to cover half of a change, 0 follows with no smoothing.
        // FollowSecond is the second thing to frame.
        FollowFrame FollowFrameKind{ FollowFrame::Motion };
        float FollowAzimuth{ k_DefaultFollowAzimuth };
        float FollowElevation{ k_DefaultFollowElevation };
        float FollowDistance{ k_DefaultFollowDistance };
        float FollowSide{ k_DefaultFollowSide };
        float FollowLookAhead{ k_DefaultFollowLookAhead };
        float FollowSpin{ k_DefaultFollowSpin };
        float FollowLagSeconds{ k_DefaultFollowLagSeconds };
        float FollowFrameLagSeconds{ k_DefaultFollowFrameLagSeconds };
        FollowRole FollowSubjectRole{ FollowRole::Agent };
        std::optional<FollowRole> FollowSecond{};

        // Follow: the run it takes with runs loaded.
        GhostChoice Ghost{};

        // Every kind but Pov: the vertical field of view of the picture in degrees. None: the one of its file, else the one of the settings of the game.
        std::optional<float> FovDegrees{};

        // Fixed: the camera goes along a file instead of staying (CAM.1). The pose of the shot is only the one an older Artemis shows.
        std::optional<ShotPath> Path{};

        // Fixed without a path: the points the camera goes to from the pose of the shot (CAM.2), by their second.
        std::vector<ShotKey> Keys{};

        // Fixed without a path, points or the other one of the two: the camera goes with a subject (CAM.4).
        std::optional<ShotRail> Rail{};
        std::optional<ShotChase> Chase{};

        // Every kind but Pov: the sway on top of it, none for a camera that is still.
        std::optional<ShotFloat> Float{};

        // Fixed and Orbit: the clip of an actor gives the time of the shot, instead of the real clock or the one of the theater.
        std::optional<ShotScene> Scene{};
    };

    // The shots of one map, in library order.
    struct ShotList : std::vector<Shot>
    {
        using vector::vector;
    };

    // Ids of shots, in the order they play. An id may repeat.
    struct ShotIdList : std::vector<std::uint32_t>
    {
        using vector::vector;
    };

    // Positions in the library of the shots to play, in the order they play.
    struct ShotIndexList : std::vector<std::size_t>
    {
        using vector::vector;
    };

    // A named order of shots of the library.
    struct Sequence
    {
        std::string Name{};
        ShotIdList ShotIds{};
    };

    struct SequenceList : std::vector<Sequence>
    {
        using vector::vector;
    };

    // The file of a map: the library, the sequences and the active one (empty for none: the whole library plays).
    struct DirectorFile
    {
        ShotList Shots{};
        SequenceList Sequences{};
        std::string ActiveSequence{};
    };

    // The file read from text, how many lines were skipped for being invalid, how many ids of sequences named no shot and whether the text was of the
    // first version (so it was migrated and is written as the current one at the next save).
    struct ParsedDirector
    {
        DirectorFile File{};
        std::size_t Skipped{ 0 };
        std::size_t DroppedIds{ 0 };
        bool IsMigrated{ false };
    };

    // What an import of shots of another map did to the file.
    struct ImportCount
    {
        std::size_t Added{ 0 };
        std::size_t Updated{ 0 };
    };

    // Eye and view direction of a shot at one moment.
    struct ShotPose
    {
        Vec3 Eye{};
        Vec3 Forward{ 1.0f, 0.0f, 0.0f };
    };

    // The yaw and pitch of a direction, in radians.
    struct ShotYawPitch
    {
        float Yaw{ 0.0f };
        float Pitch{ 0.0f };
    };

    // Where an objective is for the team of an agent and how fast it moves (the carrier's velocity while a flag is carried), from the Views of the Tick (DA0419).
    struct FollowObject
    {
        Vec3 Position{};
        Vec3 Velocity{};
    };

    // Where a subject of the follow camera comes from: the match that is played, or a run the theater has loaded.
    enum class SubjectSource : std::uint8_t
    {
        Live,
        Ghost
    };

    // Who the follow camera chases (TV4 D2). The handle of a player is not enough: a ghost has the one its agent had when it was recorded, which may be the one
    // of an agent of the match, or of the same agent in another run. The default key is nobody.
    struct SubjectKey
    {
        SubjectSource Source{ SubjectSource::Live };
        std::uint32_t Player{ k_NoHandle };

        // Only of a Ghost: its run, by the process that recorded it, the match and the first tick, as the index of the training has them. 0 for a Live one.
        std::uint32_t Pid{ 0 };
        std::uint32_t MatchId{ 0 };
        std::uint32_t TickStart{ 0 };

        friend auto operator==(const SubjectKey&, const SubjectKey&) -> bool = default;
    };

    // One agent the follow camera can chase in a frame, from the Tick and the poses of the render (VW.14c).
    struct FollowSubject
    {
        SubjectKey Key{};

        // The eye of the body as it is drawn: the camera position of the player moved by the render offset of its biped.
        Vec3 Eye{};

        // The render offset that Eye includes. The AI thread does not have it, so the wall ray starts at Eye minus this.
        Vec3 RenderOffset{};

        // Unit direction the agent aims.
        Vec3 Aim{ 1.0f, 0.0f, 0.0f };
        Vec3 Velocity{};

        // The objectives of the team of this agent, by role: own flag, enemy flag, own stand and enemy stand (FollowRole minus one). Nothing when the game has none
        // or the engine is recreating it (DA0419).
        std::array<std::optional<FollowObject>, 4> Objects{};
    };

    // The subjects of a frame, one per agent with a body.
    struct FollowSubjectList : std::vector<FollowSubject>
    {
        using vector::vector;
    };

    // The teams whose flag a track has. The runs are of games with two, and in them the enemy is the other one.
    inline constexpr std::size_t k_TrackTeams{ 2 };

    // Where the head node of a spartan looks, in its own axes (forward, left, up): against its left, some 16 degrees to its forward and its down. It is the mean of
    // the aim of the engine seen from the node in the golden films (HeadLookTests): 3 degrees off in the median and 10 at the 90th percentile, where the plain axis
    // is 18 and 23 off.
    // note: The spine and the neck share a steep aim, so over 45 degrees up or down the head shows less of it (18 degrees off in the median, 9 of them in heading).
    inline constexpr Vec3 k_HeadLook{ 0.215f, -0.961f, -0.177f };

    // The skeleton of the spartan: the parent of each node, the same in every map (the names of the nodes are not, they are ids of the strings of the map).
    inline constexpr std::array<std::int16_t, 82> k_SpartanParents{
        -1, 0, 0, 0, 1, 1, 1, 1, 7, 6, 4, 6, 4, 6, 4, 10, 9, 10, 8, 10, 9, 9, 18, 20, 19, 18, 18, 18,
        22, 27, 27, 26, 25, 31, 31, 28, 31, 28, 30, 28, 31, 28, 38, 38, 41, 41, 40, 40, 47, 44, 47, 44, 44, 44, 47, 44,
        44, 47, 47, 47, 44, 47, 61, 51, 59, 58, 48, 53, 54, 55, 52, 60, 70, 64, 65, 62, 63, 67, 69, 71, 66, 68 };

    // The node of that skeleton that turns with the aim around the vertical and never leans: its forward is the heading of the aim to 0.6 degrees in the median,
    // also when it aims at the floor (DA0545).
    inline constexpr std::size_t k_SpartanHeadingNode{ 3 };

    // The least the up of the heading node points up for its heading to count. In the recordings it is 1.
    inline constexpr float k_MinUpright{ 0.999f };

    // The head of a biped, for the eye and the look of a ghost: the node and the direction it looks, in the axes of the node, and the node of its heading, none
    // for a skeleton that is not known.
    struct HeadNode
    {
        std::size_t Node{ 0 };
        Vec3 Look{ k_HeadLook };
        std::optional<std::size_t> Heading{};
    };

    // The heads by the definition of the biped, as the recording names it.
    struct HeadNodeMap : std::unordered_map<std::uint32_t, HeadNode>
    {
        using unordered_map::unordered_map;
    };

    // The heads of the bipeds of a map. A definition is another number in each map, so they only serve the runs of theirs.
    struct MapHeads
    {
        std::uint32_t MapId{ 0 };
        HeadNodeMap Nodes{};
    };

    // The flag of a team in a sample. Handle tells a flag from the one the engine makes after a capture.
    struct TrackFlag
    {
        Vec3 Position{};
        Vec3 Velocity{};
        std::uint32_t Handle{ k_NoHandle };
        bool IsThere{ false };
        bool IsCarried{ false };
    };

    // A ghost in one sample of the recording. Biped is k_NoHandle while it has no body, and then only the flags count.
    struct TrackSample
    {
        std::uint32_t GameTick{ 0 };
        std::uint32_t Biped{ k_NoHandle };
        Vec3 Root{};
        Vec3 Eye{};
        Vec3 Look{};
        // World units per second.
        Vec3 Velocity{};
        std::array<TrackFlag, k_TrackTeams> Flags{};
    };

    // What the follow camera needs of a whole run (TV4 D2), read once from its blocks: half a MB for most runs and one for the longest.
    struct SubjectTrack
    {
        // The run, whose first tick is Key.TickStart.
        SubjectKey Key{};
        std::uint32_t TickEnd{ 0 };
        std::uint8_t Team{ 0 };

        // Which of the two flags and stands is its own, none when the recording does not say. It is not Team: a flag keeps the number of its stand, and the teams
        // change sides between rounds.
        std::optional<std::size_t> OwnFlag{};

        // In tick order, one per frame of the recording in the ticks of the run.
        std::vector<TrackSample> Samples{};
        std::array<std::optional<Vec3>, k_TrackTeams> Stands{};
    };

    // Where a wanted track is. Failed has its Reason, and it is not tried again while it stays wanted.
    enum class TrackPhase : std::uint8_t
    {
        Queued,
        Reading,
        Ready,
        Failed
    };

    // Who asks for tracks. Each one has its own list, and a track is kept while it is in any of them.
    enum class TrackUser : std::uint8_t
    {
        Director,
        // For whoever draws the path of the ghosts. Nobody asks as it yet.
        Paths
    };

    inline constexpr std::size_t k_TrackUsers{ 2 };

    // The tracks the director asks for: the ghost it follows and the ones of the next shots, so they are read before their cut.
    inline constexpr std::size_t k_TracksAhead{ 4 };

    // A track somebody wants. Run is its place in the runs that are loaded, none when it is not there.
    struct TrackEntry
    {
        SubjectKey Key{};
        std::optional<std::size_t> Run{};
        TrackPhase Phase{ TrackPhase::Queued };
        std::shared_ptr<const SubjectTrack> Track{};
        std::string Reason{};
    };

    // What the reader reads at once: some runs that are in the same blocks, by their place in Runs, and the heads of their map.
    struct TrackJob
    {
        std::shared_ptr<const TheaterLibrary> Runs{};
        std::shared_ptr<const MapHeads> Heads{};
        std::vector<std::size_t> Indices{};
    };

    // A track that was read, or null. Reason says why there is none, or what is missing in it.
    struct TrackResult
    {
        std::shared_ptr<const SubjectTrack> Track{};
        std::string Reason{};
    };

    // The tracks somebody wants, for the panel: how many there are, are read, wait for the map of their run to be loaded and cannot be read (the first Reason), and what
    // the last read took. The rest are being read.
    struct TrackStatus
    {
        std::size_t Wanted{ 0 };
        std::size_t Ready{ 0 };
        std::size_t WaitingForMap{ 0 };
        std::size_t Failed{ 0 };
        std::string Reason{};
        float Milliseconds{ 0.0f };
    };

    // Where the follow camera is and what it looks at.
    struct FollowAim
    {
        Vec3 Eye{};
        Vec3 Look{};
    };

    // The ray the follow camera asks the AI thread to cast against the walls of the map and the objects of the scene (DA0418): from the head of the agent
    // (without the render offset) along Direction for Length, and a second one straight up from the same point for UpLength (A4, the ceiling of the crane).
    // It is valid for k_FollowWallRequestSeconds after Stamp.
    struct WallRequest
    {
        SubjectKey Subject{};
        Vec3 Origin{};
        Vec3 Direction{ 1.0f, 0.0f, 0.0f };
        float Length{ 0.0f };
        float UpLength{ 0.0f };
        std::chrono::steady_clock::time_point Stamp{};
    };

    // What the AI thread found for a request: the distance to the first wall along Direction, nothing when the ray was free for Length. Microseconds is
    // what arming the scene and casting cost in that tick, for the telemetry.
    struct WallResult
    {
        SubjectKey Subject{};
        Vec3 Direction{ 1.0f, 0.0f, 0.0f };
        float Length{ 0.0f };
        std::optional<float> Hit{};

        // The ray straight up: the distance to the first ceiling, nothing when it was free for the length asked.
        std::optional<float> UpHit{};
        std::chrono::steady_clock::time_point Stamp{};
        float Microseconds{ 0.0f };
    };

    // What identifies a round: the match (an engine start) and the round of the match. A change of key is a new round, also a new match.
    struct RoundKey
    {
        std::uint64_t MatchId{ 0 };
        std::int16_t Round{ 0 };

        friend auto operator==(const RoundKey&, const RoundKey&) -> bool = default;
    };

    // What the decision to leave a shot looks at. Index and Count are positions in the playlist.
    struct AdvanceInput
    {
        std::size_t Count{ 0 };
        std::size_t Index{ 0 };

        // Seconds of the clock of the director since the shot started.
        double ElapsedSeconds{ 0.0 };
        ShotEnd End{};

        // Round changes since the shot started, without the ones of its first k_NoDoubleCutSeconds.
        std::uint32_t RoundChanges{ 0 };
    };

    // What the director sees in one frame.
    struct DirectorInput
    {
        std::chrono::steady_clock::time_point Now{};

        // The clock of the theater (TV4 D4a). With runs loaded it is the clock of the director, without them (Load 0) Now is.
        TheaterShownClock Theater{};

        // The runs of that clock, null when there are none or they are not here yet, and the switches of the panel, without the hold of the director.
        std::shared_ptr<const TheaterLibrary> Runs{};
        TheaterControls Panel{};

        // Whether there is a Tick, so the roster is known. Without it no POV shot starts and none ends.
        bool HasRoster{ false };
        std::span<const RosterEntry> Roster{};

        // Round of the match of the Tick, none without a Match.
        std::optional<std::int16_t> Round{};

        // The agents a Follow shot can chase in this frame (the ones with a body in the scene). Empty without a Tick.
        std::span<const FollowSubject> Subjects{};

        // The actors of the scene of the Animator, in its order. Empty with the scene off the stage.
        std::span<const StageActor> Actors{};

        // Whether the game did not take the field of view of the last frame that asked for one.
        bool IsFovIgnored{ false };

        // The last answer of the AI thread to the wall ray of the follow camera. A Follow shot uses it only if PickWallResult accepts it.
        std::optional<WallResult> Wall{};
    };

    // The POV request of a frame (VW.22): the player to show, nothing to withdraw the request. IsAnchor is true when the request is the anchor the
    // Viewer keeps for a local player that stays out of the match, so the telemetry can say it.
    struct PovDecision
    {
        std::optional<std::uint32_t> Player{};
        bool IsAnchor{ false };

        auto operator==(const PovDecision&) const -> bool = default;
    };

    // What the director asks of the camera in one frame. HasShot is false while it plays and waits for a shot it can show: the camera stays where the last
    // shot left it (IsKept), or as it is when there was none.
    struct DirectorFrame
    {
        bool IsPlaying{ false };
        bool HasShot{ false };
        // Without a shot to show, the pose is the last one shown. The caller asks for it again, because a frame without one gives the camera back to the engine.
        bool IsKept{ false };
        ShotKind Kind{ ShotKind::Fixed };

        // What the director asks of the clock of the theater, none to leave it to the panel. The caller gives it to the theater every frame.
        std::optional<TheaterHold> Hold{};

        // Fixed, Orbit, Follow and a kept one: the pose the free camera takes.
        Vec3 Eye{};
        float Yaw{ 0.0f };
        float Pitch{ 0.0f };
        // The vertical field of view of the picture in degrees, none for the one of the settings of the game.
        std::optional<float> FovDegrees{};

        // Pov: the player to show, also while the shot after it has no picture yet. k_NoHandle for the other kinds.
        std::uint32_t PovPlayer{ k_NoHandle };

        // Follow: the wall ray the camera wants answered for the next frames. The caller publishes it for the AI thread.
        std::optional<WallRequest> Wall{};

        // Follow: who the camera chases, nobody for the other kinds. It is not a POV request: the game keeps the free camera.
        SubjectKey Followed{};
    };

    // Where a Follow shot looks from and at, with the crane, and the forward of its frame.
    struct FollowView
    {
        Vec3 Eye{};
        Vec3 Look{};
        Vec3 Forward{ 1.0f, 0.0f, 0.0f };
    };

    // Where the clock starts a shot of a chosen ghost.
    struct GhostStart
    {
        double Seconds{ 0.0 };
        // What the shot asked for is out of the run.
        bool IsMoved{ false };
    };

    // What the camera has of the ghost it follows.
    enum class GhostPhase : std::uint8_t
    {
        // Its track is being read, or waits for its map.
        Reading,
        Unreadable,
        NotStarted,
        Ended,
        // Dead, or in a hole of the recording.
        NoBody,
        Playing
    };

    // The ghost a Follow shot follows, for the panel and the telemetry.
    struct GhostStatus
    {
        std::uint64_t Episode{ 0 };
        std::uint64_t Update{ 0 };
        float Return{ 0.0f };
        GhostPhase Phase{ GhostPhase::Reading };
        // The shot frames a flag or a stand and the recording does not say which ones are of this ghost, so the camera does not go to any (DA0546).
        bool IsFlagUnknown{ false };
        // The run is over before the start its shot asks for, so the shot goes from the start of the run.
        bool IsStartMoved{ false };
    };

    // Where playback is, for the panel and the telemetry. Index and Count are positions in the playlist (the sequence without the shots that are off).
    struct DirectorStatus
    {
        bool IsPlaying{ false };
        bool IsHolding{ false };
        std::size_t Index{ 0 };
        std::size_t Count{ 0 };
        float ElapsedSeconds{ 0.0f };

        // The seconds are the ones of the theater, and the rounds of the match do not end a shot.
        bool IsTheaterClock{ false };

        // The actor whose clip gives the seconds, empty for a shot that does not go by one.
        std::string SceneActor{};

        // A retake plays the one shot, and where it or a shot with a mark is.
        bool IsRetake{ false };
        CuePhase Cue{ CuePhase::None };
        std::uint32_t RoundChanges{ 0 };
        std::uint32_t ShotId{ 0 };
        ShotKind Kind{ ShotKind::Fixed };
        ShotEnd End{};
        std::string ShotName{};

        // The sequence that plays, empty when the whole library does.
        std::string SequenceName{};
        std::uint32_t PovPlayer{ k_NoHandle };
        SubjectKey Followed{};

        // The ghost of the Follow shot that plays, also while the camera waits for it.
        std::optional<GhostStatus> Ghost{};

        // The field of view the shot asks for in degrees, and whether the game does not take it.
        std::optional<float> FovDegrees{};
        bool IsFovIgnored{ false };

        // Why the shot has no picture, or what is not as it says, empty when all is well.
        std::string MoveProblem{};
    };

    // The file of the map: the key, the path (empty without the Artemis folder) and what the last load or save said.
    struct DirectorFileInfo
    {
        std::string MapKey{};
        std::string Path{};
        std::string Message{};
    };

    // What the ways are worked out from, with the names as the shots have them (SanitizeName). Everything here is read only and stays while a way is worked out.
    struct MoverStage
    {
        const Animator::Type::Scene& Scene;
        // The model of an actor by its id, null before it was drawn.
        std::function<std::shared_ptr<const Animator::Type::ActorModel>(std::uint32_t)> ModelOf{};
        // Leaves the way that is being worked out.
        std::stop_token Stop{};
    };
}