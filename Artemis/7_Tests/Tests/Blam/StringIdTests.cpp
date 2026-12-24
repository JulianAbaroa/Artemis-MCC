#include <gtest/gtest.h>

import Common.Log.Type;
import Common.Log.System;
import Blam.Map.Reader.Type;
import Blam.Map.Reader.State;
import Blam.Map.Reader.System;
import Blam.Map.Layer;
import Tests.Support.Log;
import Tests.Support.Maps;
import std;

// String ids of Blam.Map (AN.0, DA-nueva-1): how a string id becomes the index of its string, by hand and on forge_halo. The ids and
// names of forge_halo are the ones the AN.0 reader script printed on 2026-12-24 for objects\characters\spartans\spartans.

namespace
{
    using Common::Log::Type::LogLevel;
    using Common::Log::System::Log;
    using Blam::Map::Reader::State::StringIdStore;
    using Blam::Map::Reader::System::FormulaService;
    using Blam::Map::Reader::System::StringIdService;
    using Blam::Map::Reader::System::StringIdToIndex;
    using Tests::Support::Log::CollectingSink;
    using Tests::Support::Maps::LocatedFile;
    using Tests::Support::Maps::Locate;

    using Blam::Map::Reader::Type::Constant::k_StringIdIndexBits;
    using Blam::Map::Reader::Type::Constant::k_StringIdNamespaceMask;
    using Blam::Map::Reader::Type::Magic::Tag::k_Bipd;
    using Blam::Map::Reader::Type::Magic::Tag::k_Bloc;
    using Blam::Map::Reader::Type::Magic::Tag::k_Coll;
    using Blam::Map::Reader::Type::Magic::Tag::k_Ctrl;
    using Blam::Map::Reader::Type::Magic::Tag::k_Eqip;
    using Blam::Map::Reader::Type::Magic::Tag::k_Hlmt;
    using Blam::Map::Reader::Type::Magic::Tag::k_Jpt;
    using Blam::Map::Reader::Type::Magic::Tag::k_Mach;
    using Blam::Map::Reader::Type::Magic::Tag::k_Mode;
    using Blam::Map::Reader::Type::Magic::Tag::k_Phmo;
    using Blam::Map::Reader::Type::Magic::Tag::k_Proj;
    using Blam::Map::Reader::Type::Magic::Tag::k_Sbsp;
    using Blam::Map::Reader::Type::Magic::Tag::k_Scen;
    using Blam::Map::Reader::Type::Magic::Tag::k_Scnr;
    using Blam::Map::Reader::Type::Magic::Tag::k_Vehi;
    using Blam::Map::Reader::Type::Magic::Tag::k_Weap;
    using Tests::Support::Maps::k_ForgeHalo;

    // A string id of a namespace and an index inside it.
    constexpr auto MakeStringId(std::uint32_t space, std::uint32_t index) -> std::uint32_t
    {
        return (space << k_StringIdIndexBits) | index;
    }

    // Three namespaces of 3, 2 and 4 strings: 9 shared strings, the strings of the map start at 9.
    const std::array<std::int32_t, 3> k_Counts{ 3, 2, 4 };

    // A synthetic table with those namespaces and two strings of the map: s0..s8 shared, m0 and m1 of the map.
    auto MakeSyntheticTable(StringIdStore& store) -> void
    {
        std::vector<std::int32_t> offsets{};
        std::vector<char> data{};
        for (const std::string name : { "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "m0", "m1" })
        {
            offsets.push_back(static_cast<std::int32_t>(data.size()));
            data.insert(data.end(), name.begin(), name.end());
            data.push_back('\0');
        }
        store.Set(std::move(offsets), std::move(data), std::vector<std::int32_t>(k_Counts.begin(), k_Counts.end()));
    }

    // Magic of a tag group written as its four characters, for the groups Blam.Map has no constant for.
    constexpr auto FourCc(std::string_view code) -> std::uint32_t
    {
        std::uint32_t magic{ 0 };
        for (const char c : code) magic = (magic << 8) | static_cast<std::uint8_t>(c);
        return magic;
    }

    // Groups of forge_halo with the name of their group, for the check of the bits of the string ids. The 19 names the AN.0 script
    // matched on forge_halo, m10 and ff20_courtyard.
    const std::array<std::pair<std::uint32_t, std::string_view>, 19> k_GroupNames{ {
        { k_Bipd, "biped" }, { k_Bloc, "crate" }, { k_Coll, "collision_model" }, { k_Ctrl, "device_control" },
        { k_Eqip, "equipment" }, { k_Hlmt, "model" }, { k_Jpt, "damage_effect" }, { k_Mach, "device_machine" },
        { k_Mode, "render_model" }, { k_Phmo, "physics_model" }, { k_Proj, "projectile" }, { k_Sbsp, "scenario_structure_bsp" },
        { k_Scen, "scenery" }, { k_Scnr, "scenario" }, { k_Vehi, "vehicle" }, { k_Weap, "weapon" },
        { FourCc("bitm"), "bitmap" }, { FourCc("effe"), "effect" }, { FourCc("snd!"), "sound" },
    } };

    // Nodes of the spartan in forge_halo with the string id the map gives them. 0x59DB is the last string of the bones.
    constexpr std::array<std::pair<std::uint32_t, std::string_view>, 6> k_ForgeHaloBones{ {
        { 0x14AC, "b_pedestal" },
        { 0x14AE, "b_aim_pitch" },
        { 0x598E, "b_pelvis" },
        { 0x59B0, "b_head" },
        { 0x59B4, "b_helmet" },
        { 0x59DB, "b_r_ring3" },
    } };

    // Opens forge_halo the way the engine reports it, after the two cache files.
    auto OpenForgeHalo(Blam::Map::Layer& map, const std::filesystem::path& mapPath) -> void
    {
        const std::filesystem::path folder{ mapPath.parent_path() };
        map.m_MapLoaderService.OpenFile((folder / "shared.map").string());
        map.m_MapLoaderService.OpenFile((folder / "campaign.map").string());
        map.m_MapLoaderService.OpenFile(mapPath.string());
    }
}

TEST(StringIdTests, NamespacesFollowEachOther)
{
    EXPECT_EQ(StringIdToIndex(MakeStringId(0, 0), k_Counts), 0u);
    EXPECT_EQ(StringIdToIndex(MakeStringId(0, 2), k_Counts), 2u);
    EXPECT_EQ(StringIdToIndex(MakeStringId(1, 0), k_Counts), 3u);
    EXPECT_EQ(StringIdToIndex(MakeStringId(2, 3), k_Counts), 8u);
}

TEST(StringIdTests, PastNamespaceZeroIsAStringOfTheMap)
{
    // Index 3 is the first string past the 3 of namespace 0: the first string of the map, after the 9 shared ones.
    EXPECT_EQ(StringIdToIndex(MakeStringId(0, 3), k_Counts), 9u);
    EXPECT_EQ(StringIdToIndex(MakeStringId(0, 10), k_Counts), 16u);
}

TEST(StringIdTests, OutOfRangeDoesNotResolve)
{
    EXPECT_FALSE(StringIdToIndex(MakeStringId(1, 2), k_Counts).has_value());
    EXPECT_FALSE(StringIdToIndex(MakeStringId(3, 0), k_Counts).has_value());
    EXPECT_FALSE(StringIdToIndex(MakeStringId(0, 0), {}).has_value());
}

TEST(StringIdTests, SyntheticTableGivesTheNameOrNothing)
{
    StringIdStore store{};
    FormulaService formula{};
    StringIdService service{ store, formula };
    MakeSyntheticTable(store);

    EXPECT_EQ(service.Resolve(MakeStringId(0, 1)), "s1");
    EXPECT_EQ(service.Resolve(MakeStringId(1, 1)), "s4");
    EXPECT_EQ(service.Resolve(MakeStringId(2, 0)), "s5");
    EXPECT_EQ(service.Resolve(MakeStringId(0, 3)), "m0");
    EXPECT_EQ(service.Resolve(MakeStringId(0, 4)), "m1");

    // Past the strings of the map, past a namespace and a namespace that does not exist: no name, never the name of another id.
    EXPECT_EQ(service.Resolve(MakeStringId(0, 5)), "");
    EXPECT_EQ(service.Resolve(MakeStringId(1, 2)), "");
    EXPECT_EQ(service.Resolve(MakeStringId(3, 0)), "");

    // Offsets outside the characters give no name either.
    store.Set({ 0, 100 }, { 'a', '\0' }, { 2 });
    EXPECT_EQ(service.Resolve(MakeStringId(0, 0)), "a");
    EXPECT_EQ(service.Resolve(MakeStringId(0, 1)), "");
}

TEST(StringIdTests, ForgeHaloResolvesTheSpartanBones)
{
    const LocatedFile forge{ Locate(k_ForgeHalo) };
    if (forge.Path.empty()) GTEST_SKIP() << forge.Reason;

    CollectingSink sink{};
    Log log{ sink };
    Blam::Map::Layer map{ log };
    OpenForgeHalo(map, forge.Path);
    ASSERT_TRUE(map.m_FileStore.IsLoaded());
    EXPECT_EQ(sink.CountOf(LogLevel::Warning), 0u);

    for (const auto& [stringId, name] : k_ForgeHaloBones)
    {
        SCOPED_TRACE(name);
        EXPECT_EQ(map.m_StringIdService.Resolve(stringId), name);
    }
}

TEST(StringIdTests, ForgeHaloNamesTheTagGroups)
{
    const LocatedFile forge{ Locate(k_ForgeHalo) };
    if (forge.Path.empty()) GTEST_SKIP() << forge.Reason;

    CollectingSink sink{};
    Log log{ sink };
    Blam::Map::Layer map{ log };
    OpenForgeHalo(map, forge.Path);
    ASSERT_TRUE(map.m_FileStore.IsLoaded());

    // The group names have string ids of the shared namespaces: an independent check of the bits. At least one is in a namespace
    // other than 0, so the namespace field above the 19 bits of the index is read, not only the index.
    std::size_t found{ 0 };
    std::size_t outsideNamespaceZero{ 0 };
    const std::size_t groupCount{ map.m_TagIndexStore.GetGroupsSize() };
    for (std::size_t group{ 0 }; group < groupCount; ++group)
    {
        const auto& entry = map.m_TagIndexStore.GetGroupsData()[group];
        const auto expected = std::ranges::find(k_GroupNames, static_cast<std::uint32_t>(entry.Magic), &std::pair<std::uint32_t, std::string_view>::first);
        if (expected == k_GroupNames.end()) continue;

        const auto stringId = static_cast<std::uint32_t>(entry.StringID);
        SCOPED_TRACE(expected->second);
        EXPECT_EQ(map.m_StringIdService.Resolve(stringId), expected->second);
        ++found;
        if (((stringId >> k_StringIdIndexBits) & k_StringIdNamespaceMask) != 0) ++outsideNamespaceZero;
    }
    EXPECT_EQ(found, k_GroupNames.size());
    EXPECT_GT(outsideNamespaceZero, 0u);
}

TEST(StringIdTests, CleanupForgetsTheStrings)
{
    const LocatedFile forge{ Locate(k_ForgeHalo) };
    if (forge.Path.empty()) GTEST_SKIP() << forge.Reason;

    CollectingSink sink{};
    Log log{ sink };
    Blam::Map::Layer map{ log };
    OpenForgeHalo(map, forge.Path);
    ASSERT_TRUE(map.m_FileStore.IsLoaded());

    map.Cleanup();

    EXPECT_TRUE(map.m_StringIdStore.GetNamespaceCounts().empty());
    EXPECT_EQ(map.m_StringIdService.Resolve(k_ForgeHaloBones[0].first), "");
}