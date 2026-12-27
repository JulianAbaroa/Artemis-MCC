#include <gtest/gtest.h>

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import std;

// AN.1, the looks with a name: their file, their names, the store and the datum an object is built from.

namespace
{
    using Engine::Render::DrawCapture::State::GhostLookStore;
    using Engine::Render::DrawCapture::System::ChooseActorDefinition;
    using Engine::Render::DrawCapture::System::ChooseDatum;
    using Engine::Render::DrawCapture::System::CleanLookName;
    using Engine::Render::DrawCapture::System::ClearLookOwners;
    using Engine::Render::DrawCapture::System::DecodeLook;
    using Engine::Render::DrawCapture::System::EncodeLook;
    using Engine::Render::DrawCapture::System::EntryInjectionService;
    using Engine::Render::DrawCapture::System::IsActorModel;
    using Engine::Render::DrawCapture::System::IsLookDatum;
    using Engine::Render::DrawCapture::System::IsSameLook;
    using Engine::Render::DrawCapture::System::LookFileName;
    using Engine::Render::DrawCapture::System::LookKeyOf;
    using Engine::Render::DrawCapture::System::WriteAppearance;
    using Engine::Render::DrawCapture::Type::BlockOwner;
    using Engine::Render::DrawCapture::Type::DatumSource;
    using Engine::Render::DrawCapture::Type::EntryTemplate;
    using Engine::Render::DrawCapture::Type::GhostLook;
    using Engine::Render::DrawCapture::Type::GhostLookRequest;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PreparedSlot;
    using Engine::Render::DrawCapture::Type::PreparedSlotKey;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::TheaterModel;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseAppearance;
    using Blam::Layout::Pose::Type::PoseBlockAppearance;

    using Engine::Render::DrawCapture::Type::k_MaxLookNameBytes;
    using Engine::Render::DrawCapture::Type::k_NoLook;
    using Engine::Render::DrawCapture::Type::k_SpartanNodes;

    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace UnitOffset = Blam::Layout::Object::Type::Unit::Offset;

    constexpr std::uint32_t k_Nodes{ 3 };
    constexpr std::uint16_t k_RegionsAt{ 0xA00 };

    // A datum of a biped with its blocks of nodes, regions and change colors, each region byte the seed.
    auto MakeDatum(std::uint8_t seed = 7) -> SavedDatum
    {
        SavedDatum datum{ .ModeTag = 0xE1230456, .NodeCount = k_Nodes, .MeshCount = 12 };
        datum.Datum.assign(0x1000, 0x11);
        const auto block{ [&datum](std::size_t sizeOffset, std::size_t offsetOffset, std::uint16_t size, std::uint16_t offset) {
            std::memcpy(datum.Datum.data() + sizeOffset, &size, sizeof(size));
            std::memcpy(datum.Datum.data() + offsetOffset, &offset, sizeof(offset)); } };
        block(ObjeOffset::k_NodeMatricesSize, ObjeOffset::k_NodeMatricesOffset, static_cast<std::uint16_t>(k_Nodes * sizeof(BoneMatrix)), 0xB00);
        block(ObjeOffset::k_RegionStateSize, ObjeOffset::k_RegionStateOffset, 12, k_RegionsAt);
        block(ObjeOffset::k_Block188Size, ObjeOffset::k_Block188Offset, 48, 0xA40);
        std::fill_n(datum.Datum.begin() + k_RegionsAt, 12, seed);
        return datum;
    }

    auto MakeModel() -> TheaterModel
    {
        TheaterModel model{ .ModeTag = 0xE1230456 };
        model.Mode.Status = ModeStatus::Ok;
        model.Mode.NodeCount = k_Nodes;
        model.Mode.MeshCount = 12;
        return model;
    }
}

TEST(GhostLookTests, ALookReadsBackAsWritten)
{
    const GhostLook look{ .Name = "Noble Six", .Datum = MakeDatum() };
    const std::optional<GhostLook> read{ DecodeLook(EncodeLook(look)) };
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->Name, look.Name);
    EXPECT_EQ(read->Datum.ModeTag, look.Datum.ModeTag);
    EXPECT_EQ(read->Datum.NodeCount, look.Datum.NodeCount);
    EXPECT_EQ(read->Datum.MeshCount, look.Datum.MeshCount);
    EXPECT_EQ(read->Datum.Header.Bytes, look.Datum.Header.Bytes);
    EXPECT_EQ(read->Datum.Datum, look.Datum.Datum);
}

TEST(GhostLookTests, ACutFileAnotherVersionAndAnotherMagicDoNotRead)
{
    const std::vector<std::uint8_t> bytes{ EncodeLook(GhostLook{ .Name = "Six", .Datum = MakeDatum() }) };
    for (const std::size_t size : { std::size_t{ 0 }, std::size_t{ 11 }, std::size_t{ 13 }, std::size_t{ 40 }, bytes.size() - 1 })
    {
        EXPECT_FALSE(DecodeLook(std::span{ bytes }.first(size)).has_value()) << size;
    }

    std::vector<std::uint8_t> otherMagic{ bytes };
    otherMagic[0] ^= 1;
    EXPECT_FALSE(DecodeLook(otherMagic).has_value());

    std::vector<std::uint8_t> otherVersion{ bytes };
    ++otherVersion[4];
    EXPECT_FALSE(DecodeLook(otherVersion).has_value());

    std::vector<std::uint8_t> longer{ bytes };
    longer.push_back(0);
    EXPECT_FALSE(DecodeLook(longer).has_value());

    // The right length with one byte changed, in the middle of the datum.
    std::vector<std::uint8_t> changed{ bytes };
    changed[changed.size() / 2] ^= 1;
    EXPECT_FALSE(DecodeLook(changed).has_value());
}

TEST(GhostLookTests, AnAppearanceIsWrittenOverTheBlocksOfItsSizeAndNothingElse)
{
    const std::vector<std::uint8_t> before{ MakeDatum().Datum };
    const PoseAppearance whole{ .Colors = std::vector<std::uint8_t>(48, 0x22), .Regions = std::vector<std::uint8_t>(12, 0x33) };
    std::vector<std::uint8_t> datum{ before };
    EXPECT_TRUE(WriteAppearance(whole, datum));
    std::vector<std::uint8_t> expected{ before };
    std::fill_n(expected.begin() + 0xA40, 48, std::uint8_t{ 0x22 });
    std::fill_n(expected.begin() + k_RegionsAt, 12, std::uint8_t{ 0x33 });
    EXPECT_EQ(datum, expected);

    // Regions of another count are of another model: the engine would look them up past its own.
    datum = before;
    EXPECT_TRUE(WriteAppearance(PoseAppearance{ .Colors = whole.Colors, .Regions = std::vector<std::uint8_t>(18, 0x33) }, datum));
    EXPECT_TRUE(std::equal(datum.begin() + k_RegionsAt, datum.begin() + k_RegionsAt + 24, before.begin() + k_RegionsAt));

    // Without colors of its size the ones of the datum stay, and the caller is told.
    datum = before;
    EXPECT_FALSE(WriteAppearance(PoseAppearance{ .Colors = std::vector<std::uint8_t>(24, 0x22) }, datum));
    EXPECT_EQ(datum, before);
    std::vector<std::uint8_t> empty{};
    EXPECT_FALSE(WriteAppearance(whole, empty));
}

TEST(GhostLookTests, AnAppearanceTellsTwoObjectsApartAsALookDoes)
{
    const auto appearanceOf{ [](std::uint32_t key) { return std::make_shared<const PoseBlockAppearance>(PoseBlockAppearance{ .Key = key }); } };
    EXPECT_EQ(LookKeyOf(GhostObject{}), k_NoLook);
    EXPECT_EQ(LookKeyOf(GhostObject{ .Look = 5 }), 5u);
    EXPECT_NE(LookKeyOf(GhostObject{ .Appearance = appearanceOf(5) }), 5u);
    EXPECT_EQ(LookKeyOf(GhostObject{ .Appearance = appearanceOf(5) }), LookKeyOf(GhostObject{ .Appearance = appearanceOf(5) }));
    EXPECT_NE(LookKeyOf(GhostObject{ .Appearance = appearanceOf(5) }), LookKeyOf(GhostObject{ .Appearance = appearanceOf(6) }));
}

TEST(GhostLookTests, OnlyAWholeBipedIsADatumOfALook)
{
    EXPECT_TRUE(IsLookDatum(MakeDatum()));

    SavedDatum weapon{ MakeDatum() };
    weapon.Header.Bytes[4] = 2;
    EXPECT_FALSE(IsLookDatum(weapon));

    SavedDatum tooShort{ MakeDatum() };
    tooShort.Datum.resize(0x900);
    EXPECT_FALSE(IsLookDatum(tooShort));

    // The block of regions past the end.
    SavedDatum outside{ MakeDatum() };
    const std::uint16_t offset{ 0xFFF };
    std::memcpy(outside.Datum.data() + ObjeOffset::k_RegionStateOffset, &offset, sizeof(offset));
    EXPECT_FALSE(IsLookDatum(outside));

    // A block of regions inside the datum that the engine would copy past its own: 17 regions, and one that is not whole.
    for (const std::uint16_t size : { std::uint16_t{ 17 * 6 }, std::uint16_t{ 13 } })
    {
        SavedDatum regions{ MakeDatum() };
        std::memcpy(regions.Datum.data() + ObjeOffset::k_RegionStateSize, &size, sizeof(size));
        EXPECT_FALSE(IsLookDatum(regions)) << size;
    }

    SavedDatum otherNodes{ MakeDatum() };
    ++otherNodes.NodeCount;
    EXPECT_FALSE(IsLookDatum(otherNodes));
}

TEST(GhostLookTests, NamesAreCleanedAndEachHasItsOwnFile)
{
    EXPECT_EQ(CleanLookName("  Noble\tSix\n"), "Noble Six");
    EXPECT_EQ(CleanLookName(" \r\n "), "");

    // 62 letters and a character of two bytes: it does not fit whole, so it is left out whole.
    const std::string letters(k_MaxLookNameBytes - 1, 'a');
    EXPECT_EQ(CleanLookName(letters + "\xC3\xB1"), letters);

    for (const std::string_view name : { "..\\..\\evil", "a/b:c*?\"<>|", "CON", "\xC3\x91" "and\xC3\xBA" })
    {
        const std::string file{ LookFileName(name) };
        EXPECT_EQ(file.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-."), std::string::npos) << file;
        EXPECT_EQ(file.find('.'), file.size() - 5) << file;
        EXPECT_NE(file, std::string{ name } + ".look");
    }

    // Names that differ only in what a file name cannot keep, or in their case.
    EXPECT_NE(LookFileName("a b"), LookFileName("a/b"));
    EXPECT_NE(LookFileName("six").substr(4), LookFileName("Six").substr(4));
    EXPECT_EQ(LookFileName("Six"), LookFileName("Six"));
}

TEST(GhostLookTests, ANameKeptAgainReplacesTheLookWithAnotherId)
{
    GhostLookStore store{};
    const std::uint32_t first{ store.Set(GhostLook{ .Name = "Six", .Datum = MakeDatum(1) }) };
    const std::uint32_t other{ store.Set(GhostLook{ .Name = "Carter", .Datum = MakeDatum(2) }) };
    const std::uint32_t second{ store.Set(GhostLook{ .Name = "Six", .Datum = MakeDatum(3) }) };

    EXPECT_NE(first, k_NoLook);
    EXPECT_NE(first, second);
    EXPECT_EQ(store.Find(first), nullptr);
    ASSERT_NE(store.Find(second), nullptr);
    EXPECT_EQ(store.Find(second)->Datum.Datum[k_RegionsAt], 3);
    EXPECT_EQ(store.FindId("Six"), second);
    EXPECT_EQ(store.FindId("Carter"), other);
    EXPECT_EQ(store.FindId("Kat"), k_NoLook);
    EXPECT_EQ(store.ListNames(), (std::vector<std::string>{ "Carter", "Six" }));

    store.RequestSave(GhostLookRequest{ .Name = "Six", .Biped = 5 });
    ASSERT_TRUE(store.TakeSaveRequest().has_value());
    EXPECT_FALSE(store.TakeSaveRequest().has_value());
}

TEST(GhostLookTests, TheDatumIsTheLookElseTheTemplateElseTheSavedOne)
{
    TheaterModel model{ MakeModel() };
    const EntryTemplate entryTemplate{ .Datum = MakeDatum(1).Datum };
    const SavedDatum saved{ MakeDatum(2) };
    const GhostLook look{ .Name = "Six", .Datum = MakeDatum(3) };

    // Without a look, as before: the saved datum until there is a template.
    const DatumSource fromSaved{ ChooseDatum(model, false, nullptr, &saved) };
    EXPECT_EQ(fromSaved.Datum, &saved.Datum);
    EXPECT_TRUE(fromSaved.IsSaved);
    model.Template = &entryTemplate;
    const DatumSource fromTemplate{ ChooseDatum(model, false, nullptr, &saved) };
    EXPECT_EQ(fromTemplate.Datum, &entryTemplate.Datum);
    EXPECT_FALSE(fromTemplate.IsSaved);
    EXPECT_FALSE(fromTemplate.IsLookMissing);

    // The look goes first.
    const DatumSource fromLook{ ChooseDatum(model, true, &look, &saved) };
    EXPECT_EQ(fromLook.Datum, &look.Datum.Datum);
    EXPECT_FALSE(fromLook.IsLookMissing);

    // A look that is gone, or of another model, takes the datum of the model and says so.
    const DatumSource gone{ ChooseDatum(model, true, nullptr, &saved) };
    EXPECT_EQ(gone.Datum, &entryTemplate.Datum);
    EXPECT_TRUE(gone.IsLookMissing);
    GhostLook other{ look };
    ++other.Datum.MeshCount;
    EXPECT_EQ(ChooseDatum(model, true, &other, &saved).Datum, &entryTemplate.Datum);

    model.Template = nullptr;
    EXPECT_EQ(ChooseDatum(model, true, nullptr, nullptr).Datum, nullptr);
}

TEST(GhostLookTests, TheOwnersAreClearedAndTheArmorIsKept)
{
    const SavedDatum before{ MakeDatum() };
    SavedDatum after{ before };
    ClearLookOwners(after.Datum);

    std::uint32_t player{ 0 };
    std::memcpy(&player, after.Datum.data() + UnitOffset::k_ControllingPlayerHandle, sizeof(player));
    EXPECT_EQ(player, 0xFFFFFFFFu);
    EXPECT_TRUE(IsSameLook(before.Datum, after.Datum));
    EXPECT_FALSE(IsSameLook(before.Datum, MakeDatum(8).Datum));

    // The fields past the end of a short datum are left out.
    std::vector<std::uint8_t> tooShort(UnitOffset::k_ControllingPlayerHandle, 0x11);
    ClearLookOwners(tooShort);
    EXPECT_EQ(tooShort.back(), 0x11);
}

TEST(GhostLookTests, TwoLooksOfOneModelShareNothingPrepared)
{
    EXPECT_TRUE(EntryInjectionService::IsOtherOwner(BlockOwner{ .DefinitionTag = 1, .Look = 1 }, BlockOwner{ .DefinitionTag = 1, .Look = 2 }));
    EXPECT_FALSE((InstanceGroupKey{ .DefinitionTag = 1, .Look = 1 } == InstanceGroupKey{ .DefinitionTag = 1, .Look = 2 }));

    const PreparedSlot kept{ .Key = PreparedSlotKey{ .DefinitionTag = 1, .Look = 1 }, .Frame = 10 };
    EXPECT_TRUE(EntryInjectionService::CanReuseSlot(PreparedSlotKey{ .DefinitionTag = 1, .Look = 1 }, kept, 11, true, true, false));
    EXPECT_FALSE(EntryInjectionService::CanReuseSlot(PreparedSlotKey{ .DefinitionTag = 1, .Look = 2 }, kept, 11, true, true, false));
}

TEST(GhostLookTests, OnlyTheModelOfASpartanIsDrawnAsAnActor)
{
    ModeLayout spartan{ .Status = ModeStatus::Ok, .NodeCount = k_SpartanNodes };
    spartan.Inverses.resize(k_SpartanNodes);
    EXPECT_TRUE(IsActorModel(spartan));

    // The monitor of Forge has 4 nodes, and a definition of another map does not read.
    ModeLayout monitor{ .Status = ModeStatus::Ok, .NodeCount = 4 };
    monitor.Inverses.resize(4);
    EXPECT_FALSE(IsActorModel(monitor));
    EXPECT_FALSE(IsActorModel(ModeLayout{}));
    spartan.Status = ModeStatus::NotRead;
    EXPECT_FALSE(IsActorModel(spartan));

    // The local player is the monitor now and was a Spartan before: the actor stays a Spartan.
    spartan.Status = ModeStatus::Ok;
    const ModeLayout unread{};
    const auto modeOf{ [&](std::uint32_t definition) -> const ModeLayout& { return definition == 1 ? spartan : definition == 2 ? monitor : unread; } };
    EXPECT_EQ(ChooseActorDefinition(std::array{ 1u }, modeOf), 1u);
    EXPECT_EQ(ChooseActorDefinition(std::array{ 2u, 3u, 1u }, modeOf), 1u);
    EXPECT_EQ(ChooseActorDefinition(std::array{ 2u, 0u, 3u }, modeOf), 0u);
    EXPECT_EQ(ChooseActorDefinition({}, modeOf), 0u);
}