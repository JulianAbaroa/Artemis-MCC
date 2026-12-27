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
    using Engine::Render::DrawCapture::System::DefinitionOfDatum;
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
    constexpr std::size_t k_HeaderBytes{ Engine::Render::DrawCapture::Type::k_ObjectHeaderBytes };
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

TEST(GhostLookTests, APlainDatumHasTheNodesAndTheAppearanceOfItsModelAndNoOtherBlock)
{
    using Engine::Render::DrawCapture::System::IsDatumOfModel;
    using Engine::Render::DrawCapture::System::MakePlainDatum;
    using Engine::Render::DrawCapture::System::NodeOffsetOf;
    using Engine::Render::DrawCapture::Type::ObjectHeader;
    using Engine::Render::DrawCapture::Type::ObjectShape;

    TheaterModel model{ MakeModel() };
    model.Mode.Tag = model.ModeTag;
    model.Mode.RegionCount = 2;
    // The donor is a weapon that was hidden, by both of its bits, with the special block of regions.
    std::vector<std::uint8_t> donor(0x400, 0x11);
    const std::uint32_t donorFlags{ 0x00004C81 };
    std::memcpy(donor.data() + 0x04, &donorFlags, sizeof(donorFlags));
    ObjectHeader header{};
    header.Bytes[2] = 0xA1;
    header.Bytes[4] = 2;

    const PoseAppearance appearance{ .Colors = std::vector<std::uint8_t>(24, 0x22), .Regions = std::vector<std::uint8_t>(12, 0x33) };
    const ObjectShape sphere{ .Kind = 5, .Center = { 0.5f, 0.0f, 1.0f }, .Radius = 0.75f };
    const std::optional<SavedDatum> made{ MakePlainDatum(donor, header, 0xE4560789, model.Mode, sphere, appearance) };
    ASSERT_TRUE(made);
    EXPECT_TRUE(IsDatumOfModel(*made, model));
    EXPECT_EQ(DefinitionOfDatum(made->Datum), 0xE4560789u);
    EXPECT_EQ(made->Header.Bytes[2], 0x81);
    EXPECT_EQ(made->Header.Bytes[4], 10);
    EXPECT_EQ(made->Datum[0x8E], 10);

    const auto read{ [&made]<typename T>(std::size_t offset, T value) {
        std::memcpy(&value, made->Datum.data() + offset, sizeof(value));
        return value; } };
    EXPECT_EQ(read(0x04, std::uint32_t{}), 0x180u);
    EXPECT_EQ(read(0x20, std::array<float, 3>{}), (std::array<float, 3>{ 0.5f, 0.0f, 1.0f }));
    EXPECT_EQ(read(0x2C, 0.0f), 0.75f);
    // No handle of the donor is left.
    for (const std::size_t offset : { 0xCC, 0xF0, 0xF4, 0x104, 0x19C, 0x1A0 }) EXPECT_EQ(read(offset, std::uint32_t{}), 0xFFFFFFFFu) << offset;

    // Of the eleven blocks only the nodes, the regions and the colors are there, whole and apart.
    std::size_t end{ 0x1B0 };
    for (std::size_t offset{ 0x170 }; offset <= 0x198; offset += 4)
    {
        const auto size{ read(offset, std::uint16_t{}) };
        const auto at{ read(offset + 2, std::uint16_t{}) };
        const std::size_t expected{ offset == 0x178 ? k_Nodes * sizeof(BoneMatrix) : offset == 0x17C ? 12u : offset == 0x188 ? 24u : 0u };
        EXPECT_EQ(size, expected) << offset;
        if (expected == 0)
        {
            EXPECT_EQ(at, 0xFFFF) << offset;
            continue;
        }
        EXPECT_GE(at, end) << offset;
        EXPECT_EQ(at % 8, 0) << offset;
        end = static_cast<std::size_t>(at) + size;
    }
    EXPECT_EQ(end, made->Datum.size());
    const std::optional<std::size_t> nodes{ NodeOffsetOf(made->Datum, k_Nodes) };
    ASSERT_TRUE(nodes);
    EXPECT_EQ(read(*nodes, 0.0f), 1.0f);
    std::vector<std::uint8_t> again{ made->Datum };
    EXPECT_TRUE(WriteAppearance(appearance, again));
    EXPECT_EQ(again, made->Datum);

    // Regions with the special block at their end say so in the flags.
    PoseAppearance special{ appearance };
    special.Regions.resize(12 + 32);
    const std::optional<SavedDatum> tailed{ MakePlainDatum(donor, header, 0xE4560789, model.Mode, ObjectShape{ .Kind = 5 }, special) };
    ASSERT_TRUE(tailed);
    EXPECT_EQ(tailed->Datum[0x05], 0x05);
    float radius{ 0.0f };
    std::memcpy(&radius, tailed->Datum.data() + 0x2C, sizeof(radius));
    EXPECT_GT(radius, 0.0f);

    // The engine reads a unit by the kind of its definition, past the end of a datum like this: a body, a vehicle and the like have none.
    for (const std::uint16_t kind : { std::uint16_t{ 0 }, std::uint16_t{ 1 }, std::uint16_t{ 12 } })
    {
        EXPECT_FALSE(MakePlainDatum(donor, header, 1, model.Mode, ObjectShape{ .Kind = kind, .Radius = 1.0f }, appearance)) << kind;
    }

    // Regions of another model, none, a model that did not read or a donor that is cut give nothing.
    PoseAppearance other{ appearance };
    other.Regions.resize(18);
    EXPECT_FALSE(MakePlainDatum(donor, header, 1, model.Mode, sphere, other));
    EXPECT_FALSE(MakePlainDatum(donor, header, 1, model.Mode, sphere, PoseAppearance{}));
    EXPECT_FALSE(MakePlainDatum(std::span{ donor }.first(0x100), header, 1, model.Mode, sphere, appearance));
    model.Mode.RegionCount = 0;
    EXPECT_FALSE(MakePlainDatum(donor, header, 1, model.Mode, sphere, PoseAppearance{}));
    model.Mode.RegionCount = 2;
    model.Mode.Status = ModeStatus::BadMode;
    EXPECT_FALSE(MakePlainDatum(donor, header, 1, model.Mode, sphere, appearance));
}

TEST(GhostLookTests, TheShapeOfADefinitionIsReadFromItsTag)
{
    using Engine::Render::DrawCapture::System::ReadObjectShape;

    std::array<std::uint8_t, 0x40> tag{};
    const auto put{ [&tag](std::size_t offset, const auto value) { std::memcpy(tag.data() + offset, &value, sizeof(value)); } };
    put(0x00, std::uint16_t{ 5 });
    put(0x0C, 0.25f);
    put(0x10, std::array<float, 3>{ 1.0f, 2.0f, 3.0f });
    Engine::Render::DrawCapture::Type::TargetSources sources{};
    EXPECT_FALSE(ReadObjectShape(sources, 7));
    sources.ResolveTag = [&tag](std::uint32_t handle) -> std::uintptr_t { return handle == 7 ? reinterpret_cast<std::uintptr_t>(tag.data()) : 0; };
    sources.Read = [](std::uintptr_t address, void* destination, std::size_t bytes) -> bool {
        std::memcpy(destination, reinterpret_cast<const void*>(address), bytes);
        return true; };

    const auto shape{ ReadObjectShape(sources, 7) };
    ASSERT_TRUE(shape);
    EXPECT_EQ(shape->Kind, 5);
    EXPECT_EQ(shape->Radius, 0.25f);
    EXPECT_EQ(shape->Center.Z, 3.0f);
    EXPECT_FALSE(ReadObjectShape(sources, 8));

    // A sphere that is not one is left out, and the kind stays.
    put(0x0C, std::numeric_limits<float>::infinity());
    EXPECT_EQ(ReadObjectShape(sources, 7)->Kind, 5);
    EXPECT_EQ(ReadObjectShape(sources, 7)->Radius, 0.0f);
}

TEST(GhostLookTests, ADatumCopiedFromAHiddenObjectIsShown)
{
    std::vector<std::uint8_t> datum(0x10, 0xFF);
    std::vector<std::uint8_t> header(k_HeaderBytes, 0xFF);
    Engine::Render::DrawCapture::System::ShowDatum(datum, header);
    std::vector<std::uint8_t> expected(0x10, 0xFF);
    expected[4] = 0xFE;
    EXPECT_EQ(datum, expected);
    std::vector<std::uint8_t> expectedHeader(k_HeaderBytes, 0xFF);
    expectedHeader[2] = 0xDF;
    EXPECT_EQ(header, expectedHeader);

    std::vector<std::uint8_t> cut(6, 0xFF);
    Engine::Render::DrawCapture::System::ShowDatum(cut, header);
    EXPECT_EQ(cut, (std::vector<std::uint8_t>(6, 0xFF)));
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