#include <gtest/gtest.h>

import Common.Engine.Type;
import Services.Layer;
import Engine.Base.Layer;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.System;
import std;

// What is left of the puppet probe (TEMPORAL, A22 sec. 17): the hide of the draw capture (RE-G2a), the slot of an object in the interpolation buffer and the
// pure parts of the render probe (RE-G1c), the store and the service without the game. The calls to the engine have no test without MCC.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Engine::Base::Puppet::State::PuppetRequestStore;
    using Engine::Base::Puppet::System::CompareContexts;
    using Engine::Base::Puppet::System::DecideObjectHide;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Base::Puppet::Type::ObjectHideAction;
    using Engine::Base::Puppet::System::IsEntrySaltValid;
    using Engine::Base::Puppet::System::FindInterpolationSlot;
    using Engine::Base::Puppet::System::IsFrameNearLimit;
    using Engine::Base::Puppet::System::IsNearCacheLimit;
    using Engine::Base::Puppet::System::MakeFrameRecord;
    using Engine::Base::Puppet::System::MergeFrameRecords;
    using Engine::Base::Puppet::System::PushRenderFrame;
    using Engine::Base::Puppet::System::SummarizeRenderWindow;
    using Engine::Base::Puppet::Type::ContextRelation;
    using Engine::Base::Puppet::Type::RenderCacheSample;
    using Engine::Base::Puppet::Type::RenderContextView;
    using Engine::Base::Puppet::Type::RenderFrameRecord;
    using Engine::Base::Puppet::Type::RenderFrameWindow;
    using Engine::Base::Puppet::Type::k_FrameCacheNormalLimit;
    using Engine::Base::Puppet::Type::k_NearLimitMargin;
    using Engine::Base::Puppet::Type::k_RenderWindowFrames;
}

TEST(PuppetProbeTests, TheSlotOfAnObjectIsFoundByFrameAndIndex)
{
    constexpr std::uintptr_t k_Buffer{ 0x100000000 };
    constexpr std::uintptr_t k_Frame{ 0x1A2B834 };
    constexpr std::uintptr_t k_Slot{ 0x3410 };

    EXPECT_EQ(FindInterpolationSlot(k_Buffer, 0, 0xE5B30000), std::optional<std::uintptr_t>{ k_Buffer });
    EXPECT_EQ(FindInterpolationSlot(k_Buffer, 0, 0xE5B30344), std::optional<std::uintptr_t>{ k_Buffer + (0x344 * k_Slot) });
    EXPECT_EQ(FindInterpolationSlot(k_Buffer, 1, 0xE5B30344), std::optional<std::uintptr_t>{ k_Buffer + k_Frame + (0x344 * k_Slot) });
    EXPECT_EQ(FindInterpolationSlot(k_Buffer, 1, 0x000107FF), std::optional<std::uintptr_t>{ k_Buffer + k_Frame + (0x7FF * k_Slot) });
    EXPECT_EQ(FindInterpolationSlot(k_Buffer, 3, 0x00010001), std::optional<std::uintptr_t>{ k_Buffer + (3 * k_Frame) + k_Slot });
}

TEST(PuppetProbeTests, ThereIsNoSlotForNoBufferAFrameOutOfRangeOrAnIndexOfTheLimitOrMore)
{
    EXPECT_FALSE(FindInterpolationSlot(0, 0, 0x00010001).has_value());
    EXPECT_FALSE(FindInterpolationSlot(0x1000, 4, 0x00010001).has_value());
    EXPECT_FALSE(FindInterpolationSlot(0x1000, 0, 0x00010800).has_value());
    EXPECT_FALSE(FindInterpolationSlot(0x1000, 0, 0xFFFFFFFF).has_value());
}

TEST(PuppetProbeTests, TheServiceWithoutTheGameFindsNoHideAndCallsNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    // No haloreach.dll in the process: object_hide is not found, nothing is called and nothing is dereferenced, whatever the thread context.
    EXPECT_FALSE(base.m_PuppetService.Install());
    EXPECT_FALSE(base.m_PuppetRequestStore.IsHideAvailable());

    base.m_PuppetRequestStore.SetHideRequest(ObjectHide{ .Handle = 0x10005, .IsHidden = true });
    base.m_PuppetService.Update(0);
    base.m_PuppetService.Update(1);

    EXPECT_EQ(base.m_PuppetRequestStore.GetHideApplied(), ObjectHide{});

    base.m_PuppetService.Uninstall();
}

TEST(PuppetProbeTests, TheContextsOfTheRenderAndOfTheGameAreComparedByAddressAndByTable)
{
    const RenderContextView game{ .IsRead = true, .Address = 0x1000, .Table = 0x9000 };

    EXPECT_EQ(CompareContexts(RenderContextView{ .IsRead = true, .Address = 0x1000, .Table = 0x9000 }, game), ContextRelation::Same);
    EXPECT_EQ(CompareContexts(RenderContextView{ .IsRead = true, .Address = 0x2000, .Table = 0x9000 }, game), ContextRelation::SameTable);
    EXPECT_EQ(CompareContexts(RenderContextView{ .IsRead = true, .Address = 0x2000, .Table = 0xA000 }, game), ContextRelation::Different);
    // A table of 0 is no table: two contexts with none are not a mirror.
    EXPECT_EQ(CompareContexts(RenderContextView{ .IsRead = true, .Address = 0x2000, .Table = 0 }, RenderContextView{ .IsRead = true, .Address = 0x3000, .Table = 0 }), ContextRelation::Different);
    EXPECT_EQ(CompareContexts(RenderContextView{}, game), ContextRelation::Unknown);
    EXPECT_EQ(CompareContexts(game, RenderContextView{}), ContextRelation::Unknown);
}

TEST(PuppetProbeTests, TheCacheIsNearTheLimitWithinTheMarginOrPastIt)
{
    EXPECT_FALSE(IsNearCacheLimit(k_FrameCacheNormalLimit - k_NearLimitMargin - 1, k_FrameCacheNormalLimit, k_NearLimitMargin));
    EXPECT_TRUE(IsNearCacheLimit(k_FrameCacheNormalLimit - k_NearLimitMargin, k_FrameCacheNormalLimit, k_NearLimitMargin));
    EXPECT_TRUE(IsNearCacheLimit(k_FrameCacheNormalLimit, k_FrameCacheNormalLimit, k_NearLimitMargin));
    EXPECT_TRUE(IsNearCacheLimit(k_FrameCacheNormalLimit + 1, k_FrameCacheNormalLimit, k_NearLimitMargin));
}

TEST(PuppetProbeTests, AFrameRecordHasTheListFullOnlyWhenTheCountReachesTheCapacity)
{
    EXPECT_FALSE(MakeFrameRecord(RenderCacheSample{ .IsRead = true, .Used = 10, .ObjectCount = 1023, .ObjectCapacity = 1024 }).IsListFull);
    EXPECT_TRUE(MakeFrameRecord(RenderCacheSample{ .IsRead = true, .Used = 10, .ObjectCount = 1024, .ObjectCapacity = 1024 }).IsListFull);
    EXPECT_FALSE(MakeFrameRecord(RenderCacheSample{ .IsRead = true, .Used = 10, .ObjectCount = 5, .ObjectCapacity = 0 }).IsListFull);
    EXPECT_EQ(MakeFrameRecord(RenderCacheSample{ .IsRead = true, .Used = 77, .ObjectCount = 5, .ObjectCapacity = 1024 }).Used, 77);
}

TEST(PuppetProbeTests, TwoReadsOfTheSameFrameKeepTheMostUsedAndTheFullList)
{
    const RenderFrameRecord merged{ MergeFrameRecords(RenderFrameRecord{ .Used = 500, .ObjectCount = 10, .IsListFull = false },
        RenderFrameRecord{ .Used = 20, .ObjectCount = 30, .IsListFull = true }) };

    EXPECT_EQ(merged.Used, 500);
    EXPECT_EQ(merged.ObjectCount, 30);
    EXPECT_TRUE(merged.IsListFull);
}

TEST(PuppetProbeTests, ADeadFrameIsNotNearTheLimit)
{
    EXPECT_FALSE(IsFrameNearLimit(RenderFrameRecord{ .Used = 100, .ObjectCount = 10 }));
    EXPECT_TRUE(IsFrameNearLimit(RenderFrameRecord{ .Used = k_FrameCacheNormalLimit - 100, .ObjectCount = 10 }));
    EXPECT_TRUE(IsFrameNearLimit(RenderFrameRecord{ .Used = 100, .ObjectCount = 1024, .IsListFull = true }));
}

TEST(PuppetProbeTests, TheWindowKeepsTheLastSixHundredFramesAndCountsTheOnesNearTheLimit)
{
    RenderFrameWindow window{};

    EXPECT_EQ(SummarizeRenderWindow(window).Frames, 0u);

    // A frame near the limit and one with the list full, then enough quiet frames to push both out of the window but one.
    PushRenderFrame(window, RenderFrameRecord{ .Used = k_FrameCacheNormalLimit, .ObjectCount = 50 });
    PushRenderFrame(window, RenderFrameRecord{ .Used = 100, .ObjectCount = 1024, .IsListFull = true });

    auto summary{ SummarizeRenderWindow(window) };
    EXPECT_EQ(summary.Frames, 2u);
    EXPECT_EQ(summary.MaxUsed, k_FrameCacheNormalLimit);
    EXPECT_EQ(summary.MaxObjects, 1024);
    EXPECT_EQ(summary.NearLimitFrames, 2u);
    EXPECT_EQ(summary.ListFullFrames, 1u);

    for (std::size_t frame{ 0 }; frame < k_RenderWindowFrames - 1; ++frame) PushRenderFrame(window, RenderFrameRecord{ .Used = 200, .ObjectCount = 7 });

    // The first one (near the limit) went out, the full list is the oldest of the 600.
    summary = SummarizeRenderWindow(window);
    EXPECT_EQ(summary.Frames, k_RenderWindowFrames);
    EXPECT_EQ(summary.MaxUsed, 200);
    EXPECT_EQ(summary.NearLimitFrames, 1u);
    EXPECT_EQ(summary.ListFullFrames, 1u);

    PushRenderFrame(window, RenderFrameRecord{ .Used = 200, .ObjectCount = 7 });

    summary = SummarizeRenderWindow(window);
    EXPECT_EQ(summary.Frames, k_RenderWindowFrames);
    EXPECT_EQ(summary.NearLimitFrames, 0u);
    EXPECT_EQ(summary.ListFullFrames, 0u);
    EXPECT_EQ(summary.MaxObjects, 7);
}

TEST(PuppetProbeTests, AnEntryIsOfTheHandleOnlyInsideTheTableAndWithTheSaltOfTheHandle)
{
    constexpr std::uint32_t k_Handle{ 0xE5B30344 };

    EXPECT_TRUE(IsEntrySaltValid(k_Handle, 2048, 0xE5B3));
    // Another salt: the slot was reused.
    EXPECT_FALSE(IsEntrySaltValid(k_Handle, 2048, 0xE5B4));
    EXPECT_FALSE(IsEntrySaltValid(k_Handle, 2048, 0));
    // The index 0x344 is outside a table of 0x344 entries or fewer, and a table with no capacity has none.
    EXPECT_FALSE(IsEntrySaltValid(k_Handle, 0x344, 0xE5B3));
    EXPECT_TRUE(IsEntrySaltValid(k_Handle, 0x345, 0xE5B3));
    EXPECT_FALSE(IsEntrySaltValid(k_Handle, 0, 0xE5B3));
    EXPECT_FALSE(IsEntrySaltValid(k_Handle, -1, 0xE5B3));
}

TEST(PuppetProbeTests, TheObjectHideIsCalledOnlyForALiveObjectWhoseStateChanged)
{
    const ObjectHide shown{ .Handle = 0x10005, .IsHidden = false };
    const ObjectHide hidden{ .Handle = 0x10005, .IsHidden = true };

    EXPECT_EQ(DecideObjectHide(shown, shown, true), ObjectHideAction::None);
    EXPECT_EQ(DecideObjectHide(hidden, hidden, false), ObjectHideAction::None);
    EXPECT_EQ(DecideObjectHide(hidden, shown, true), ObjectHideAction::Call);
    EXPECT_EQ(DecideObjectHide(shown, hidden, true), ObjectHideAction::Call);

    // A dead object or no object is taken as applied without calling the engine.
    EXPECT_EQ(DecideObjectHide(hidden, shown, false), ObjectHideAction::Drop);
    EXPECT_EQ(DecideObjectHide(ObjectHide{}, hidden, true), ObjectHideAction::Drop);
    EXPECT_EQ(DecideObjectHide(shown, ObjectHide{}, true), ObjectHideAction::Call);
}

TEST(PuppetProbeTests, TheHideRequestAndWhatWasAppliedAreKeptWholeAndDroppedByCleanup)
{
    PuppetRequestStore store{};
    EXPECT_FALSE(store.IsHideAvailable());
    EXPECT_EQ(store.GetHideRequest().Handle, k_NoHandle);
    EXPECT_FALSE(store.GetHideApplied().IsHidden);

    store.SetHideAvailable(true);
    store.SetHideRequest(ObjectHide{ .Handle = 0xABCD0012, .IsHidden = true });
    EXPECT_EQ(store.GetHideRequest(), (ObjectHide{ .Handle = 0xABCD0012, .IsHidden = true }));
    EXPECT_EQ(store.GetHideApplied().Handle, k_NoHandle);

    store.SetHideApplied(store.GetHideRequest());
    EXPECT_EQ(store.GetHideApplied(), store.GetHideRequest());

    store.Cleanup();
    EXPECT_EQ(store.GetHideRequest(), ObjectHide{});
    EXPECT_EQ(store.GetHideApplied(), ObjectHide{});
    EXPECT_TRUE(store.IsHideAvailable());
}