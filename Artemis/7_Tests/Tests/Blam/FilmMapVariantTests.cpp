#include <gtest/gtest.h>

import Blam.Layout.MapVariantFile.Type;
import Blam.Layout.Object.Type;
import Tests.Support.FilmFile;
import std;

// The map variant a film carries and the removal of the objects a match moves (BOT3), on films made by hand and, when they are on the PC, on the real
// films of the desktop.

namespace
{
    namespace FilmFile = Blam::Layout::MapVariantFile::Type::Film;
    namespace MapVariant = Blam::Layout::Object::Type::MapVariant;
    namespace Constant = Blam::Layout::Object::Type::Constant;
    namespace Offset = Blam::Layout::Object::Type::Mvar::Offset;

    using Tests::Support::FilmFile::Bytes;
    using Tests::Support::FilmFile::MakeFilm;
    using Tests::Support::FilmFile::MakeMapVariant;
    using Tests::Support::FilmFile::Put;
    using Tests::Support::FilmFile::TestPlacement;

    constexpr std::uint8_t k_Normal{ 0x0C };
    constexpr std::uint8_t k_Fixed{ 0x4C };
    constexpr std::uint8_t k_Phased{ 0xCC };

    template <typename T>
    auto Get(std::span<const std::byte> bytes, std::size_t offset) -> T
    {
        T value{};
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
        return value;
    }

    auto PlacementOf(std::span<const std::byte> block, std::size_t index) -> std::span<const std::byte>
    {
        return block.subspan(Constant::k_PlacementsOffset + index * Constant::k_PlacementSize, Constant::k_PlacementSize);
    }

    auto ErrorOf(const Bytes& film) -> std::string
    {
        const auto result{ FilmFile::Read(film) };
        return result ? std::string{} : result.error();
    }
}

TEST(FilmMapVariantTests, ReadsTheMapVariantAndItsName)
{
    Bytes block{ MakeMapVariant(u"Desert Bus: Neon Tower", std::array{ TestPlacement{ .Palette = 0x46 } }) };

    const auto film{ FilmFile::Read(MakeFilm(block)) };

    ASSERT_TRUE(film.has_value()) << film.error();
    EXPECT_EQ(film->Name, u"Desert Bus: Neon Tower");

    // The handles of the simulation, 0 in a film, read as none.
    std::ranges::fill(std::span{ block }.subspan(Constant::k_MapVariantHandlesOffset), std::byte{ 0xFF });
    EXPECT_EQ(film->Block, block);
}

TEST(FilmMapVariantTests, RefusesWhatIsNotAFilmWithAMapVariant)
{
    const Bytes block{ MakeMapVariant(u"Map", std::array{ TestPlacement{ .Palette = 0x46 } }) };
    const Bytes film{ MakeFilm(block) };

    EXPECT_NE(ErrorOf({}).find("not a BLF file"), std::string::npos);
    EXPECT_NE(ErrorOf(Bytes(0x1000, std::byte{ 0x41 })).find("not a BLF file"), std::string::npos);
    EXPECT_NE(ErrorOf(Bytes(film.begin(), film.begin() + 0x30)).find("no flmh"), std::string::npos);
    EXPECT_NE(ErrorOf(Bytes(film.begin(), film.begin() + 0x10000)).find("cut short"), std::string::npos);

    const auto withField{ [&](std::size_t offset, auto value)
    {
        Bytes changed{ block };
        Put(changed, offset, value);
        return ErrorOf(MakeFilm(changed));
    } };

    EXPECT_NE(withField(Constant::k_MapVariantVersionOffset, std::uint16_t{ 0x1F }).find("version"), std::string::npos);
    EXPECT_NE(withField(Constant::k_MapVariantQuotasOffset, std::uint16_t{ 0 }).find("without a Forge variant"), std::string::npos);
    EXPECT_NE(withField(Constant::k_MapVariantQuotasOffset, std::uint16_t{ 257 }).find("quotas"), std::string::npos);
    EXPECT_NE(withField(Constant::k_MapVariantLabelCountOffset, std::int32_t{ -1 }).find("labels"), std::string::npos);
    EXPECT_NE(withField(Constant::k_PlacementsOffset + Offset::k_PaletteIndex, std::uint16_t{ 145 }).find("palette"), std::string::npos);
    EXPECT_NE(withField(Constant::k_PlacementsOffset + Offset::k_GametypeLabel, std::uint16_t{ 0 }).find("label"), std::string::npos);
    EXPECT_NE(withField(Constant::k_PlacementsOffset + Offset::k_Position + 4, std::numeric_limits<float>::quiet_NaN()).find("out of the world"), std::string::npos);
}

TEST(FilmMapVariantTests, OnlyWhatAMatchMovesIsMovable)
{
    struct Case
    {
        std::string_view Name{};
        std::uint16_t Palette{ 0 };
        std::uint16_t Variant{ 0 };
        std::uint8_t ForgeFlags{ 0 };
        bool IsMovable{ false };
    };

    constexpr std::array k_Cases{
        Case{ "a weapon", 0x02, 0, k_Normal, true }, Case{ "a fixed weapon", 0x0A, 0, k_Fixed, true }, Case{ "a jet pack", 0x1D, 0, k_Normal, true },
        Case{ "a falcon", 0x20, 0, k_Normal, true }, Case{ "a cart", 0x5D, 0, k_Normal, true }, Case{ "the target laser", 0x8D, 0, k_Fixed, true },
        Case{ "a battery", 0x28, 2, k_Normal, true }, Case{ "a container", 0x75, 0, k_Normal, true }, Case{ "a fixed container", 0x75, 0, k_Fixed, false },
        Case{ "a phased space crate", 0x43, 0, k_Phased, false }, Case{ "a slayer cart", 0x84, 0, k_Normal, true },
        Case{ "a golf club", 0x34, 2, k_Fixed, true }, Case{ "a soccer ball", 0x34, 4, k_Normal, true }, Case{ "a golf cup", 0x34, 5, k_Normal, false },
        Case{ "a heavy shield", 0x74, 2, k_Normal, false }, Case{ "a powerup", 0x2A, 0, k_Normal, true }, Case{ "a fixed powerup", 0x2A, 2, k_Fixed, true }, Case{ "a forerunner crate", 0x75, 5, k_Normal, false }, Case{ "a health station", 0x29, 0, k_Normal, false },
        Case{ "a grav lift", 0x2B, 4, k_Normal, false }, Case{ "a teleporter", 0x33, 0, k_Normal, false }, Case{ "a spawn point", 0x36, 0, k_Normal, false },
        Case{ "a flag stand", 0x3E, 0, k_Normal, false }, Case{ "a wall", 0x4A, 8, k_Normal, false }, Case{ "a shield", 0x6F, 0, k_Normal, false },
    };

    for (const Case& item : k_Cases) EXPECT_EQ(MapVariant::IsMovable(item.Palette, item.Variant, item.ForgeFlags), item.IsMovable) << item.Name;
}

TEST(FilmMapVariantTests, RemovingTheMovableObjectsLeavesTheRestWhereItWas)
{
    const std::array placements{ TestPlacement{ .Palette = 0x46 }, TestPlacement{ .Palette = 0x20 }, TestPlacement{ .Palette = 0x75, .ForgeFlags = k_Normal },
        TestPlacement{ .Palette = 0x75, .ForgeFlags = k_Fixed }, TestPlacement{ .Palette = 0x36 } };
    const Bytes block{ MakeMapVariant(u"Map", placements) };

    const auto still{ MapVariant::RemoveMovable(block) };

    ASSERT_TRUE(still.has_value()) << still.error();
    EXPECT_EQ(still->Removed, 2u);
    EXPECT_EQ(MapVariant::Read(still->Block)->PlacementsInUse, 3u);

    // The ones that stay keep their slot and their bytes.
    for (const std::size_t index : { 0, 3, 4 }) EXPECT_TRUE(std::ranges::equal(PlacementOf(still->Block, index), PlacementOf(block, index))) << index;

    // An empty slot as the engine writes it, read in the films.
    Bytes empty(Constant::k_PlacementSize, std::byte{ 0 });
    for (const std::size_t offset : { 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x2C, 0x2D, 0x44, 0x45, 0x4A }) empty[offset] = std::byte{ 0xFF };
    empty[0x47] = std::byte{ 8 };
    for (const std::size_t index : { 1, 2 }) EXPECT_TRUE(std::ranges::equal(PlacementOf(still->Block, index), empty)) << index;

    const auto countsOf{ [&](std::size_t palette) {
        const std::size_t at{ Constant::k_MapVariantCountsOffset + palette * Constant::k_MapVariantCountsStride };
        return std::array{ std::to_integer<int>(still->Block[at]), std::to_integer<int>(still->Block[at + 1]), std::to_integer<int>(still->Block[at + 2]) };
        } };
    EXPECT_EQ(countsOf(0x20), (std::array{ 0, 9, 0 }));
    EXPECT_EQ(countsOf(0x75), (std::array{ 0, 9, 1 }));
    EXPECT_EQ(countsOf(0x46), (std::array{ 1, 9, 1 }));

    // Nothing is left to remove, and the block of another map is not touched.
    EXPECT_EQ(MapVariant::RemoveMovable(still->Block)->Removed, 0u);
    Bytes other{ block };
    Put<std::uint32_t>(other, Constant::k_MapVariantMapIdOffset, 1055);
    EXPECT_FALSE(MapVariant::RemoveMovable(other).has_value());
    EXPECT_FALSE(MapVariant::RemoveMovable(std::span{ block }.first(100)).has_value());
}

// note: The films of the desktop are the user's and are not in the repository: without them there is nothing to read.
TEST(FilmMapVariantTests, AFreeFlagStandHasNoLabelAndStaysInEveryGametype)
{
    constexpr std::uint8_t k_Flags{ 0x2C };
    Bytes block{ MakeMapVariant(u"Stands", std::array{ TestPlacement{ .Palette = 0x3E, .ForgeFlags = k_Flags }, TestPlacement{ .Palette = 0x4A, .ForgeFlags = k_Flags },
        TestPlacement{ .Palette = 0x3E, .ForgeFlags = k_Normal } }) };
    const auto labelAt = [](std::size_t index) -> std::size_t { return Constant::k_PlacementsOffset + index * Constant::k_PlacementSize + Offset::k_GametypeLabel; };
    for (std::size_t index{ 0 }; index < 3; ++index) Put<std::uint16_t>(block, labelAt(index), 4);

    const auto free{ MapVariant::FreeFlagStands(block) };
    ASSERT_TRUE(free.has_value()) << free.error();
    EXPECT_EQ(free->Freed, 2u);

    // Only the label and the bit of the stands change.
    Bytes expected{ block };
    Put<std::uint16_t>(expected, labelAt(0), Constant::k_NoLabel);
    Put<std::uint16_t>(expected, labelAt(2), Constant::k_NoLabel);
    Put<std::uint8_t>(expected, Constant::k_PlacementsOffset + Offset::k_ForgeFlags, k_Normal);
    EXPECT_EQ(free->Block, expected);
    EXPECT_EQ(Get<std::uint8_t>(PlacementOf(free->Block, 1), Offset::k_ForgeFlags), k_Flags);

    EXPECT_FALSE(MapVariant::FreeFlagStands(Bytes(10)).has_value());
    Put<std::uint32_t>(block, Constant::k_MapVariantMapIdOffset, 3010);
    EXPECT_FALSE(MapVariant::FreeFlagStands(block).has_value());
}

TEST(FilmMapVariantTests, EveryFilmOfTheDesktopGivesAMapVariantThatHoldsTogether)
{
    std::size_t length{ 0 };
    std::array<char, 512> profile{};
    if (getenv_s(&length, profile.data(), profile.size(), "USERPROFILE") != 0 || length == 0) GTEST_SKIP() << "no user folder";

    const std::filesystem::path folder{ std::filesystem::path{ profile.data() } / "Desktop" / "films" };
    std::error_code error{};
    std::size_t read{ 0 };
    std::size_t withoutVariant{ 0 };

    for (const auto& file : std::filesystem::directory_iterator(folder, error))
    {
        if (file.path().extension() != ".film" && file.path().extension() != ".mov") continue;

        std::ifstream stream{ file.path(), std::ios::binary };
        Bytes head(FilmFile::k_FilmHeadBytes);
        stream.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
        head.resize(static_cast<std::size_t>(stream.gcount()));

        const std::string name{ file.path().filename().string() };
        const auto film{ FilmFile::Read(head) };

        if (!film)
        {
            EXPECT_NE(film.error().find("without a Forge variant"), std::string::npos) << name << ": " << film.error();
            ++withoutVariant;
            continue;
        }

        ++read;
        EXPECT_FALSE(film->Name.empty()) << name;

        const auto still{ MapVariant::RemoveMovable(film->Block) };
        ASSERT_TRUE(still.has_value()) << name << ": " << still.error();

        const auto before{ MapVariant::Read(film->Block) };
        const auto after{ MapVariant::Read(still->Block) };
        EXPECT_EQ(after->PlacementsInUse + still->Removed, before->PlacementsInUse) << name;

        // The counts of the palette agree with the placements, before and after.
        for (const Bytes* block : { &film->Block, &still->Block })
        {
            std::array<int, Constant::k_MapVariantCountsMax> placed{};
            for (std::size_t index{ 0 }; index < Constant::k_MaxPlacements; ++index)
            {
                const auto placement{ PlacementOf(*block, index) };
                if ((Get<std::uint16_t>(placement, Offset::k_PlacementFlags) & Constant::k_PlacementInUseBit) != 0) ++placed[Get<std::uint16_t>(placement, Offset::k_PaletteIndex)];
            }
            for (std::size_t palette{ 0 }; palette < before->Quotas; ++palette)
            {
                const std::size_t at{ Constant::k_MapVariantCountsOffset + palette * Constant::k_MapVariantCountsStride };
                EXPECT_EQ(std::to_integer<int>((*block)[at + 2]), placed[palette] & 0xFF) << name << " palette " << palette;
            }
        }
    }

    if (read + withoutVariant == 0) GTEST_SKIP() << "no films in the folder films of the desktop";

    std::println("{} films with a map variant, {} without", read, withoutVariant);
    EXPECT_GT(read, withoutVariant);
}