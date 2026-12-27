module Blam.Runtime.Pose.System;

import Common.Engine.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Semantic::Type::Physics;
    using Common::Team::Type::Team;

    using Blam::Layout::Pose::Type::PoseAppearance;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Snapshot::Type::BlockRange;
    using Blam::Layout::Snapshot::Type::RawObject;
    using Blam::Layout::Snapshot::Type::RegionId;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::Layout::Snapshot::Type::k_PoseChainDepth;
    using Blam::Runtime::Game::Type::Alive::AliveGame;
    using Blam::Runtime::Object::State::BoneMatricesStore;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Alive::ObjectTable;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Blam::Runtime::Object::Type::BoneMatrix::BoneMatrixTable;
    using Blam::Runtime::Object::Type::Crate::Crate;
    using Blam::Runtime::Object::Type::Equipment::Equipment;
    using Blam::Runtime::Object::Type::Projectile::Projectile;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Blam::Runtime::Object::Type::Weapon::Weapon;
    using Blam::Runtime::Player::Type::Alive::AlivePlayer;
    using Blam::Runtime::Player::Type::Alive::PlayerTable;

    using Blam::Layout::Object::Type::Constant::k_GameGlobalsMapVariant;
    using Blam::Layout::Object::Type::Constant::k_GameModeMultiplayer;
    using Blam::Layout::Object::Type::Constant::k_GameModeTypeOffset;
    using Blam::Layout::Object::Type::Constant::k_HiddenBit;
    using Blam::Layout::Object::Type::Constant::k_MapVariantSize;
    using Blam::Layout::Object::Type::Constant::k_ObjectFlagsOffset;
    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_MaxObjects;
    using Common::Engine::Type::k_NoHandle;
    using Blam::Layout::Object::Type::Constant::k_RegionBlockMaxSize;

    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;

    constexpr std::uint8_t k_NoTeam{ static_cast<std::uint8_t>(Team::Neutral) };

    // return: The bytes of a variable block of the datum, empty when the object has not got it or it is larger than a pose keeps.
    auto CopyBlock(const RawObject& raw, std::size_t descriptorOffset) -> std::vector<std::uint8_t>
    {
        const std::optional<BlockRange> block{ raw.FindBlock(descriptorOffset) };
        if (!block || block->Size > k_RegionBlockMaxSize) return {};

        const std::span<const std::uint8_t> bytes{ raw.Bytes.subspan(block->Offset, block->Size) };
        return std::vector<std::uint8_t>{ bytes.begin(), bytes.end() };
    }

    // Builds the objects of one frame in order, each handle once.
    class FrameBuilder
    {
    public:
        FrameBuilder(const Snapshot& snapshot, const ObjectTable& objects, const BoneMatricesStore& bones, const AliveGame& game, bool isFilm,
            PoseFrame& frame) : m_Snapshot(snapshot), m_Objects(objects), m_Bones(bones), m_IsFilm(isFilm), m_Frame(frame)
        {
            for (const auto& element : game.MegaloObjects)
            {
                const AliveObject* object{ this->Find(element.ObjectHandle) };
                if (object != nullptr && std::holds_alternative<Weapon>(object->Specific)) m_WorldHandles.insert(element.ObjectHandle);
            }
        }

        // return: The live object of the handle, or null (no handle, not in the table, or the slot has another salt).
        auto Find(std::uint32_t handle) const -> const AliveObject*
        {
            if (handle == k_NoHandle) return nullptr;

            const auto found{ m_Objects.find(handle) };
            return found == m_Objects.end() ? nullptr : &found->second;
        }

        auto AddPlayer(const AlivePlayer& player) -> void
        {
            const AliveObject* biped{ this->Find(player.AliveBipedHandle) };
            if (biped == nullptr || m_Emitted.contains(biped->Handle)) return;

            const std::uint8_t team{ static_cast<std::uint8_t>(player.Team) };
            this->Add(*biped, PoseRole::Biped, player.Handle, team);

            const AliveObject* parent{ this->Find(biped->ParentHandle) };
            if (parent != nullptr && m_IsFilm) m_Roots.insert(this->RootOf(*parent));
            else if (parent != nullptr && !m_Emitted.contains(parent->Handle)) this->Add(*parent, PoseRole::Parent, player.Handle, team);

            this->AddChildren(biped->ChildHandle, PoseRole::Child, player.Handle, team, 1, std::get_if<Biped>(&biped->Specific));
        }

        // Adds the flags by handle.
        auto AddWorld() -> void
        {
            std::vector<std::uint32_t> handles{ m_WorldHandles.begin(), m_WorldHandles.end() };
            std::ranges::sort(handles);

            for (const std::uint32_t handle : handles)
            {
                const AliveObject* object{ this->Find(handle) };
                if (object == nullptr || m_Emitted.contains(handle)) continue;

                const Team team{ object->Multiplayer ? object->Multiplayer->Team : Team::Neutral };
                this->Add(*object, PoseRole::World, k_NoHandle, static_cast<std::uint8_t>(team));
                if (m_IsFilm) this->AddChildren(object->ChildHandle, PoseRole::World, k_NoHandle, k_NoTeam, 1, nullptr);
            }
        }

        // Adds the trees of what the players hang from and of the loose objects, by the handle of their root. After every player and the flags, which are
        // left out of the trees.
        auto AddTrees() -> void
        {
            for (const auto& [handle, object] : m_Objects)
            {
                if (Blam::Runtime::Pose::System::IsLoose(object)) m_Roots.insert(this->RootOf(object));
            }

            std::vector<std::uint32_t> handles{ m_Roots.begin(), m_Roots.end() };
            std::ranges::sort(handles);

            for (const std::uint32_t handle : handles) this->AddTree(handle);

            // A chain of siblings ends at one the table has not got, and what comes after it is not reached from its root.
            handles.clear();
            for (const auto& [handle, object] : m_Objects)
            {
                if (Blam::Runtime::Pose::System::IsLoose(object) && !m_Emitted.contains(handle)) handles.push_back(handle);
            }
            std::ranges::sort(handles);
            for (const std::uint32_t handle : handles) this->AddTree(handle);
        }

    private:
        // Adds the object and the chain of its children as World, if the object is live and not in the frame yet.
        auto AddTree(std::uint32_t handle) -> void
        {
            const AliveObject* root{ this->Find(handle) };
            if (root == nullptr || m_Emitted.contains(handle)) return;

            this->Add(*root, PoseRole::World, k_NoHandle, k_NoTeam);
            this->AddChildren(root->ChildHandle, PoseRole::World, k_NoHandle, k_NoTeam, 1, nullptr);
        }

        // return: The handle of the highest loose object of the chain of parents, counting the object: what a turret is mounted on is not in its tree when it
        // belongs to the map (a Fixed crate). The top of the chain when none is loose.
        auto RootOf(const AliveObject& object) const -> std::uint32_t
        {
            const AliveObject* top{ &object };
            const AliveObject* loose{ nullptr };
            for (std::size_t depth{ 0 }; depth < k_PoseChainDepth; ++depth)
            {
                if (Blam::Runtime::Pose::System::IsLoose(*top)) loose = top;

                const AliveObject* parent{ this->Find(top->ParentHandle) };
                if (parent == nullptr) break;

                top = parent;
            }
            return loose != nullptr ? loose->Handle : top->Handle;
        }

        // Adds the chain of siblings that starts at the handle, each one followed by its own children.
        auto AddChildren(std::uint32_t first, PoseRole role, std::uint32_t owner, std::uint8_t team, std::size_t depth, const Biped* holder) -> void
        {
            if (depth > k_PoseChainDepth) return;

            std::uint32_t handle{ first };
            for (std::uint32_t visited{ 0 }; visited < k_MaxObjects; ++visited)
            {
                const AliveObject* child{ this->Find(handle) };
                if (child == nullptr) return;

                if (!m_Emitted.contains(handle) && !m_WorldHandles.contains(handle))
                {
                    // note: A biped the table has not decoded (no Biped in its row) leaves the part Unknown.
                    const PosePart part{ holder != nullptr ? Blam::Runtime::Pose::System::ChoosePart(handle, *holder) : PosePart::Unknown };
                    this->Add(*child, role, owner, team, part);
                    this->AddChildren(child->ChildHandle, role, owner, team, depth + 1, holder);
                }

                handle = child->NextSiblingHandle;
            }
        }

        auto Add(const AliveObject& object, PoseRole role, std::uint32_t owner, std::uint8_t team, PosePart part = PosePart::Unknown) -> void
        {
            m_Emitted.insert(object.Handle);

            const BoneMatrixTable* table{ m_Bones.Get(object.Handle) };
            if (table == nullptr || table->Matrices.empty()) return;

            PoseObject pose{
                .Handle = object.Handle,
                .OwnerPlayer = owner,
                .ParentHandle = object.ParentHandle,
                .Role = role,
                .Part = part,
                .Team = team,
                .DefinitionIndex = object.DatumIndex,
                .Nodes = table->Matrices };

            const RawObject* raw{ m_Snapshot.RawObjects.Find(object.Handle) };
            if (raw != nullptr)
            {
                pose.IsHidden = (raw->Read<std::uint32_t>(k_ObjectFlagsOffset) & k_HiddenBit) != 0;
                pose.Appearance = PoseAppearance{ .Colors = CopyBlock(*raw, ObjeOffset::k_Block188Size), .Regions = CopyBlock(*raw, ObjeOffset::k_RegionStateSize) };
            }

            m_Frame.Objects.push_back(std::move(pose));
        }

        const Snapshot& m_Snapshot;
        const ObjectTable& m_Objects;
        const BoneMatricesStore& m_Bones;
        bool m_IsFilm{};
        PoseFrame& m_Frame;
        std::unordered_set<std::uint32_t> m_WorldHandles{};
        std::unordered_set<std::uint32_t> m_Roots{};
        std::unordered_set<std::uint32_t> m_Emitted{};
    };
}

namespace Blam::Runtime::Pose::System
{
    auto IsLoose(const AliveObject& object) -> bool
    {
        if (std::holds_alternative<Crate>(object.Specific))
        {
            return !object.Placement || (object.Placement->Physics != Physics::Fixed && object.Placement->Physics != Physics::Phased);
        }

        return std::holds_alternative<Vehicle>(object.Specific) || std::holds_alternative<Weapon>(object.Specific) ||
            std::holds_alternative<Equipment>(object.Specific) || std::holds_alternative<Biped>(object.Specific) ||
            std::holds_alternative<Projectile>(object.Specific);
    }

    auto IsFilmSample(const Snapshot& snapshot) -> bool
    {
        if (snapshot.IsLight) return false;
        if (snapshot.IsCaptured(RegionId::Placements)) return true;

        return snapshot.IsCaptured(RegionId::GameGlobals) && snapshot.Read<std::uint8_t>(RegionId::GameGlobals, k_GameModeTypeOffset) != k_GameModeMultiplayer;
    }

    auto ChoosePart(std::uint32_t handle, const Biped& holder) -> PosePart
    {
        if (handle == k_NoHandle) return PosePart::OtherChild;
        if (handle == holder.EquippedWeaponHandle) return PosePart::EquippedWeapon;
        if (handle == holder.PrimaryWeaponHandle || handle == holder.SecondaryWeaponHandle) return PosePart::UnequippedWeapon;
        if (handle == holder.ArmorAbilityHandle) return PosePart::ArmorAbility;
        return PosePart::OtherChild;
    }

    auto ChooseMapVariantName(std::string_view setupName, std::string_view startConfigName, std::uint64_t hash, std::string_view lastName,
        std::uint64_t lastHash) -> std::string
    {
        if (!setupName.empty()) return std::string{ setupName };
        if (!startConfigName.empty()) return std::string{ startConfigName };
        if (hash != 0 && hash == lastHash) return std::string{ lastName };
        return {};
    }

    auto ChooseMapVariantHash(std::uint64_t hash, std::uint64_t replacedHash, std::uint32_t samples) -> std::uint64_t
    {
        if (replacedHash != 0 && hash == replacedHash && samples < k_MaxReplacedSamples) return 0;
        return hash;
    }

    auto HashMapVariant(const Snapshot& snapshot) -> std::optional<std::uint64_t>
    {
        if (!snapshot.IsCaptured(RegionId::GameGlobals)) return std::nullopt;

        const std::vector<std::uint8_t>& globals{ snapshot.Regions[static_cast<std::size_t>(RegionId::GameGlobals)].Bytes };
        if (globals.size() < k_GameGlobalsMapVariant + k_MapVariantSize) return std::nullopt;

        constexpr std::uint64_t k_Offset{ 0xCBF29CE484222325ull };
        constexpr std::uint64_t k_Prime{ 0x100000001B3ull };
        std::uint64_t hash{ k_Offset };
        for (const std::uint8_t byte : std::span<const std::uint8_t>{ globals }.subspan(k_GameGlobalsMapVariant, k_MapVariantSize))
        {
            hash = (hash ^ byte) * k_Prime;
        }
        return hash;
    }

    auto BuildPoseFrame(const Snapshot& snapshot, const ObjectTable& objects, const BoneMatricesStore& bones, const PlayerTable& players,
        const AliveGame& game, std::uint32_t matchId, std::uint32_t mapId, bool isFilm) -> PoseFrame
    {
        PoseFrame frame{ .MatchId = matchId, .GameTick = game.EngineTick, .MapId = mapId };
        FrameBuilder builder{ snapshot, objects, bones, game, isFilm, frame };

        std::vector<const AlivePlayer*> ordered{};
        ordered.reserve(players.size());
        for (const auto& [handle, player] : players) ordered.push_back(&player);
        std::ranges::sort(ordered, [](const AlivePlayer* a, const AlivePlayer* b) { return (a->Handle & k_HandleIndexMask) < (b->Handle & k_HandleIndexMask); });

        for (const AlivePlayer* player : ordered) builder.AddPlayer(*player);
        builder.AddWorld();
        if (isFilm) builder.AddTrees();
        return frame;
    }
}