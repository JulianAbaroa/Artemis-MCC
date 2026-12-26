export module DevTools.Viewer.Director.System:Shots;

import Common.Math.Type;
import Perception.Details.Type;
import Perception.Entities.Type;
import Perception.Players.Type;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: The word of the kind in the shot file and the telemetry: fixed, orbit, pov or follow.
    auto ShotKindName(Director::Type::ShotKind kind) -> std::string_view;

    // return: The word the panel has for the shot: path for one that goes along a file, points for one that goes through them, rail or chase for
    // one that goes with a subject, else its kind.
    auto ShotTypeName(const Director::Type::Shot& shot) -> std::string_view;

    // return: The word of the role in the shot file: agent, own_flag, enemy_flag, own_stand or enemy_stand.
    auto FollowRoleName(Director::Type::FollowRole role) -> std::string_view;

    // return: The word of the frame in the shot file: aim, motion or world.
    auto FollowFrameName(Director::Type::FollowFrame frame) -> std::string_view;

    // return: Whether the kind shows an Artemis bot chosen when the shot starts (Pov and Follow), so it needs a live bot and a roster to start.
    auto DoesShotNeedAgent(Director::Type::ShotKind kind) -> bool;

    // return: The name a new shot of the kind gets: the kind and the number after the ones the list already has of it ("Orbit 3").
    auto DefaultShotName(const Director::Type::ShotList& shots, Director::Type::ShotKind kind) -> std::string;

    // return: Whether the end can be used: seconds above zero, rounds a whole number of one or more, and hold. Finite numbers only.
    auto IsShotEndValid(const Director::Type::ShotEnd& end) -> bool;

    // return: Whether the shot can be played: a valid end, finite numbers, for an orbit a radius that is not negative and for a follow shot a distance and a
    // lag that are not negative, a known second target and a ghost choice that can be used (only a follow shot has one). Only a fixed shot
    // has a path, points, a rail or a chase, never two of them, and every kind but pov a field of view and a sway.
    auto IsShotValid(const Director::Type::Shot& shot) -> bool;

    // return: Whether the mark can be used by a shot of the kind: a start that is not negative, a speed the theater has (0 only with the real clock) and the real
    // clock only in an Orbit.
    auto IsMarkValid(Director::Type::ShotKind kind, const Director::Type::ShotMark& mark) -> bool;

    // return: The mark with what a shot of the kind cannot have put right: the speed inside the ones of the theater (0 stays only with the real clock, and with it
    // a speed under the slowest goes to the nearest of the two), no negative start and no real clock out of an Orbit.
    auto FitMark(Director::Type::ShotKind kind, const Director::Type::ShotMark& mark) -> Director::Type::ShotMark;

    // return: A fixed shot with the pose of the free camera (yaw and pitch in radians). The id is left for the store.
    auto MakeFixedShot(std::string name, const Common::Math::Type::Vec3& eye, float yaw, float pitch) -> Director::Type::Shot;

    // return: A Fixed shot without an end that looks straight down at the middle of the box, with its longer side across the picture, from as high as the
    // whole box needs to be in a picture of k_TopDownAspect.
    // param fovDegrees: The vertical field of view of the picture, held to the ones a shot may have.
    auto MakeTopDownShot(const Common::Math::Type::Vec3& min, const Common::Math::Type::Vec3& max, float fovDegrees) -> Director::Type::Shot;

    // Puts the shot in the file under its name, in the place and with the id of the one that has that name if there is one, and makes the sequence of that name,
    // with only the shot, the active one.
    // param id: The id the shot takes when it is new.
    auto PutSoloShot(Director::Type::DirectorFile& file, Director::Type::Shot shot, std::uint32_t id) -> void;

    // return: The eye and the direction to the center of an orbit shot after elapsedSeconds of real time, always looking at the center. Time that is not
    // finite counts as zero.
    auto OrbitPose(const Director::Type::Shot& shot, double elapsedSeconds) -> Director::Type::ShotPose;

    // return: The unit direction of the horizontal part of the aim, or nothing when the aim is (almost) vertical or unusable and has no heading.
    auto FollowHorizontalOf(const Common::Math::Type::Vec3& aim) -> std::optional<Common::Math::Type::Vec3>;

    // return: The horizontal unit forward the frame has for the subject now, or nothing when it has none this frame: the Aim frame when the aim is vertical,
    // the Motion frame when the speed in the plane is not above k_FollowMotionMinSpeed (or is not usable). The World frame is always +X.
    auto FollowForwardOf(Director::Type::FollowFrame frame, const Director::Type::FollowSubject& subject) -> std::optional<Common::Math::Type::Vec3>;

    // return: The heading of the frame Motion with hysteresis (DA0419). The agent counts as moving from a speed in the plane above k_FollowMotionEnterSpeed until it is
    // under k_FollowMotionMinSpeed. While it moves the heading is the direction of the velocity, except a direction more than 120 degrees from the one held, which has
    // to last k_FollowMotionFlipSeconds to take its place. While it does not move, the last heading. Nothing before there was ever one.
    // param state: Updated. param dtSeconds: Real time since the last call, not usable counts as zero.
    auto MotionHeading(Director::Type::FollowMotionState& state, const Common::Math::Type::Vec3& velocity, double dtSeconds) -> std::optional<Common::Math::Type::Vec3>;

    // return: The angle (radians) the spring gives after dtSeconds going the short way round from previous towards target, the fraction 1 - 2^(-dt / halfLife) of the
    // way, dt held to k_FollowMaxDeltaSeconds. The target as it is without a previous angle or a half life above zero.
    auto SmoothAngle(std::optional<float> previous, float target, double dtSeconds, float halfLifeSeconds) -> float;

    // return: The subject of a role for the agent: the agent itself for Agent, else the pivot of the objective (its position and k_FollowObjectLift over it) with the aim
    // of the agent and the velocity of the objective (the carrier's while a flag is carried). Nothing when the objective is not there this frame (DA0419).
    auto FollowRoleSubject(const Director::Type::FollowSubject& agent, Director::Type::FollowRole role) -> std::optional<Director::Type::FollowSubject>;

    // return: Where a follow shot wants the camera and what it looks at, without smoothing or walls (DA0419). The pivot is the eye of the subject. The azimuth
    // FollowAzimuth + FollowSpin * elapsedSeconds (degrees, positive to the left) turns the forward of the frame around Z, and the camera is FollowDistance
    // from the pivot in that direction raised to FollowElevation (held to k_FollowMaxElevation), moved FollowSide to the right of its own view. It looks at
    // the pivot moved FollowLookAhead ahead (along the aim of the agent with the Aim frame, along the forward of the frame with the others), moved Side too.
    // With azimuth 180, elevation atan2(0.8, 3.5), distance hypot(3.5, 0.8) and look ahead 2 it is the chase of the first version.
    // param forward: The horizontal unit forward of the frame (the last one that was valid when FollowForwardOf gives none).
    // param second: The pivot of a second subject (DA0419). The pivot is the middle point of the two, the distance grows by k_FollowLineSpread per wu between them up to
    // k_FollowMaxDistance (never below FollowDistance) and the camera looks at the middle point. The caller gives the line from the first to the second as forward.
    auto FollowPose(const Director::Type::Shot& shot, const Director::Type::FollowSubject& subject, const Common::Math::Type::Vec3& forward, double elapsedSeconds,
        const std::optional<Common::Math::Type::Vec3>& second = std::nullopt) -> Director::Type::FollowAim;

    // return: The yaw and pitch of the camera of a follow shot with that pose. Those of the look vector, except when the shot looks from over or under its
    // subject (|FollowElevation| above k_FollowTopDownElevation): there the vector has no heading, the yaw is the one of the forward of the frame, so the
    // frame says which way is up on the screen, and the pitch is still the one of the vector.
    auto FollowYawPitch(const Director::Type::Shot& shot, const Director::Type::FollowAim& pose, const Common::Math::Type::Vec3& forward) -> Director::Type::ShotYawPitch;

    // return: The shot with the fields of the preset (frame, azimuth, elevation, distance, side, look ahead, spin, subject, second) and the default lag. The rest is kept.
    auto ApplyFollowPreset(Director::Type::Shot shot, const Director::Type::FollowPreset& preset) -> Director::Type::Shot;

    // return: The pose the spring gives after dtSeconds, covering the fraction 1 - 2^(-dt / lag) of the way to the desired one, for the eye and the look point
    // separately (no angles, so no turn of 360 degrees). The desired pose as it is when there is no previous one, the lag is not above zero or the look point
    // jumped more than k_FollowSnapDistance. The step is held to k_FollowMaxDeltaSeconds and a time that is not usable counts as zero.
    auto SmoothFollow(const std::optional<Director::Type::FollowAim>& previous, const Director::Type::FollowAim& desired, double dtSeconds, float lagSeconds)
        -> Director::Type::FollowAim;

    // return: The eye pulled in front of a wall. Without a hit it is the eye as it is. With a hit at that distance from the pivot along the way to the eye, it
    // is that far minus k_FollowWallMargin, and never farther than the eye was. A wall closer than the margin leaves the eye at the pivot: the eye never ends
    // behind the wall (DA0418).
    // param pivot: The eye of the agent, where the ray started.
    // param hitDistance: The distance the ray of the pivot to the eye found a wall at.
    auto ClampToWall(const Common::Math::Type::Vec3& pivot, const Common::Math::Type::Vec3& eye, std::optional<float> hitDistance) -> Common::Math::Type::Vec3;

    // return: The eye kept at most maxDistance from the pivot along the way to it, as it is when it is already that close. It is what the camera does with no
    // answer of the AI thread: it may not go farther from the head than it was kept the frame before, so it never pops out of a wall it was cut by (DA0418 A3).
    auto LimitEyeDistance(const Common::Math::Type::Vec3& pivot, const Common::Math::Type::Vec3& eye, float maxDistance) -> Common::Math::Type::Vec3;

    // return: How high the eye rises over the clamped eye when the free distance is short (the crane, A4): zero from k_FollowMinDistance on, k_FollowCraneHeight
    // when the distance is zero, and in between linearly, so there is no jump at the minimum.
    auto CraneTarget(float clampedDistance) -> float;

    // return: The most the eye may rise before it meets the ceiling: the hit of the ray straight up less k_FollowWallMargin and less what the clamped eye is
    // already above the head (eyeRise), never below zero. Without a hit the ray was free for its length and the ceiling is k_FollowCraneHeight.
    auto CraneCeiling(std::optional<float> upHit, float eyeRise) -> float;

    // return: The lift of the crane: CraneTarget limited by CraneCeiling.
    auto CraneLift(float clampedDistance, std::optional<float> upHit, float eyeRise) -> float;

    // return: A value that goes towards the target with the spring of SmoothFollow (the fraction 1 - 2^(-dt / lag) of the way, dt held to
    // k_FollowMaxDeltaSeconds), the target as it is without a previous value or with no lag. Used for the lift of the crane, so it moves like the eye.
    auto SmoothScalar(std::optional<float> previous, float target, double dtSeconds, float lagSeconds) -> float;

    // return: The key of an agent of the match.
    auto LiveSubject(std::uint32_t playerHandle) -> Director::Type::SubjectKey;

    // return: The handle of the player in the match, k_NoHandle for a ghost: its handle is the one of the recording, so nothing of the match (the roster, the
    // selection, the POV) may be looked up with it.
    auto LivePlayerOf(const Director::Type::SubjectKey& subject) -> std::uint32_t;

    // return: The answer of the AI thread the follow camera may use: the last one when it is for the same subject, was cast along a direction whose cosine with
    // the direction now is above k_FollowWallMinCosine, covers the length now and is not older than k_FollowWallResultSeconds. Nothing otherwise, and then
    // the camera is not cut by walls in that frame.
    // param direction: Unit vector from the head of the agent to the camera now.
    auto PickWallResult(const std::optional<Director::Type::WallResult>& last, const Director::Type::SubjectKey& subject,
        const Common::Math::Type::Vec3& direction, float length, std::chrono::steady_clock::time_point now) -> std::optional<Director::Type::WallResult>;

    // return: The agents of the roster a follow shot can chase in this frame: the live bots that have a body in the players of the Tick. The eye is the camera
    // position of the player plus the render offset of its biped (the body as it is drawn), the aim comes from the body (the camera forward when that is empty).
    // A bot without a usable eye or aim is left out.
    // The objectives of the team of each one (flags and stands) come from SideObjectivesOf of the Views, so the roles and the observation of the agent agree.
    // without objectives or entities (a game without them) every role of an objective is absent.
    auto BuildFollowSubjects(std::span<const Roster::Type::RosterEntry> roster, const Perception::Players::Type::Players& players,
        const Interpolation::Type::FramePoses& poses, const Perception::Details::Type::ObjectiveDetails* objectives, const Perception::Entities::Type::Entities* entities)
        -> Director::Type::FollowSubjectList;

    // return: The yaw and pitch of a direction, as the free camera has them. A direction that is not usable gives zero for both.
    auto YawPitchOf(const Common::Math::Type::Vec3& forward) -> Director::Type::ShotYawPitch;

    // return: An orbit that starts exactly where the camera is and looks at its center.
    // param hit: Where the center ray of the camera meets the scene. Without it the center is where forward meets the plane k_NoHitDrop below the eye, or
    // k_NoHitDistance ahead when forward does not go down, and never farther than k_MaxCenterDistance.
    // note: The name and the turn speed are left for the caller.
    auto OrbitFromPose(const Common::Math::Type::Vec3& eye, const Common::Math::Type::Vec3& forward, const std::optional<Common::Math::Type::Vec3>& hit)
        -> Director::Type::Shot;

    // return: Whether the key is one of another round than the last one seen. The first key seen is not a change.
    auto IsRoundChange(const std::optional<Director::Type::RoundKey>& last, const Director::Type::RoundKey& now) -> bool;

    // return: The round changes of the shot after this frame: one more when the round changed and the shot started at least k_NoDoubleCutSeconds ago.
    auto AddRoundChange(std::uint32_t counted, bool isRoundChanged, double elapsedSeconds) -> std::uint32_t;

    // return: The playlist position to go to, or nothing to stay in this shot. Seconds ends when its seconds pass (rounds never cut it), Rounds when the
    // counted round changes reach its value (seconds never cut it) and Hold never. After the last shot comes the first. A position out of the playlist goes
    // to the first, an empty playlist does nothing. A value that is not usable counts as the default of its kind.
    auto Advance(const Director::Type::AdvanceInput& input) -> std::optional<std::size_t>;

    // return: The progress of a shot for the telemetry: "12.3/20 s" for seconds, "12.3 s, round 1/2" for rounds and "12.3 s, hold" for hold.
    auto DescribeShotProgress(const Director::Type::ShotEnd& end, double elapsedSeconds, std::uint32_t roundChanges) -> std::string;

    // return: The handle of the next Artemis bot of the roster after the one of lastHandle, in the order of the roster and wrapping, skipping humans and dead
    // bots. Without a last handle in the roster it starts at the beginning. Nothing when there is no live bot.
    auto PickPovAgent(std::span<const Roster::Type::RosterEntry> roster, std::uint32_t lastHandle) -> std::optional<std::uint32_t>;

    // return: The first playlist position that can be played, looking at first and then going by direction (+1 or -1) once around the playlist. A POV or Follow
    // shot can be played only when hasAgent says there is somebody for it. Nothing when no shot qualifies, so the caller never loops.
    // param playlist: Library positions of the shots to play, from Playlist. A position out of the library is skipped.
    auto NextPlayableShot(const Director::Type::ShotList& shots, const Director::Type::ShotIndexList& playlist, std::size_t first, int direction,
        const std::function<bool(const Director::Type::Shot&)>& hasAgent) -> std::optional<std::size_t>;

    // return: The POV request of this frame. While the director plays the request is its own: the player of a POV shot, also while the shot after it waits for
    // its picture, and nothing for any other shot, whatever Watch POV and the selection say. Otherwise Watch POV with an observed player. When
    // that gives no request and the local player is kept out of the match (VW.22), the request is the anchor, so the game view never goes back to a local
    // player that has no camera. A request of the rules above always wins over the anchor. Nothing when there is none (and no anchor).
    // note: A Follow shot asks for nothing: it publishes no directed player, because the game keeps the free camera and the director moves it.
    // param directedPlayer: The player of the POV shot that plays, or of the one before a shot that waits for its picture, else k_NoHandle.
    // param observed: The player observed (the selected one), k_NoHandle when none.
    // param isLocalOut: Whether the local player is kept out of the match (LocalSpawnStore::IsKeptOut).
    // param anchor: The agent that holds the view while the local player is out, k_NoHandle when there is none.
    auto DecidePovRequest(bool isDirectorPlaying, std::uint32_t directedPlayer, bool isWatchPovOn, std::uint32_t observed, bool isLocalOut, std::uint32_t anchor)
        -> Director::Type::PovDecision;

    // return: The name the director file of the map is looked up by (VW.22 A7): the name of the active map variant, else the name of the recorded match
    // configuration the current engine start transplanted (a configuration carries its map variant inside, so the variant service has no name for it),
    // else empty (SanitizeMapKey then gives "default").
    auto ResolveMapName(std::string_view mapVariantName, std::string_view startConfigName) -> std::string;

    // return: The map name as a file name: letters, digits, '-', '_' and '.' are kept, every other character becomes '_', up to 64 characters and never
    // starting with a dot. "default" for an empty name.
    auto SanitizeMapKey(std::string_view name) -> std::string;

    // return: Whether the key is the one of the maps without a name (or there is no key yet), whatever its case: Windows gives both the same file.
    auto IsSharedMapKey(std::string_view key) -> bool;
}