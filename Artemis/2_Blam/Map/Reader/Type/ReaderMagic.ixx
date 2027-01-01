export module Blam.Map.Reader.Type:Magic;

import std;

export namespace Blam::Map::Reader::Type::Magic
{
    // Added to a shifted tag address to get its virtual address.
    constexpr std::int64_t k_Expand{ 0x50000000LL };

    // Value of the 'tags' marker at the end of the index table header.
    constexpr std::uint32_t k_IndexHeader{ 0x74616773 };

    // Four character codes of the tag groups.
    namespace Tag
    {
        constexpr std::uint32_t k_Bipd{ 0x62697064 };
        constexpr std::uint32_t k_Bitm{ 0x6269746D };
        constexpr std::uint32_t k_Bloc{ 0x626C6F63 };
        constexpr std::uint32_t k_Coll{ 0x636F6C6C };
        constexpr std::uint32_t k_Ctrl{ 0x6374726C };
        constexpr std::uint32_t k_Eqip{ 0x65716970 };
        constexpr std::uint32_t k_Hlmt{ 0x686C6D74 };
        constexpr std::uint32_t k_Jpt{ 0x6A707421 };
        constexpr std::uint32_t k_Lbsp{ 0x4C627370 };
        constexpr std::uint32_t k_Mach{ 0x6D616368 };
        constexpr std::uint32_t k_Mode{ 0x6D6F6465 };
        constexpr std::uint32_t k_Phmo{ 0x70686D6F };
        constexpr std::uint32_t k_Play{ 0x706C6179 };
        constexpr std::uint32_t k_Proj{ 0x70726F6A };
        constexpr std::uint32_t k_Rmsh{ 0x726D7368 };
        constexpr std::uint32_t k_Sbsp{ 0x73627370 };
        constexpr std::uint32_t k_Scen{ 0x7363656E };
        constexpr std::uint32_t k_Scnr{ 0x73636E72 };
        constexpr std::uint32_t k_Sddt{ 0x73646474 };
        constexpr std::uint32_t k_Sldt{ 0x734C6454 };
        constexpr std::uint32_t k_Vehi{ 0x76656869 };
        constexpr std::uint32_t k_Weap{ 0x77656170 };
        constexpr std::uint32_t k_Zone{ 0x7A6F6E65 };
    }
}