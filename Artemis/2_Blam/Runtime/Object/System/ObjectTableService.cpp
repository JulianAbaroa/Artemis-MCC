module Blam.Runtime.Object.System;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.ZoneShape.Type;
import Common.Tag.Type;
import Common.Team.Type;
import Blam.MapModel.Definitions.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import Blam.Layout.Snapshot.Type;

namespace
{
    namespace TagName = Common::Tag::Type;
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace MvarOffset = Blam::Layout::Object::Type::Mvar::Offset;

    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Common::ZoneShape::Type::ZoneShapeKind;
    using Common::Team::Type::Team;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;
    using Blam::MapModel::Definitions::Type::Object::ToObjectKind;
    using Blam::Runtime::Object::Type::RawCopy::RawCopy;
    using Blam::Layout::Snapshot::Type::RawObject;
    using Blam::Layout::Snapshot::Type::RawObjectTable;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::Runtime::Object::Type::BoneMatrix::BonesHeader;
    using Blam::Runtime::Object::Type::BoneMatrix::IsBoneMatrixValid;
    using Blam::Runtime::Object::Type::BoneMatrix::Transform;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::Crate::Crate;
    using Blam::Runtime::Object::Type::Equipment::Equipment;
    using Blam::Runtime::Object::Type::Projectile::Projectile;
    using Blam::Runtime::Object::Type::Scenery::Scenery;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Blam::Runtime::Object::Type::Weapon::Weapon;
    using Blam::Runtime::Object::Type::Projectile::ProjectileFlags;
    using Blam::Runtime::Object::Type::Crate::Teleport::Teleport;
    using Blam::Runtime::Object::Type::Crate::Teleport::Allowed;
    using Blam::Runtime::Object::Type::Weapon::WeaponAction;
    using Common::Semantic::Type::ChargeState;
    using Blam::Runtime::Object::Type::Biped::ZoomLevel;
    using Blam::Runtime::Object::Type::Biped::VerticalInput;
    using Blam::Runtime::Object::Type::Biped::GrenadeType;
    using Blam::Runtime::Object::Type::Biped::Damage;
    using Blam::MapModel::Definitions::Type::Object::DamageReportingType;
    using Blam::Runtime::Object::Type::Placement::Placement;
    using Blam::Runtime::Object::Type::Placement::Symmetry;
    using Common::Semantic::Type::Physics;

    using Common::Engine::Type::k_NoTick;
    using Blam::Runtime::Object::Type::Constant::k_PlacementInUseBit;
    using Blam::Runtime::Object::Type::Constant::k_NotPlacedAtStartBit;
    using Blam::Runtime::Object::Type::Constant::k_SymmetryShift;
    using Blam::Runtime::Object::Type::Constant::k_SymmetryMask;
    using Blam::Runtime::Object::Type::Constant::k_GameSpecificBit;
    using Blam::Runtime::Object::Type::Constant::k_FixedBit;
    using Blam::Runtime::Object::Type::Constant::k_InPhantomBit;
    using Blam::Runtime::Object::Type::Constant::k_PhasedBit;
    using Blam::Runtime::Object::Type::Constant::k_DefaultColor;
    using Blam::Runtime::Object::Type::Constant::k_TriggerHeldBit;
    using Blam::Runtime::Object::Type::Constant::k_ZoomedBit;
    using Blam::Runtime::Object::Type::Constant::k_ActionMask;
    using Blam::Runtime::Object::Type::Constant::k_OverheatedMask;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_SaltShift;
    using Common::Engine::Type::k_MaxObjects;
    using Common::Engine::Type::k_MaxPlayers;
    using Blam::Layout::Snapshot::Type::RegionId;
    namespace PlayerOffset = Blam::Layout::Player::Type::Offset;
    using Blam::Layout::Player::Type::Size::k_Base;

    // note: The origin of a parented object is local to its parent, so it is carried
    // through the parent chain. Halo frames are forward, left (up x forward) and up.
    auto ResolveWorldOrigin(const RawObjectTable& raws, const RawObject& datum, int depth = 0) -> Vec3
    {
        const Vec3 local = datum.Read<Vec3>(ObjeOffset::k_Origin);
        const std::uint32_t parentHandle = datum.Read<std::uint32_t>(ObjeOffset::k_ParentHandle);

        if (parentHandle == k_NoHandle || depth >= 8) return local;

        const RawObject* parentFound = raws.Find(parentHandle);
        if (parentFound == nullptr) return local;

        const RawObject& parent = *parentFound;
        const Vec3 parentOrigin = ResolveWorldOrigin(raws, parent, depth + 1);
        const Vec3 forward = parent.Read<Vec3>(ObjeOffset::k_Forward);
        const Vec3 up = parent.Read<Vec3>(ObjeOffset::k_Up);
        const Vec3 left{
            up.Y * forward.Z - up.Z * forward.Y,
            up.Z * forward.X - up.X * forward.Z,
            up.X * forward.Y - up.Y * forward.X };

        return Vec3{
            parentOrigin.X + forward.X * local.X + left.X * local.Y + up.X * local.Z,
            parentOrigin.Y + forward.Y * local.X + left.Y * local.Y + up.Y * local.Z,
            parentOrigin.Z + forward.Z * local.X + left.Z * local.Y + up.Z * local.Z };
    }

    using Blam::Runtime::Object::Type::Constant::k_DamageSectionStride;
    using Blam::Layout::Object::Type::Constant::k_RegionBlockMaxSize;

    using Blam::Layout::Object::Type::Constant::k_MinDatumSize;

    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace UnitOffset = Blam::Layout::Object::Type::Unit::Offset;
    namespace BipdOffset = Blam::Layout::Object::Type::Bipd::Offset;
    namespace WeapOffset = Blam::Layout::Object::Type::Weap::Offset;
    namespace ItemOffset = Blam::Layout::Object::Type::Item::Offset;
    namespace ProjOffset = Blam::Layout::Object::Type::Proj::Offset;
    namespace EqipOffset = Blam::Layout::Object::Type::Eqip::Offset;
    namespace SeatBlock = Blam::Layout::Object::Type::Block::Seat;
    namespace MultiplayerBlock = Blam::Layout::Object::Type::Block::Multiplayer;

    // Fields that are not confirmed in the datum layouts yet. They keep the name they had before the migration.
    constexpr std::size_t k_ProjectileFlags{ ProjOffset::k_Unknown1a8 };
    constexpr std::size_t k_VehicleBoostThrottle{ UnitOffset::k_Unknown53c };
    constexpr std::size_t k_VehicleBoostCooldown{ UnitOffset::k_Unknown544 };

    // Damage slots of a unit and the bytes between two of them.
    constexpr std::size_t k_DamageSlots{ 4 };
    constexpr std::size_t k_DamageSlotStride{ UnitOffset::k_Damage1Tick - UnitOffset::k_Damage0Tick };

    // Weapon slots of a unit, as ActiveWeaponSlot indexes them, and the bytes between two handles.
    constexpr std::uint8_t k_WeaponSlots{ 4 };
    constexpr std::size_t k_WeaponSlotStride{ sizeof(std::uint32_t) };

    // Nodes a model can have. Descriptors above it are not plausible.
    constexpr std::uint32_t k_MaxNodes{ 1024 };
}

namespace Blam::Runtime::Object::System
{
    auto ObjectTableService::AddObject(std::uint32_t handle, std::uint32_t datumIndex, ObjectKind objectKind) -> AliveObject*
    {
        auto tag = m_TagResolverService.ResolveHandle(datumIndex);
        if (!tag.IsValid) return nullptr;

        AliveObject object;
        object.Handle = handle;
        object.DatumIndex = datumIndex;
        object.FourCC = tag.FourCC;
        object.TagName = tag.TagName;

        if (object.FourCC == "" || object.TagName == "") return nullptr;

        Profile profile;
        this->SetProfile(object, profile);
        profile.ObjectKind = objectKind;
        object.Profile = profile;

        // The object that had the slot is gone: the engine reused it under another salt.
        const std::uint32_t occupant{ m_ObjectStore.SlotHandle(handle) };
        if (occupant != k_NoHandle && occupant != handle) this->RemoveObject(occupant);

        // A new object has no clean state to reuse, whatever the slot held before.
        const std::uint32_t slot{ handle & k_HandleIndexMask };
        if (slot < k_MaxObjects) m_RawCopies[slot].Handle = k_NoHandle;

        return &m_ObjectStore.AddRow(handle, object);
    }

    auto ObjectTableService::RemoveObject(std::uint32_t handle) -> void
    {
        m_ObjectStore.RemoveRow(handle);
        m_BoneMatricesStore.Discard(handle);
        m_DamageSectionsStore.Discard(handle);
    }

    auto ObjectTableService::TakeRawCopy(const RawObject& datum) -> bool
    {
        const std::uint32_t slot{ datum.Handle & k_HandleIndexMask };
        if (slot >= k_MaxObjects) return true;

        RawCopy& copy{ m_RawCopies[slot] };
        copy.SeenTick = m_Tick;

        if (copy.Handle == datum.Handle && copy.Bytes.size() == datum.Bytes.size() &&
            (datum.Bytes.empty() || std::memcmp(copy.Bytes.data(), datum.Bytes.data(), datum.Bytes.size()) == 0)) return false;

        copy.Handle = datum.Handle;
        copy.Bytes.assign(datum.Bytes.begin(), datum.Bytes.end());
        return true;
    }

    auto ObjectTableService::SetProfile(AliveObject& object, Profile& profile) -> void
    {
        profile.HasColl = m_TagResolverService.HasColl(object.TagName);
        profile.HasHlmt = m_TagResolverService.HasHlmt(object.TagName);
        profile.HasMode = m_TagResolverService.HasMode(object.TagName);
    }

    auto ObjectTableService::UpdateRows(const Snapshot& snapshot) -> void
    {
        for (const RawObject& datum : snapshot.RawObjects)
        {
            const std::uint32_t handle{ datum.Handle };
            // An index the table cannot hold has no slot: the object is not stored.
            if ((handle & k_HandleIndexMask) >= k_MaxObjects) continue;

            bool isChanged{ false };
            AliveObject* object{ m_ObjectStore.FindRow(handle) };
            if (object == nullptr)
            {
                object = this->AddObject(handle, datum.Read<std::uint32_t>(ObjeOffset::k_TagHandle), ToObjectKind(datum.KindId));
                if (object == nullptr) continue;

                isChanged = true;
            }

            // A clean object keeps its tables. A dirty one starts without them and gets the ones its datum still has.
            if (this->TakeRawCopy(datum))
            {
                m_BoneMatricesStore.Discard(handle);
                m_DamageSectionsStore.Discard(handle);
                this->UpdateObjectData(datum, *object, snapshot.IsLight);
                isChanged = true;
            }

            // The pose frame of a sample tick needs the matrices of the weapons (the flags), which the light ticks before it did not read: a weapon that
            // did not change since then has no table and is read now (DA0432). One that has none in its datum is looked at again on every sample, which is cheap.
            if (snapshot.IsLight && snapshot.IsPoseSample && m_BoneMatricesStore.Get(handle) == nullptr) this->ReadBoneMatrixTable(datum, *object);

            const std::optional<Placement> placement{ this->ReadPlacement(snapshot, datum) };
            if (placement != object->Placement)
            {
                object->Placement = placement;
                isChanged = true;
            }

            const Vec3 worldOrigin{ ResolveWorldOrigin(snapshot.RawObjects, datum) };
            if (std::memcmp(&worldOrigin, &object->WorldOrigin, sizeof(Vec3)) != 0)
            {
                object->WorldOrigin = worldOrigin;
                isChanged = true;
            }

            // The parent moves without the datum of the biped changing, so this one is recomputed too.
            if (Biped* biped{ std::get_if<Biped>(&object->Specific) })
            {
                const std::optional<Vec3> nodeOrigin{ this->ResolveNodeOrigin(snapshot.RawObjects, datum) };
                if (nodeOrigin.has_value() != biped->NodeOrigin.has_value() ||
                    (nodeOrigin && std::memcmp(&*nodeOrigin, &*biped->NodeOrigin, sizeof(Vec3)) != 0))
                {
                    biped->NodeOrigin = nodeOrigin;
                    isChanged = true;
                }
            }

            if (isChanged) m_ObjectStore.MarkChanged(handle);
        }
    }

    auto ObjectTableService::RemoveGoneRows() -> void
    {
        for (const RawCopy& copy : m_RawCopies)
        {
            if (copy.Handle == k_NoHandle || copy.SeenTick == m_Tick) continue;

            if (m_ObjectStore.FindRow(copy.Handle) != nullptr) this->RemoveObject(copy.Handle);
        }
    }

    auto ObjectTableService::UpdateObjectTable(const Snapshot& snapshot) -> void
    {
        if (!snapshot.HasObjectTable) return;

        // note: The audit follows links to objects a light snapshot does not have.
        if (!snapshot.IsLight) this->AuditHandles(snapshot);

        ++m_Tick;
        m_ObjectStore.Edit([&] {
            this->UpdateRows(snapshot);
            this->RemoveGoneRows();
        });

        m_BoneMatricesStore.Prune();
        m_DamageSectionsStore.Prune();

        m_ObjectStore.Publish();
    }

    auto ObjectTableService::UpdateObjectData(const RawObject& datum, AliveObject& object, bool isLight) -> void
    {
        object.NextSiblingHandle = datum.Read<std::uint32_t>(ObjeOffset::k_NextSiblingHandle);
        object.ChildHandle = datum.Read<std::uint32_t>(ObjeOffset::k_ChildHandle);
        object.ParentHandle = datum.Read<std::uint32_t>(ObjeOffset::k_ParentHandle);

        object.BoundingCenter = datum.Read<Vec3>(ObjeOffset::k_BoundingCenter);
        object.Origin = datum.Read<Vec3>(ObjeOffset::k_Origin);
        object.Forward = datum.Read<Vec3>(ObjeOffset::k_Forward);
        object.Up = datum.Read<Vec3>(ObjeOffset::k_Up);
        object.LinearVelocity = datum.Read<Vec3>(ObjeOffset::k_LinearVelocity);
        object.AngularVelocity = datum.Read<Vec3>(ObjeOffset::k_AngularVelocity);

        object.BoundingRadius = datum.Read<float>(ObjeOffset::k_BoundingRadius);
        object.DamageReceived = datum.Read<float>(ObjeOffset::k_DamageReceived);
        object.MaxHealth = datum.Read<float>(ObjeOffset::k_MaxHealth);
        object.MaxShield = datum.Read<float>(ObjeOffset::k_MaxShield);
        object.IsInPhantom = (datum.Read<std::uint32_t>(ObjeOffset::k_ObjectFlags2) & k_InPhantomBit) != 0;

        object.HlmtVariant = datum.Read<std::uint16_t>(ObjeOffset::k_ModelVariant);

        object.Multiplayer = this->ReadMultiplayer(datum);

        // note: The flag pass of a light snapshot reads neither the skeleton nor the damage of a weapon. The skeleton of a pose sample is read in UpdateRows.
        if (!isLight)
        {
            this->ReadBoneMatrixTable(datum, object);
            this->ReadDamageSectionTable(datum, object);
        }

        switch (object.Profile.ObjectKind)
        {
        case ObjectKind::Biped:
        {
            this->UpdateBiped(datum, object);
            break;
        }

        case ObjectKind::Vehicle:
        {
            this->UpdateVehicle(datum, object);
            break;
        }

        case ObjectKind::Weapon:
        {
            this->UpdateWeapon(datum, object);
            break;
        }

        case ObjectKind::Equipment:
        {
            this->UpdateEquipment(datum, object);
            break;
        }

        case ObjectKind::Projectile:
        {
            this->UpdateProjectiles(datum, object);
            break;
        }

        case ObjectKind::Scenery:
        {
            this->UpdateScenery(datum, object);
            break;
        }

        case ObjectKind::Crate:
        {
            this->UpdateCrate(datum, object);
            break;
        }

        default:
            object.Specific = std::monostate{};
            break;
        }
    }

    auto ObjectTableService::ReadMultiplayer(const RawObject& datum) -> std::optional<Multiplayer>
    {
        if (!datum.FindBlock(MultiplayerBlock::k_Descriptor)) return std::nullopt;

        Multiplayer multiplayer{};

        multiplayer.Shape.Radius = datum.ReadBlock<float>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_Radius);
        multiplayer.Shape.Length = datum.ReadBlock<float>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_Length);
        multiplayer.Shape.Top = datum.ReadBlock<float>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_Top);
        multiplayer.Shape.Bottom = datum.ReadBlock<float>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_Bottom);
        multiplayer.Shape.Kind = datum.ReadBlock<ZoneShapeKind>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_ShapeKind);
        multiplayer.Team = datum.ReadBlock<Team>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_Team);

        return multiplayer;
    }

    auto ObjectTableService::ReadPlacement(const Snapshot& snapshot, const RawObject& datum) -> std::optional<Placement>
    {
        const std::uint16_t index = datum.Read<std::uint16_t>(ObjeOffset::k_VariantPlacementIndex);
        if (index == 0xFFFF) return std::nullopt;

        const std::optional<std::uint16_t> flags = snapshot.ReadPlacement<std::uint16_t>(index, MvarOffset::k_PlacementFlags);
        if (!flags || (*flags & k_PlacementInUseBit) == 0) return std::nullopt;

        const std::uint8_t forgeFlags = snapshot.ReadPlacement<std::uint8_t>(index, MvarOffset::k_ForgeFlags).value_or(0);

        Placement placement{};
        placement.Index = index;

        if ((forgeFlags & k_PhasedBit) != 0) placement.Physics = Physics::Phased;
        else if ((forgeFlags & k_FixedBit) != 0) placement.Physics = Physics::Fixed;
        else placement.Physics = Physics::Normal;

        placement.Symmetry = static_cast<Symmetry>((forgeFlags >> k_SymmetryShift) & k_SymmetryMask);
        placement.IsPlacedAtStart = (forgeFlags & k_NotPlacedAtStartBit) == 0;
        placement.IsGameSpecific = (forgeFlags & k_GameSpecificBit) != 0;

        placement.SpawnSequence = snapshot.ReadPlacement<std::int8_t>(index, MvarOffset::k_SpawnSequence).value_or(0);
        placement.SpawnTime = snapshot.ReadPlacement<std::uint8_t>(index, MvarOffset::k_SpawnTime).value_or(0);
        placement.Color = snapshot.ReadPlacement<std::uint8_t>(index, MvarOffset::k_Color).value_or(k_DefaultColor);

        return placement;
    }

    auto ObjectTableService::ResolveBonesHeader(const RawObject& datum) -> std::optional<BonesHeader>
    {
        const std::uint16_t size = datum.Read<std::uint16_t>(ObjeOffset::k_NodeMatricesSize);
        const std::uint16_t offset = datum.Read<std::uint16_t>(ObjeOffset::k_NodeMatricesOffset);

        if (offset == 0xFFFF || offset < k_MinDatumSize) return std::nullopt;
        if (size == 0 || size % sizeof(BoneMatrix) != 0) return std::nullopt;

        const std::uint32_t nodeCount = static_cast<std::uint32_t>(size / sizeof(BoneMatrix));
        if (nodeCount >= k_MaxNodes) return std::nullopt;

        BonesHeader header{};
        header.Offset = offset;
        header.NodeCount = nodeCount;

        return header;
    }

    auto ObjectTableService::ResolveNodeOrigin(const RawObjectTable& raws, const RawObject& datum) -> std::optional<Vec3>
    {
        const std::uint32_t parentHandle{ datum.Read<std::uint32_t>(ObjeOffset::k_ParentHandle) };
        const RawObject* parent{ parentHandle == k_NoHandle ? nullptr : raws.Find(parentHandle) };
        if (parent == nullptr) return std::nullopt;

        const std::optional<BonesHeader> header{ this->ResolveBonesHeader(*parent) };
        const std::int8_t node{ datum.Read<std::int8_t>(ObjeOffset::k_ParentNodeIndex) };
        if (!header || node < 0 || static_cast<std::uint32_t>(node) >= header->NodeCount) return std::nullopt;

        BoneMatrix matrix{};
        if (!parent->ReadRaw(header->Offset + (static_cast<std::size_t>(node) * sizeof(BoneMatrix)), &matrix, sizeof(BoneMatrix))) return std::nullopt;
        if (!IsBoneMatrixValid(matrix)) return std::nullopt;

        const Vec3 local{ datum.Read<Vec3>(ObjeOffset::k_Origin) };
        return Transform(matrix, local.X, local.Y, local.Z);
    }

    auto ObjectTableService::ReadBoneMatrixTable(const RawObject& datum, AliveObject& object) -> void
    {
        const std::optional<BonesHeader> header = this->ResolveBonesHeader(datum);
        if (!header) return;

        const std::uintptr_t offset = header->Offset;
        const std::size_t nodeCount = header->NodeCount;

        if (nodeCount == 0) return;

        // The matrices are read straight into the buffer the store kept from the last tick.
        BoneMatrixTable& table = m_BoneMatricesStore.Write(object.Handle);
        table.Matrices.resize(nodeCount);

        const std::size_t bytes = nodeCount * sizeof(BoneMatrix);
        if (!datum.ReadRaw(offset, table.Matrices.data(), bytes)) m_BoneMatricesStore.Discard(object.Handle);
    }

    auto ObjectTableService::ReadDamageSectionTable(const RawObject& datum, AliveObject& object) -> void
    {
        // The table is filled in the buffers the store kept from the last tick.
        DamageSectionTable& table = m_DamageSectionsStore.Write(object.Handle);

        this->ReadDamageSections(datum, table);
        this->ReadRegionBlock(datum, table);

        if (table.Sections.empty() && table.Regions.Bytes.empty()) m_DamageSectionsStore.Discard(object.Handle);
    }

    auto ObjectTableService::ReadDamageSections(const RawObject& datum, DamageSectionTable& table) -> void
    {
        const std::uint16_t regionsSize = datum.Read<std::uint16_t>(ObjeOffset::k_DamageSectionsSize);
        const std::uint16_t regionsOffsetRaw = datum.Read<std::uint16_t>(ObjeOffset::k_DamageSectionsOffset);

        if (regionsOffsetRaw == 0xFFFF) return;
        const std::uint16_t count = regionsSize / k_DamageSectionStride;
        if (count == 0 || count >= 256) return;

        // count < 256, so the raw sections fit in this array and need no vector.
        std::array<DamageSection, 256> raw{};
        if (!datum.ReadRaw(regionsOffsetRaw, raw.data(), count * sizeof(DamageSection))) return;

        table.Sections.resize(count);

        for (std::uint16_t section = 0; section < count; ++section)
        {
            table.Sections[section].DamageLevelMask = raw[section].DamageLevelMask;

            table.Sections[section].Vitality = raw[section].Vitality;
        }
    }

    auto ObjectTableService::ReadRegionBlock(const RawObject& datum, DamageSectionTable& table) -> void
    {
        const std::uint16_t size = datum.Read<std::uint16_t>(ObjeOffset::k_RegionStateSize);
        const std::uint16_t offset = datum.Read<std::uint16_t>(ObjeOffset::k_RegionStateOffset);

        if (offset == 0xFFFF || size == 0 || size > k_RegionBlockMaxSize) return;

        table.Regions.Bytes.resize(size);
        if (!datum.ReadRaw(offset, table.Regions.Bytes.data(), size))
        {
            table.Regions.Bytes.clear();
            return;
        }

        table.Regions.Size = size;
        table.Regions.Offset = offset;
    }

    auto ObjectTableService::UpdateBiped(const RawObject& datum, AliveObject& object) -> void
    {
        Biped biped{};

        biped.TicksAlive = datum.Read<std::uint32_t>(UnitOffset::k_TicksAlive);
        biped.Aim = datum.Read<Vec3>(UnitOffset::k_CurrentAim);

        biped.MovementInput = datum.Read<Vec2>(UnitOffset::k_Throttle);
        // note: The two bytes the repo read before are the low bytes of the control flags.
        const std::uint64_t controlFlags = datum.Read<std::uint64_t>(UnitOffset::k_ControlFlags);
        biped.VerticalInput = static_cast<VerticalInput>(controlFlags & 0xFF);
        biped.CrouchFraction = datum.Read<float>(UnitOffset::k_CrouchFraction);
        biped.IsAbilityActive = static_cast<std::uint8_t>((controlFlags >> 8) & 0xFF);
        biped.ZoomLevel = datum.Read<ZoomLevel>(UnitOffset::k_ZoomLevel);

        biped.SurfaceNormal = datum.Read<Vec3>(BipdOffset::k_SurfaceNormal);
        biped.GroundObjectHandle = datum.Read<std::uint32_t>(BipdOffset::k_GroundObjectHandle);
        biped.ContactMaterial = datum.Read<std::uint16_t>(BipdOffset::k_ContactMaterial);
        biped.OnStructure = datum.Read<std::uint8_t>(BipdOffset::k_OnStructure) != 0;

        biped.PrimaryWeaponHandle = datum.Read<std::uint32_t>(UnitOffset::k_PrimaryWeaponHandle);
        biped.SecondaryWeaponHandle = datum.Read<std::uint32_t>(UnitOffset::k_SecondaryWeaponHandle);

        // note: The slot reads 0xFF in a vehicle, where the engine hides the weapons.
        const std::uint8_t slot{ datum.Read<std::uint8_t>(UnitOffset::k_ActiveWeaponSlot) };
        biped.EquippedWeaponHandle = slot < k_WeaponSlots
            ? datum.Read<std::uint32_t>(UnitOffset::k_PrimaryWeaponHandle + (slot * k_WeaponSlotStride))
            : k_NoHandle;

        biped.ArmorAbilityHandle = datum.Read<std::uint32_t>(UnitOffset::k_ArmorAbilityHandle);

        biped.SelectedGrenade = datum.Read<GrenadeType>(UnitOffset::k_SelectedGrenadeType);
        biped.FragGrenades = datum.Read<std::uint8_t>(UnitOffset::k_FragGrenadeCount);
        biped.PlasmaGrenades = datum.Read<std::uint8_t>(UnitOffset::k_PlasmaGrenadeCount);

        biped.SeatIndex = datum.Read<std::int16_t>(UnitOffset::k_ParentSeatIndex);

        for (std::size_t i{ 0 }; i < k_DamageSlots; ++i)
        {
            const std::size_t slotOffset{ i * k_DamageSlotStride };

            const std::uint32_t tick{ datum.Read<std::uint32_t>(UnitOffset::k_Damage0Tick + slotOffset) };
            if (tick == k_NoTick) continue;

            biped.Damages.push_back(Damage{
                .Tick = tick,
                .Health = datum.Read<float>(UnitOffset::k_Damage0Health + slotOffset),
                .Shield = datum.Read<float>(UnitOffset::k_Damage0Shield + slotOffset),
                .BipedHandle = datum.Read<std::uint32_t>(UnitOffset::k_Damage0BipedHandle + slotOffset),
                .PlayerHandle = datum.Read<std::uint32_t>(UnitOffset::k_Damage0PlayerHandle + slotOffset),
                .ReportingType = static_cast<DamageReportingType>(datum.Read<std::uint16_t>(UnitOffset::k_Damage0ReportingType + slotOffset)),
            });
        }

        biped.LastDamageTick = datum.Read<std::uint32_t>(UnitOffset::k_LastDamageTick);

        // note: The game clock of a biped (obje 0xD8) is the current tick on every update, so it needs no global.
        const std::uint32_t gameTick{ datum.Read<std::uint32_t>(ObjeOffset::k_LastUpdateTick) };
        if (biped.LastDamageTick != k_NoTick && gameTick >= biped.LastDamageTick)
        {
            biped.TicksSinceDamage = gameTick - biped.LastDamageTick;
        }

        object.Specific = biped;
    }

    auto ObjectTableService::UpdateVehicle(const RawObject& datum, AliveObject& object) -> void
    {
        Vehicle vehicle{};

        vehicle.Kind = Blam::Runtime::Object::Type::Vehicle::ResolveVehicleType(object.TagName);
        vehicle.SeatLayout = Blam::Runtime::Object::Type::Vehicle::GetSeatLayout(vehicle.Kind);

        if (const auto seats = datum.FindBlock(SeatBlock::k_Descriptor))
        {
            const std::size_t seatCount = seats->Size / SeatBlock::k_ElementSize;

            vehicle.SeatAvailability.reserve(seatCount);
            for (std::size_t seat{ 0 }; seat < seatCount; ++seat)
            {
                vehicle.SeatAvailability.push_back(datum.ReadBlock<float>(
                    SeatBlock::k_Descriptor, (seat * SeatBlock::k_ElementSize) + SeatBlock::k_Target));
            }
        }

        if (TagName::Vehicle::HasBoost(object.TagName))
        {
            vehicle.BoostThrottle = datum.Read<float>(k_VehicleBoostThrottle);
            vehicle.BoostEnergy = datum.Read<float>(UnitOffset::k_BoostValue);
            vehicle.BoostCooldown = datum.Read<float>(k_VehicleBoostCooldown);
        }

        object.Specific = vehicle;
    }

    auto ObjectTableService::UpdateWeapon(const RawObject& datum, AliveObject& object) -> void
    {
        Weapon weapon{};

        weapon.TotalHeat = datum.Read<float>(WeapOffset::k_TotalHeat);
        weapon.TotalEnergy = 1.0f - datum.Read<float>(WeapOffset::k_TotalEnergy);
        weapon.IsOverheated = (datum.Read<std::uint16_t>(WeapOffset::k_WeaponFlags) & k_OverheatedMask) != 0;
        weapon.Magazines[0].Reserve = datum.Read<std::uint16_t>(WeapOffset::k_Magazine0TotalAmmo);
        weapon.Magazines[0].Loaded = datum.Read<std::uint16_t>(WeapOffset::k_Magazine0CurrentAmmo);
        weapon.Magazines[1].Reserve = datum.Read<std::uint16_t>(WeapOffset::k_Magazine1TotalAmmo);
        weapon.Magazines[1].Loaded = datum.Read<std::uint16_t>(WeapOffset::k_Magazine1CurrentAmmo);

        const std::uint8_t actionByte = static_cast<std::uint8_t>(datum.Read<std::uint16_t>(WeapOffset::k_InputMask));
        weapon.IsTriggerHeld = (actionByte & k_TriggerHeldBit) != 0;
        weapon.IsZoomed = (actionByte & k_ZoomedBit) != 0;
        weapon.Action = static_cast<WeaponAction>(actionByte & k_ActionMask);

        weapon.BusyTimer = datum.Read<std::uint16_t>(WeapOffset::k_BusyTimer);
        weapon.Magazine0ReloadState = datum.Read<std::uint16_t>(WeapOffset::k_Magazine0ReloadState);
        weapon.ChargeState = datum.Read<ChargeState>(WeapOffset::k_Trigger0ChargeState);

        weapon.IsTracking = datum.Read<std::uint8_t>(WeapOffset::k_IsTracking);
        weapon.TrackedObject = datum.Read<std::uint32_t>(WeapOffset::k_TrackedObjectHandle);
        weapon.TrackingState = datum.Read<std::uint32_t>(WeapOffset::k_TrackingState);
        weapon.HolderUnit = datum.Read<std::uint32_t>(ItemOffset::k_HolderUnit);

        object.Specific = weapon;
    }

    auto ObjectTableService::UpdateEquipment(const RawObject& datum, AliveObject& object) -> void
    {
        Equipment equipment{};

        equipment.Energy = datum.Read<float>(EqipOffset::k_Energy);
        equipment.IsActive = datum.Read<std::uint32_t>(EqipOffset::k_ActivationTick) != k_NoTick;

        object.Specific = equipment;
    }

    auto ObjectTableService::UpdateProjectiles(const RawObject& datum, AliveObject& object) -> void
    {
        Projectile projectile{};

        projectile.Flags = datum.Read<ProjectileFlags>(k_ProjectileFlags);
        projectile.OwnerPlayer = datum.Read<std::uint32_t>(ObjeOffset::k_OwnerPlayerHandle);
        projectile.OwnerBiped = datum.Read<std::uint32_t>(ObjeOffset::k_OwnerBipedHandle);
        projectile.ShooterRoot = datum.Read<std::uint32_t>(ProjOffset::k_ShooterRootHandle);
        projectile.ParentNode = datum.Read<std::int8_t>(ObjeOffset::k_ParentNodeIndex);

        object.Specific = projectile;
    }

    auto ObjectTableService::UpdateCrate(const RawObject& datum, AliveObject& object) -> void
    {
        Crate crate{};

        if (Common::Tag::Type::Teleport::IsTeleport(object.TagName))
        {
            Teleport teleport{};

            if (object.Multiplayer) teleport.ZoneShape = object.Multiplayer->Shape;
            teleport.Channel = datum.ReadBlock<std::uint8_t>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_Channel);
            teleport.Allowed = datum.ReadBlock<Allowed>(MultiplayerBlock::k_Descriptor, MultiplayerBlock::k_Allowed);

            crate.Teleport = teleport;
        }

        object.Specific = crate;
    }

    auto ObjectTableService::UpdateScenery(const RawObject& datum, AliveObject& object) -> void
    {
        Scenery scenery{};

        object.Specific = scenery;
    }

    auto ObjectTableService::GetHandleAudit() const -> const HandleAudit&
    {
        return m_HandleAudit;
    }

    auto ObjectTableService::AuditHandles(const Snapshot& snapshot) -> void
    {
        // Salt of the live object in each slot, 0 for a free one (the capture skips the entries with salt 0).
        std::array<std::uint16_t, k_MaxObjects> salts{};
        for (const RawObject& datum : snapshot.RawObjects)
        {
            const std::uint32_t handle{ datum.Handle };
            const std::uint32_t index{ handle & k_HandleIndexMask };
            if (index < salts.size()) salts[index] = static_cast<std::uint16_t>(handle >> k_SaltShift);
        }

        HandleAudit audit{};
        const auto count{ [&](std::uint32_t handle) {
            // Both values mean "no object": the engine writes -1, and the player table and the unit weapon slots keep 0 before there is one.
            if (handle == k_NoHandle || handle == 0) return;

            ++audit.Checked;

            const std::uint32_t index{ handle & k_HandleIndexMask };
            const std::uint16_t salt{ static_cast<std::uint16_t>(handle >> k_SaltShift) };
            if (salt == 0) ++audit.ZeroSalt;

            if (index >= salts.size() || salts[index] == 0) ++audit.Free;
            else if (salts[index] == salt) ++audit.Matching;
            else ++audit.Stale;
        } };

        for (const RawObject& datum : snapshot.RawObjects)
        {
            count(datum.Read<std::uint32_t>(ObjeOffset::k_ParentHandle));
            count(datum.Read<std::uint32_t>(ObjeOffset::k_ChildHandle));
            count(datum.Read<std::uint32_t>(ObjeOffset::k_NextSiblingHandle));

            switch (ToObjectKind(datum.KindId))
            {
            case ObjectKind::Biped:
            case ObjectKind::Vehicle:
                // note: Bipeds and vehicles are units (their component starts at 0x9D8 after the unit one), so the weapon slots are at the
                // same offsets. The bipd ground object field is left out: it holds 1, 2 and 3 (not handles, salt 0) in some ticks of
                // cgb_displace_1min.
                for (std::uint8_t slot{ 0 }; slot < k_WeaponSlots; ++slot)
                {
                    count(datum.Read<std::uint32_t>(UnitOffset::k_PrimaryWeaponHandle + (slot * k_WeaponSlotStride)));
                }
                break;

            case ObjectKind::Projectile:
                count(datum.Read<std::uint32_t>(ObjeOffset::k_OwnerBipedHandle));
                count(datum.Read<std::uint32_t>(ProjOffset::k_ShooterRootHandle));
                break;

            default:
                break;
            }
        }

        // The object handles of the player table: the bipeds the player controls and controlled, the weapons and the objective.
        if (snapshot.IsCaptured(RegionId::PlayerArray))
        {
            for (std::size_t index{ 0 }; index < k_MaxPlayers; ++index)
            {
                const std::size_t entry{ index * k_Base };
                if (snapshot.Read<std::uint16_t>(RegionId::PlayerArray, entry + PlayerOffset::k_Handle) == 0) continue;

                for (const std::uintptr_t field : { PlayerOffset::k_AliveBipedHandle, PlayerOffset::k_DeadBipedHandle,
                    PlayerOffset::k_CurrentBipedHandle, PlayerOffset::k_PrimaryWeaponHandle, PlayerOffset::k_SecondaryWeaponHandle,
                    PlayerOffset::k_ObjectiveHandle })
                {
                    count(snapshot.Read<std::uint32_t>(RegionId::PlayerArray, entry + field));
                }
            }
        }

        m_HandleAudit = audit;

        if (audit.ZeroSalt > 0 && m_ReportedEpoch != snapshot.TeardownEpoch)
        {
            m_ReportedEpoch = snapshot.TeardownEpoch;
            m_Log.Message("[ObjectTableService] WARNING: {} object links have salt 0, which no live object has.", audit.ZeroSalt);
        }
    }

    auto ObjectTableService::Cleanup() -> void
    {
        m_ObjectStore.Cleanup();
        // m_HandleAudit and m_ReportedEpoch are written by the AI thread only: the next map's first tick replaces them.

        m_Log.Message("[ObjectTableService] INFO: Cleanup completed.");
    }
}