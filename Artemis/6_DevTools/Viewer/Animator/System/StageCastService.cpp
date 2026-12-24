module DevTools.Viewer.Animator.System;
import :StageCast;
import :Scenes;

import Common.Math.Type;
import Blam.Runtime.Object.Type;
import Perception.Players.Type;
import Views.Raycast.Type;
import Views.Raycast.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Wall.System;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Bridge::Codec::Tick::Type::Tick;
    using Perception::Players::Type::Player;
    using Views::Raycast::Type::RaycastHit;
    using Views::Raycast::Type::RaycastScene;
    using Views::Raycast::Type::SelfExclusion;
    using DevTools::Viewer::Animator::Type::PlaceRequest;

    using Views::Raycast::System::CastSceneRay;
    using DevTools::Viewer::Wall::System::ArmWallScene;
}

namespace DevTools::Viewer::Animator::System
{
    auto StageCastService::Update(const std::shared_ptr<const Tick>& tick) -> void
    {
        if (!tick) return;

        this->UpdateDefinition(*tick);

        m_Store.DropOldPlaceRequest(std::chrono::steady_clock::now());
        const std::optional<PlaceRequest> request{ m_Store.TakePlaceRequest() };
        if (!request) return;

        const RaycastScene& scene{ ArmWallScene(m_SceneStore, m_ObjectStore, m_CollidableService) };
        const SelfExclusion none{};
        const std::optional<Vec3> floor{ FindFloor([&](const Vec3& origin, const Vec3& direction, float length) -> std::optional<Vec3>
        {
            const RaycastHit hit{ CastSceneRay(m_Raycaster, scene, none, origin, direction, length, nullptr) };
            return hit.Hit ? std::optional{ hit.Point } : std::nullopt;
        }, *request) };

        if (floor) m_Store.MoveActor(request->Actor, *floor);
        m_Store.SetNote(floor ? "placed" : "not placed, there is no floor where the camera looks");
    }

    auto StageCastService::UpdateDefinition(const Tick& tick) -> void
    {
        if (!tick.Players) return;

        const auto local{ std::ranges::find_if(tick.Players->Rows, [](const Player& player) { return player.LocalIndex == 0; }) };
        if (local == tick.Players->Rows.end()) return;

        const auto table{ m_ObjectStore.Acquire() };
        if (!table) return;

        const auto biped{ table->find(local->BipedHandle) };
        if (biped != table->end()) m_Store.SetDefinition(biped->second.DatumIndex);
    }

    auto StageCastService::Cleanup() -> void
    {
        m_Store.Cleanup();
        m_SceneStore.Cleanup();
    }
}