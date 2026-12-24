module DevTools.Viewer.Animator.System;
import :StageCast;
import :Scenes;
import :PropPlacing;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Blam.MapModel.Definitions.Type;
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
    using Blam::Map::Reader::State::TagIndexStore;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;
    using Perception::Players::Type::Player;
    using Views::Raycast::Type::RaycastHit;
    using Views::Raycast::Type::RaycastScene;
    using Views::Raycast::Type::SelfExclusion;
    using DevTools::Viewer::Animator::Type::PlaceRequest;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropCandidate;

    using Views::Raycast::System::CastSceneRay;
    using DevTools::Viewer::Wall::System::ArmWallScene;
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::System::Add;
    using Common::Math::System::Cross;
    using Common::Math::System::Normalize;
    using Common::Math::System::Scale;
    using DevTools::Viewer::Animator::Type::k_MaxProps;
    using DevTools::Viewer::Animator::Type::k_PlaceLength;

    // How far to the right of the object its copy goes, in radii, and between which distances in world units.
    constexpr float k_CopyRadii{ 2.0f };
    constexpr float k_MinCopyStep{ 0.3f };
    constexpr float k_MaxCopyStep{ 3.0f };

    // return: Whether something can be copied: it has a body, and is not alive (its materials ask for its owner).
    auto IsCopyable(ObjectKind kind) -> bool
    {
        switch (kind)
        {
        case ObjectKind::Vehicle:
        case ObjectKind::Weapon:
        case ObjectKind::Equipment:
        case ObjectKind::Terminal:
        case ObjectKind::Projectile:
        case ObjectKind::Scenery:
        case ObjectKind::Machine:
        case ObjectKind::Control:
        case ObjectKind::Crate:
            return true;
        default:
            return false;
        }
    }

    // return: The magic of a group of four letters, 0 for any other text.
    auto MagicOf(std::string_view group) -> std::uint32_t
    {
        constexpr std::size_t k_Letters{ 4 };
        if (group.size() != k_Letters) return 0;

        std::uint32_t magic{ 0 };
        for (const char letter : group) magic = magic << 8 | static_cast<std::uint8_t>(letter);
        return magic;
    }

    // return: The tag with a name in the loaded map, or k_NoHandle.
    auto FindTag(const TagIndexStore& store, std::string_view group, std::string_view name) -> std::uint32_t
    {
        const std::uint32_t magic{ MagicOf(group) };
        const auto count{ static_cast<std::int32_t>(store.GetTagsSize()) };
        for (std::int32_t index{ 0 }; magic != 0 && index < count; ++index)
        {
            const auto& tag{ store.GetTag(index) };
            if (tag.TagGroupIndex < 0 || store.GetGroupMagic(tag.TagGroupIndex) != magic || store.GetTagName(index) != name) continue;

            return static_cast<std::uint32_t>(tag.DatumIndexSalt) << 16 | static_cast<std::uint32_t>(index);
        }
        return k_NoHandle;
    }
}

namespace DevTools::Viewer::Animator::System
{
    auto StageCastService::Update(const std::shared_ptr<const Tick>& tick) -> void
    {
        if (!tick) return;

        this->UpdateDefinition(*tick);
        this->UpdateProps();

        m_Store.DropOldPlaceRequest(std::chrono::steady_clock::now());
        const std::optional<PlaceRequest> request{ m_Store.TakePlaceRequest() };
        if (!request) return;
        if (request->IsCopy)
        {
            m_Store.SetNote(this->CopyObject(*request));
            return;
        }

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

    auto StageCastService::UpdateProps() -> void
    {
        for (const Prop& prop : m_Store.CopyScene().Props)
        {
            if (prop.Definition == 0) m_Store.SetPropDefinition(prop.Id, FindTag(m_TagStore, prop.Group, prop.Tag));
        }
    }

    auto StageCastService::CopyObject(const PlaceRequest& request) -> std::string
    {
        const auto table{ m_ObjectStore.Acquire() };
        if (!table) return "not copied, the objects of the match are not read";

        const RaycastScene& scene{ ArmWallScene(m_SceneStore, m_ObjectStore, m_CollidableService) };
        const RaycastHit hit{ CastSceneRay(m_Raycaster, scene, SelfExclusion{}, request.Origin, request.Direction, k_PlaceLength, nullptr) };

        std::vector<PropCandidate> candidates{};
        for (const auto& [handle, object] : *table)
        {
            if (object.ParentHandle != k_NoHandle || !IsCopyable(object.Profile.ObjectKind)) continue;

            candidates.push_back(PropCandidate{ .Handle = handle, .Center = object.BoundingCenter, .Radius = object.BoundingRadius, .HasModel = object.Profile.HasMode });
        }

        const std::uint32_t chosen{ ChooseProp(candidates, request.Origin, request.Direction, hit.Hit ? hit.Distance : k_PlaceLength, hit.Hit ? hit.ObjectHandle : k_NoHandle) };
        const auto found{ table->find(chosen) };
        if (chosen == k_NoHandle || found == table->end()) return "not copied, there is no object where the camera looks";

        const AliveObject& object{ found->second };
        const Vec3 up{ 0.0f, 0.0f, 1.0f };
        const Vec3 right{ Normalize(Cross(request.Direction, up), Vec3{ 1.0f, 0.0f, 0.0f }) };
        const float step{ std::clamp(object.BoundingRadius * k_CopyRadii, k_MinCopyStep, k_MaxCopyStep) };
        const Vec3 forward{ object.Forward };
        const Vec3 left{ Cross(object.Up, forward) };
        const Vec3 turn{ DegreesOf({ .Scale = 1.0f, .Rotation = { forward.X, forward.Y, forward.Z, left.X, left.Y, left.Z, object.Up.X, object.Up.Y, object.Up.Z } }) };
        const std::string name{ object.TagName.substr(object.TagName.find_last_of("\\/") + 1) };
        const std::uint32_t added{ m_Store.AddProp(Prop{ .Name = name, .Tag = object.TagName, .Group = object.FourCC, .Definition = object.DatumIndex,
            .Position = Add(object.WorldOrigin, Scale(right, step)), .Turn = turn }) };
        if (added == 0) return std::format("not copied, the scene has {} objects already or the place of this one did not read", k_MaxProps);

        return std::format("copied {}.{}: press Try it to draw it", object.TagName, object.FourCC);
    }

    auto StageCastService::Cleanup() -> void
    {
        m_Store.Cleanup();
        m_SceneStore.Cleanup();
    }
}