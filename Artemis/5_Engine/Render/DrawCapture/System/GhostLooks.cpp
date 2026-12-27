module Engine.Render.DrawCapture.System;
import :GhostLooks;
import :InjectionService;

import Common.Engine.Type;
import Common.Hash.System;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::DatumSource;
    using Engine::Render::DrawCapture::Type::GhostLook;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostSource;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::ObjectHeader;
    using Engine::Render::DrawCapture::Type::ObjectShape;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::TheaterModel;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseAppearance;

    using Common::Engine::Type::k_NoHandle;
    using Common::Hash::System::Crc32;
    using Common::Hash::System::Fnv1a64;
    using Engine::Render::DrawCapture::Type::k_AppearanceKeyBit;
    using Engine::Render::DrawCapture::Type::TargetSources;
    using Engine::Render::DrawCapture::Type::k_CrateKind;
    using Engine::Render::DrawCapture::Type::k_DefinitionCenterOffset;
    using Engine::Render::DrawCapture::Type::k_DefinitionKindOffset;
    using Engine::Render::DrawCapture::Type::k_DefinitionRadiusOffset;
    using Engine::Render::DrawCapture::Type::k_UnitKindMask;
    using Engine::Render::DrawCapture::Type::k_HeaderHiddenBit;
    using Engine::Render::DrawCapture::Type::k_LookExtension;
    using Engine::Render::DrawCapture::Type::k_LookMagic;
    using Engine::Render::DrawCapture::Type::k_LookVersion;
    using Engine::Render::DrawCapture::Type::k_MaxLookNameBytes;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteRegions;
    using Engine::Render::DrawCapture::Type::k_MinPlainRadius;
    using Engine::Render::DrawCapture::Type::k_PlainFlags;
    using Blam::Layout::Object::Type::Constant::k_EntryFlagsOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryKindOffset;
    using Blam::Layout::Object::Type::Constant::k_HiddenBit;
    using Blam::Layout::Object::Type::Constant::k_MinDatumSize;
    using Blam::Layout::Object::Type::Constant::k_ObjectFlagsOffset;
    namespace BlocOffset = Blam::Layout::Object::Type::Bloc::Offset;
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace BipdOffset = Blam::Layout::Object::Type::Bipd::Offset;
    namespace UnitOffset = Blam::Layout::Object::Type::Unit::Offset;
    using Engine::Render::DrawCapture::Type::k_SpartanNodes;

    // The type of object of a biped in its header.
    constexpr std::uint8_t k_BipedKind{ 0 };
    constexpr char k_DeleteCharacter{ '\x7F' };
    // Past the last field of a unit that is written in a fake object.
    constexpr std::size_t k_UnitBytes{ UnitOffset::k_Unknown984 + sizeof(std::uint32_t) };

    constexpr std::array<std::size_t, 25> k_OwnerOffsets{ ObjeOffset::k_HavokComponentHandle, ObjeOffset::k_OwnerPlayerHandle, ObjeOffset::k_OwnerBipedHandle,
        UnitOffset::k_AiActorHandle, UnitOffset::k_Handle1c0, UnitOffset::k_ControllingPlayerHandle,
        UnitOffset::k_Handle1d0, UnitOffset::k_AimedObjectHandle, UnitOffset::k_AimedObjectHandle2,
        UnitOffset::k_ControlSourceHandleA, UnitOffset::k_ControlSourceHandleB, UnitOffset::k_Damage0BipedHandle,
        UnitOffset::k_Damage0PlayerHandle, UnitOffset::k_Damage1BipedHandle, UnitOffset::k_Damage1PlayerHandle,
        UnitOffset::k_Damage2BipedHandle, UnitOffset::k_Damage2PlayerHandle, UnitOffset::k_Damage3BipedHandle,
        UnitOffset::k_Damage3PlayerHandle, UnitOffset::k_DamageHandle548, UnitOffset::k_DamageHandle550,
        UnitOffset::k_DamageHandle554, UnitOffset::k_Handle980, UnitOffset::k_Unknown990,
        BipdOffset::k_GroundObjectHandle };

    // The bytes of the file of a look before the ones its CRC-32 covers: the magic, the version and the CRC-32.
    constexpr std::size_t k_LookCheckedBytes{ 3 * sizeof(std::uint32_t) };

    // The block of regions (A24): an entry of 6 bytes per region, and 0x20 more bytes at its end with bit 10 of the flags of the object.
    constexpr std::size_t k_RegionEntryBytes{ 6 };
    constexpr std::size_t k_RegionTailBytes{ 32 };
    constexpr std::uint32_t k_RegionTailBit{ 10 };

    // The blocks of a datum: a size and an offset (u16 each) one after another, with this offset when there is none. Each starts at a multiple of 8 bytes.
    constexpr std::size_t k_BlockEntryBytes{ 2 * sizeof(std::uint16_t) };
    constexpr std::uint16_t k_NoBlock{ (std::numeric_limits<std::uint16_t>::max)() };
    constexpr std::size_t k_BlockAlignment{ 8 };
    // The offsets of the blocks are signed.
    constexpr std::size_t k_MaxPlainBytes{ 0x7FFF };

    // return: The bytes of a block of a datum from its size and its offset (u16 each), empty when it has none or it does not fit.
    auto BlockOf(std::span<const std::uint8_t> datum, std::size_t sizeOffset, std::size_t offsetOffset) -> std::span<const std::uint8_t>
    {
        std::uint16_t size{ 0 };
        std::uint16_t offset{ 0 };
        if (sizeOffset + sizeof(size) > datum.size() || offsetOffset + sizeof(offset) > datum.size()) return {};

        std::memcpy(&size, datum.data() + sizeOffset, sizeof(size));
        std::memcpy(&offset, datum.data() + offsetOffset, sizeof(offset));
        if (size == 0 || offset == 0 || static_cast<std::size_t>(offset) + size > datum.size()) return {};

        return datum.subspan(offset, size);
    }

    // return: Whether the block of regions of a datum has whole entries, at least one and at most k_MaxPaletteRegions.
    auto HasUsableRegions(std::span<const std::uint8_t> datum) -> bool
    {
        std::uint32_t flags{ 0 };
        std::memcpy(&flags, datum.data() + ObjeOffset::k_Unknown4, sizeof(flags));
        const std::size_t tail{ (flags >> k_RegionTailBit & 1u) != 0 ? k_RegionTailBytes : 0 };
        const std::size_t size{ BlockOf(datum, ObjeOffset::k_RegionStateSize, ObjeOffset::k_RegionStateOffset).size() };
        if (size <= tail || (size - tail) % k_RegionEntryBytes != 0) return false;

        return (size - tail) / k_RegionEntryBytes <= static_cast<std::size_t>(k_MaxPaletteRegions);
    }

    // return: Whether a byte continues the UTF-8 character before it (10xxxxxx).
    auto IsContinuation(char c) -> bool
    {
        return static_cast<unsigned char>(c) >> 6 == 0b10;
    }

    auto IsPlainCharacter(char c) -> bool
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto CleanLookName(std::string_view name) -> std::string
    {
        std::string clean{ name };
        std::ranges::replace_if(clean, [](char c) { return (c >= 0 && c < ' ') || c == k_DeleteCharacter; }, ' ');

        if (clean.size() > k_MaxLookNameBytes)
        {
            std::size_t end{ k_MaxLookNameBytes };
            while (end > 0 && IsContinuation(clean[end])) --end;
            clean.resize(end);
        }

        const std::size_t first{ clean.find_first_not_of(' ') };
        if (first == std::string::npos) return {};

        return clean.substr(first, clean.find_last_not_of(' ') - first + 1);
    }

    auto NamedFile(std::string_view name, std::string_view extension) -> std::string
    {
        std::string file{ name };
        std::ranges::replace_if(file, [](char c) { return !IsPlainCharacter(c); }, '_');
        const std::span<const std::uint8_t> bytes{ reinterpret_cast<const std::uint8_t*>(name.data()), name.size() };
        return std::format("{}_{:016X}{}", file, Fnv1a64(bytes), extension);
    }

    auto LookFileName(std::string_view name) -> std::string
    {
        return NamedFile(name, k_LookExtension);
    }

    auto PathText(const std::filesystem::path& path) -> std::string
    {
        const std::u8string text{ path.u8string() };
        return std::string{ text.begin(), text.end() };
    }

    auto EncodeLook(const GhostLook& look) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> bytes{};
        const auto append{ [&bytes](std::uint32_t value) {
            const std::array<std::uint8_t, sizeof(value)> raw{ std::bit_cast<std::array<std::uint8_t, sizeof(value)>>(value) };
            bytes.insert(bytes.end(), raw.begin(), raw.end()); } };

        const std::vector<std::uint8_t> datum{ EntryInjectionService::EncodeSavedDatums(std::span{ &look.Datum, 1 }) };
        for (const std::uint32_t value : { k_LookMagic, k_LookVersion, 0u, static_cast<std::uint32_t>(look.Name.size()) }) append(value);
        bytes.insert(bytes.end(), look.Name.begin(), look.Name.end());
        bytes.insert(bytes.end(), datum.begin(), datum.end());

        const std::uint32_t crc{ Crc32(std::span{ bytes }.subspan(k_LookCheckedBytes)) };
        std::memcpy(bytes.data() + k_LookCheckedBytes - sizeof(crc), &crc, sizeof(crc));
        return bytes;
    }

    auto DecodeLook(std::span<const std::uint8_t> bytes) -> std::optional<GhostLook>
    {
        std::array<std::uint32_t, 4> head{};
        if (bytes.size() < sizeof(head)) return std::nullopt;

        std::memcpy(head.data(), bytes.data(), sizeof(head));
        const auto [magic, version, crc, nameBytes]{ head };
        const std::span<const std::uint8_t> rest{ bytes.subspan(sizeof(head)) };
        if (magic != k_LookMagic || version != k_LookVersion || crc != Crc32(bytes.subspan(k_LookCheckedBytes))) return std::nullopt;
        if (nameBytes > k_MaxLookNameBytes || nameBytes > rest.size()) return std::nullopt;

        const std::string name{ rest.begin(), rest.begin() + nameBytes };
        if (name.empty() || CleanLookName(name) != name) return std::nullopt;

        std::optional<std::vector<SavedDatum>> saved{ EntryInjectionService::DecodeSavedDatums(rest.subspan(nameBytes)) };
        if (!saved || saved->size() != 1 || !IsLookDatum(saved->front())) return std::nullopt;

        return GhostLook{ .Name = name, .Datum = std::move(saved->front()) };
    }

    auto IsLookDatum(const SavedDatum& datum) -> bool
    {
        const std::span<const std::uint8_t> bytes{ datum.Datum };
        if (datum.Header.Bytes[k_EntryKindOffset] != k_BipedKind || bytes.size() < k_UnitBytes) return false;

        return BlockOf(bytes, ObjeOffset::k_NodeMatricesSize, ObjeOffset::k_NodeMatricesOffset).size() == datum.NodeCount * sizeof(BoneMatrix) &&
            datum.NodeCount > 0 && HasUsableRegions(bytes) &&
            !BlockOf(bytes, ObjeOffset::k_Block188Size, ObjeOffset::k_Block188Offset).empty();
    }

    auto ClearLookOwners(std::span<std::uint8_t> datum) -> void
    {
        for (const std::size_t offset : k_OwnerOffsets)
        {
            if (offset + sizeof(k_NoHandle) <= datum.size()) std::memcpy(datum.data() + offset, &k_NoHandle, sizeof(k_NoHandle));
        }
    }

    auto IsSameLook(std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) -> bool
    {
        return first.size() == second.size() &&
            std::ranges::equal(BlockOf(first, ObjeOffset::k_RegionStateSize, ObjeOffset::k_RegionStateOffset),
                BlockOf(second, ObjeOffset::k_RegionStateSize, ObjeOffset::k_RegionStateOffset)) &&
            std::ranges::equal(BlockOf(first, ObjeOffset::k_Block188Size, ObjeOffset::k_Block188Offset),
                BlockOf(second, ObjeOffset::k_Block188Size, ObjeOffset::k_Block188Offset));
    }

    auto WriteAppearance(const PoseAppearance& appearance, std::span<std::uint8_t> datum) -> bool
    {
        const auto write = [datum](std::span<const std::uint8_t> bytes, std::size_t sizeOffset, std::size_t offsetOffset) -> bool
        {
            const std::span<const std::uint8_t> held{ BlockOf(datum, sizeOffset, offsetOffset) };
            if (held.empty() || held.size() != bytes.size()) return false;

            std::ranges::copy(bytes, datum.begin() + (held.data() - datum.data()));
            return true;
        };

        write(appearance.Regions, ObjeOffset::k_RegionStateSize, ObjeOffset::k_RegionStateOffset);
        return write(appearance.Colors, ObjeOffset::k_Block188Size, ObjeOffset::k_Block188Offset);
    }

    auto ReadObjectShape(const TargetSources& sources, std::uint32_t definition) -> std::optional<ObjectShape>
    {
        const std::uintptr_t address{ sources.ResolveTag && sources.Read ? sources.ResolveTag(definition) : 0 };
        ObjectShape shape{};
        if (address == 0 || !sources.Read(address + k_DefinitionKindOffset, &shape.Kind, sizeof(shape.Kind)) ||
            !sources.Read(address + k_DefinitionRadiusOffset, &shape.Radius, sizeof(shape.Radius)) ||
            !sources.Read(address + k_DefinitionCenterOffset, &shape.Center, sizeof(shape.Center))) return std::nullopt;

        if (!std::isfinite(shape.Radius) || !Common::Math::System::IsFinite(shape.Center)) return ObjectShape{ .Kind = shape.Kind };
        return shape;
    }

    auto MakePlainDatum(std::span<const std::uint8_t> donor, const ObjectHeader& header, std::uint32_t definition, const ModeLayout& mode, const ObjectShape& shape,
        const PoseAppearance& appearance) -> std::optional<SavedDatum>
    {
        const bool isUnit{ shape.Kind < 32 && (k_UnitKindMask >> shape.Kind & 1u) != 0 };
        if (isUnit) return std::nullopt;

        // note: The engine looks each region of the datum up in the model without a check.
        const std::size_t regionBytes{ mode.RegionCount * k_RegionEntryBytes };
        const bool hasTail{ appearance.Regions.size() == regionBytes + k_RegionTailBytes };
        if (mode.Status != ModeStatus::Ok || mode.NodeCount == 0 || mode.RegionCount == 0 || mode.RegionCount > static_cast<std::uint32_t>(k_MaxPaletteRegions) ||
            (!hasTail && appearance.Regions.size() != regionBytes) || donor.size() < k_MinDatumSize) return std::nullopt;

        SavedDatum made{ .ModeTag = mode.Tag, .NodeCount = mode.NodeCount, .MeshCount = mode.MeshCount, .Header = header };
        std::vector<std::uint8_t>& datum{ made.Datum };
        datum.assign(donor.begin(), donor.begin() + k_MinDatumSize);
        datum.resize(BlocOffset::k_ComponentEnd);
        const auto write{ [&datum](std::size_t offset, const auto value) { std::memcpy(datum.data() + offset, &value, sizeof(value)); } };
        for (std::size_t offset{ ObjeOffset::k_NodeOrientationsASize }; offset <= ObjeOffset::k_Block198Size; offset += k_BlockEntryBytes)
        {
            write(offset, std::uint16_t{ 0 });
            write(offset + sizeof(std::uint16_t), k_NoBlock);
        }

        const auto append{ [&datum, &write](std::span<const std::uint8_t> bytes, std::size_t sizeOffset, std::size_t offsetOffset) {
            if (bytes.empty()) return;

            datum.resize((datum.size() + k_BlockAlignment - 1) / k_BlockAlignment * k_BlockAlignment);
            write(sizeOffset, static_cast<std::uint16_t>(bytes.size()));
            write(offsetOffset, static_cast<std::uint16_t>(datum.size()));
            datum.insert(datum.end(), bytes.begin(), bytes.end()); } };
        const std::vector<BoneMatrix> nodes(mode.NodeCount, BoneMatrix{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f } });
        append(std::span{ reinterpret_cast<const std::uint8_t*>(nodes.data()), nodes.size() * sizeof(BoneMatrix) }, ObjeOffset::k_NodeMatricesSize, ObjeOffset::k_NodeMatricesOffset);
        append(appearance.Regions, ObjeOffset::k_RegionStateSize, ObjeOffset::k_RegionStateOffset);
        append(appearance.Colors, ObjeOffset::k_Block188Size, ObjeOffset::k_Block188Offset);
        if (datum.size() > k_MaxPlainBytes) return std::nullopt;

        write(ObjeOffset::k_TagHandle, definition);
        write(k_ObjectFlagsOffset, k_PlainFlags | (hasTail ? 1u << k_RegionTailBit : 0u));
        write(ObjeOffset::k_BoundingCenter, shape.Center);
        write(ObjeOffset::k_BoundingRadius, (std::max)(shape.Radius, k_MinPlainRadius));
        write(ObjeOffset::k_ObjectType, k_CrateKind);
        for (const std::size_t offset : { ObjeOffset::k_HavokComponentHandle, ObjeOffset::k_OwnerPlayerHandle, ObjeOffset::k_OwnerBipedHandle, ObjeOffset::k_Unknown104,
            ObjeOffset::k_Unknown19c, ObjeOffset::k_Unknown1a0 }) write(offset, k_NoHandle);

        made.Header.Bytes[k_EntryKindOffset] = k_CrateKind;
        ShowDatum(datum, made.Header.Bytes);
        return made;
    }

    auto ShowDatum(std::span<std::uint8_t> datum, std::span<std::uint8_t> header) -> void
    {
        std::uint32_t flags{ 0 };
        if (datum.size() < k_ObjectFlagsOffset + sizeof(flags) || header.size() <= k_EntryFlagsOffset) return;

        std::memcpy(&flags, datum.data() + k_ObjectFlagsOffset, sizeof(flags));
        flags &= ~k_HiddenBit;
        std::memcpy(datum.data() + k_ObjectFlagsOffset, &flags, sizeof(flags));
        header[k_EntryFlagsOffset] &= static_cast<std::uint8_t>(~k_HeaderHiddenBit);
    }

    auto LookKeyOf(const GhostObject& object) -> std::uint32_t
    {
        return object.Appearance ? object.Appearance->Key | k_AppearanceKeyBit : object.Look;
    }

    auto ChooseGhostSource(bool isTheaterOn, bool isDrawingTheater, std::size_t actors) -> GhostSource
    {
        if (isTheaterOn) return isDrawingTheater ? GhostSource::Theater : GhostSource::None;

        return actors > 0 ? GhostSource::Actors : GhostSource::None;
    }

    auto IsDatumOfModel(const SavedDatum& datum, const TheaterModel& model) -> bool
    {
        return model.Mode.Status == ModeStatus::Ok && datum.ModeTag == model.ModeTag && datum.NodeCount == model.Mode.NodeCount &&
            datum.MeshCount == model.Mode.MeshCount;
    }

    auto IsActorModel(const ModeLayout& mode) -> bool
    {
        return mode.Status == ModeStatus::Ok && mode.NodeCount == k_SpartanNodes && mode.Inverses.size() == k_SpartanNodes;
    }

    auto WhyNoProp(const ModeLayout& mode) -> std::string
    {
        if (mode.Status == ModeStatus::NotRead) return "its definition has no render model in this map";
        if (mode.Status != ModeStatus::Ok) return "its render model did not read";
        if (mode.NodeCount == 0 || mode.Inverses.size() != mode.NodeCount) return "its render model has no nodes to place it with";

        return {};
    }

    auto NodeOffsetOf(std::span<const std::uint8_t> datum, std::size_t nodes) -> std::optional<std::size_t>
    {
        std::int16_t size{ 0 };
        std::int16_t offset{ 0 };
        if (nodes == 0 || datum.size() < ObjeOffset::k_NodeMatricesSize + sizeof(size) || datum.size() < ObjeOffset::k_NodeMatricesOffset + sizeof(offset)) return std::nullopt;

        std::memcpy(&size, datum.data() + ObjeOffset::k_NodeMatricesSize, sizeof(size));
        std::memcpy(&offset, datum.data() + ObjeOffset::k_NodeMatricesOffset, sizeof(offset));
        const std::size_t bytes{ nodes * sizeof(BoneMatrix) };
        if (offset <= 0 || size <= 0 || static_cast<std::size_t>(size) != bytes || static_cast<std::size_t>(offset) + bytes > datum.size()) return std::nullopt;

        return static_cast<std::size_t>(offset);
    }

    auto ChooseActorDefinition(std::span<const std::uint32_t> definitions, const std::function<const ModeLayout&(std::uint32_t)>& modeOf) -> std::uint32_t
    {
        const auto spartan{ std::ranges::find_if(definitions, [&modeOf](std::uint32_t definition) { return definition != 0 && IsActorModel(modeOf(definition)); }) };
        return spartan != definitions.end() ? *spartan : 0;
    }

    auto DefinitionOfDatum(std::span<const std::uint8_t> datum) -> std::uint32_t
    {
        std::uint32_t definition{ 0 };
        if (datum.size() < ObjeOffset::k_TagHandle + sizeof(definition)) return definition;

        std::memcpy(&definition, datum.data() + ObjeOffset::k_TagHandle, sizeof(definition));
        return definition;
    }

    auto ChooseDatum(const TheaterModel& model, bool hasLook, const GhostLook* look, const SavedDatum* saved) -> DatumSource
    {
        if (hasLook && look != nullptr && IsDatumOfModel(look->Datum, model)) return DatumSource{ .Datum = &look->Datum.Datum, .Header = &look->Datum.Header };

        if (model.Template != nullptr && !model.Template->Datum.empty())
        {
            return DatumSource{ .Datum = &model.Template->Datum, .Header = &model.Template->DatumHeader, .IsLookMissing = hasLook };
        }

        if (saved == nullptr || !IsDatumOfModel(*saved, model)) return DatumSource{ .IsLookMissing = hasLook };

        return DatumSource{ .Datum = &saved->Datum, .Header = &saved->Header, .IsSaved = true, .IsLookMissing = hasLook };
    }
}