export module DevTools.Viewer.Animator.System:StageCast;

import Blam.Map.Reader.State;
import Blam.MapModel.World.System;
import Blam.Runtime.Object.State;
import Perception.Collidable.System;
import Views.Raycast.State;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // Puts an actor of the Animator where the camera looks (AN.1), with a ray scene of its own: the static map and the pieces of Forge that stay where they are, as
    // the wall ray of the follow camera. It also says which definition the biped of the local player has, copies the object the camera looks at (AN.3e) and finds the
    // tags of the objects of the scene in the map.
    // note: Update runs in the observer of the AI thread after the tick, and casts nothing unless the panel asked. Cleanup runs on the lifecycle thread.
    class StageCastService
    {
    private:
        using TagIndexStore = Blam::Map::Reader::State::TagIndexStore;
        using Raycaster = Blam::MapModel::World::System::Raycaster;
        using ObjectTableStore = Blam::Runtime::Object::State::ObjectTableStore;
        using CollidableService = Perception::Collidable::System::CollidableService;
        using RaycastSceneStore = Views::Raycast::State::RaycastSceneStore;
        using Tick = Bridge::Codec::Tick::Type::Tick;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;
        using PlaceRequest = DevTools::Viewer::Animator::Type::PlaceRequest;

    public:
        StageCastService(const Raycaster& raycaster, const ObjectTableStore& objectStore, CollidableService& collidableService, const TagIndexStore& tagStore,
            AnimatorStore& store) :
            m_Raycaster(raycaster), m_ObjectStore(objectStore), m_CollidableService(collidableService), m_TagStore(tagStore), m_Store(store) {}
        ~StageCastService() = default;

        StageCastService(const StageCastService&) = delete;
        auto operator=(const StageCastService&) -> StageCastService& = delete;

        // param tick: The Tick just published (nothing is done without one).
        auto Update(const std::shared_ptr<const Tick>& tick) -> void;

        // Takes the actors off the stage, and drops the scene of the rays on the next Update.
        auto Cleanup() -> void;

    private:
        const Raycaster& m_Raycaster;
        const ObjectTableStore& m_ObjectStore;
        CollidableService& m_CollidableService;
        const TagIndexStore& m_TagStore;
        AnimatorStore& m_Store;
        RaycastSceneStore m_SceneStore{};

        // Keeps the definition of the biped of the local player. One that is dead leaves the last.
        auto UpdateDefinition(const Tick& tick) -> void;

        // Finds the tag of each object of the scene that was not looked for in this map.
        auto UpdateProps() -> void;

        // Adds a copy of the object the ray of the request points at, beside it.
        // return: What became of it, for the panel.
        auto CopyObject(const PlaceRequest& request) -> std::string;
    };
}