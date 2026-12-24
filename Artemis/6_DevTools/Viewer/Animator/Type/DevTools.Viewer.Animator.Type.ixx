export module DevTools.Viewer.Animator.Type;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::GestureRequest;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;

    using Engine::Render::DrawCapture::Type::k_NoTeam;
}

export namespace DevTools::Viewer::Animator::Type
{
    // The folder of the scenes in the folder of Artemis, one file each. A scene does not belong to a map (DA0471).
    inline constexpr std::string_view k_SceneFolder{ "Animator\\Scenes" };
    inline constexpr std::string_view k_SceneExtension{ ".json" };
    inline constexpr std::uint32_t k_SceneVersion{ 1 };
    // The most bytes of a file that is read, the most scenes listed and the most actors of a scene.
    inline constexpr std::uintmax_t k_MaxSceneBytes{ 1048576 };
    inline constexpr std::size_t k_MaxScenes{ 256 };
    inline constexpr std::size_t k_MaxActors{ 64 };

    // The most definitions of the biped of the local player that are kept in a match.
    inline constexpr std::size_t k_MaxDefinitions{ 8 };

    // The ray that places an actor: its length, how far below the point it looks for the floor, how far back from the point it looks down, and how far when the
    // point is on a wall (the floor is lower than that under it), all in world units.
    inline constexpr float k_PlaceLength{ 200.0f };
    inline constexpr float k_FloorLength{ 50.0f };
    inline constexpr float k_PlaceStepBack{ 0.05f };
    inline constexpr float k_WallStepBack{ 0.3f };
    // A request older than this is dropped: nothing answered it (no match).
    inline constexpr double k_PlaceRequestSeconds{ 1.0 };

    // The farthest an actor can be from the origin on an axis (the engine clamps positions there), and the largest number of a pose.
    inline constexpr float k_MaxActorPosition{ 50000.0f };
    inline constexpr float k_MaxPoseNumber{ 1000.0f };

    // The clips and the skeleton they are made for, in the folder of Artemis (AN.2b): the most bytes of a file that is read, the most clips, and how often the
    // folder is looked at.
    inline constexpr std::string_view k_AnimatorFolder{ "Animator" };
    inline constexpr std::string_view k_ClipFolder{ "Clips" };
    // The poses of the editor (AN.5a), read with the clips and named after their folder, so one never takes the name of a clip.
    inline constexpr std::string_view k_PoseFolder{ "Poses" };
    inline constexpr std::size_t k_MaxPoseName{ 64 };
    inline constexpr std::string_view k_ClipExtension{ ".gclip" };
    inline constexpr std::string_view k_SkeletonFolder{ "Skeletons" };
    inline constexpr std::string_view k_SkeletonName{ "spartan_reach" };
    inline constexpr std::uintmax_t k_MaxClipBytes{ 16777216 };
    inline constexpr std::size_t k_MaxClips{ 256 };
    inline constexpr std::chrono::milliseconds k_ClipReadPause{ 500 };

    // The fastest a clip is played.
    inline constexpr float k_MaxClipSpeed{ 10.0f };

    // One actor. Look is the name of its look, empty for none. Team is a value of Common::Team::Type::Team, k_NoTeam to keep the colors of the look. Motion says
    // whether its pose or its clip moves it, and the other one is kept.
    // note: Id and Gesture are of this session and are not in the file.
    struct Actor
    {
        std::uint32_t Id{ 0 };
        std::string Name{};
        std::string Look{};
        Vec3 Position{};
        float YawDegrees{ 0.0f };
        std::uint8_t Team{ k_NoTeam };
        bool IsVisible{ true };
        ActorMotion Motion{ ActorMotion::Pose };
        GhostPoseOptions Pose{};
        std::string Clip{};
        float ClipSpeed{ 1.0f };
        GestureRequest Gesture{};
    };

    struct Scene
    {
        std::string Name{};
        std::vector<Actor> Actors{};
    };

    // A scene read from a text, or why it did not read.
    struct SceneReading
    {
        std::optional<Scene> Read{};
        std::string Problem{};
    };

    // The request to put an actor where a ray hits. The feet go to the floor there.
    struct PlaceRequest
    {
        std::uint32_t Actor{ 0 };
        Vec3 Origin{};
        Vec3 Direction{ 1.0f, 0.0f, 0.0f };
        std::chrono::steady_clock::time_point Stamp{};
    };

    // Casts a ray (origin, direction, length). It gives the first point hit, or nothing.
    using StageCastFunction = std::function<std::optional<Vec3>(const Vec3&, const Vec3&, float)>;

    // The longest step of the clock of the clips, in seconds: after a stop of the game they go on from where they were.
    inline constexpr double k_MaxClipStep{ 0.1 };

    // A clip of the folder by the name of its file. Clip is the last one that could be read, null when none could. Problem says what is wrong with the file as it
    // is now, empty when nothing is.
    struct ClipFile
    {
        std::string Name{};
        std::shared_ptr<const Animation::Clip::Type::AnimationClip> Clip{};
        std::string Problem{};
    };

    // Everything read from the folder of the Animator: the skeleton the clips are made for, null until one could be read, and the clips sorted by name.
    struct ClipLibrary
    {
        std::uint64_t Version{ 0 };
        std::shared_ptr<const Animation::Skeleton::Type::SkeletonDefinition> Skeleton{};
        std::string SkeletonProblem{};
        std::vector<ClipFile> Files{};
    };

    struct BoundClip
    {
        std::shared_ptr<const Animation::Clip::Type::AnimationClip> Clip{};
        Animation::Player::Type::ClipBinding Binding{};
    };

    // A render model joined to the skeleton (Body, never null), with the mask from the waist up and the clips already bound to it.
    struct ClipRig
    {
        std::shared_ptr<const Animation::Skeleton::Type::Rig> Body{ std::make_shared<const Animation::Skeleton::Type::Rig>() };
        std::vector<float> WaistUp{};
        std::vector<BoundClip> Bound{};
    };

    // The pose that is edited (AN.5a). Pose is empty until the actor was drawn once and gave the one it had. Serial is another number for each edit.
    struct PoseEdit
    {
        std::uint32_t Actor{ 0 };
        std::uint64_t Serial{ 0 };
        std::optional<Animation::Player::Type::NodePose> Pose{};
    };

    // The model of the actor that is edited, null before it was drawn, and what takes it to the world.
    struct EditedModel
    {
        std::shared_ptr<const Animation::Skeleton::Type::Rig> Body{};
        Blam::Layout::Object::Type::BoneMatrix::BoneMatrix Root{};
    };

    // Where an actor is in its clip and in its gesture, from one frame to the next.
    struct ActorPlayer
    {
        std::uint32_t Actor{ 0 };
        // The last frame it was moved in, and the last request of a gesture that was seen.
        std::uint64_t Frame{ 0 };
        std::uint64_t Serial{ 0 };
        // Seconds of the clip, already with its speed.
        double ClipSeconds{ 0.0 };

        // The gesture that runs, null without one, its seconds, and how it goes over the clip, as it was when it started.
        std::shared_ptr<const Animation::Clip::Type::AnimationClip> Gesture{};
        double GestureSeconds{ 0.0 };
        Engine::Render::DrawCapture::Type::GestureBlend Blend{};
        // The pose there was when the gesture took the place of another one, until the gesture is all in.
        std::optional<Animation::Player::Type::NodePose> From{};
        // The pose of the last frame.
        Animation::Player::Type::NodePose Last{};
    };
}