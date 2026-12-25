export module DevTools.Viewer.Director.System:Paths;

import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: Whether the text is the name of a file of the folder of the paths, and not a way out of it.
    auto IsPathName(std::string_view name) -> bool;

    auto IsPathValid(const Director::Type::ShotPath& path) -> bool;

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