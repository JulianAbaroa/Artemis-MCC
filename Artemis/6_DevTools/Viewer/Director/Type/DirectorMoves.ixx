export module DevTools.Viewer.Director.Type:Moves;

import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
}

export namespace DevTools::Viewer::Director::Type
{
    // The vertical field of view a shot may ask for, in degrees of the picture. The game shows from about 1 to 110.
    inline constexpr float k_MinFovDegrees{ 5.0f };
    inline constexpr float k_MaxFovDegrees{ 100.0f };

    // The folder of the director, inside the one of Artemis.
    inline constexpr std::string_view k_DirectorFolder{ "Director" };

    // The files of the paths: their folder, inside the one of the shots, their extension and their version. A path is up to k_MaxPathBytes long.
    inline constexpr std::string_view k_PathFolder{ "Paths" };
    inline constexpr std::string_view k_PathExtension{ ".json" };
    inline constexpr double k_PathVersion{ 1.0 };
    inline constexpr std::uintmax_t k_MaxPathBytes{ 8 * 1024 * 1024 };
    inline constexpr std::size_t k_MaxPathSamples{ 100000 };
    inline constexpr std::size_t k_MaxPathName{ 64 };
    inline constexpr float k_MinPathFps{ 1.0f };
    inline constexpr float k_MaxPathFps{ 240.0f };
    // Farther than this from the origin, in world units, there is no map.
    inline constexpr float k_MaxPathDistance{ 10000.0f };

    // The points of a shot: how many there may be, how near in time and the second a new one gets after the last.
    inline constexpr std::size_t k_MaxShotKeys{ 64 };
    inline constexpr double k_MinKeyGapSeconds{ 0.05 };
    inline constexpr double k_MaxKeySeconds{ 3600.0 };
    inline constexpr double k_NewKeySeconds{ 3.0 };

    // The ways of the subjects: points per second, how long the last speed of one that is gone takes to end, and how near its ends are when it is a loop.
    inline constexpr double k_MoverRate{ 30.0 };
    inline constexpr double k_MoverFadeSeconds{ 1.5 };
    inline constexpr float k_MoverLoopGap{ 0.05f };
    inline constexpr double k_MaxMoverSeconds{ 900.0 };
    // The limits of a rail and of a chase, and the seconds of the way a chase takes together.
    inline constexpr float k_MaxRailDistance{ 100.0f };
    inline constexpr float k_MinRailSmooth{ 0.1f };
    inline constexpr float k_MaxRailSmooth{ 5.0f };
    inline constexpr float k_MinChaseDistance{ 0.1f };
    inline constexpr float k_MaxChaseDistance{ 100.0f };
    inline constexpr float k_MaxChaseLag{ 5.0f };
    inline constexpr double k_ChaseSmooth{ 0.2 };

    // How long a shot waits at its start for its file to be read, in seconds, and how often the reader looks at the files.
    inline constexpr double k_PathWaitSeconds{ 5.0 };
    inline constexpr std::chrono::milliseconds k_PathReadPause{ 500 };

    // The latest second of a clip a shot may start at.
    inline constexpr double k_MaxSceneSeconds{ 3600.0 };

    // Real seconds the actor that gives the time of a shot may stand still before the panel says it.
    inline constexpr double k_SceneStillSeconds{ 1.0 };

    // How far a shot may sway and how fast, and what it gets when it is turned on.
    inline constexpr float k_MaxFloatDistance{ 0.2f };
    inline constexpr float k_MaxFloatDegrees{ 5.0f };
    inline constexpr float k_MinFloatSeconds{ 1.0f };
    inline constexpr float k_MaxFloatSeconds{ 60.0f };
    inline constexpr float k_DefaultFloatDistance{ 0.01f };
    inline constexpr float k_DefaultFloatDegrees{ 0.25f };
    inline constexpr float k_DefaultFloatSeconds{ 6.0f };

    // Where the camera is and how it looks. Yaw and pitch are in radians, as CameraService has them.
    struct CameraPose
    {
        Vec3 Eye{};
        float Yaw{ 0.0f };
        float Pitch{ 0.0f };

        // The vertical field of view of the picture in degrees, none for the one of the settings of the game.
        std::optional<float> FovDegrees{};
    };

    // A Fixed shot that follows a file (CAM.1): its name in the folder of the paths, without the extension.
    struct ShotPath
    {
        std::string File{};
        // The actor of the scene the file is relative to, empty for the one the file names. Only used by a file in the space of an actor.
        std::string Actor{};
        // The second of the file the shot starts at, so one file is enough for several shots.
        double FromSeconds{ 0.0 };

        friend auto operator==(const ShotPath&, const ShotPath&) -> bool = default;
    };

    // How the camera is at a key: it stops there, or it goes on without braking.
    enum class KeyPace : std::uint8_t
    {
        Ease,
        Flow
    };

    // A point a Fixed shot goes to (CAM.2).
    struct ShotKey
    {
        // The second of the shot the camera is there, above zero: the pose of the shot itself is the one of second zero.
        double Seconds{ 0.0 };
        // Without a field of view it is the one of the point before, or of the first one after it that has it.
        CameraPose Pose{};
        KeyPace Pace{ KeyPace::Ease };
    };

    // What the panel asks for: the camera that is seen, as a new point after the last one or in the place of the one with the index.
    struct KeyRequest
    {
        std::uint32_t ShotId{ 0 };
        std::optional<std::size_t> Index{};
    };

    // A slow sway on top of what the shot does (CAM.3), as a camera in the hands of someone. The same in every take, for it only depends on the second and the seed.
    struct ShotFloat
    {
        // The farthest it goes from its place, in world units on each axis, and from where it looks, in degrees of yaw and of pitch.
        float Distance{ k_DefaultFloatDistance };
        float Degrees{ k_DefaultFloatDegrees };
        // How long the slowest sway takes to go and come back.
        float Seconds{ k_DefaultFloatSeconds };
        std::uint32_t Seed{ 1 };
    };

    // The time of a shot is the one of the clip of an actor of the scene of the Animator (CAM.5), by its name.
    struct ShotScene
    {
        std::string Actor{};
        // The second of its clip the shot starts at: the actor is put there each time. None: it goes on from where the actor is.
        std::optional<double> StartSeconds{};
    };

    // Where a shot that goes by an actor started, in seconds of the clip it played, for a retake of a shot that says no second.
    struct SceneStart
    {
        std::uint32_t Actor{ 0 };
        std::string Clip{};
        double Seconds{ 0.0 };
    };

    // What a camera goes with (CAM.4): an actor of the scene of the Animator by a node of its model, or an object of the scene.
    enum class MoverKind : std::uint8_t
    {
        Actor,
        Object
    };

    struct ShotSubject
    {
        MoverKind Kind{ MoverKind::Actor };
        std::string Name{};
        // Of an actor: the name of the node, empty for its hips.
        std::string Node{};
    };

    // A camera on rails: the pose of the shot, moved a little with a subject and never turned. The directions are the ones of the pose, all level but the height.
    struct ShotRail
    {
        ShotSubject Subject{};
        // Where the subject is when the camera is just in the pose of the shot. None: the middle of its way.
        std::optional<Vec3> Reference{};
        // How far the camera goes with it, in world units: back and ahead whole, and to the sides and up only a share of it.
        float Back{ 0.8f };
        float Ahead{ 0.8f };
        float SideShare{ 0.1f };
        float UpShare{ 0.05f };
        float MaxSide{ 0.15f };
        float MaxUp{ 0.05f };
        // The seconds of its way that are taken together, so the camera does not copy every step.
        float Smooth{ 0.6f };
    };

    // A camera behind a subject, on the side the pose of the shot sees it from: it goes where the subject was some seconds before, and looks at where it is. It goes back
    // before one that comes fast, so it never turns around.
    struct ShotChase
    {
        ShotSubject Subject{};
        float Distance{ 1.0f };
        float Lag{ 0.15f };
    };

    // The way of a subject over the whole clip of its actor, one point each Step seconds of it, all of them known before the shot starts.
    struct MoverTrack
    {
        std::vector<Vec3> Points{};
        double Step{ 0.0 };
        // Whether the last point is the first one again.
        bool IsLoop{ false };
        // The middle of where it is seen.
        Vec3 Middle{};
        // The actor of the scene whose time is the one of the way, by its id, 0 for one that never moves.
        std::uint32_t Clock{ 0 };
    };

    // The way of a subject, or why there is none, or what is not as it says.
    struct MoverFile
    {
        std::shared_ptr<const MoverTrack> Track{};
        std::string Problem{};
    };

    // The ways of the subjects of the shots, by MoverKeyOf, and the nodes of the actors whose model is known, by their name.
    struct MoverLibrary
    {
        std::map<std::string, MoverFile, std::less<>> Files{};
        std::map<std::string, std::vector<std::string>, std::less<>> Nodes{};
    };

    // What the numbers of a path are relative to: the world, or the place of an actor and where it faces.
    enum class PathSpace : std::uint8_t
    {
        World,
        Actor
    };

    // The camera of a file, one pose per frame of it. The yaw goes on over a whole turn, so two poses in a row are never a turn apart.
    struct CameraPath
    {
        PathSpace Space{ PathSpace::World };
        std::string Actor{};
        float Fps{ 0.0f };
        std::vector<CameraPose> Samples{};
    };

    // A path read from a text, or why it did not read.
    struct PathReading
    {
        std::optional<CameraPath> Path{};
        std::string Problem{};
    };

    // A path of the folder: the last one that could be read, and what is wrong with the file now.
    struct PathFile
    {
        std::shared_ptr<const CameraPath> Path{};
        std::string Problem{};
    };

    // What the reader found: the names of the folder, sorted, and the files the shots use.
    struct PathLibrary
    {
        std::vector<std::string> Names{};
        std::map<std::string, PathFile, std::less<>> Files{};
    };

    // An actor of the scene of the Animator, as a camera needs it.
    struct StageActor
    {
        // As the file of the shots has it (SanitizeName).
        std::string Name{};
        Vec3 Position{};
        float YawDegrees{ 0.0f };
        std::uint32_t Id{ 0 };
        // The clip that moves it, empty for one that is not visible or that a clip does not move.
        std::string Clip{};
    };
}