export module DevTools.Viewer.Wall.System;

import Blam.MapModel.World.System;
import Blam.Runtime.Object.State;
import Perception.Collidable.System;
import Views.Raycast.Type;
import Views.Raycast.State;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import std;

export namespace DevTools::Viewer::Wall::System
{
    // return: The objects of refs that stop the camera (A4): only the ones the engine places Fixed or Phased (the pieces of Forge, the stands), gathered with
    // the functions given. Bipeds, vehicles, weapons, the flag, grenades and projectiles are left out, so they never cut the camera in.
    // param reuse: The cache of the gather, as GatherSceneObjects takes it.
    auto GatherWallObjects(Views::Raycast::Type::ScenePartsCache& reuse, const Views::Raycast::Type::SceneRefs& refs, const Views::Raycast::Type::SceneKeyFunction& keyOf,
        const Views::Raycast::Type::ScenePartsFunction& partsOf) -> Views::Raycast::Type::SceneObjects;

    // Arms a ray scene with the objects of the table that GatherWallObjects keeps. Without a table it has only what is not of an object.
    // return: The scene of the store.
    auto ArmWallScene(Views::Raycast::State::RaycastSceneStore& sceneStore, const Blam::Runtime::Object::State::ObjectTableStore& objectStore,
        Perception::Collidable::System::CollidableService& collidableService) -> const Views::Raycast::Type::RaycastScene&;

    // return: The distance along the ray of the request to the first wall of the map or of the scene, nothing when the ray is free for its length.
    // param exclusion: What the ray ignores.
    auto CastWallRequest(const Blam::MapModel::World::System::Raycaster& raycaster, const Views::Raycast::Type::RaycastScene& scene,
        const Views::Raycast::Type::SelfExclusion& exclusion, const Director::Type::WallRequest& request) -> std::optional<float>;

    // return: The same for the ray straight up from the origin of the request, for its UpLength: the ceiling of the crane.
    auto CastUpRequest(const Blam::MapModel::World::System::Raycaster& raycaster, const Views::Raycast::Type::RaycastScene& scene,
        const Views::Raycast::Type::SelfExclusion& exclusion, const Director::Type::WallRequest& request) -> std::optional<float>;

    // Answers the wall ray of the follow camera on the AI thread (DA0418, A7), with its own ray scene: the same system the rays of the agents use (the static
    // map and the pieces of Forge that stay where they are: only Fixed or Phased objects are in its scene), armed apart from the one of the pipeline.
    // note: Update runs in the observer of the AI thread after the tick, like the collidable scene. It does nothing, and spends nothing, unless the render
    // thread asked for a ray in the last k_FollowWallRequestSeconds. Cleanup runs on the lifecycle thread: it only marks the scene, and the next Update
    // empties it before using it (the hierarchies point into the collision models of the map).
    class WallCastService
    {
    private:
        using Tick = Bridge::Codec::Tick::Type::Tick;
        using Raycaster = Blam::MapModel::World::System::Raycaster;
        using ObjectTableStore = Blam::Runtime::Object::State::ObjectTableStore;
        using CollidableService = Perception::Collidable::System::CollidableService;
        using RaycastSceneStore = Views::Raycast::State::RaycastSceneStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;

    public:
        WallCastService(const Raycaster& raycaster, const ObjectTableStore& objectStore, CollidableService& collidableService, DirectorStore& directorStore) :
            m_Raycaster(raycaster), m_ObjectStore(objectStore), m_CollidableService(collidableService), m_DirectorStore(directorStore) {}
        ~WallCastService() = default;

        WallCastService(const WallCastService&) = delete;
        auto operator=(const WallCastService&) -> WallCastService& = delete;

        // Arms the scene of the tick and casts the ray of the request, then publishes the answer with what it cost.
        // param tick: The Tick just published (nothing is cast without one).
        auto Update(const std::shared_ptr<const Tick>& tick) -> void;

        // Drops the scene on the next Update.
        auto Cleanup() -> void;

    private:
        const Raycaster& m_Raycaster;
        const ObjectTableStore& m_ObjectStore;
        CollidableService& m_CollidableService;
        DirectorStore& m_DirectorStore;
        RaycastSceneStore m_SceneStore{};
    };
}