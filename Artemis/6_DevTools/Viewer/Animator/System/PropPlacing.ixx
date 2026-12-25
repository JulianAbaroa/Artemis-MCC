export module DevTools.Viewer.Animator.System:PropPlacing;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // AN.3e: where an object of a scene is at a second. Everything here is pure, and depends only on the second, so a time that starts again repeats the same.

    // return: The place with a position and a turn in degrees about its own forward, left and up axes (roll, pitch and yaw, applied in that order).
    auto PlaceAt(const Common::Math::Type::Vec3& position, const Common::Math::Type::Vec3& turn) -> Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    // return: The turn in degrees of a place, as PlaceAt takes it.
    auto DegreesOf(const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& place) -> Common::Math::Type::Vec3;

    // return: The stretch an object is in at a second, nothing before its first one.
    auto StretchAt(const Animator::Type::Prop& prop, double seconds) -> std::optional<std::size_t>;

    // return: Where the object is, nothing when it is hidden, or why it cannot be placed. A flight and an object that stays start where the stretch before is at that
    // same second, so passing to them never jumps.
    auto PlaceProp(const Animator::Type::Prop& prop, const Animator::Type::PropView& view) -> Engine::Render::DrawCapture::Type::PropPlace;

    // return: The stretch that holds the object to a node from the second of a moment on, just where it was, or nothing without the node or its place.
    auto GrabAt(const Animator::Type::PropMoment& moment, std::string_view node) -> std::optional<Animator::Type::PropStretch>;

    // return: The stretch that puts the object in a node from the second of a moment on, with nothing between the two and its axes on the ones of the node, or
    // nothing without the node. The object does not have to be seen then.
    auto PutInNode(const Animator::Type::PropMoment& moment, std::string_view node) -> std::optional<Animator::Type::PropStretch>;

    // Puts a stretch in its place by its start. One that starts at the same time is replaced.
    // return: False when the object is full.
    auto PutStretch(Animator::Type::Prop& prop, Animator::Type::PropStretch stretch) -> bool;

    // return: The object a ray points at, or k_NoHandle: the smallest one it crosses before it hits something, else the one it hits, else the nearest to the line.
    // param reach: How far the ray goes before it hits something.
    // param hit: The object that is hit, k_NoHandle when it is none.
    auto ChooseProp(std::span<const Animator::Type::PropCandidate> candidates, const Common::Math::Type::Vec3& origin, const Common::Math::Type::Vec3& direction,
        float reach, std::uint32_t hit) -> std::uint32_t;
}