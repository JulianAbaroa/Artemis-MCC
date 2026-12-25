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

    // How long a shot waits at its start for its file to be read, in seconds, and how often the reader looks at the files.
    inline constexpr double k_PathWaitSeconds{ 5.0 };
    inline constexpr std::chrono::milliseconds k_PathReadPause{ 500 };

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
    };
}