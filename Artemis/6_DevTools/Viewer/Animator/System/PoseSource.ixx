export module DevTools.Viewer.Animator.System:PoseSource;

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // AN.5a: the pieces of the editor of poses that are pure or only touch the disk.

    // return: The pose of a clip at a second and, over it, of a gesture at one of its own, as when it is all in. Null clips are the rest and no gesture.
    auto PoseOfMoment(const Animation::Skeleton::Type::Rig& rig, const Animation::Clip::Type::AnimationClip* clip, double seconds,
        const Animation::Clip::Type::AnimationClip* gesture, double gestureSeconds, bool isWaistUp) -> Animation::Player::Type::NodePose;

    // return: The pixel of a point of the world on a screen of a size, or nothing when it is behind the camera.
    auto PixelOf(const Engine::Base::Memory::Type::GameCamera::GameCamera& camera, const Common::Math::Type::Vec2& size, const Common::Math::Type::Vec3& point)
        -> std::optional<Common::Math::Type::Vec2>;

    // return: The name a pose is saved with, which is the one of its file: letters, digits, spaces, dashes and low lines, any other as a low line. Empty when
    // nothing is left.
    auto PoseNameOf(std::string_view text) -> std::string;

    // return: The name a pose of the library was saved with, or empty. As in the disk, capitals make no difference.
    auto SavedNameOf(const DevTools::Viewer::Animator::Type::ClipLibrary& library, std::string_view name) -> std::string;

    // return: The first loop of the library that is not a saved pose, or the first pose without one. Empty when there is nothing to play.
    auto FirstLoopOf(const DevTools::Viewer::Animator::Type::ClipLibrary& library) -> std::string;

    // Writes a pose to its file in the folder of the poses (k_PoseFolder), by its name (PoseNameOf). A pose with that name is replaced, whole or not at all.
    // param folder: The folder of the Animator.
    // return: Why it was not saved, or empty.
    // note: It writes the disk, so never the render thread.
    auto SavePose(const std::filesystem::path& folder, const Animation::Clip::Type::AnimationClip& pose) -> std::string;
}