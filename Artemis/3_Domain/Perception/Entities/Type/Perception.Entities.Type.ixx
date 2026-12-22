export module Perception.Entities.Type;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.MapModel.Definitions.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::Function;
    using Common::Semantic::Type::Group;
    using Common::Semantic::Type::Lifecycle;
    using Common::Semantic::Type::Binding;
    using Common::Semantic::Type::Physics;
    using Common::Semantic::Type::Capability;
    using Common::Team::Type::Team;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;

    using Common::Engine::Type::k_NoHandle;
}

export namespace Perception::Entities::Type
{
    // One live object with its meaning: classification, state, team, pose and capabilities (DA0019).
    // note: FirstSeenTick waits for a global game tick (A8, DA0082) and OwnerPlayer for the owners of projectiles and bubbles (A3, Q48).
    struct Entity
    {
        std::uint32_t Handle{};

        ::ObjectKind Kind{ ::ObjectKind::Invalid };
        ::Function Function{ ::Function::Unknown };

        // Value of the subtype enum of the function (Subtype::<Function>). 0 is None.
        std::uint8_t Subtype{};
        ::Group Group{ ::Group::Unknown };

        // Dead when the first damage section has no vitality left (DA0085). Objects without vitality are always Active.
        ::Lifecycle Lifecycle{ ::Lifecycle::Active };

        // Link to the parent and the parent handle, or 0xFFFFFFFF when Free.
        ::Binding Binding{ ::Binding::Free };
        std::uint32_t BoundTo{ k_NoHandle };
        std::uint32_t ParentHandle{ k_NoHandle };

        // From the multiplayer block of the object only (DA0054). Neutral without it.
        // note: A biped takes the team of its player from the player table, or Neutral without a player (DA0094).
        ::Team Team{ ::Team::Neutral };

        // Forge physics of the placement (DA0079). None without placement.
        ::Physics Physics{ ::Physics::None };

        Capability Capabilities{ Capability::None };

        Vec3 BoundingCenter{};
        float BoundingRadius{};
        Vec3 WorldOrigin{};
        Vec3 Forward{};
        Vec3 Up{};
        Vec3 LinearVelocity{};
        Vec3 AngularVelocity{};

        // Vitality of the first damage section, from 0 to 1 (VitalityDetails, DA0085).
        // note: Only objects with HasVitality and damage sections in the datum.
        std::optional<float> Vitality{};
    };

    // Every live object as an entity, sorted by handle.
    struct Entities
    {
        std::vector<Entity> Rows{};

        // return: The entity of the handle, or null if it is not live.
        // note: Binary search, so Rows must stay sorted by handle.
        auto Find(std::uint32_t handle) const -> const Entity*
        {
            const auto it{ std::ranges::lower_bound(Rows, handle, {}, &Entity::Handle) };
            return (it == Rows.end() || it->Handle != handle) ? nullptr : &*it;
        }
    };
}