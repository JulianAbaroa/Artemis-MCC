export module DevTools.Viewer.Animator.System:Scenes;

import Common.Math.Type;
import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // The scenes of the Animator (AN.1): their text and where an actor stands. Everything here is pure.

    // return: The text of the file of a scene: JSON with the version, the name, the actors and the objects, one per line.
    auto FormatScene(const Animator::Type::Scene& scene) -> std::string;

    // return: The scene of a text, with ids from 1 on, only good inside it: SetScene gives the real ones. A field that is not known is ignored and one that is not there keeps its default. A text that is not JSON, of
    // a newer version, or with a known field of another type or out of its range gives nothing but the problem, so half a scene is never loaded.
    auto ParseScene(std::string_view text) -> Animator::Type::SceneReading;

    // return: The turn in degrees with which something at a position looks at a point, or nothing when the point is right above or below it.
    auto YawToward(const Common::Math::Type::Vec3& position, const Common::Math::Type::Vec3& point) -> std::optional<float>;

    // return: The floor under the point the ray of the request hits, or nothing when it hits nothing or there is no floor there. On a wall it is the floor in front of it.
    auto FindFloor(const Animator::Type::StageCastFunction& cast, const Animator::Type::PlaceRequest& request) -> std::optional<Common::Math::Type::Vec3>;
}