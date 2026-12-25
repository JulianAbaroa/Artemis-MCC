export module DevTools.Viewer.Animator.Type;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Correction.Type;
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

    // The corrections of the clips (AN.5b), a file each with the name of its clip: the most bytes of one, and how long the panel has to be quiet before one is written.
    inline constexpr std::string_view k_CorrectionFolder{ "Corrections" };
    inline constexpr std::string_view k_CorrectionExtension{ ".json" };
    inline constexpr std::uintmax_t k_MaxCorrectionBytes{ 4194304 };
    inline constexpr std::chrono::milliseconds k_CorrectionQuiet{ 500 };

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

    // AN.3e: the limits of the objects of a scene: how many, their stretches, the seconds and the numbers of a flight, and the bytes of the name of a tag.
    inline constexpr std::size_t k_MaxProps{ 32 };
    inline constexpr std::size_t k_MaxStretches{ 32 };
    inline constexpr float k_MaxStretchSeconds{ 3600.0f };
    inline constexpr float k_MaxFlightNumber{ 100.0f };
    inline constexpr std::size_t k_MaxTagName{ 256 };

    // Two stretches closer than this, in seconds, are the same one: a new one takes the place of the old one.
    inline constexpr float k_StretchGap{ 0.01f };

    // What an object does from a second on: it lies somewhere in the world, goes with a node of its actor, stays where the stretch before left it, flies from there to
    // a point, or is not seen.
    enum class StretchKind : std::uint8_t
    {
        Loose,
        Attached,
        Stay,
        Flight,
        Hidden
    };

    // One stretch of the time of an object, until the next one starts. Position is a place in the world (Loose), one in the frame of the node (Attached) or the end of
    // the flight. Turn is in degrees about its own forward, left and up axes (roll, pitch and yaw, applied in that order).
    struct PropStretch
    {
        float Start{ 0.0f };
        StretchKind Kind{ StretchKind::Loose };
        std::string Node{};
        Vec3 Position{};
        Vec3 Turn{};

        // Of a flight: how long it takes, whether it goes to where the camera is then, how high it rises over the straight line (world units), its turns per second
        // forward, and whether it is gone when it arrives.
        float Seconds{ 0.6f };
        bool IsToCamera{ false };
        float Arc{ 0.3f };
        float Spin{ 1.0f };
        bool IsGone{ false };
    };

    // An object of a scene (AN.3e), drawn as the actors are. Tag and Group say which object of the map it is a copy of. Actor is the id of the actor it goes with, 0 for
    // none, and its time is the one of the loop of that actor, or of the last time it played Gesture when it has one. Position and Turn are where it is before its
    // first stretch, and the stretches go in the order of their start.
    // note: Id and Definition are of this session. Definition is the tag in this map: 0 when it was not looked for, k_NoHandle when it is not there.
    struct Prop
    {
        std::uint32_t Id{ 0 };
        std::string Name{};
        std::string Tag{};
        std::string Group{};
        std::uint32_t Definition{ 0 };
        std::uint32_t Actor{ 0 };
        std::string Gesture{};
        Vec3 Position{};
        Vec3 Turn{};
        bool IsVisible{ true };
        std::vector<PropStretch> Stretches{};
    };

    struct Scene
    {
        std::string Name{};
        std::vector<Actor> Actors{};
        std::vector<Prop> Props{};
    };

    // A scene read from a text, or why it did not read.
    struct SceneReading
    {
        std::optional<Scene> Read{};
        std::string Problem{};
    };

    // The request to put an actor where a ray hits, its feet on the floor there, or to copy the object it points at (AN.3e).
    struct PlaceRequest
    {
        bool IsCopy{ false };
        std::uint32_t Actor{ 0 };
        Vec3 Origin{};
        Vec3 Direction{ 1.0f, 0.0f, 0.0f };
        std::chrono::steady_clock::time_point Stamp{};
    };

    // An object of the match that can be copied, as the ray of the camera sees it. HasModel says that a render model has the name of its tag.
    struct PropCandidate
    {
        std::uint32_t Handle{ 0 };
        Vec3 Center{};
        float Radius{ 0.0f };
        bool HasModel{ false };
    };

    // How far from the line of sight, over its distance, the object that is copied can be when the ray crosses none.
    inline constexpr float k_AimSlack{ 0.1f };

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

    // The corrections of a clip, by its name. List is null when there are none or its file cannot be used, and Problem says why it cannot, empty when it can.
    struct CorrectionFile
    {
        std::string Clip{};
        std::shared_ptr<const Animation::Correction::Type::CorrectionList> List{};
        std::string Problem{};
    };

    // The corrections of all the clips, sorted by name. Version 0 is before they were read.
    struct CorrectionLibrary
    {
        std::uint64_t Version{ 0 };
        std::vector<CorrectionFile> Files{};
    };

    // What became of writing a file. Found is what there was on the disk, when it was not what was read last: that one stays, and nothing was written.
    struct CorrectionWriting
    {
        std::string Problem{};
        std::optional<CorrectionFile> Found{};
    };

    // The corrections of each clip that is played, also as a gesture.
    struct CorrectionsByClip : std::unordered_map<const Animation::Clip::Type::AnimationClip*, std::shared_ptr<const Animation::Correction::Type::CorrectionList>>
    {
        using unordered_map::unordered_map;
    };

    // A clip, the nodes of its tracks in a model and its corrections joined to it, with the list they come from. All are null without a clip, and the last two
    // without corrections.
    struct BoundClip
    {
        std::shared_ptr<const Animation::Clip::Type::AnimationClip> Clip{};
        std::shared_ptr<const Animation::Player::Type::ClipBinding> Binding{};
        std::shared_ptr<const Animation::Correction::Type::CorrectionList> List{};
        std::shared_ptr<const Animation::Correction::Type::BoundCorrections> Corrections{};
    };

    // All that says where the body of an actor is at any second of its clip (AN.5b), with no gesture: its model (never null and valid), its clip with its corrections, and where it stands.
    // Stamp is another number whenever one of them changes, also between two actors, so what was worked out with it is good while the number is the same.
    struct ActorModel
    {
        std::uint32_t Actor{ 0 };
        std::uint64_t Stamp{ 0 };
        std::shared_ptr<const Animation::Skeleton::Type::Rig> Body{};
        BoundClip Clip{};
        Blam::Layout::Object::Type::BoneMatrix::BoneMatrix Root{};
    };

    // A render model joined to the skeleton (Body, never null), with the mask from the waist up, the corrections there are (null for none) and the clips already bound
    // to it with them.
    struct ClipRig
    {
        std::shared_ptr<const Animation::Skeleton::Type::Rig> Body{ std::make_shared<const Animation::Skeleton::Type::Rig>() };
        std::vector<float> WaistUp{};
        std::shared_ptr<const CorrectionsByClip> Corrections{};
        std::vector<BoundClip> Bound{};
    };

    // A second of a clip, by its name.
    struct ClipMoment
    {
        std::string Clip{};
        double Seconds{ 0.0 };
    };

    // The pose that is edited (AN.5a). Pose is empty until the actor was drawn once and gave the one it had. Moment is where that one was in its clip, or nothing when
    // it was not only the one of a clip (a gesture, a pose, the rest). Serial is another number for each edit.
    struct PoseEdit
    {
        std::uint32_t Actor{ 0 };
        std::uint64_t Serial{ 0 };
        std::optional<Animation::Player::Type::NodePose> Pose{};
        std::optional<ClipMoment> Moment{};
    };

    // The model of the actor that is edited, null before it was drawn, and what takes it to the world.
    struct EditedModel
    {
        std::shared_ptr<const Animation::Skeleton::Type::Rig> Body{};
        Blam::Layout::Object::Type::BoneMatrix::BoneMatrix Root{};
    };

    // AN.3e: the time of an actor held at a second of its clip, or of a gesture when it has a name, so it can be looked at and the objects put in their place.
    struct ActorHold
    {
        std::uint32_t Actor{ 0 };
        std::string Gesture{};
        double Seconds{ 0.0 };
    };

    // The part of the clip of an actor that is repeated (AN.5b), in seconds.
    struct ClipSection
    {
        double First{ 0.0 };
        double Last{ 0.0 };
    };

    // The shortest part that is repeated, in seconds.
    inline constexpr double k_MinSection{ 0.1 };

    // What was asked of the time of an actor (AN.5b): the second it is held at, else the one it starts again from, once it plays Clip when that has a name, and the part it repeats.
    struct TimeRequest
    {
        std::optional<ActorHold> Hold{};
        std::optional<double> Start{};
        std::string Clip{};
        std::optional<ClipSection> Section{};
    };

    // The time of an actor in its clip or in a gesture: the second it is at, how long it lasts, and the seconds since it started, more than its length once
    // something that is not a loop is over.
    struct ActorClock
    {
        double Seconds{ 0.0 };
        double Length{ 0.0 };
        double Elapsed{ 0.0 };
    };

    // What an object is placed with: the second it is at, where the camera is, and what gives a node of its actor at a second up to now, or nothing.
    struct PropView
    {
        double Seconds{ 0.0 };
        std::optional<Vec3> Camera{};
        std::function<std::optional<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix>(std::string_view node, double seconds)> NodeAt{};
    };

    // Where an object was in the last frame it was placed in, with the actor it goes with as it was drawn in that same frame (Body null without one).
    struct PropMoment
    {
        std::uint32_t Prop{ 0 };
        ActorClock Clock{};
        std::optional<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Place{};
        std::shared_ptr<const Animation::Skeleton::Type::Rig> Body{};
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Nodes{};
    };

    // A gesture an actor played, the seconds since it started, also after its end, and how it goes over the clip.
    struct PlayedGesture
    {
        std::string Name{};
        std::shared_ptr<const Animation::Clip::Type::AnimationClip> Clip{};
        double Seconds{ 0.0 };
        Engine::Render::DrawCapture::Type::GestureBlend Blend{};
    };

    // Where an actor is in its clip and in its gesture, from one frame to the next.
    struct ActorPlayer
    {
        std::uint32_t Actor{ 0 };
        // The last frame it was moved in, and the last request of a gesture that was seen.
        std::uint64_t Frame{ 0 };
        std::uint64_t Serial{ 0 };
        // The name of the clip, the seconds of it, already with its speed, and the part it repeats.
        std::string Clip{};
        double ClipSeconds{ 0.0 };
        std::optional<ClipSection> Section{};

        // The gesture that runs, null without one, its seconds, and how it goes over the clip, as it was when it started.
        std::shared_ptr<const Animation::Clip::Type::AnimationClip> Gesture{};
        double GestureSeconds{ 0.0 };
        Engine::Render::DrawCapture::Type::GestureBlend Blend{};
        // The pose there was when the gesture took the place of another one, until the gesture is all in.
        std::optional<Animation::Player::Type::NodePose> From{};
        // The pose of the last frame.
        Animation::Player::Type::NodePose Last{};
        // Each gesture it played, once and the last one at the end: the objects go on with the time of theirs.
        std::vector<PlayedGesture> Played{};
    };
}