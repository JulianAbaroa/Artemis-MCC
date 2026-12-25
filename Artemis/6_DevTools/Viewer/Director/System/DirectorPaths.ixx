export module DevTools.Viewer.Director.System:Paths;

import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: Whether the text is the name of a file of the folder of the paths, and not a way out of it.
    auto IsPathName(std::string_view name) -> bool;

    auto IsPathValid(const Director::Type::ShotPath& path) -> bool;

    // return: The word of the pace in the shot file: ease or flow.
    auto KeyPaceName(Director::Type::KeyPace pace) -> std::string_view;

    // return: Whether the points can be played: in order, k_MinKeyGapSeconds or more apart and from second zero, with finite numbers in range.
    auto AreKeysValid(std::span<const Director::Type::ShotKey> keys) -> bool;

    // return: Where the camera of a shot with points is at the second: through every one of them, without passing any on the way, and still at the last. With
    // Ease it stops at the point and with Flow it goes on, and the pose of the shot has the pace of the first one, so two points with Flow are an even speed.
    auto SampleKeys(const Director::Type::Shot& shot, double seconds) -> Director::Type::CameraPose;

    // Puts the pose of the request in the shot: in the place of its point, or as a new one after the last. A point that was there keeps its field of view.
    // return: Whether the shot changed. One that moves in another way has no points.
    auto PutKey(Director::Type::Shot& shot, std::optional<std::size_t> index, const Director::Type::CameraPose& pose) -> bool;

    auto IsFloatValid(const Director::Type::ShotFloat& sway) -> bool;

    // return: The pose with the sway of the second. It never leaves the distance and the degrees of the sway, and the field of view does not change.
    auto AddFloat(const Director::Type::CameraPose& pose, const Director::Type::ShotFloat& sway, double seconds) -> Director::Type::CameraPose;

    // Reads the text of a path: {"version": 1, "fps": 30, "space": "world" | "actor", "actor": "name", "samples": [[x, y, z, yaw, pitch(, fov)], ...]}, in world
    // units and degrees, with the vertical field of view of the picture. Every sample has the same numbers.
    // return: The path, or the problem. Never half a path.
    auto ParseCameraPath(std::string_view text) -> Director::Type::PathReading;

    // return: The pose of the path at the second, on a curve through its samples. The first one before it, the last one after it.
    // param path: With one sample or more.
    auto SamplePath(const Director::Type::CameraPath& path, double seconds) -> Director::Type::CameraPose;

    // return: The seconds from the first sample to the last one.
    auto PathLength(const Director::Type::CameraPath& path) -> double;

    // return: The pose in the world of one that is relative to an actor: x to where it faces, y to its left and z up, from its place on the floor.
    auto PlaceAtActor(const Director::Type::CameraPose& pose, const Director::Type::StageActor& actor) -> Director::Type::CameraPose;

    // return: The first actor with the name, or null.
    auto FindStageActor(std::span<const Director::Type::StageActor> actors, std::string_view name) -> const Director::Type::StageActor*;
}