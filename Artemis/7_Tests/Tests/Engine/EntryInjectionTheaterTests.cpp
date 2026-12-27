#include <gtest/gtest.h>

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import std;

// RE-H1, the ghosts of the theater as objects of the engine: the frames of ghosts shared with their spares, the handles cleared in a copied datum, the file
// of the saved datums, the palettes moved to the shared slot and the times averaged per frame.

namespace
{
    using Engine::Render::DrawCapture::State::EntryInjectionStore;
    using Engine::Render::DrawCapture::State::GhostFrameStore;
    using Engine::Render::DrawCapture::System::EntryInjectionService;
    using Engine::Render::DrawCapture::System::GhostGpuMeter;
    using Engine::Render::DrawCapture::System::GhostLod;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;
    using Engine::Render::DrawCapture::Type::GhostLodMeshNote;
    using Engine::Render::DrawCapture::Type::k_GhostLodErrors;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
    using Engine::Render::DrawCapture::Type::k_GhostLodMaxPixels;
    using Blam::Layout::Pose::Type::PosePart;
    using Engine::Render::DrawCapture::Type::EntryInjectionTimings;
    using Engine::Render::DrawCapture::Type::FarPartLimits;
    using Engine::Render::DrawCapture::Type::GhostDistances;
    using Engine::Render::DrawCapture::Type::GhostGpuTimings;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::LooseObject;

    using Engine::Render::DrawCapture::Type::GhostPassGpu;
    using Engine::Render::DrawCapture::Type::InjectionPass;
    using Engine::Render::DrawCapture::Type::PreparedSlot;
    using Engine::Render::DrawCapture::Type::PreparedSlotKey;
    using Engine::Render::DrawCapture::Type::BlockColorFormat;
    using Engine::Render::DrawCapture::Type::BlockColors;
    using Engine::Render::DrawCapture::Type::BlockOwner;
    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::Type::k_FarPartReferenceFocal;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::WantedBiped;
    using Engine::Render::DrawCapture::Type::k_SavedDatumFile;
    using Engine::Render::DrawCapture::Type::k_ObjectHeaderBytes;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;

    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;

    // return: A datum whose block of change colors, at the offset 0x200, holds the colors.
    auto DatumWithColors(std::span<const std::array<float, 3>> colors) -> std::vector<std::uint8_t>
    {
        constexpr std::int16_t k_Offset{ 0x200 };
        const auto size{ static_cast<std::int16_t>(colors.size_bytes()) };
        std::vector<std::uint8_t> datum(static_cast<std::size_t>(k_Offset) + colors.size_bytes());
        std::memcpy(datum.data() + ObjeOffset::k_Block188Size, &size, sizeof(size));
        std::memcpy(datum.data() + ObjeOffset::k_Block188Offset, &k_Offset, sizeof(k_Offset));
        std::memcpy(datum.data() + k_Offset, colors.data(), colors.size_bytes());
        return datum;
    }
}

TEST(EntryInjectionTheater, GhostFramesAreSharedAndComeBackAsSpares)
{
    GhostFrameStore store{};
    EXPECT_EQ(store.ShareIfNewer(0), nullptr);
    EXPECT_TRUE(store.TakeSpare().Ghosts.empty());

    const auto frameOf{ [](std::size_t ghosts) { return GhostFrame{ .Version = 99, .Ghosts = std::vector<GhostPose>(ghosts) }; } };

    // The reader is given the frame itself with the next version, once.
    store.Publish(frameOf(3));
    std::shared_ptr<const GhostFrame> first{ store.ShareIfNewer(0) };
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->Version, 1u);
    EXPECT_EQ(first->Ghosts.size(), 3u);
    EXPECT_EQ(store.ShareIfNewer(1), nullptr);
    const GhostPose* firstGhosts{ first->Ghosts.data() };

    // A newer frame does not take the one the reader holds: it comes back as a spare, with its memory, when the reader lets it go.
    store.Publish(frameOf(5));
    EXPECT_EQ(store.CountSpares(), 0u);
    std::shared_ptr<const GhostFrame> second{ store.ShareIfNewer(first->Version) };
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(second->Version, 2u);
    EXPECT_EQ(first->Ghosts.data(), firstGhosts);
    first.reset();
    EXPECT_EQ(store.CountSpares(), 1u);
    GhostFrame spare{ store.TakeSpare() };
    EXPECT_EQ(spare.Ghosts.data(), firstGhosts);
    EXPECT_EQ(store.CountSpares(), 0u);

    // A frame nobody reads comes back when the next one is published, and the copy still gives the whole frame.
    store.Publish(std::move(spare));
    second.reset();
    store.Publish(frameOf(2));
    EXPECT_EQ(store.CountSpares(), 2u);
    GhostFrame copy{};
    EXPECT_TRUE(store.CopyIfNewer(0, copy));
    EXPECT_EQ(copy.Version, 4u);
    EXPECT_EQ(copy.Ghosts.size(), 2u);

    // The spares stop at four, and a frame past the most ghosts is cut.
    for (int frame{ 0 }; frame < 4; ++frame) store.Publish(frameOf(1));
    EXPECT_EQ(store.CountSpares(), 4u);
    store.Publish(frameOf(k_MaxGhosts + 3));
    EXPECT_EQ(store.ShareIfNewer(0)->Ghosts.size(), k_MaxGhosts);

    // A cleared store gives an empty frame.
    store.Clear();
    std::shared_ptr<const GhostFrame> cleared{ store.ShareIfNewer(0) };
    ASSERT_NE(cleared, nullptr);
    EXPECT_TRUE(cleared->Ghosts.empty());
}

TEST(EntryInjectionTheater, ClearsTheHandlesOfLiveObjectsInADatum)
{
    // Two headers: index 0 empty, index 1 live with salt 0xE001.
    std::vector<std::uint8_t> headers(2 * k_ObjectHeaderBytes);
    const std::uint16_t salt{ 0xE001 };
    const std::uintptr_t address{ 0x1000 };
    std::memcpy(headers.data() + k_ObjectHeaderBytes, &salt, sizeof(salt));
    std::memcpy(headers.data() + k_ObjectHeaderBytes + 0x10, &address, sizeof(address));

    // A live handle at 4, a handle with another salt at 8, a handle past the table at 12 and a float at 0.
    std::vector<std::uint8_t> datum(16);
    const float value{ 1.5f };
    const std::array<std::uint32_t, 3> handles{ 0xE0010001, 0xE0020001, 0xE0010005 };
    std::memcpy(datum.data(), &value, sizeof(value));
    std::memcpy(datum.data() + 4, handles.data(), sizeof(handles));

    const std::vector<std::size_t> cleared{ EntryInjectionService::ClearObjectHandles(datum, headers) };
    ASSERT_EQ(cleared.size(), 1u);
    EXPECT_EQ(cleared[0], 4u);

    std::array<std::uint32_t, 3> after{};
    std::memcpy(after.data(), datum.data() + 4, sizeof(after));
    EXPECT_EQ(after[0], 0xFFFFFFFFu);
    EXPECT_EQ(after[1], handles[1]);
    EXPECT_EQ(after[2], handles[2]);
}

TEST(EntryInjectionTheater, ALooseObjectIsTheFirstOfItsDefinitionThatHangsFromNoOtherElseAnyOne)
{
    // The datums by their address: a definition and a parent.
    struct Datum
    {
        std::uint32_t Definition{ 0 };
        std::uint32_t Parent{ 0xFFFFFFFF };
    };
    const std::map<std::uintptr_t, Datum> datums{ { 0x1000, { .Definition = 5, .Parent = 0xE0010009 } }, { 0x2000, { .Definition = 5 } }, { 0x3000, { .Definition = 5 } },
        { 0x4000, { .Definition = 6 } }, { 0x5000, { .Definition = 7, .Parent = 0xE0010009 } } };
    const auto read = [&datums](std::uintptr_t address, void* destination, std::size_t bytes) -> bool
    {
        for (const auto& [start, datum] : datums)
        {
            const bool isDefinition{ address == start + ObjeOffset::k_TagHandle };
            if (!isDefinition && address != start + ObjeOffset::k_ParentHandle) continue;
            std::memcpy(destination, isDefinition ? &datum.Definition : &datum.Parent, bytes);
            return true;
        }
        return false;
    };

    // Index 0 is empty, 1 hangs from another, 2 and 3 are of the same definition, 4 is not asked, 5 cannot be read and 6, the only one of its definition, hangs from another.
    constexpr std::array<std::uintptr_t, 7> addresses{ 0, 0x1000, 0x2000, 0x3000, 0x4000, 0x9000, 0x5000 };
    std::vector<std::uint8_t> headers(addresses.size() * k_ObjectHeaderBytes);
    for (std::size_t index{ 1 }; index < addresses.size(); ++index)
    {
        const auto salt{ static_cast<std::uint16_t>(0xE000 + index) };
        std::memcpy(headers.data() + index * k_ObjectHeaderBytes, &salt, sizeof(salt));
        std::memcpy(headers.data() + index * k_ObjectHeaderBytes + 0x10, &addresses[index], sizeof(std::uintptr_t));
    }

    const std::array<std::uint32_t, 3> asked{ 5, 7, 8 };
    EXPECT_EQ(EntryInjectionService::FindLooseObjects(headers, asked, read), (std::vector<LooseObject>{ LooseObject{ .Definition = 5, .Handle = 0xE0020002 },
        LooseObject{ .Definition = 7, .Handle = 0xE0060006 } }));
    EXPECT_TRUE(EntryInjectionService::FindLooseObjects(headers, {}, read).empty());
}

TEST(EntryInjectionTheater, APropAndALooseObjectAreDrawnAlone)
{
    EXPECT_FALSE(EntryInjectionService::IsDrawnAlone(GhostObject{}));
    EXPECT_FALSE(EntryInjectionService::IsDrawnAlone(GhostObject{ .IsBiped = true }));
    EXPECT_TRUE(EntryInjectionService::IsDrawnAlone(GhostObject{ .Prop = 3 }));
    EXPECT_TRUE(EntryInjectionService::IsDrawnAlone(GhostObject{ .IsLoose = true }));
}

TEST(EntryInjectionTheater, SavedDatumsReadBackAsWritten)
{
    SavedDatum first{ .ModeTag = 0xE1230456, .NodeCount = 51, .MeshCount = 12 };
    first.Header.Bytes[4] = 1;
    first.Datum.assign(20304, 0x5A);
    SavedDatum second{ .ModeTag = 0xE7890ABC, .NodeCount = 3, .MeshCount = 1 };
    second.Datum.assign(0x200, 0x11);
    const std::array<SavedDatum, 2> saved{ first, second };

    const std::vector<std::uint8_t> bytes{ EntryInjectionService::EncodeSavedDatums(saved) };
    const auto read{ EntryInjectionService::DecodeSavedDatums(bytes) };
    ASSERT_TRUE(read.has_value());
    ASSERT_EQ(read->size(), 2u);
    EXPECT_EQ((*read)[0].ModeTag, first.ModeTag);
    EXPECT_EQ((*read)[0].NodeCount, first.NodeCount);
    EXPECT_EQ((*read)[0].MeshCount, first.MeshCount);
    EXPECT_EQ((*read)[0].Header.Bytes, first.Header.Bytes);
    EXPECT_EQ((*read)[0].Datum, first.Datum);
    EXPECT_EQ((*read)[1].Datum, second.Datum);

    std::vector<std::uint8_t> cut{ bytes.begin(), bytes.end() - 1 };
    EXPECT_FALSE(EntryInjectionService::DecodeSavedDatums(cut).has_value());

    std::vector<std::uint8_t> otherMagic{ bytes };
    otherMagic[0] = 0;
    EXPECT_FALSE(EntryInjectionService::DecodeSavedDatums(otherMagic).has_value());
}

TEST(EntryInjectionTheater, TheNodesOfTheSavedDatumsAreReadFromTheirFile)
{
    const std::filesystem::path folder{ std::filesystem::temp_directory_path() / "artemis_saved_nodes_test" };
    std::filesystem::remove_all(folder);
    EXPECT_TRUE(EntryInjectionService::ReadSavedNodeCounts(folder).empty());

    std::filesystem::create_directories(folder);
    SavedDatum spartan{ .ModeTag = 0xE1230456, .NodeCount = 82, .MeshCount = 12 };
    spartan.Datum.assign(0x200, 0x5A);
    const std::vector<std::uint8_t> bytes{ EntryInjectionService::EncodeSavedDatums(std::array{ spartan }) };
    const auto write = [&folder](std::span<const std::uint8_t> content) -> void
    {
        std::ofstream stream{ folder / k_SavedDatumFile, std::ios::binary | std::ios::trunc };
        stream.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
    };

    write(bytes);
    EXPECT_EQ(EntryInjectionService::ReadSavedNodeCounts(folder), std::vector<std::uint32_t>{ 82 });

    // A file that is cut counts as one with nothing.
    write(std::span{ bytes }.first(bytes.size() - 1));
    EXPECT_FALSE(EntryInjectionService::ReadDatumFile(folder / k_SavedDatumFile).has_value());
    EXPECT_TRUE(EntryInjectionService::ReadSavedNodeCounts(folder).empty());
    std::filesystem::remove_all(folder);
}

TEST(EntryInjectionTheater, TheBipedAskedForStaysUntilAnotherOneIs)
{
    EntryInjectionStore store{};
    EXPECT_EQ(store.GetWantedBiped(), WantedBiped{});

    const WantedBiped bot{ .Handle = 0xE2000040, .Definition = 0x9A4F3083 };
    store.SetWantedBiped(bot);
    EXPECT_EQ(store.GetWantedBiped(), bot);
    EXPECT_EQ(store.GetWantedBiped(), bot);
    store.SetWantedBiped(WantedBiped{});
    EXPECT_EQ(store.GetWantedBiped().Definition, 0u);
}

TEST(EntryInjectionTheater, PalettesMoveToTheSharedSlotAtTheSameDistance)
{
    // A palette reserved at offset 0x1200 of frame 5, taken out from base 0x1200, and its second palette 0x400 bytes after it, into the slot at 0x9000 of frame 6.
    const std::uint32_t slot{ 6u << 18 | 0x9000u };
    EXPECT_EQ(EntryInjectionService::RebasePalette(5u << 18 | 0x1200u, 0x1200, slot), slot);
    EXPECT_EQ(EntryInjectionService::RebasePalette(5u << 18 | 0x1600u, 0x1200, slot), slot + 0x400u);
    EXPECT_EQ(EntryInjectionService::RebasePalette(0xFFFFFFFFu, 0x1200, slot), 0xFFFFFFFFu);
    EXPECT_EQ(EntryInjectionService::RebasePalette(5u << 18 | 0x1000u, 0x1200, slot), 0xFFFFFFFFu);
}

TEST(EntryInjectionTheater, TimingsAreAveragedPerFrame)
{
    const EntryInjectionTimings sum{ .Frames = 4, .FrameMilliseconds = 66.0f, .DatumMilliseconds = 8.0f, .EngineMilliseconds = 20.0f, .DrawMilliseconds = 12.0f,
        .ModelCalls = 400.0f, .Ghosts = 128.0f, .BuiltObjects = 768.0f, .DroppedObjects = 40.0f, .ReusedObjects = 80.0f, .UnseenObjects = 120.0f, .DistanceFrames = 2, .NearestGhost = 10.0f,
        .MedianGhost = 60.0f, .FarthestGhost = 200.0f, .PresentMilliseconds = 20.0f, .ArtemisPresentMilliseconds = 4.0f };
    const EntryInjectionTimings average{ EntryInjectionService::AverageTimings(sum) };
    EXPECT_EQ(average.Frames, 4u);
    EXPECT_FLOAT_EQ(average.FrameMilliseconds, 16.5f);
    EXPECT_FLOAT_EQ(average.DatumMilliseconds, 2.0f);
    EXPECT_FLOAT_EQ(average.EngineMilliseconds, 5.0f);
    EXPECT_FLOAT_EQ(average.DrawMilliseconds, 3.0f);
    EXPECT_FLOAT_EQ(average.ModelCalls, 100.0f);
    EXPECT_FLOAT_EQ(average.Ghosts, 32.0f);
    EXPECT_FLOAT_EQ(average.BuiltObjects, 192.0f);
    EXPECT_FLOAT_EQ(average.DroppedObjects, 10.0f);
    EXPECT_FLOAT_EQ(average.ReusedObjects, 20.0f);
    EXPECT_FLOAT_EQ(average.UnseenObjects, 30.0f);
    EXPECT_FLOAT_EQ(average.NearestGhost, 5.0f);
    EXPECT_FLOAT_EQ(average.MedianGhost, 30.0f);
    EXPECT_FLOAT_EQ(average.FarthestGhost, 100.0f);
    EXPECT_FLOAT_EQ(average.PresentMilliseconds, 5.0f);
    EXPECT_FLOAT_EQ(average.ArtemisPresentMilliseconds, 1.0f);


    EXPECT_EQ(EntryInjectionService::AverageTimings(EntryInjectionTimings{}).FrameMilliseconds, 0.0f);
}

TEST(EntryInjectionTheater, AZoomThatDoublesM11HalvesTheEffectiveDistance)
{
    EXPECT_FLOAT_EQ(EntryInjectionService::EffectiveDistance(100.0f, 1.5f, 1.5f), 100.0f);
    EXPECT_FLOAT_EQ(EntryInjectionService::EffectiveDistance(100.0f, 3.0f, 1.5f), 50.0f);
    EXPECT_FLOAT_EQ(EntryInjectionService::EffectiveDistance(100.0f, 0.75f, 1.5f), 200.0f);

    // Without a camera nothing is far.
    EXPECT_EQ(EntryInjectionService::EffectiveDistance(1000.0f, 0.0f, 1.5f), 0.0f);
    EXPECT_EQ(EntryInjectionService::EffectiveDistance(1000.0f, -1.0f, 1.5f), 0.0f);
}

TEST(EntryInjectionTheater, EachPartIsDrawnUpToItsLimitAndTheBipedTheRideAndTheFlagsAlways)
{
    const FarPartLimits limits{};
    const std::array<std::pair<PosePart, float>, 4> parts{ { { PosePart::OtherChild, 10.0f }, { PosePart::ArmorAbility, 20.0f },
        { PosePart::UnequippedWeapon, 40.0f }, { PosePart::EquippedWeapon, 60.0f } } };
    for (const auto& [part, limit] : parts)
    {
        EXPECT_TRUE(EntryInjectionService::IsPartDrawn(part, limit, limits));
        EXPECT_FALSE(EntryInjectionService::IsPartDrawn(part, std::nextafter(limit, 1000.0f), limits));
        EXPECT_TRUE(EntryInjectionService::IsPartDrawn(part, 0.0f, limits));
    }

    EXPECT_TRUE(EntryInjectionService::IsPartDrawn(PosePart::Unknown, 100000.0f, limits));

    // The limits are the ones given.
    EXPECT_FALSE(EntryInjectionService::IsPartDrawn(PosePart::EquippedWeapon, 60.0f, FarPartLimits{ .EquippedWeapon = 50.0f }));
}

TEST(EntryInjectionTheater, TheFarPartsAreDroppedByDefaultWithTheLimitsOfD437AndTheStoreKeepsWhatIsSet)
{
    EntryInjectionStore store{};
    EXPECT_TRUE(store.IsDroppingFarParts());
    FarPartLimits limits{ store.GetFarPartLimits() };
    EXPECT_EQ(limits.OtherChild, 10.0f);
    EXPECT_EQ(limits.ArmorAbility, 20.0f);
    EXPECT_EQ(limits.UnequippedWeapon, 40.0f);
    EXPECT_EQ(limits.EquippedWeapon, 60.0f);

    store.SetDroppingFarParts(false);
    store.SetFarPartLimit(PosePart::ArmorAbility, 75.0f);
    store.SetFarPartLimit(PosePart::Unknown, 1.0f);
    limits = store.GetFarPartLimits();
    EXPECT_FALSE(store.IsDroppingFarParts());
    EXPECT_EQ(limits.ArmorAbility, 75.0f);
    EXPECT_EQ(limits.OtherChild, 10.0f);
}

namespace
{
    // A camera at the origin with the zoom of the reference, or with the M11 given.
    GameCamera CameraWithM11(float m11)
    {
        GameCamera camera{};
        camera.M11 = m11;
        return camera;
    }

    PreparedSlotKey KeyAt(float x, std::uint32_t definition = 7, std::uint8_t team = 1)
    {
        return PreparedSlotKey{ .DefinitionTag = definition, .Team = team, .Root = Common::Math::Type::Vec3{ .X = x, .Y = 0.0f, .Z = 0.0f } };
    }

    // Reuse of a slot prepared in frame 10 for the key at x = 100, asked in frame 11 with everything on, a far ghost and an off frame, but for what is changed.
    bool CanReuse(const PreparedSlotKey& key, const PreparedSlot& kept = PreparedSlot{ .Key = KeyAt(100.0f), .Frame = 10 }, std::uint32_t frame = 11,
        bool isHalving = true, bool isFar = true, bool isTurn = false)
    {
        return EntryInjectionService::CanReuseSlot(key, kept, frame, isHalving, isFar, isTurn);
    }
}

TEST(EntryInjectionTheater, AGhostIsFarOnlyBeyondTheThresholdOfTheEffectiveDistance)
{
    const float focal{ k_FarPartReferenceFocal };
    const GameCamera camera{ CameraWithM11(focal) };

    // The edge is near, one step past is far.
    EXPECT_FALSE(EntryInjectionService::IsGhostFar({ 30.0f, 0.0f, 0.0f }, camera, 30.0f));
    EXPECT_TRUE(EntryInjectionService::IsGhostFar({ 30.01f, 0.0f, 0.0f }, camera, 30.0f));
    EXPECT_FALSE(EntryInjectionService::IsGhostFar({ 0.0f, 0.0f, 0.0f }, camera, 30.0f));
    EXPECT_TRUE(EntryInjectionService::IsGhostFar({ 18.0f, 24.0f, 1.0f }, camera, 30.0f));

    // The camera position counts.
    GameCamera moved{ camera };
    moved.Position = Common::Math::Type::Vec3{ .X = 100.0f, .Y = 0.0f, .Z = 0.0f };
    EXPECT_FALSE(EntryInjectionService::IsGhostFar({ 120.0f, 0.0f, 0.0f }, moved, 30.0f));
    EXPECT_TRUE(EntryInjectionService::IsGhostFar({ 0.0f, 0.0f, 0.0f }, moved, 30.0f));

    // A zoom that doubles M11 halves the distance: 50 wu is far at normal zoom and near at double.
    EXPECT_TRUE(EntryInjectionService::IsGhostFar({ 50.0f, 0.0f, 0.0f }, camera, 30.0f));
    EXPECT_FALSE(EntryInjectionService::IsGhostFar({ 50.0f, 0.0f, 0.0f }, CameraWithM11(focal * 2.0f), 30.0f));
    EXPECT_TRUE(EntryInjectionService::IsGhostFar({ 61.0f, 0.0f, 0.0f }, CameraWithM11(focal * 2.0f), 30.0f));

    // Without a camera (M11 not positive) nothing is far.
    EXPECT_FALSE(EntryInjectionService::IsGhostFar({ 5000.0f, 0.0f, 0.0f }, CameraWithM11(0.0f), 30.0f));
}

TEST(EntryInjectionTheater, TheTurnAlternatesEveryFrameAndHalfOfTheGhostsAreInTurnInEachOne)
{
    // The parity is the one of the index of the ghost plus the frame.
    EXPECT_TRUE(EntryInjectionService::IsGhostTurn(0, 10));
    EXPECT_FALSE(EntryInjectionService::IsGhostTurn(0, 11));
    EXPECT_FALSE(EntryInjectionService::IsGhostTurn(1, 10));
    EXPECT_TRUE(EntryInjectionService::IsGhostTurn(1, 11));

    // Four far ghosts: two are prepared in every frame, and a ghost is prepared every other frame.
    for (std::uint32_t frame{ 100 }; frame < 108; ++frame)
    {
        std::size_t inTurn{ 0 };
        for (std::size_t ghost{ 0 }; ghost < 4; ++ghost)
        {
            if (EntryInjectionService::IsGhostTurn(ghost, frame)) ++inTurn;
            EXPECT_NE(EntryInjectionService::IsGhostTurn(ghost, frame), EntryInjectionService::IsGhostTurn(ghost, frame + 1));
        }
        EXPECT_EQ(inTurn, 2u);
    }
}

TEST(EntryInjectionTheater, ASlotIsReusedOnlyInTheFrameRightAfterItsPreparationWithTheSameKeyOfAFarGhostOffItsTurn)
{
    // Everything holds: reused. A root that moved less than 0.5 wu is the same object, 0.6 is not.
    EXPECT_TRUE(CanReuse(KeyAt(100.0f)));
    EXPECT_TRUE(CanReuse(KeyAt(100.4f)));
    EXPECT_TRUE(CanReuse(KeyAt(99.6f)));
    EXPECT_FALSE(CanReuse(KeyAt(100.6f)));
    EXPECT_FALSE(CanReuse(KeyAt(99.4f)));

    // Another definition or another team is another object.
    EXPECT_FALSE(CanReuse(KeyAt(100.0f, 8)));
    EXPECT_FALSE(CanReuse(KeyAt(100.0f, 7, 0)));

    // A slot prepared two frames ago, in this same frame, in a later one, or never is prepared.
    EXPECT_FALSE(CanReuse(KeyAt(100.0f), PreparedSlot{ .Key = KeyAt(100.0f), .Frame = 9 }));
    EXPECT_FALSE(CanReuse(KeyAt(100.0f), PreparedSlot{ .Key = KeyAt(100.0f), .Frame = 11 }));
    EXPECT_FALSE(CanReuse(KeyAt(100.0f), PreparedSlot{ .Key = KeyAt(100.0f), .Frame = 12 }));
    EXPECT_FALSE(CanReuse(KeyAt(100.0f), PreparedSlot{}));

    // Without the box, for a near ghost or on its turn, it is prepared.
    EXPECT_FALSE(CanReuse(KeyAt(100.0f), PreparedSlot{ .Key = KeyAt(100.0f), .Frame = 10 }, 11, false));
    EXPECT_FALSE(CanReuse(KeyAt(100.0f), PreparedSlot{ .Key = KeyAt(100.0f), .Frame = 10 }, 11, true, false));
    EXPECT_FALSE(CanReuse(KeyAt(100.0f), PreparedSlot{ .Key = KeyAt(100.0f), .Frame = 10 }, 11, true, true, true));
}

TEST(EntryInjectionTheater, AFarGhostIsNeverLeftTwoFramesInARowWithoutPreparing)
{
    // A far ghost over eight frames: a frame is reused only when the one before prepared it, so prepared and reused frames alternate.
    PreparedSlot kept{};
    const PreparedSlotKey key{ KeyAt(100.0f) };
    std::uint32_t reusedInARow{ 0 };
    std::uint32_t prepared{ 0 };
    for (std::uint32_t frame{ 20 }; frame < 28; ++frame)
    {
        const bool isTurn{ EntryInjectionService::IsGhostTurn(3, frame) };
        if (EntryInjectionService::CanReuseSlot(key, kept, frame, true, true, isTurn))
        {
            ++reusedInARow;
            EXPECT_LE(reusedInARow, 1u);
            continue;
        }

        reusedInARow = 0;
        ++prepared;
        kept = PreparedSlot{ .Key = key, .Frame = frame };
    }
    EXPECT_EQ(prepared, 5u);

    // Even when the first frame is not its turn, a slot that was never prepared is prepared first and reused after.
    EXPECT_FALSE(EntryInjectionService::CanReuseSlot(key, PreparedSlot{}, 21, true, true, false));
}

TEST(EntryInjectionTheater, TheColorsOfABlockAreTheSecondHalfOfTheOnesOfTheDatumPacked)
{
    const std::array<std::array<float, 3>, 4> colors{ { { 1.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f }, { 1.0f, 0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f } } };
    // 0.5 is 127.5 of 255, cut to 127.
    EXPECT_EQ(EntryInjectionService::PackChangeColors(DatumWithColors(colors)), (BlockColors{ .Colors = { 0xFFFF7F00, 0xFF0000FF }, .Count = 2 }));

    // A block holds four colors at most, the first ones of the second half.
    std::array<std::array<float, 3>, 10> many{};
    many[5] = { 1.0f, 0.0f, 0.0f };
    many[9] = { 0.0f, 1.0f, 0.0f };
    EXPECT_EQ(EntryInjectionService::PackChangeColors(DatumWithColors(many)), (BlockColors{ .Colors = { 0xFFFF0000, 0xFF000000, 0xFF000000, 0xFF000000 }, .Count = 4 }));
}

TEST(EntryInjectionTheater, ADatumWithoutChangeColorsOrWithThemPastItsEndGivesNone)
{
    EXPECT_EQ(EntryInjectionService::PackChangeColors({}), BlockColors{});
    EXPECT_EQ(EntryInjectionService::PackChangeColors(DatumWithColors({})), BlockColors{});

    const std::array<std::array<float, 3>, 2> colors{ { { 1.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f } } };
    std::vector<std::uint8_t> cut{ DatumWithColors(colors) };
    cut.pop_back();
    EXPECT_EQ(EntryInjectionService::PackChangeColors(cut), BlockColors{});
}

TEST(EntryInjectionTheater, TheColorsWrittenToABlockAreAt0x108WithTheirCountAt0x118AndTouchNothingElse)
{
    // The bytes of a pool with a block of 0x270 bytes, whose entry points to +0x120.
    std::vector<std::uint8_t> pool(0x270 * 2, 0xCC);
    const auto entry{ reinterpret_cast<std::uintptr_t>(pool.data()) + 0x270 + 0x120 };
    const std::span<std::uint8_t> renderState{ EntryInjectionService::BoundRenderState(pool, entry) };
    ASSERT_EQ(renderState.data(), pool.data() + 0x270 + 0x120);

    const BlockColors colors{ .Colors = { 0xFFAC0606, 0xFF010203 }, .Count = 2 };
    EntryInjectionService::WriteBlockColors(renderState, colors);

    std::vector<std::uint8_t> expected(0x270 * 2, 0xCC);
    const std::array<std::uint8_t, 17> written{ 0x06, 0x06, 0xAC, 0xFF, 0x03, 0x02, 0x01, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 2 };
    std::ranges::copy(written, expected.begin() + 0x270 + 0x120 + 0x108);
    EXPECT_EQ(pool, expected);
    EXPECT_EQ(EntryInjectionService::ReadBlockColors(renderState), colors);

    // The model render reads the four colors whatever the count, so one left past the count is a difference.
    pool[0x270 + 0x120 + 0x108 + 12] = 1;
    EXPECT_NE(EntryInjectionService::ReadBlockColors(renderState), colors);
}

TEST(EntryInjectionTheater, ARenderStateThatIsNotWholeInsideThePoolIsNotTouched)
{
    std::vector<std::uint8_t> pool(0x270);
    const auto first{ reinterpret_cast<std::uintptr_t>(pool.data()) };
    // The colors and the count end at +0x119.
    EXPECT_FALSE(EntryInjectionService::BoundRenderState(pool, first + 0x270 - 0x119).empty());
    EXPECT_TRUE(EntryInjectionService::BoundRenderState(pool, first + 0x270 - 0x118).empty());
    EXPECT_TRUE(EntryInjectionService::BoundRenderState(pool, first - 1).empty());
    EXPECT_TRUE(EntryInjectionService::BoundRenderState(pool, 0).empty());
    EXPECT_TRUE(EntryInjectionService::BoundRenderState({}, 0).empty());
}

TEST(EntryInjectionTheater, TheDatumOfAGhostOfAFilmMovesForTheLightAndTheRestOfItStays)
{
    // The values of the datum of a warthog at rest: the bit 10 of the second flags, a Havok component and no velocity.
    std::vector<std::uint8_t> datum(0x200, 0x11);
    const std::uint32_t resting{ 0x00000405 };
    const std::uint32_t component{ 0xE35001E8 };
    const std::array<float, 3> still{};
    std::memcpy(datum.data() + ObjeOffset::k_ObjectFlags2, &resting, sizeof(resting));
    std::memcpy(datum.data() + ObjeOffset::k_HavokComponentHandle, &component, sizeof(component));
    std::memcpy(datum.data() + ObjeOffset::k_LinearVelocity, still.data(), sizeof(still));

    std::vector<std::uint8_t> expected{ datum };
    const std::uint32_t moving{ 0x00000005 };
    const std::uint32_t none{ 0xFFFFFFFF };
    const std::array<float, 3> velocity{ 0.0f, 0.0f, -0.06f };
    std::memcpy(expected.data() + ObjeOffset::k_ObjectFlags2, &moving, sizeof(moving));
    std::memcpy(expected.data() + ObjeOffset::k_HavokComponentHandle, &none, sizeof(none));
    std::memcpy(expected.data() + ObjeOffset::k_LinearVelocity, velocity.data(), sizeof(velocity));
    // And no light baked for the place of the object it was copied from.
    std::memcpy(expected.data() + 0x19C, &none, sizeof(none));
    std::memcpy(expected.data() + 0x1A0, &none, sizeof(none));
    EntryInjectionService::WriteLightMovement(datum);
    EXPECT_EQ(datum, expected);

    std::vector<std::uint8_t> cut(0x1A0, 0x11);
    const std::vector<std::uint8_t> before{ cut };
    EntryInjectionService::WriteLightMovement(cut);
    EXPECT_EQ(cut, before);
}

TEST(EntryInjectionTheater, TheLightOfASlotIsStaleWithAnotherObjectOrFarFromWhereItWas)
{
    const PreparedSlotKey key{ .DefinitionTag = 7, .Root = { .X = 10.0f, .Y = 20.0f, .Z = 5.0f } };
    const PreparedSlot before{ .Key = key, .Frame = 3 };
    EXPECT_FALSE(EntryInjectionService::IsLightStale(before, key));
    EXPECT_FALSE(EntryInjectionService::IsLightStale(PreparedSlot{}, key));

    // A step of a vehicle goes from one light to the other, a jump does not.
    EXPECT_FALSE(EntryInjectionService::IsLightStale(before, PreparedSlotKey{ .DefinitionTag = 7, .Root = { .X = 11.0f, .Y = 20.0f, .Z = 5.0f } }));
    EXPECT_TRUE(EntryInjectionService::IsLightStale(before, PreparedSlotKey{ .DefinitionTag = 7, .Root = { .X = 10.0f, .Y = 24.0f, .Z = 5.0f } }));
    EXPECT_TRUE(EntryInjectionService::IsLightStale(before, PreparedSlotKey{ .DefinitionTag = 8, .Root = key.Root }));
}

TEST(EntryInjectionTheater, TwoEqualObjectsOfAFilmAreNotDrawnInAGroup)
{
    const Common::Math::Type::Vec3 root{ .X = 1.0f };
    EXPECT_NE(EntryInjectionService::CellOfSlot(true, 200, 3, root, 0.0f), EntryInjectionService::CellOfSlot(true, 200, 4, root, 0.0f));

    // A training, or the copies of a measurement, stay in groups by place.
    EXPECT_EQ(EntryInjectionService::CellOfSlot(false, 200, 3, root, 0.0f), EntryInjectionService::CellOfSlot(false, 200, 4, root, 0.0f));
    EXPECT_EQ(EntryInjectionService::CellOfSlot(true, 5000, 3, root, 0.0f), EntryInjectionService::CellOfSlot(true, 5000, 4, root, 0.0f));
}

TEST(EntryInjectionTheater, OnlyTheTwoMarksOfTheLightOfABlockAreCleared)
{
    std::vector<std::uint8_t> pool(0x270 * 2, 0xCC);
    std::vector<std::uint8_t> expected{ pool };
    expected[0x270 + 2] = 0;
    expected[0x270 + 3] = 0;
    // The index of a block is the low half of its handle.
    EntryInjectionService::ForgetLight(pool, 0x270, 0x7A110001);
    EXPECT_EQ(pool, expected);

    EntryInjectionService::ForgetLight(pool, 0x270, 0xFFFFFFFF);
    EntryInjectionService::ForgetLight(pool, 0x270, 2);
    EXPECT_EQ(pool, expected);
}

TEST(EntryInjectionTheater, ABlockIsCorrectedOnlyWithTheOptionTheFormatSeenAndOtherColorsInABlockTakenBefore)
{
    const BlockColors red{ .Colors = { 0xFFAC0606 }, .Count = 1 };
    const BlockColors blue{ .Colors = { 0xFF092D98 }, .Count = 1 };
    EXPECT_TRUE(EntryInjectionService::IsBlockCorrected(true, BlockColorFormat::Confirmed, false, red, blue));
    EXPECT_FALSE(EntryInjectionService::IsBlockCorrected(false, BlockColorFormat::Confirmed, false, red, blue));
    EXPECT_FALSE(EntryInjectionService::IsBlockCorrected(true, BlockColorFormat::Unknown, false, red, blue));
    EXPECT_FALSE(EntryInjectionService::IsBlockCorrected(true, BlockColorFormat::Wrong, false, red, blue));
    EXPECT_FALSE(EntryInjectionService::IsBlockCorrected(true, BlockColorFormat::Confirmed, true, red, blue));
    EXPECT_FALSE(EntryInjectionService::IsBlockCorrected(true, BlockColorFormat::Confirmed, false, blue, blue));
}

TEST(EntryInjectionTheater, AColorIsOfAMeasuredTeamWithinTheTolerance)
{
    EXPECT_EQ(EntryInjectionService::TeamOfColor({ 172.0f / 255.0f, 6.0f / 255.0f, 6.0f / 255.0f }), std::uint8_t{ 0 });
    EXPECT_EQ(EntryInjectionService::TeamOfColor({ 9.0f / 255.0f, 45.0f / 255.0f, 152.0f / 255.0f }), std::uint8_t{ 1 });
    EXPECT_EQ(EntryInjectionService::TeamOfColor({ 172.0f / 255.0f, 10.0f / 255.0f, 6.0f / 255.0f }), std::nullopt);
    EXPECT_EQ(EntryInjectionService::TeamOfColor({}), std::nullopt);
}

TEST(EntryInjectionTheater, ABlockIsOfAnotherOwnerWhenItsDefinitionOrItsTeamChanges)
{
    const BlockOwner owner{ .DefinitionTag = 0x9A4F3083, .Team = 0 };
    EXPECT_FALSE(EntryInjectionService::IsOtherOwner(owner, owner));
    EXPECT_TRUE(EntryInjectionService::IsOtherOwner(owner, BlockOwner{ .DefinitionTag = 0x9A4F3083, .Team = 1 }));
    EXPECT_TRUE(EntryInjectionService::IsOtherOwner(owner, BlockOwner{ .DefinitionTag = 0x83671BD9, .Team = 0 }));
}

TEST(EntryInjectionTheater, TheColorsOfTheBlocksAreCorrectedByDefault)
{
    EntryInjectionStore store{};
    EXPECT_TRUE(store.IsCorrectingBlockColors());
    store.SetCorrectingBlockColors(false);
    EXPECT_FALSE(store.IsCorrectingBlockColors());
}

TEST(EntryInjectionTheater, TheFarGhostsAreHalvedBeyond30WuByDefaultAndTheStoreKeepsWhatIsSet)
{
    EntryInjectionStore store{};
    EXPECT_TRUE(store.IsHalvingFarGhosts());
    EXPECT_EQ(store.GetHalfRateDistance(), 30.0f);

    store.SetHalvingFarGhosts(false);
    store.SetHalfRateDistance(75.0f);
    EXPECT_FALSE(store.IsHalvingFarGhosts());
    EXPECT_EQ(store.GetHalfRateDistance(), 75.0f);
}

TEST(EntryInjectionTheater, TheDistancesOfAFrameGiveTheNearestTheMedianAndTheFarthestGhost)
{
    const GhostDistances distances{ EntryInjectionService::SummarizeDistances({ 40.0f, 5.0f, 300.0f, 20.0f, 80.0f }) };
    EXPECT_EQ(distances.Count, 5u);
    EXPECT_FLOAT_EQ(distances.Nearest, 5.0f);
    EXPECT_FLOAT_EQ(distances.Median, 40.0f);
    EXPECT_FLOAT_EQ(distances.Farthest, 300.0f);

    EXPECT_EQ(EntryInjectionService::SummarizeDistances({}).Count, 0u);
}

TEST(EntryInjectionTheater, TheGpuTimesOfThePassesAreReadFromTheTicksAndAveragedPerFrame)
{
    EXPECT_EQ(GhostGpuMeter::ToPassIndex(InjectionPass::Albedo), 0u);
    EXPECT_EQ(GhostGpuMeter::ToPassIndex(InjectionPass::Color), 1u);

    EXPECT_FLOAT_EQ(GhostGpuMeter::ToMilliseconds(1000, 3000, 1000000), 2.0f);
    EXPECT_EQ(GhostGpuMeter::ToMilliseconds(3000, 1000, 1000000), 0.0f);
    EXPECT_EQ(GhostGpuMeter::ToMilliseconds(1000, 3000, 0), 0.0f);

    GhostGpuTimings sum{ .Frames = 2, .Discarded = 1, .FrameMilliseconds = 6.0f };
    sum.Passes[0] = GhostPassGpu{ .Milliseconds = 4.0f, .Vertices = 2000.0, .Primitives = 1000.0 };
    const GhostGpuTimings average{ GhostGpuMeter::AverageTimings(sum) };
    EXPECT_EQ(average.Frames, 2u);
    EXPECT_EQ(average.Discarded, 1u);
    EXPECT_FLOAT_EQ(average.FrameMilliseconds, 3.0f);
    EXPECT_FLOAT_EQ(average.Passes[0].Milliseconds, 2.0f);
    EXPECT_DOUBLE_EQ(average.Passes[0].Vertices, 1000.0);
    EXPECT_DOUBLE_EQ(average.Passes[0].Primitives, 500.0);

    // The copy of the palettes and the rows are averaged over the frames that measured them.
    GhostGpuTimings prepared{ .Frames = 4, .PaletteCopyMilliseconds = 0.6f, .RowsMilliseconds = 9.0f, .PrepareFrames = 3 };
    const GhostGpuTimings preparedAverage{ GhostGpuMeter::AverageTimings(prepared) };
    EXPECT_EQ(preparedAverage.PrepareFrames, 3u);
    EXPECT_FLOAT_EQ(preparedAverage.PaletteCopyMilliseconds, 0.2f);
    EXPECT_FLOAT_EQ(preparedAverage.RowsMilliseconds, 3.0f);

    // GR9b G: the build of the palettes from the nodes is averaged over the same frames (0 in the ones without it), and the frames that had it are kept.
    GhostGpuTimings skinned{ .Frames = 4, .PaletteCopyMilliseconds = 0.6f, .RowsMilliseconds = 9.0f, .PrepareFrames = 3, .SkinMilliseconds = 0.9f, .SkinFrames = 2 };
    const GhostGpuTimings skinnedAverage{ GhostGpuMeter::AverageTimings(skinned) };
    EXPECT_FLOAT_EQ(skinnedAverage.SkinMilliseconds, 0.3f);
    EXPECT_EQ(skinnedAverage.SkinFrames, 2u);
    EXPECT_EQ(preparedAverage.SkinFrames, 0u);
    EXPECT_FLOAT_EQ(preparedAverage.SkinMilliseconds, 0.0f);

    EXPECT_EQ(GhostGpuMeter::AverageTimings(GhostGpuTimings{}).FrameMilliseconds, 0.0f);
}

TEST(EntryInjectionTheater, TheOwnLodLevelFollowsTheDistanceOfEachLevel)
{
    const GhostLodLimits limits{};
    EXPECT_EQ(GhostLod::ChooseLevel(0.0f, limits), 0);
    for (std::size_t level{ 1 }; level <= k_GhostLodLevels; ++level)
    {
        const float distance{ GhostLod::GetLevelDistance(level, limits) };
        EXPECT_EQ(GhostLod::ChooseLevel(distance * 0.99f, limits), level - 1) << level;
        EXPECT_EQ(GhostLod::ChooseLevel(distance * 1.01f, limits), level) << level;
    }

    EXPECT_EQ(GhostLod::ChooseLevel(1.0e6f, limits), k_GhostLodLevels);
}

TEST(EntryInjectionTheater, TheOwnLodLevelsGetTwiceAsFarEachAndStartNear6WorldUnitsWithOnePixel)
{
    const GhostLodLimits limits{ .MaxPixels = 1.0f };
    EXPECT_NEAR(GhostLod::GetLevelDistance(1, limits), 5.9f, 0.1f);
    for (std::size_t level{ 2 }; level <= k_GhostLodLevels; ++level)
    {
        EXPECT_NEAR(GhostLod::GetLevelDistance(level, limits) / GhostLod::GetLevelDistance(level - 1, limits),
            k_GhostLodErrors[level - 1] / k_GhostLodErrors[level - 2], 1.0e-4f);
    }

    EXPECT_TRUE(std::isinf(GhostLod::GetLevelDistance(0, limits)));
    EXPECT_TRUE(std::isinf(GhostLod::GetLevelDistance(k_GhostLodLevels + 1, limits)));
}

TEST(EntryInjectionTheater, MorePixelsOfErrorBringTheOwnLodLevelsCloserAndNoneKeepsTheMeshOfTheEngine)
{
    const GhostLodLimits two{ .MaxPixels = 2.0f };
    EXPECT_NEAR(GhostLod::GetLevelDistance(3, two), GhostLod::GetLevelDistance(3, GhostLodLimits{ .MaxPixels = 1.0f }) / 2.0f, 1.0e-3f);

    const GhostLodLimits none{ .MaxPixels = 0.0f };
    EXPECT_TRUE(std::isinf(GhostLod::GetLevelDistance(1, none)));
    EXPECT_EQ(GhostLod::ChooseLevel(1.0e6f, none), 0);
}

TEST(EntryInjectionTheater, TheOwnLodIsOnByDefaultAndItsMostErrorOnScreenIsClamped)
{
    EntryInjectionStore store{};
    EXPECT_TRUE(store.IsUsingGhostLod());
    EXPECT_EQ(store.GetGhostLodLimits().MaxPixels, 2.0f);
    store.SetGhostLodMaxPixels(2.5f);
    EXPECT_EQ(store.GetGhostLodLimits().MaxPixels, 2.5f);
    store.SetGhostLodMaxPixels(-1.0f);
    EXPECT_EQ(store.GetGhostLodLimits().MaxPixels, 0.0f);
    store.SetGhostLodMaxPixels(100.0f);
    EXPECT_EQ(store.GetGhostLodLimits().MaxPixels, k_GhostLodMaxPixels);
    store.SetGhostLodMaxPixels(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(store.GetGhostLodLimits().MaxPixels, 2.0f);
}

TEST(EntryInjectionTheater, AStripBecomesAListWithItsWindingAndWithoutTheDegenerateTriangles)
{
    // Two strips joined by repeated indices: 0 1 2 3, then 3 4 (degenerate), then 4 5 6.
    const std::array<std::uint16_t, 9> strip{ 0, 1, 2, 3, 3, 4, 4, 5, 6 };
    const std::vector<std::uint32_t> list{ GhostLod::Unstrip(strip) };
    const std::vector<std::uint32_t> expected{ 0, 1, 2, 2, 1, 3, 4, 5, 6 };
    EXPECT_EQ(list, expected);
    EXPECT_TRUE(GhostLod::Unstrip(std::array<std::uint16_t, 2>{ 0, 1 }).empty());
}

TEST(EntryInjectionTheater, TheOwnLodSimplifiesAGridToFewerTrianglesOverItsVertices)
{
    // A wavy grid of 33 x 33 vertices with the position at the start of a vertex of 44 bytes, like the ones of the engine (each error of a level takes a
    // different share of its triangles).
    constexpr std::size_t side{ 33 };
    constexpr std::size_t stride{ 44 };
    std::vector<std::uint8_t> vertices(side * side * stride);
    for (std::size_t y{ 0 }; y < side; ++y)
    {
        for (std::size_t x{ 0 }; x < side; ++x)
        {
            const std::array<float, 3> position{ static_cast<float>(x), static_cast<float>(y),
                3.0f * std::sin(0.4f * static_cast<float>(x)) * std::cos(0.3f * static_cast<float>(y)) };
            std::memcpy(vertices.data() + (y * side + x) * stride, position.data(), sizeof(position));
        }
    }

    std::vector<std::uint32_t> list{};
    for (std::uint32_t y{ 0 }; y + 1 < side; ++y)
    {
        for (std::uint32_t x{ 0 }; x + 1 < side; ++x)
        {
            const std::uint32_t corner{ y * static_cast<std::uint32_t>(side) + x };
            list.insert(list.end(), { corner, corner + 1, corner + static_cast<std::uint32_t>(side), corner + 1, corner + static_cast<std::uint32_t>(side) + 1,
                corner + static_cast<std::uint32_t>(side) });
        }
    }

    GhostLodMeshNote note{};
    const auto levels{ GhostLod::SimplifyLevels(list, vertices.data(), side * side, stride, note) };
    std::size_t previous{ list.size() };
    for (std::size_t level{ 0 }; level < k_GhostLodLevels; ++level)
    {
        ASSERT_FALSE(levels[level].empty());
        EXPECT_EQ(levels[level].size() % 3, 0u);
        EXPECT_LT(levels[level].size(), previous);
        EXPECT_EQ(note.LevelTriangles[level], levels[level].size() / 3);
        EXPECT_TRUE(std::ranges::all_of(levels[level], [](std::uint16_t index) { return index < side * side; }));
        previous = levels[level].size();
    }
}