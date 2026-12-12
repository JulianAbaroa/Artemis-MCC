#include <gtest/gtest.h>

import Common.Engine.Type;
import Services.Layer;
import Engine.Base.Layer;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.System;
import std;

// What is left of the puppet probe (TEMPORAL, A22 sec. 17): the hide of the draw capture (RE-G2a), the slot of an object in the interpolation buffer, the
// entry check of the render probe, the store and the service without the game. The calls to the engine have no test without MCC.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Engine::Base::Puppet::State::PuppetRequestStore;
    using Engine::Base::Puppet::System::DecideObjectHide;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Base::Puppet::Type::ObjectHideAction;
    using Engine::Base::Puppet::System::IsEntrySaltValid;
    using Engine::Base::Puppet::System::FindInterpolationSlot;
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