export module Blam.Runtime.Object.Type:Alive;

import :Profile;
import :Equipment;
import :Vehicle;
import :Weapon;
import :Biped;
import :Crate;
import :Scenery;
import :Projectile;
import :Multiplayer;
import :Placement;

import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Runtime::Object::Type::Profile::Profile;
    using Blam::Runtime::Object::Type::Equipment::Equipment;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Blam::Runtime::Object::Type::Weapon::Weapon;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::Crate::Crate;
    using Blam::Runtime::Object::Type::Scenery::Scenery;
    using Blam::Runtime::Object::Type::Projectile::Projectile;
    using Blam::Runtime::Object::Type::Multiplayer::Multiplayer;
    using Blam::Runtime::Object::Type::Placement::Placement;
}

export namespace Blam::Runtime::Object::Type::Alive
{
    // Data of the kind of the object. Monostate for the kinds without specific data.
    struct Specific : std::variant<std::monostate, Equipment::Equipment, Vehicle::Vehicle, Weapon::Weapon, Biped::Biped, Crate::Crate,
        Scenery::Scenery, Projectile::Projectile>
    {
        using variant::variant;
    };

    struct AliveObject
    {
        std::uint32_t DatumIndex{};

        std::string FourCC{};
        std::string TagName{};
        std::uint16_t HlmtVariant{};

        std::uint32_t Handle{};
        std::uint32_t NextSiblingHandle{};
        std::uint32_t ChildHandle{};
        std::uint32_t ParentHandle{};

        // note: Center of the bounding sphere, world space (offset 0x20). Not the origin of the object (DA0027).
        Vec3 BoundingCenter{};
        // note: object origin (offset 0x44), local to the parent if parented.
        Vec3 Origin{};
        // note: origin resolved to world space through the parent chain.
        // Zone shapes (Top/Bottom) are measured from here, not from BoundingCenter.
        Vec3 WorldOrigin{};
        Vec3 Forward{};
        Vec3 Up{};

        Vec3 LinearVelocity{};
        Vec3 AngularVelocity{};

        float BoundingRadius{};
        float DamageReceived{};

        // Health and shield at full vitality (obje 0x10C and 0x110): what the fractions of Biped::Damages are of.
        float MaxHealth{};
        float MaxShield{};

        // note: The object is inside a phantom volume that pushes it: a lift or a man cannon (obje 0xDC bit 16, DA0261).
        // Set the tick it enters and cleared the tick it leaves. Never set by walking on the solid of the lift.
        bool IsInPhantom{ false };

        ::Profile Profile{};

        // note: Only objects that have the multiplayer block.
        std::optional<::Multiplayer> Multiplayer{};
        // note: Only objects placed by the map variant (obje 0x1C). Holds the Forge settings, Physics included.
        std::optional<::Placement> Placement{};
        Specific Specific{};
    };

    // Live objects, by handle.
    struct ObjectTable : std::unordered_map<std::uint32_t, AliveObject>
    {
        using unordered_map::unordered_map;
    };
}