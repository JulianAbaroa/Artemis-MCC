#include <gtest/gtest.h>

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Blam.Layout.Pose.Type;
import std;

// RE-H1, the ghosts of the theater as objects of the engine: the handles cleared in a copied datum, the file of the saved datums, the palettes moved to the
// shared slot and the times averaged per frame.

namespace
{
    using Engine::Render::DrawCapture::State::EntryInjectionStore;
    using Engine::Render::DrawCapture::System::EntryInjectionService;
    using Blam::Layout::Pose::Type::PosePart;
    using Engine::Render::DrawCapture::Type::EntryInjectionTimings;
    using Engine::Render::DrawCapture::Type::FarPartLimits;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::k_ObjectHeaderBytes;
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
        .ModelCalls = 400.0f, .Ghosts = 128.0f, .BuiltObjects = 768.0f, .DroppedObjects = 40.0f };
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
    const std::array<std::pair<PosePart, float>, 4> parts{ { { PosePart::OtherChild, 20.0f }, { PosePart::ArmorAbility, 50.0f },
        { PosePart::UnequippedWeapon, 100.0f }, { PosePart::EquippedWeapon, 200.0f } } };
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
    EXPECT_EQ(limits.OtherChild, 20.0f);
    EXPECT_EQ(limits.ArmorAbility, 50.0f);
    EXPECT_EQ(limits.UnequippedWeapon, 100.0f);
    EXPECT_EQ(limits.EquippedWeapon, 200.0f);

    store.SetDroppingFarParts(false);
    store.SetFarPartLimit(PosePart::ArmorAbility, 75.0f);
    store.SetFarPartLimit(PosePart::Unknown, 1.0f);
    limits = store.GetFarPartLimits();
    EXPECT_FALSE(store.IsDroppingFarParts());
    EXPECT_EQ(limits.ArmorAbility, 75.0f);
    EXPECT_EQ(limits.OtherChild, 20.0f);
}