export module DevTools.Viewer.Animator.System:StageCast;

import Blam.MapModel.World.System;
import Blam.Runtime.Object.State;
import Perception.Collidable.System;
import Views.Raycast.State;
import Bridge.Codec.Tick.Type;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // Puts an actor of the Animator where the camera looks (AN.1), with a ray scene of its own: the static map and the pieces of Forge that stay where they are, as
    // the wall ray of the follow camera. It also says which definition the biped of the local player has.
    // note: Update runs in the observer of the AI thread after the tick, and casts nothing unless the panel asked. Cleanup runs on the lifecycle thread.
    class StageCastService
    {
    private:
        using Raycaster = Blam::MapModel::World::System::Raycaster;
        using ObjectTableStore = Blam::Runtime::Object::State::ObjectTableStore;
        using CollidableService = Perception::Collidable::System::CollidableService;
        using RaycastSceneStore = Views::Raycast::State::RaycastSceneStore;
        using Tick = Bridge::Codec::Tick::Type::Tick;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;

    public:
        StageCastService(const Raycaster& raycaster, const ObjectTableStore& objectStore, CollidableService& collidableService, AnimatorStore& store) :
            m_Raycaster(raycaster), m_ObjectStore(objectStore), m_CollidableService(collidableService), m_Store(store) {}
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
        AnimatorStore& m_Store;
        RaycastSceneStore m_SceneStore{};

        // Keeps the definition of the biped of the local player. One that is dead leaves the last.
        auto UpdateDefinition(const Tick& tick) -> void;
    };
}