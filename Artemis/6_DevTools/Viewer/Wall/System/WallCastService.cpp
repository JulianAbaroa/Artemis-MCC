module DevTools.Viewer.Wall.System;

import Common.Math.Type;
import Common.Semantic.Type;
import Blam.Runtime.Object.Type;
import Perception.Collidable.Type;
import Views.Raycast.System;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::Physics;
    using Blam::MapModel::World::System::Raycaster;
    using Blam::Runtime::Object::State::ObjectTableStore;
    using Perception::Collidable::System::CollidableService;
    using Perception::Collidable::Type::CollidablePart;
    using Perception::Collidable::Type::CollidablePartsKey;
    using Views::Raycast::State::RaycastSceneStore;
    using Views::Raycast::Type::RaycastHit;
    using Views::Raycast::Type::RaycastScene;
    using Views::Raycast::Type::SceneKeyFunction;
    using Views::Raycast::Type::ScenePartsCache;
    using Views::Raycast::Type::ScenePartsFunction;
    using Views::Raycast::Type::SceneObjects;
    using Views::Raycast::Type::SceneRef;
    using Views::Raycast::Type::SceneRefs;
    using Views::Raycast::Type::SelfExclusion;
    using DevTools::Viewer::Director::Type::WallRequest;
    using DevTools::Viewer::Director::Type::WallResult;

    using DevTools::Viewer::Director::Type::k_FollowWallRequestSeconds;
}

namespace DevTools::Viewer::Wall::System
{
    auto GatherWallObjects(ScenePartsCache& reuse, const SceneRefs& refs, const SceneKeyFunction& keyOf, const ScenePartsFunction& partsOf) -> SceneObjects
    {
        SceneRefs fixedRefs{};
        fixedRefs.reserve(refs.size());
        std::ranges::copy_if(refs, std::back_inserter(fixedRefs), [](const SceneRef& ref) { return ref.IsFixedPhysics; });

        return Views::Raycast::System::GatherSceneObjects(reuse, fixedRefs, keyOf, partsOf, nullptr);
    }

    auto ArmWallScene(RaycastSceneStore& sceneStore, const ObjectTableStore& objectStore, CollidableService& collidableService) -> const RaycastScene&
    {
        // note: Only what stays where it is stops the camera (A4): the objects the engine places Fixed or Phased, with the static map. Nothing else is in
        // this scene, so nothing needs excluding: not the body of the agent, not the other bipeds, the weapons, the flag, grenades, projectiles or vehicles.
        const auto table{ objectStore.Acquire() };
        RaycastScene& scene{ sceneStore.Scene() };

        if (table)
        {
            SceneRefs refs{};
            refs.reserve(table->size());
            for (const auto& [handle, object] : *table)
            {
                const bool isFixedPhysics{ object.Placement && (object.Placement->Physics == Physics::Fixed || object.Placement->Physics == Physics::Phased) };
                refs.push_back(SceneRef{ handle, isFixedPhysics, &object });
            }

            const SceneKeyFunction keyOf{ [&](const SceneRef& ref, CollidablePartsKey& key, bool isKnown) { return collidableService.UpdatePartsKey(*ref.Object, key, isKnown); } };
            const ScenePartsFunction partsOf{ [&](std::uint32_t handle) -> std::optional<std::vector<CollidablePart>>
            {
                auto collidable = collidableService.CollectPartsFor(handle);
                if (!collidable) return std::nullopt;

                return std::move(collidable->Parts);
            } };

            SceneObjects objects{ GatherWallObjects(sceneStore.Parts(), refs, keyOf, partsOf) };
            Views::Raycast::System::ArmFixedScene(scene, objects);
            Views::Raycast::System::ArmMobileScene(scene, objects);
        }
        else
        {
            sceneStore.Parts().clear();
        }

        return scene;
    }

    auto CastWallRequest(const Raycaster& raycaster, const RaycastScene& scene, const SelfExclusion& exclusion, const WallRequest& request) -> std::optional<float>
    {
        const RaycastHit hit{ Views::Raycast::System::CastSceneRay(raycaster, scene, exclusion, request.Origin, request.Direction, request.Length, nullptr) };
        return hit.Hit ? std::optional<float>{ hit.Distance } : std::nullopt;
    }

    auto CastUpRequest(const Raycaster& raycaster, const RaycastScene& scene, const SelfExclusion& exclusion, const WallRequest& request) -> std::optional<float>
    {
        WallRequest up{ request };
        up.Direction = Vec3{ 0.0f, 0.0f, 1.0f };
        up.Length = request.UpLength;

        return CastWallRequest(raycaster, scene, exclusion, up);
    }

    auto WallCastService::Update(const std::shared_ptr<const Tick>& tick) -> void
    {
        const std::optional<WallRequest> request{ m_DirectorStore.GetWallRequest() };
        const auto start{ std::chrono::steady_clock::now() };

        if (!request || !tick) return;
        if (std::chrono::duration<double>(start - request->Stamp).count() > k_FollowWallRequestSeconds) return;

        const RaycastScene& scene{ ArmWallScene(m_SceneStore, m_ObjectStore, m_CollidableService) };
        const SelfExclusion none{};
        const std::optional<float> hit{ CastWallRequest(m_Raycaster, scene, none, *request) };
        const std::optional<float> upHit{ CastUpRequest(m_Raycaster, scene, none, *request) };

        const auto end{ std::chrono::steady_clock::now() };
        m_DirectorStore.SetWallResult(WallResult{ .Subject = request->Subject, .Direction = request->Direction, .Length = request->Length, .Hit = hit,
            .UpHit = upHit, .Stamp = end, .Microseconds = std::chrono::duration<float, std::micro>(end - start).count() });
    }

    auto WallCastService::Cleanup() -> void
    {
        m_SceneStore.Cleanup();
    }
}