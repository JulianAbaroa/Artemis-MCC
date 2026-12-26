export module Tests.Support.FilmFile;

import Blam.Layout.Game.Type;
import Blam.Layout.MapVariantFile.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    namespace FileParse = Blam::Layout::MapVariantFile::Type::Parse;
    namespace FilmReader = Blam::Layout::MapVariantFile::Type::Film;
    namespace Constant = Blam::Layout::Object::Type::Constant;
    namespace Offset = Blam::Layout::Object::Type::Mvar::Offset;

    // Bytes of the header chunk of a real film, and the size its data chunk claims, far beyond the bytes that are read.
    constexpr std::uint32_t k_FilmHeaderSize{ 0x1F520 };
    constexpr std::uint32_t k_FilmDataSize{ 0x3000000 };
    constexpr std::uint32_t k_FilmDataTag{ 0x666C6D64 };
}

// Films and map variant blocks made by hand, for the tests of what reads them.
export namespace Tests::Support::FilmFile
{
    using Bytes = std::vector<std::byte>;

    template <typename T>
    auto Put(Bytes& bytes, std::size_t offset, T value) -> void
    {
        std::memcpy(bytes.data() + offset, &value, sizeof(T));
    }

    struct TestPlacement
    {
        std::uint16_t Palette{ 0 };
        std::uint16_t Variant{ 0 };
        std::uint8_t ForgeFlags{ 0 };
    };

    // return: A map variant of Forge World with a name, no label and those placements, counted in the table of the palette with a minimum of 1.
    auto MakeMapVariant(std::u16string_view name, std::span<const TestPlacement> placements) -> Bytes
    {
        Bytes block(Constant::k_MapVariantSize, std::byte{ 0 });
        Put<std::uint16_t>(block, Constant::k_MapVariantVersionOffset, Constant::k_MapVariantVersion);
        Put<std::uint16_t>(block, Constant::k_MapVariantQuotasOffset, 145);
        Put<std::uint32_t>(block, Constant::k_MapVariantMapIdOffset, Constant::k_ForgeWorldMapId);
        for (std::size_t index{ 0 }; index < name.size(); ++index)
        {
            Put<char16_t>(block, Blam::Layout::Game::Type::Offset::k_MapVariantName + index * sizeof(char16_t), name[index]);
        }

        for (std::size_t index{ 0 }; index < placements.size(); ++index)
        {
            const std::size_t at{ Constant::k_PlacementsOffset + index * Constant::k_PlacementSize };
            Put<std::uint16_t>(block, at + Offset::k_PlacementFlags, Constant::k_PlacementInUseBit);
            Put<std::uint16_t>(block, at + Offset::k_PaletteIndex, placements[index].Palette);
            Put<std::uint16_t>(block, at + Offset::k_Unknown2e, placements[index].Variant);
            Put<std::uint8_t>(block, at + Offset::k_ForgeFlags, placements[index].ForgeFlags);
            Put<std::uint16_t>(block, at + Offset::k_GametypeLabel, Constant::k_NoLabel);
            Put<float>(block, at + Offset::k_Position, static_cast<float>(index));

            const std::size_t counts{ Constant::k_MapVariantCountsOffset + placements[index].Palette * Constant::k_MapVariantCountsStride };
            block[counts] = std::byte{ 1 };
            block[counts + 1] = std::byte{ 9 };
            block[counts + 2] = static_cast<std::byte>(std::to_integer<int>(block[counts + 2]) + 1);
        }

        return block;
    }

    // return: The first bytes of a film with that map variant: the BLF chunk, the header chunk and the start of its data, cut as when only the
    // first bytes of a film are read.
    auto MakeFilm(const Bytes& mapVariant) -> Bytes
    {
        Bytes film{};
        const auto append{ [&](std::uint32_t tag, std::uint32_t claimed, std::size_t held)
        {
            const std::size_t start{ film.size() };
            for (const std::uint32_t value : { tag, claimed })
            {
                for (int shift{ 24 }; shift >= 0; shift -= 8) film.push_back(static_cast<std::byte>((value >> shift) & 0xFF));
            }
            film.resize(start + held, std::byte{ 0 });
            return start;
        } };

        append(FileParse::k_FileTag, static_cast<std::uint32_t>(FileParse::k_FileChunkMinSize), FileParse::k_FileChunkMinSize);
        const std::size_t header{ append(FilmReader::k_FilmHeaderTag, k_FilmHeaderSize, k_FilmHeaderSize) };
        std::ranges::copy(mapVariant, film.begin() + static_cast<std::ptrdiff_t>(header + FilmReader::k_FilmMapVariantOffset));
        append(k_FilmDataTag, k_FilmDataSize, 0x40);
        return film;
    }
}