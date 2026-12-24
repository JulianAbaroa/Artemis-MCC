export module DevTools.Viewer.Animator.Type;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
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

    // One actor. Look is the name of its look, empty for none. Team is a value of Common::Team::Type::Team, k_NoTeam to keep the colors of the look.
    // note: Id is of this session and is not in the file.
    struct Actor
    {
        std::uint32_t Id{ 0 };
        std::string Name{};
        std::string Look{};
        Vec3 Position{};
        float YawDegrees{ 0.0f };
        std::uint8_t Team{ k_NoTeam };
        bool IsVisible{ true };
        GhostPoseOptions Pose{};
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
}