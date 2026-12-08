module DevTools.Viewer.Wall.System;

import Perception.Players.Type;
import Views.Raycast.System;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using Blam::MapModel::World::System::Raycaster;
    using Views::Raycast::Type::PlayerExclusions;
    using Views::Raycast::Type::RaycastHit;
    using Views::Raycast::Type::RaycastScene;
    using Views::Raycast::Type::SelfExclusion;
    using DevTools::Viewer::Director::Type::WallRequest;
    using DevTools::Viewer::Director::Type::WallResult;

    using DevTools::Viewer::Director::Type::k_FollowWallRequestSeconds;
}

namespace DevTools::Viewer::Wall::System
{
    auto CastWallRequest(const Raycaster& raycaster, const RaycastScene& scene, const SelfExclusion& exclusion, const WallRequest& request) -> std::optional<float>
    {
        const RaycastHit hit{ Views::Raycast::System::CastSceneRay(raycaster, scene, exclusion, request.Origin, request.Direction, request.Length, nullptr) };
        return hit.Hit ? std::optional<float>{ hit.Distance } : std::nullopt;
    }

    auto WallCastService::Update(const std::shared_ptr<const Tick>& tick) -> void
    {
        const std::optional<WallRequest> request{ m_DirectorStore.GetWallRequest() };
        const auto start{ std::chrono::steady_clock::now() };

        if (!request || !tick || !tick->Players || !tick->Entities || !tick->ObjectGraph) return;
        if (std::chrono::duration<double>(start - request->Stamp).count() > k_FollowWallRequestSeconds) return;

        const auto row{ tick->Players->Index.find(request->Player) };
        if (row == tick->Players->Index.end()) return;

        Views::Raycast::System::PrepareScene(m_SceneStore.Scene(), m_SceneStore.Parts(), m_CollidableService, m_ObjectStore);
        const PlayerExclusions exclusions{ Views::Raycast::System::BuildGraphExclusions(*tick->Players, *tick->Entities, *tick->ObjectGraph) };
        if (row->second >= exclusions.size()) return;

        const std::optional<float> hit{ CastWallRequest(m_Raycaster, m_SceneStore.Scene(), exclusions[row->second], *request) };

        const auto end{ std::chrono::steady_clock::now() };
        m_DirectorStore.SetWallResult(WallResult{ .Player = request->Player, .Direction = request->Direction, .Length = request->Length, .Hit = hit,
            .Stamp = end, .Microseconds = std::chrono::duration<float, std::micro>(end - start).count() });
    }

    auto WallCastService::Cleanup() -> void
    {
        m_SceneStore.Cleanup();
    }
}