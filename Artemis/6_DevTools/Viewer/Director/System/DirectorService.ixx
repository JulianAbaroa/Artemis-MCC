export module DevTools.Viewer.Director.System;

export import :Shots;
export import :Library;
export import :Tracks;
export import :Ghosts;
export import :Heads;
export import :Reader;
export import :Paths;
export import :Movers;
export import :PathReader;
export import :SceneClock;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Log.System;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
}

export namespace DevTools::Viewer::Director::System
{
    // Plays the playlist of the map (the active sequence, or the library), one shot after the other, and keeps the file of the map (VW.14, VW.16).
    // One clock for the whole director (TV4 D4a): the one of the theater while it has runs, so the length of a shot, the turn of an Orbit and the spin of a
    // Follow go with the ghosts (half speed, pause, scrub, loop), else real time. A clock that goes back before the start of the shot starts it again.
    // A shot with a mark (ShotMark) and runs loaded has a cue: the camera in its place, the clock at the start, the poses there, k_CueStillSeconds still, and it
    // runs with the speed and the real time of the mark. The director holds the clock for it (DirectorFrame::Hold) and never touches the switches of the panel. A
    // retake (RequestRetake) does that with one shot, marked or not, and stays at its last frame, until another retake, a step, or a stop.
    // With runs loaded a Follow shot follows a ghost and never a bot of the match (TV4 D2): the one its GhostChoice takes when it starts, the same one in a retake. It
    // is seen through its track, which the director asks the TrackStore for, with the ones of the next shots. A cue waits for it. A POV shot is skipped then, because
    // the bot of the match is hidden behind the ghosts.
    // A Fixed shot with a rail or a chase (CAM.4) goes with an actor or an object by the time of the clip of its actor, not by the seconds of the shot, along a way
    // that is known before it starts.
    // A Fixed shot or an Orbit that goes by an actor (ShotScene, CAM.5) has the clip of the actor as its clock, whatever the theater has loaded. With a second to start
    // at it has the cue of a shot with a mark: the actor put there, k_CueStillSeconds still, and it runs. Without one it goes on from where the actor is, and a retake
    // goes back to where that was. When the actor comes, goes or changes its clip the shot starts again, by the clock it has then.
    // A shot with a sway (CAM.3) has it on top of its pose, by the seconds of the shot.
    // A Fixed shot with points (CAM.2) goes from its pose through them by the seconds of the shot, and stays at the last one.
    // A Fixed shot with a path (CAM.1) goes along the file by the seconds of the shot. It waits at its start until the reader has the file, and without a file or
    // its actor the camera stays where it was.
    // A shot that chooses its ghost (IsGhostChosen) always starts with it on screen: the clock goes to its run with a cue when it is not there. When the run ends the
    // camera stays k_GhostEndSeconds and the shot is over, but for one that ends by Hold.
    // note: Without runs the pose of a shot only depends on the real clock (steady_clock), never on the game time, so the camera is smooth while the training
    // runs at x9. The springs of a Follow shot are real time for a bot and steps of the clock of the theater for a ghost. Update is for the render thread at the scene point, Persist and Observe for the one at Present: they share only the store. The camera, the
    // selection and the POV request are applied by the caller from the DirectorFrame.
    class DirectorService
    {
    private:
        using Log = Common::Log::System::Log;

        using Vec3 = Common::Math::Type::Vec3;

        using DirectorFile = DevTools::Viewer::Director::Type::DirectorFile;
        using DirectorFrame = DevTools::Viewer::Director::Type::DirectorFrame;
        using DirectorInput = DevTools::Viewer::Director::Type::DirectorInput;
        using FollowAim = DevTools::Viewer::Director::Type::FollowAim;
        using FollowSubject = DevTools::Viewer::Director::Type::FollowSubject;
        using FollowView = DevTools::Viewer::Director::Type::FollowView;
        using GhostStatus = DevTools::Viewer::Director::Type::GhostStatus;
        using CameraPath = DevTools::Viewer::Director::Type::CameraPath;
        using CameraPose = DevTools::Viewer::Director::Type::CameraPose;
        using MoverTrack = DevTools::Viewer::Director::Type::MoverTrack;
        using PathStore = DevTools::Viewer::Director::State::PathStore;
        using ActorModelStore = DevTools::Viewer::Animator::State::ActorModelStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using RoundKey = DevTools::Viewer::Director::Type::RoundKey;
        using SubjectKey = DevTools::Viewer::Director::Type::SubjectKey;
        using CuePhase = DevTools::Viewer::Director::Type::CuePhase;
        using Shot = DevTools::Viewer::Director::Type::Shot;
        using ShotSubject = DevTools::Viewer::Director::Type::ShotSubject;
        using StageActor = DevTools::Viewer::Director::Type::StageActor;
        using TheaterHold = DevTools::Viewer::Theater::Type::TheaterHold;
        using ShotIndexList = DevTools::Viewer::Director::Type::ShotIndexList;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using TrackStore = DevTools::Viewer::Director::State::TrackStore;

    public:
        DirectorService(DirectorStore& store, TrackStore& trackStore, PathStore& pathStore, ClockStore& clockStore, const ActorModelStore& modelStore, Log& log) :
            m_Store(store), m_TrackStore(trackStore), m_PathStore(pathStore), m_ClockStore(clockStore), m_Log(log), m_Scene(clockStore, modelStore) {}
        ~DirectorService() = default;

        DirectorService(const DirectorService&) = delete;
        auto operator=(const DirectorService&) -> DirectorService& = delete;

        // Loads the file of the map when its key changes and saves it after every edit.
        // param directory: The Artemis folder of LOCALAPPDATA. Empty keeps the file in memory only. The file is <directory>\Director\<key>.txt, with the
        // key made from GetFileMapName of the store (SanitizeMapKey).
        // note: Called at Present, so an edit made with the Viewer inactive is saved too. A file that is missing is an empty one, a file that cannot be
        // read or written leaves its message in the file info of the store. A file of the first version is migrated when it is read, and the first save
        // keeps the old text next to it as <key>.txt.v1.bak. The first save over a file of an Artemis without the marks of the shots keeps it as <key>.txt.v2.bak, and over
        // one of an Artemis without the paths of the camera as <key>.txt.cam.bak.
        auto Persist(const std::string& directory) -> void;

        // Watches the match key (the engine start count) and, when a match starts that the director must play from the load, asks the store to play from
        // the first shot of the playlist. It does that for Auto-play and for the sequence the bench asked for (SetLoadRequest of the store). The first key
        // seen is a start too, except zero, which is no match.
        // return: Whether it asked to play, so the caller makes the Viewer active before the game shows the camera of the local player.
        // note: Called at Present, after Persist, so the file of the map is already there.
        auto Observe(std::uint64_t matchId, bool isAutoPlay) -> bool;

        // Answers the requests of the store (play or stop, next or previous shot, play from the start), moves to the next shot when the current one is
        // over and gives the pose of the camera for this frame. Without playing it gives an empty frame.
        // note: The POV or Follow agent is chosen when the shot starts (PickPovAgent, the same turn for both, or PickGhost with runs loaded).
        // note: A Follow shot gives the pose of the spring (VW.14c): the pose the shot wants from the agent of the frame, smoothed in real time and pulled in
        // front of the walls with the answer of the AI thread in input.Wall (the frame carries the next request). While the agent has no body (dead) the camera stays at its last pose, and without any pose yet the frame has
        // no shot, like a POV shot that waits. The spring starts again with every shot.
        // note: The POV agent is chosen when a POV shot starts. A playlist with nothing to play makes it wait and try again every k_RetrySeconds (every frame
        // while there is no Tick, so a POV shot starts the frame the roster is known), the camera stays where it is and nothing loops in a frame. A Play
        // from the panel with an empty playlist does not start, a start for a new match waits for shots.
        auto Update(const DirectorInput& input) -> DirectorFrame;

        // Stops playing and drops the pending requests. Called when the Viewer is deactivated.
        auto Stop() -> void;

    private:
        DirectorStore& m_Store;
        TrackStore& m_TrackStore;
        PathStore& m_PathStore;
        ClockStore& m_ClockStore;
        Log& m_Log;

        // The time of a shot that goes by an actor.
        SceneClock m_Scene;

        // Persistence.
        std::string m_LoadedKey{};
        std::string m_LoadedDirectory{};
        bool m_IsLoaded{ false };
        bool m_IsFirstVersionOnDisk{ false };
        bool m_IsBeforeMarksOnDisk{ false };
        bool m_IsBeforeMovesOnDisk{ false };
        std::uint64_t m_SavedRevision{ 0 };

        // Match start.
        std::optional<std::uint64_t> m_ObservedMatch{};

        // Playback. The file and the playlist are a copy of the store, taken again when it changes.
        bool m_IsRunning{ false };
        bool m_IsHolding{ false };
        bool m_IsCacheDirty{ true };
        std::size_t m_Index{ 0 };
        std::uint32_t m_ShotId{ 0 };
        std::uint32_t m_RoundChanges{ 0 };
        std::uint64_t m_CacheRevision{ 0 };
        std::uint64_t m_CacheLoadSerial{ 0 };
        DirectorFile m_File{};
        ShotIndexList m_Playlist{};
        std::string m_RequestedSequence{};
        std::string m_WarnedSequence{};
        std::uint64_t m_UpdateMatchId{ 0 };
        std::uint32_t m_PovHandle{ k_NoHandle };
        SubjectKey m_FollowKey{};
        std::uint32_t m_LastPovAgent{ k_NoHandle };
        std::optional<RoundKey> m_LastRound{};

        // The ghost of the Follow shot that plays: its place in the runs and what the panel says of it.
        std::optional<std::size_t> m_FollowRun{};
        std::optional<GhostStatus> m_GhostStatus{};
        // When the clock was first seen past the end of the run.
        std::optional<std::chrono::steady_clock::time_point> m_RunEndedAt{};
        // The shot in turn began at the end of the clock and its ghost plays after the loop.
        bool m_IsLoopDue{ false };
        // The last ghost a shot in turn took, and the one each shot of the file took, which its retake repeats.
        SubjectKey m_LastGhost{};
        std::unordered_map<std::uint32_t, SubjectKey> m_TakenGhosts{};
        // The tracks asked for: the one of the shot that plays and the ones of the next. Due when something they come from changed.
        std::vector<SubjectKey> m_WantedGhosts{};
        bool m_IsWantDue{ true };

        // The start of the shot, in real time and, with runs loaded, in seconds of the theater. The load that clock is of (0 without runs) and the seconds of the
        // shot at the last frame, so a load or an unload in the middle of a shot goes on from there.
        std::chrono::steady_clock::time_point m_ShotStart{};
        double m_ShotStartSeconds{ 0.0 };
        // What the loops of the theater took from that start since the shot began.
        double m_LoopedSeconds{ 0.0 };
        std::uint64_t m_ClockLoad{ 0 };
        double m_Elapsed{ 0.0 };

        // The cue of the shot that plays (CuePhase): the hold it asks for (a new serial for each jump), its start and when it stops being still. A retake has the
        // id of its shot, 0 before one was found.
        CuePhase m_Cue{ CuePhase::None };
        std::uint64_t m_HoldSerial{ 0 };
        double m_CueStart{ 0.0 };
        std::chrono::steady_clock::time_point m_StillUntil{};
        bool m_IsRetake{ false };
        std::uint32_t m_RetakeId{ 0 };
        // Where a retake of a shot without a mark starts: where the shot started, when it is the one that was playing. None: where the clock is.
        std::optional<double> m_RetakeStart{};
        // The place in the playlist before the retake, for a shot the playlist does not have.
        std::optional<std::size_t> m_ReturnIndex{};
        // The seconds of the theater at this frame and at the one before, which tell when its loop went back to 0.
        double m_TheaterSeconds{ 0.0 };
        double m_LastTheaterSeconds{ 0.0 };
        std::chrono::steady_clock::time_point m_RetryAt{};

        // What is shown while a shot has no pose yet: the last pose of the shots before it, or the bot of a POV one.
        std::optional<DirectorFrame> m_KeptFrame{};
        // Since when the cue waits for the theater, and whether the log says it.
        std::optional<std::chrono::steady_clock::time_point> m_JumpSince{};
        bool m_IsJumpLogged{ false };
        // Path, rail or chase: the file or the way of the subject of the shot that plays, by its name, and since when the shot waits for it. A file is the
        // same one until the shot ends, and a way changes with the scene.
        std::shared_ptr<const CameraPath> m_Path{};
        std::shared_ptr<const MoverTrack> m_Mover{};
        ShotSubject m_Subject{};
        // The second of its clip and the place the subject or the actor of the shot had in the last pose, which a retake that ended stays with.
        std::optional<double> m_HeldSecond{};
        std::optional<StageActor> m_HeldActor{};
        std::string m_PathName{};
        std::chrono::steady_clock::time_point m_PathSince{};
        // Whether the shot is still at its start for it, and the question to the reader it must have the answer of: the one of the last start of the playback.
        bool m_IsPathStarting{ false };
        std::uint64_t m_PathQuestion{ 0 };
        // What the panel says of the move of the shot, empty when all is well.
        std::string m_MoveProblem{};

        // Follow: what the camera shows, none until the shot has a pose.
        std::optional<FollowView> m_FollowView{};

        // Follow, of a ghost: the last step worked out, counted from the start of the shot, in which clock, and the view of the step before. The camera is between both.
        std::optional<std::int64_t> m_GhostStep{};
        bool m_IsGhostStepRealTime{ false };
        FollowView m_GhostViewBefore{};
        // Whether a wall ray was answered since the steps began, at that time. Until then the camera is worked out but not shown.
        bool m_IsGhostWalled{ false };
        std::chrono::steady_clock::time_point m_GhostSince{};

        // Follow: the last pose of the camera (after the spring and the walls), the last forward of the frame that had a heading and when the pose was last
        // updated. All of them are forgotten when a shot starts.
        std::optional<FollowAim> m_FollowAim{};
        std::optional<Vec3> m_FollowHorizontal{};

        // Follow: the horizontal forward of the frame the last pose used (after its own spring), for the yaw of a camera over its subject, the angle of that spring,
        // what the frame Motion remembers and the pivot of the last pose (a jump of it is a respawn: the forward does not spring from the old one).
        Vec3 m_FollowForward{ 1.0f, 0.0f, 0.0f };
        std::optional<float> m_FrameYaw{};
        Director::Type::FollowMotionState m_MotionState{};
        std::optional<Vec3> m_FollowPivot{};
        std::optional<Director::Type::WallRequest> m_WallRequest{};

        // Follow: the distance from the head the eye was kept at the frame before (after the walls), the most it may grow without an answer of the AI thread.
        std::optional<float> m_FollowKeptDistance{};

        // Follow: how high the crane has the eye over the pose of m_FollowAim (A4). It goes through the spring like the eye. Not in m_FollowAim, so the spring of
        // the eye does not carry it.
        std::optional<float> m_FollowLift{};
        std::optional<std::chrono::steady_clock::time_point> m_FollowTime{};

        // Reads the file of the key into the store.
        auto Load(const std::string& directory, const std::string& key) -> void;

        // Writes the file of the key.
        auto Save(const std::string& directory, const std::string& key) -> void;

        // Forgets the sequence the bench asked for, so the active one plays again.
        auto ClearRequestedSequence() -> void;

        // Takes the file of the store again when it changed (an edit, a load or a new requested sequence) and makes the playlist from it.
        // return: Whether the library was replaced by a load, so the playback starts again from the first shot.
        auto Refresh() -> bool;

        // return: The playlist position of the shot that plays, which an edit may have moved, or nothing when the edit took it out of the playlist.
        auto LocateCurrent() -> std::optional<std::size_t>;

        // Takes the clock of the frame: with another load, or none now, the shot that plays goes on in the new clock from the seconds it had.
        // return: Whether the clock is another one.
        auto TakeClock(const DirectorInput& input) -> bool;

        // return: Whether the shot does not go by the clock of the theater: there are no runs, it is an Orbit that asks for real seconds, or it goes by an actor.
        auto IsOffTheater(const Shot& shot) const -> bool;

        // return: The seconds since the shot started, in its clock. 0 until its cue lets it run, the last ones in a retake that ended, and negative when the clock
        // of the theater went back before its start.
        auto ElapsedOf(const Shot& shot, const DirectorInput& input) const -> double;

        // Starts the cue of the shot that begins, or none when it needs none.
        auto StartCue(const Shot& shot, const DirectorInput& input) -> void;

        // return: Where the shot that plays started, in seconds of the theater.
        auto StartOfShot() const -> double;

        // Moves the clock to the start of the cue again.
        auto JumpToStart() -> void;

        // Moves the cue on: the clock arrived, the still second passed.
        auto StepCue(const Shot& shot, const DirectorInput& input) -> void;

        // return: Whether the clock of the theater has no more for a shot that ends by seconds: its end is the end of the runs, or of the retake. A shot with no cue
        // that starts at the end of the runs, where the clock stays, lasts its seconds in real time, so a sequence never stops there.
        auto IsClockOver(const Shot& shot, const DirectorInput& input) const -> bool;

        // return: The second of the clock a shot that follows a ghost is over at, because its run ended. None for one that goes on.
        auto RunOverSeconds(const Shot& shot, const DirectorInput& input) const -> std::optional<double>;

        // return: Whether the run of the ghost ended and the camera was still long enough. At the end of the clock, which stays there, that is real time.
        auto IsRunOver(const Shot& shot, const DirectorInput& input) -> bool;

        // return: What the shot asks of the clock of the theater: what its cue needs, and that it does not loop under a ghost that ends. None without runs.
        auto MakeHold(const Shot& shot, const DirectorInput& input) const -> std::optional<TheaterHold>;

        // Leaves the retake and the cue.
        auto ClearCue() -> void;

        // return: The run the shot takes with the runs loaded, none when no one fits.
        // param clock: The second of the theater it starts at, without a mark.
        // param kept: The ghost a shot in turn takes again if it still can, instead of the next one.
        // param last: The ghost the turn goes on from.
        auto PickRun(const Shot& shot, const DirectorInput& input, double clock, const SubjectKey& kept, const SubjectKey& last) const -> std::optional<std::size_t>;

        // Gives a Follow shot who it follows: a ghost with runs loaded, else the next bot. Nobody when there is none. The camera starts again with somebody else.
        auto TakeSubject(const Shot& shot, const DirectorInput& input) -> void;

        // return: Whether nobody is left for the shot that plays. What is not known yet ends nothing.
        auto IsAgentGone(const Shot& shot, const DirectorInput& input) const -> bool;

        // return: Whether the track of the ghost that is followed is still on its way.
        auto IsTrackDue() const -> bool;

        // return: What is shown while there is no picture: the last pose, or after a POV shot its bot, while it is in the match and no runs are loaded.
        auto WaitingFrame(const DirectorInput& input) const -> DirectorFrame;

        // Asks for the tracks of the ghost that is followed and of the next shots.
        auto WantTracks(const DirectorInput& input) -> void;

        // Forgets every track.
        auto DropTracks() -> void;

        // Says what the camera has of the ghost at the clock of this frame.
        // param seconds: The ones of its run, none before its start.
        auto DescribePhase(const Shot& shot, std::optional<double> seconds) -> void;

        // Forgets the pose of the follow camera and its springs.
        auto ResetFollow() -> void;

        // Takes the file of a shot that goes along one, or the way of the subject of one that goes with it, when the reader has it.
        // return: Whether the shot must wait for it. It does not wait for a file that is not there or cannot be read, nor for one
        // that is chosen while it plays.
        auto IsPathDue(const Shot& shot, const DirectorInput& input) -> bool;

        // return: Where a Fixed shot has the camera at its second, or nothing when its path has no file or no actor, or its subject no way. It says why in m_MoveProblem.
        auto FixedPose(const Shot& shot, const DirectorInput& input, double elapsed) -> std::optional<CameraPose>;

        // Answers a request of the panel: where the subject of a rail is now is its reference.
        auto TakeReference(const DirectorInput& input) -> void;

        // return: The second of its clip the subject of a way is at now, 0 for one that never moves, or nothing when its actor is not drawn.
        auto SecondOf(const MoverTrack& track, const DirectorInput& input) const -> std::optional<double>;

        // return: The same for a rail or a chase, by the clip of the actor of its subject.
        auto MoverPose(const Shot& shot, const DirectorInput& input) -> std::optional<CameraPose>;

        // Starts the first shot that can be played, looking at the playlist position first and then going by direction. Without one it holds and tries
        // again later.
        auto Begin(std::size_t first, int direction, const DirectorInput& input) -> void;

        // Starts playing from the first shot. return: False when the playlist is empty and the start is not for a new match.
        auto Start(const DirectorInput& input, const std::optional<RoundKey>& round, bool isForNewMatch) -> bool;

        // Stops the playback by itself: there is nothing to play.
        // return: The empty frame.
        auto EndPlayback() -> DirectorFrame;

        // return: The frame of a shot that is playing, or the frame of a wait when there is none.
        auto Publish(const DirectorInput& input) -> DirectorFrame;

        // Moves the follow camera to this frame. Without the agent in the subjects, or a body of the ghost, it stays.
        auto UpdateFollow(const Shot& shot, const DirectorInput& input) -> void;

        // Moves the camera of a ghost to the clock of this frame, in steps from the start of the shot.
        auto UpdateGhost(const Shot& shot, const DirectorInput& input) -> void;

        // Moves the pose of the follow camera: the wanted pose of the agent, the spring, then the wall.
        // param elapsed: The seconds of the shot. param dt: The ones since the last pose, for the springs.
        auto StepFollow(const Shot& shot, const FollowSubject& agent, const DirectorInput& input, double elapsed, double dt) -> void;

        // return: What the last pose shows.
        auto ViewOfPose() const -> FollowView;
    };
}