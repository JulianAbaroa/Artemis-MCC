export module Blam.Layout.MapVariantFile.Type:Film;

import :Parse;

import Blam.Layout.Game.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    namespace MapVariant = Blam::Layout::Object::Type::MapVariant;

    using Blam::Layout::Game::Type::Offset::k_MapVariantName;
    using Blam::Layout::Game::Type::Offset::k_VariantNameLength;
    using Blam::Layout::Object::Type::Constant::k_MapVariantCountsMax;
    using Blam::Layout::Object::Type::Constant::k_MapVariantHandlesOffset;
    using Blam::Layout::Object::Type::Constant::k_MapVariantSize;
    using Blam::Layout::Object::Type::Constant::k_MapVariantVersion;
    using Blam::Layout::Object::Type::Constant::k_MaxPlacements;
    using Blam::Layout::Object::Type::Constant::k_NoLabel;
    using Blam::Layout::Object::Type::Constant::k_PlacementInUseBit;
    using Blam::Layout::Object::Type::Constant::k_PlacementSize;
    using Blam::Layout::Object::Type::Constant::k_PlacementsOffset;
    using Blam::Layout::Object::Type::Mvar::Offset::k_GametypeLabel;
    using Blam::Layout::Object::Type::Mvar::Offset::k_PaletteIndex;
    using Blam::Layout::Object::Type::Mvar::Offset::k_PlacementFlags;
    using Blam::Layout::Object::Type::Mvar::Offset::k_Position;

    // Farthest coordinate a placement may have. Forge World is 600 units long.
    constexpr float k_MaxCoordinate{ 10000.0f };

    template <typename T>
    auto ReadLittleEndian(std::span<const std::byte> bytes, std::size_t offset) -> T
    {
        T value{};
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
        return value;
    }

    // return: Why the placements of the block are not the ones of a map variant, empty when they are.
    auto FindPlacementProblem(std::span<const std::byte> block, std::uint16_t quotas, std::size_t labels) -> std::string
    {
        for (std::uint32_t index{ 0 }; index < k_MaxPlacements; ++index)
        {
            const std::span<const std::byte> placement{ block.subspan(k_PlacementsOffset + index * k_PlacementSize, k_PlacementSize) };
            if ((ReadLittleEndian<std::uint16_t>(placement, k_PlacementFlags) & k_PlacementInUseBit) == 0) continue;

            const auto palette{ ReadLittleEndian<std::uint16_t>(placement, k_PaletteIndex) };
            if (palette >= quotas) return std::format("object {} has palette index {} of {}", index, palette, quotas);

            const auto label{ ReadLittleEndian<std::uint16_t>(placement, k_GametypeLabel) };
            if (label != k_NoLabel && label >= labels) return std::format("object {} has label {} of {}", index, label, labels);

            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                const auto coordinate{ ReadLittleEndian<float>(placement, k_Position + axis * sizeof(float)) };

                // Written so that a coordinate that is not a number fails too.
                if (!(std::abs(coordinate) <= k_MaxCoordinate)) return std::format("object {} is out of the world", index);
            }
        }

        return {};
    }
}

// Pure reading of the map variant a film of Reach carries (.film, .mov): the whole one the match was played on, not packed, inside its header chunk.
// It works on bytes it is given and never touches the disk or the game.
export namespace Blam::Layout::MapVariantFile::Type::Film
{
    // Tag of the header chunk of a film, and where the map variant starts from the start of that chunk (measured in 83 films, 2026-12-26).
    inline constexpr std::uint32_t k_FilmHeaderTag{ 0x666C6D68 };
    inline constexpr std::size_t k_FilmMapVariantOffset{ 0x11688 };

    // Bytes from the start of a film that hold its header chunk: all this needs.
    inline constexpr std::size_t k_FilmHeadBytes{ 0x20000 };

    struct FilmMapVariant
    {
        // UTF-16 as the film holds it: the callers that may import Common convert it.
        std::u16string Name{};
        // The map variant, k_MapVariantSize bytes, as the start configuration of a match takes it.
        std::vector<std::byte> Block{};
    };

    // return: The name of a map variant, empty when the block is too small.
    // param block: The map variant, as a film or a recorded configuration holds it.
    auto ReadVariantName(std::span<const std::byte> block) -> std::u16string
    {
        std::u16string name{};
        if (block.size() < k_MapVariantSize) return name;

        for (std::size_t index{ 0 }; index < k_VariantNameLength; ++index)
        {
            const auto unit{ ReadLittleEndian<char16_t>(block, k_MapVariantName + index * sizeof(char16_t)) };
            if (unit == u'\0') break;
            name.push_back(unit);
        }

        return name;
    }

    // param bytes: The film, or its first k_FilmHeadBytes.
    // return: The map variant, or why there is none: not a film, a header chunk cut short, a match played on the map without a Forge variant, or
    // bytes that are not the ones of a map variant (version, labels, palette index, label or position of a placement).
    auto Read(std::span<const std::byte> bytes) -> std::expected<FilmMapVariant, std::string>
    {
        const auto chunk{ Parse::FindChunk(bytes, k_FilmHeaderTag) };
        if (!chunk) return std::unexpected(chunk.error());
        if (!*chunk) return std::unexpected("not a film (no flmh chunk)");

        const Parse::Chunk header{ **chunk };
        if (header.Size < k_FilmMapVariantOffset + k_MapVariantSize) return std::unexpected(std::format("the flmh chunk is too small ({} bytes)", header.Size));

        const std::span<const std::byte> block{ bytes.subspan(header.Offset + k_FilmMapVariantOffset, k_MapVariantSize) };
        const auto fields{ MapVariant::Read(block) };
        if (!fields) return std::unexpected("the map variant is too small");
        if (fields->Version != k_MapVariantVersion) return std::unexpected(std::format("the map variant has version 0x{:X}", fields->Version));
        if (fields->Quotas == 0) return std::unexpected("the match was played on the map without a Forge variant");

        if (fields->Quotas > k_MapVariantCountsMax) return std::unexpected(std::format("the map variant has {} quotas", fields->Quotas));

        const auto labels{ MapVariant::ReadLabels(block) };
        if (!labels) return std::unexpected(labels.error());

        if (std::string problem{ FindPlacementProblem(block, fields->Quotas, labels->size()) }; !problem.empty()) return std::unexpected(std::move(problem));

        FilmMapVariant film{ .Name = ReadVariantName(block), .Block = std::vector<std::byte>(block.begin(), block.end()) };

        // The simulation handles of a match, which a film leaves at 0 and a recorded configuration at -1 (none).
        std::ranges::fill(std::span{ film.Block }.subspan(k_MapVariantHandlesOffset), std::byte{ 0xFF });

        return film;
    }
}