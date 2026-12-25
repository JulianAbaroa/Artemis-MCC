export module DevTools.Viewer.Director.System:Movers;

import Common.Math.Type;
import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: The word of the kind in the shot file: actor or object.
    auto MoverKindName(Director::Type::MoverKind kind) -> std::string_view;

    auto IsRailValid(const Director::Type::ShotRail& rail) -> bool;
    auto IsChaseValid(const Director::Type::ShotChase& chase) -> bool;

    // return: Whether the shot may go by that actor from that second.
    auto IsSceneValid(const Director::Type::ShotScene& scene) -> bool;

    // return: What the shot goes with, null for one that goes with nothing.
    auto SubjectOf(const Director::Type::Shot& shot) -> const Director::Type::ShotSubject*;

    // return: The name of the way of the subject in the library. For an object it has where the camera is too, for one that is thrown to the camera flies there.
    auto MoverKeyOf(const Director::Type::ShotSubject& subject, const Common::Math::Type::Vec3& eye) -> std::string;

    // return: Where the subject is at a second of the clip of its actor, the middle of the points around it in some seconds. It looks to both sides, so it is not late.
    // param track: With one point or more.
    auto MoverAt(const Director::Type::MoverTrack& track, double seconds, double smooth) -> Common::Math::Type::Vec3;

    // return: The camera of a rail with its subject at the second of the clip. With the subject at the reference it is just the pose of the shot, and it brakes into the
    // limits.
    auto RailPose(const Director::Type::Shot& shot, const Director::Type::MoverTrack& track, double seconds) -> Director::Type::CameraPose;

    // return: The camera of a chase with its subject at the second of the clip.
    auto ChasePose(const Director::Type::Shot& shot, const Director::Type::MoverTrack& track, double seconds) -> Director::Type::CameraPose;

    // Works out the way of a subject over the clip of its actor, with its corrections and its contacts, from the model the Animator has of each actor that was drawn
    // (ActorModel and NodesAt). Its gestures and a pose that is being edited are not in the way.
    // return: The way, or the problem. A subject that is not seen in a part goes on from its last speed until it stops, and to where it is seen again.
    auto BakeMover(const Director::Type::ShotSubject& subject, const Common::Math::Type::Vec3& eye, const Director::Type::MoverStage& stage) -> Director::Type::MoverFile;
}