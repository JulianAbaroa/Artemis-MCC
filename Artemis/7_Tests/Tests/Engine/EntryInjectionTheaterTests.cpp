#include <gtest/gtest.h>

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import std;

// RE-H1, the ghosts of the theater as objects of the engine: the handles cleared in a copied datum, the file of the saved datums, and the store that says the
// entries draw the ghosts.

namespace
{
    using Engine::Render::DrawCapture::State::GhostFrameStore;
    using Engine::Render::DrawCapture::System::EntryInjectionService;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::k_ObjectHeaderBytes;
}

TEST(EntryInjectionTheater, TheGhostStoreSaysWhenTheEntriesDrawTheGhosts)
{
    GhostFrameStore store{};
    EXPECT_FALSE(store.IsDrawnByEntries());

    store.SetDrawnByEntries(true);
    EXPECT_TRUE(store.IsDrawnByEntries());

    store.SetDrawnByEntries(false);
    EXPECT_FALSE(store.IsDrawnByEntries());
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
