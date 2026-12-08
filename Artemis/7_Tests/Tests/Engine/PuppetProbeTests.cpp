#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Services.Layer;
import Engine.Base.Layer;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.System;
import Blam.Layout.Object.Type;
import std;

// The puppet probe (TEMPORAL RE-G1a, D416): the pure decisions (where a puppet stands, how many nodes are copied, the translation of a matrix, what the
// requests turn into), the two stores and the service without the game. The calls to the engine have no test without MCC.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Engine::Base::Puppet::State::PuppetRequestStore;
    using Engine::Base::Puppet::State::PuppetStatusStore;
    using Engine::Base::Puppet::System::CanCopyBlock;
    using Engine::Base::Puppet::System::ChooseRenderSlotMode;
    using Engine::Base::Puppet::System::CompareContexts;
    using Engine::Base::Puppet::System::DecideInterpolationBlock;
    using Engine::Base::Puppet::System::DescribeInterpolationBlock;
    using Engine::Base::Puppet::System::DescribeFailure;
    using Engine::Base::Puppet::System::DiagnoseFailure;
    using Engine::Base::Puppet::System::GetPoolDelta;
    using Engine::Base::Puppet::System::GetSlotSpanBytes;
    using Engine::Base::Puppet::System::ListChildren;
    using Engine::Base::Puppet::System::IsSourceFrameCopyable;
    using Engine::Base::Puppet::System::MarkSlotValid;
    using Engine::Base::Puppet::System::WriteValidSlot;
    using Engine::Base::Puppet::Type::InterpolationBlock;
    using Engine::Base::Puppet::Type::InterpolationConditions;
    using Engine::Base::Puppet::Type::PuppetBudget;
    using Engine::Base::Puppet::Type::PuppetFailure;
    using Engine::Base::Puppet::Type::PuppetHandles;
    using Engine::Base::Puppet::Type::k_PoolFailureMargin;
    using Engine::Base::Puppet::Type::RenderSlotMode;
    using Engine::Base::Puppet::Type::k_InterpolationBlockCount;
    using Engine::Base::Puppet::Type::k_InterpolationSlotHandleOffset;
    using Engine::Base::Puppet::Type::k_InterpolationSlotMatricesOffset;
    using Engine::Base::Puppet::Type::k_InterpolationSlotStride;
    using Engine::Base::Puppet::Type::k_InterpolationSlotTagOffset;
    using Engine::Base::Puppet::Type::k_InterpolationSlotVectorsOffset;
    using Engine::Base::Puppet::System::ComputeMirrorDistances;
    using Engine::Base::Puppet::System::DecideFreeze;
    using Engine::Base::Puppet::System::DecideObjectHide;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Base::Puppet::Type::ObjectHideAction;
    using Engine::Base::Puppet::System::DecideWriteAfterSim;
    using Engine::Base::Puppet::System::IsEntrySaltValid;
    using Engine::Base::Puppet::Type::NodeTranslations;
    using Engine::Base::Puppet::Type::PuppetWritePoint;
    using Engine::Base::Puppet::Type::k_EntryUpdateBit;
    using Engine::Base::Puppet::System::CountPuppetNodes;
    using Engine::Base::Puppet::System::DecidePuppetActions;
    using Engine::Base::Puppet::System::FindInterpolationSlot;
    using Engine::Base::Puppet::System::IsFrameNearLimit;
    using Engine::Base::Puppet::System::IsNearCacheLimit;
    using Engine::Base::Puppet::System::IsRenderSlotNodeCountValid;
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
    using Engine::Base::Puppet::System::PlacePuppet;
    using Engine::Base::Puppet::System::TranslateBoneMatrix;
    using Engine::Base::Puppet::Type::PuppetStatus;
    using Engine::Base::Puppet::Type::k_MaxPuppets;
    using Engine::Base::Puppet::Type::k_OffsetDefault;
    using Engine::Base::Puppet::Type::k_OffsetMax;
    using Engine::Base::Puppet::Type::k_OffsetMin;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    constexpr float k_Tolerance{ 1e-5f };
}

TEST(PuppetProbeTests, TheFirstPuppetStandsToTheRightOfTheSourceAtTheOffset)
{
    // Facing +X, the right of the source is -Y.
    const Vec3 place{ PlacePuppet(Vec3{ 10.0f, 20.0f, 3.0f }, Vec3{ 1.0f, 0.0f, 0.0f }, 1.5f, 0) };
    EXPECT_NEAR(place.X, 10.0f, k_Tolerance);
    EXPECT_NEAR(place.Y, 20.0f - 1.5f, k_Tolerance);
    EXPECT_NEAR(place.Z, 3.0f, k_Tolerance);
}

TEST(PuppetProbeTests, ThePuppetsFillSquareRingsAroundTheSourceOnceEachAndNeverOnTheSource)
{
    // Offset 2: radius 20 cells, 1680 cells. Facing +X, a cell (x, y) is at (2 * y, -2 * x).
    constexpr float k_Offset{ 2.0f };
    std::set<std::pair<int, int>> cells{};
    for (std::size_t slot{ 0 }; slot < 1680; ++slot)
    {
        const Vec3 place{ PlacePuppet(Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, k_Offset, slot) };
        const int x{ static_cast<int>(std::lround(-place.Y / k_Offset)) };
        const int y{ static_cast<int>(std::lround(place.X / k_Offset)) };
        const int ring{ (std::max)(std::abs(x), std::abs(y)) };

        EXPECT_GE(ring, 1) << "slot " << slot;
        EXPECT_LE(ring, 20) << "slot " << slot;
        EXPECT_EQ(ring, slot < 8 ? 1 : (slot < 24 ? 2 : ring)) << "slot " << slot;
        EXPECT_TRUE(cells.insert({ x, y }).second) << "slot " << slot;
    }

    EXPECT_EQ(cells.size(), 1680u);
}

TEST(PuppetProbeTests, TheSlotsWrapAfterTheCellsInsideTheRadiusSoThePuppetsStayWithinFortyUnits)
{
    // Offset 5: radius 8 cells, 288 cells, 40 units.
    const Vec3 first{ PlacePuppet(Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, 5.0f, 0) };
    const Vec3 wrapped{ PlacePuppet(Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, 5.0f, 288) };
    EXPECT_NEAR(wrapped.X, first.X, k_Tolerance);
    EXPECT_NEAR(wrapped.Y, first.Y, k_Tolerance);

    for (std::size_t slot{ 0 }; slot < 2000; ++slot)
    {
        const Vec3 place{ PlacePuppet(Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, 5.0f, slot) };
        EXPECT_LE(std::abs(place.X), 40.0f + k_Tolerance) << "slot " << slot;
        EXPECT_LE(std::abs(place.Y), 40.0f + k_Tolerance) << "slot " << slot;
    }
}

TEST(PuppetProbeTests, TheRightFollowsTheForwardOnTheHorizontalPlaneAndIgnoresItsPitch)
{
    // Facing +Y (and looking up), the right is +X.
    const Vec3 place{ PlacePuppet(Vec3{}, Vec3{ 0.0f, 0.6f, 0.8f }, 2.0f, 0) };
    EXPECT_NEAR(place.X, 2.0f, k_Tolerance);
    EXPECT_NEAR(place.Y, 0.0f, k_Tolerance);
    EXPECT_NEAR(place.Z, 0.0f, k_Tolerance);
}

TEST(PuppetProbeTests, AForwardStraightUpHasNoRightSoTheWorldOneIsTaken)
{
    const Vec3 place{ PlacePuppet(Vec3{}, Vec3{ 0.0f, 0.0f, 1.0f }, 1.0f, 0) };
    EXPECT_NEAR(place.X, 0.0f, k_Tolerance);
    EXPECT_NEAR(place.Y, -1.0f, k_Tolerance);
    EXPECT_NEAR(place.Z, 0.0f, k_Tolerance);
}

TEST(PuppetProbeTests, TheNodesCopiedAreTheSmallerBlockInWholeMatrices)
{
    constexpr std::uint16_t k_Matrix{ sizeof(BoneMatrix) };

    EXPECT_EQ(CountPuppetNodes(static_cast<std::uint16_t>(40 * k_Matrix), static_cast<std::uint16_t>(40 * k_Matrix)), 40u);
    EXPECT_EQ(CountPuppetNodes(static_cast<std::uint16_t>(40 * k_Matrix), static_cast<std::uint16_t>(30 * k_Matrix)), 30u);
    EXPECT_EQ(CountPuppetNodes(static_cast<std::uint16_t>(10 * k_Matrix), static_cast<std::uint16_t>(30 * k_Matrix)), 10u);
    EXPECT_EQ(CountPuppetNodes(static_cast<std::uint16_t>((10 * k_Matrix) + 7), static_cast<std::uint16_t>(30 * k_Matrix)), 10u);
    EXPECT_EQ(CountPuppetNodes(0, static_cast<std::uint16_t>(30 * k_Matrix)), 0u);
    EXPECT_EQ(CountPuppetNodes(k_Matrix - 1, k_Matrix), 0u);
}

TEST(PuppetProbeTests, ATranslatedMatrixKeepsItsScaleAndRotationAndMovesOnlyItsTranslation)
{
    BoneMatrix matrix{};
    matrix.Scale = 1.25f;
    for (std::size_t index{ 0 }; index < matrix.Rotation.size(); ++index) matrix.Rotation[index] = static_cast<float>(index) + 0.5f;
    matrix.Translation = { 1.0f, 2.0f, 3.0f };

    const BoneMatrix moved{ TranslateBoneMatrix(matrix, Vec3{ 0.5f, -2.0f, 10.0f }) };

    EXPECT_FLOAT_EQ(moved.Scale, 1.25f);
    EXPECT_EQ(moved.Rotation, matrix.Rotation);
    EXPECT_FLOAT_EQ(moved.Translation[0], 1.5f);
    EXPECT_FLOAT_EQ(moved.Translation[1], 0.0f);
    EXPECT_FLOAT_EQ(moved.Translation[2], 13.0f);
    EXPECT_FLOAT_EQ(matrix.Translation[0], 1.0f);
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

TEST(PuppetProbeTests, TheNodesOfASlotAreAtLeastOneAndFitInIt)
{
    EXPECT_FALSE(IsRenderSlotNodeCountValid(0));
    EXPECT_TRUE(IsRenderSlotNodeCountValid(1));
    EXPECT_TRUE(IsRenderSlotNodeCountValid(100));
    // The slot spans from +4 to +0x3414: 0x48 + 255 * 0x34 = 0x3414 is the last that fits.
    EXPECT_TRUE(IsRenderSlotNodeCountValid(254));
    EXPECT_TRUE(IsRenderSlotNodeCountValid(255));
    EXPECT_FALSE(IsRenderSlotNodeCountValid(256));
}

TEST(PuppetProbeTests, ABlockIsCopiedOnlyWithTheSameNonZeroSizeAndInsideBothDatums)
{
    EXPECT_TRUE(CanCopyBlock(0x20, 0x100, 0x200, 0x20, 0x180, 0x300));
    EXPECT_TRUE(CanCopyBlock(0x20, 0x1E0, 0x200, 0x20, 0x2E0, 0x300));
    EXPECT_FALSE(CanCopyBlock(0x20, 0x100, 0x200, 0x24, 0x180, 0x300));
    EXPECT_FALSE(CanCopyBlock(0, 0xFFFF, 0x200, 0, 0xFFFF, 0x300));
    EXPECT_FALSE(CanCopyBlock(0x20, 0x1E1, 0x200, 0x20, 0x180, 0x300));
    EXPECT_FALSE(CanCopyBlock(0x20, 0x100, 0x200, 0x20, 0x2E1, 0x300));
    EXPECT_FALSE(CanCopyBlock(0x20, 0xFFF0, 0x200, 0x20, 0x180, 0x300));
}

TEST(PuppetProbeTests, TheRenderSlotModeIsValidByDefaultAndTheAppearanceIsOnAndBothStayAfterCleanup)
{
    PuppetRequestStore store{};
    EXPECT_EQ(store.GetRenderSlotMode(), RenderSlotMode::Valid);
    EXPECT_TRUE(store.IsCopyAppearance());

    store.SetRenderSlotMode(RenderSlotMode::Matrices);
    store.SetCopyAppearance(false);
    store.Cleanup();
    EXPECT_EQ(store.GetRenderSlotMode(), RenderSlotMode::Matrices);
    EXPECT_FALSE(store.IsCopyAppearance());

    store.SetRenderSlotMode(RenderSlotMode::Off);
    EXPECT_EQ(store.GetRenderSlotMode(), RenderSlotMode::Off);
}

TEST(PuppetProbeTests, WithNoRequestsNothingHappens)
{
    const auto actions{ DecidePuppetActions(0, false, 5, k_MaxPuppets) };
    EXPECT_FALSE(actions.IsDeleteAll);
    EXPECT_EQ(actions.Spawn, 0u);
    EXPECT_EQ(actions.Rejected, 0u);
}

TEST(PuppetProbeTests, TheSpawnsAreServedUnderTheLimit)
{
    const auto actions{ DecidePuppetActions(10, false, 3, k_MaxPuppets) };
    EXPECT_EQ(actions.Spawn, 10u);
    EXPECT_EQ(actions.Rejected, 0u);
}

TEST(PuppetProbeTests, TheSpawnsThatDoNotFitAreRejected)
{
    const auto actions{ DecidePuppetActions(10, false, k_MaxPuppets - 4, k_MaxPuppets) };
    EXPECT_EQ(actions.Spawn, 4u);
    EXPECT_EQ(actions.Rejected, 6u);
}

TEST(PuppetProbeTests, DeletingEverythingMakesRoomForTheSpawnsOfTheSameUpdate)
{
    const auto actions{ DecidePuppetActions(10, true, k_MaxPuppets, k_MaxPuppets) };
    EXPECT_TRUE(actions.IsDeleteAll);
    EXPECT_EQ(actions.Spawn, 10u);
    EXPECT_EQ(actions.Rejected, 0u);
}

TEST(PuppetProbeTests, TheRequestStoreStartsWithTheControlsAtTheirDefaults)
{
    PuppetRequestStore store{};
    EXPECT_FLOAT_EQ(store.GetOffset(), k_OffsetDefault);
    EXPECT_TRUE(store.IsPhysicsOff());
    EXPECT_TRUE(store.IsMatrixWrite());
    EXPECT_EQ(store.GetSourceBiped(), k_NoHandle);
    EXPECT_EQ(store.TakeSpawns(), 0u);
    EXPECT_FALSE(store.TakeDeleteAll());
}

TEST(PuppetProbeTests, TheOffsetIsClampedAndANonNumberCountsAsTheDefault)
{
    PuppetRequestStore store{};

    store.SetOffset(0.0f);
    EXPECT_FLOAT_EQ(store.GetOffset(), k_OffsetMin);

    store.SetOffset(100.0f);
    EXPECT_FLOAT_EQ(store.GetOffset(), k_OffsetMax);

    store.SetOffset(2.25f);
    EXPECT_FLOAT_EQ(store.GetOffset(), 2.25f);

    store.SetOffset(std::numeric_limits<float>::quiet_NaN());
    EXPECT_FLOAT_EQ(store.GetOffset(), k_OffsetDefault);
}

TEST(PuppetProbeTests, TheRequestsAreTakenOnceAndCleanupDropsThemKeepingTheControls)
{
    PuppetRequestStore store{};
    store.AddSpawns(1);
    store.AddSpawns(10);
    store.RequestDeleteAll();
    store.SetSourceBiped(0x12340001);
    store.SetPhysicsOff(false);
    store.SetMatrixWrite(false);
    store.SetOffset(3.0f);

    EXPECT_EQ(store.TakeSpawns(), 11u);
    EXPECT_EQ(store.TakeSpawns(), 0u);
    EXPECT_TRUE(store.TakeDeleteAll());
    EXPECT_FALSE(store.TakeDeleteAll());

    store.AddSpawns(5);
    store.RequestDeleteAll();
    store.Cleanup();

    EXPECT_EQ(store.TakeSpawns(), 0u);
    EXPECT_FALSE(store.TakeDeleteAll());
    EXPECT_EQ(store.GetSourceBiped(), k_NoHandle);
    EXPECT_FALSE(store.IsPhysicsOff());
    EXPECT_FALSE(store.IsMatrixWrite());
    EXPECT_FLOAT_EQ(store.GetOffset(), 3.0f);
}

TEST(PuppetProbeTests, TheStatusStoreGivesBackWhatWasPublished)
{
    PuppetStatusStore store{};
    EXPECT_EQ(store.Get().Alive, 0u);

    store.Publish(PuppetStatus{ .Alive = 7, .Requested = 10, .Created = 8, .Failed = 2, .WritesPerTick = 7, .Faults = 1, .WriteNanoseconds = 12345,
        .SlotsWritten = 20, .SlotsNoBuffer = 1, .SlotsInactive = 2, .SlotsInsideTick = 7, .SlotsForeign = 3, .SlotsInvalid = 4, .AppearanceCopied = 5, .AppearanceSkipped = 6,
        .FirstHandle = 0xE5B30010, .SourceHandle = 0xE5B30001, .FirstDelta = { 1.0f, 2.0f, 3.0f }, .FrozenPuppets = 9, .FreezeRestored = 11,
        .SlotPuppets = 80, .SlotsSourceInvalid = 13, .SlotNanoseconds = 54321, .SlotBytes = 600000 });
    const PuppetStatus status{ store.Get() };

    EXPECT_EQ(status.Alive, 7u);
    EXPECT_EQ(status.Requested, 10u);
    EXPECT_EQ(status.Created, 8u);
    EXPECT_EQ(status.Failed, 2u);
    EXPECT_EQ(status.WritesPerTick, 7u);
    EXPECT_EQ(status.Faults, 1u);
    EXPECT_EQ(status.WriteNanoseconds, 12345u);
    EXPECT_EQ(status.SlotsWritten, 20u);
    EXPECT_EQ(status.SlotsNoBuffer, 1u);
    EXPECT_EQ(status.SlotsInactive, 2u);
    EXPECT_EQ(status.SlotsInsideTick, 7u);
    EXPECT_EQ(status.SlotsForeign, 3u);
    EXPECT_EQ(status.SlotsInvalid, 4u);
    EXPECT_EQ(status.AppearanceCopied, 5u);
    EXPECT_EQ(status.AppearanceSkipped, 6u);
    EXPECT_EQ(status.FirstHandle, 0xE5B30010u);
    EXPECT_EQ(status.SourceHandle, 0xE5B30001u);
    EXPECT_FLOAT_EQ(status.FirstDelta.Y, 2.0f);
    EXPECT_EQ(status.FrozenPuppets, 9u);
    EXPECT_EQ(status.FreezeRestored, 11u);
    EXPECT_EQ(status.SlotPuppets, 80u);
    EXPECT_EQ(status.SlotsSourceInvalid, 13u);
    EXPECT_EQ(status.SlotNanoseconds, 54321u);
    EXPECT_EQ(status.SlotBytes, 600000u);
}

TEST(PuppetProbeTests, TheStatusStoreGivesBackTheHandlesOfThePuppets)
{
    PuppetStatusStore store{};
    EXPECT_TRUE(store.GetHandles().empty());

    PuppetHandles handles{};
    handles.push_back(0xE5B30010);
    handles.push_back(0xE5B30011);
    store.PublishHandles(handles);

    const PuppetHandles read{ store.GetHandles() };
    ASSERT_EQ(read.size(), 2u);
    EXPECT_EQ(read[1], 0xE5B30011u);

    store.PublishHandles(PuppetHandles{});
    EXPECT_TRUE(store.GetHandles().empty());
}

TEST(PuppetProbeTests, TheServiceWithoutTheGameInstallsNothingAndDropsTheRequests)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    // No haloreach.dll in the process: no function is found, nothing is called and nothing is dereferenced, whatever the thread context.
    EXPECT_FALSE(base.m_PuppetService.Install());

    base.m_PuppetRequestStore.AddSpawns(3);
    base.m_PuppetRequestStore.RequestDeleteAll();
    base.m_PuppetService.Update(0);
    base.m_PuppetService.Update(1);
    base.m_PuppetService.WriteMatrices(0);
    base.m_PuppetService.WriteMatrices(1);

    EXPECT_EQ(base.m_PuppetRequestStore.TakeSpawns(), 0u);
    EXPECT_FALSE(base.m_PuppetRequestStore.TakeDeleteAll());
    EXPECT_EQ(base.m_PuppetStatusStore.Get().Alive, 0u);
    EXPECT_EQ(base.m_PuppetStatusStore.Get().Created, 0u);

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

TEST(PuppetProbeTests, TheWritePointIsAfterSimByDefaultAndTheFreezeIsOff)
{
    PuppetRequestStore store{};

    EXPECT_EQ(store.GetWritePoint(), PuppetWritePoint::AfterSim);
    EXPECT_FALSE(store.IsFreezeUpdate());

    store.SetWritePoint(PuppetWritePoint::TickEnd);
    store.SetFreezeUpdate(true);
    EXPECT_EQ(store.GetWritePoint(), PuppetWritePoint::TickEnd);
    EXPECT_TRUE(store.IsFreezeUpdate());

    // The controls stay between matches.
    store.Cleanup();
    EXPECT_EQ(store.GetWritePoint(), PuppetWritePoint::TickEnd);
    EXPECT_TRUE(store.IsFreezeUpdate());
}

TEST(PuppetProbeTests, TheMatricesAreCopiedAgainAfterTheSimulationOnlyWithThatWritePoint)
{
    EXPECT_TRUE(DecideWriteAfterSim(PuppetWritePoint::AfterSim));
    EXPECT_FALSE(DecideWriteAfterSim(PuppetWritePoint::TickEnd));
}

TEST(PuppetProbeTests, TheFreezeClearsOnlyTheUpdateBitAndSeesWhenTheEngineSetsItAgain)
{
    // Flags 0x0004: the bit is set, nothing frozen before.
    auto decision{ DecideFreeze(0x0004, false) };
    EXPECT_EQ(decision.Flags, 0x0000u);
    EXPECT_TRUE(decision.IsChanged);
    EXPECT_FALSE(decision.IsRestored);

    // Other bits stay.
    decision = DecideFreeze(0x0415, false);
    EXPECT_EQ(decision.Flags, 0x0411u);
    EXPECT_TRUE(decision.IsChanged);

    // Cleared before and the engine set it again.
    decision = DecideFreeze(0x0004, true);
    EXPECT_TRUE(decision.IsRestored);
    EXPECT_TRUE(decision.IsChanged);

    // Cleared before and still clear: nothing to do.
    decision = DecideFreeze(0x0010, true);
    EXPECT_EQ(decision.Flags, 0x0010u);
    EXPECT_FALSE(decision.IsChanged);
    EXPECT_FALSE(decision.IsRestored);
    EXPECT_EQ(k_EntryUpdateBit, 0x04u);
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

TEST(PuppetProbeTests, TheMirrorDistancesSayWhetherTheWriteReachesTheMirror)
{
    const NodeTranslations source{ .IsRead = true, .Nodes = 5, .First = { 10.0f, 0.0f, 0.0f }, .Head = { 10.0f, 0.0f, 1.0f } };
    const NodeTranslations game{ .IsRead = true, .Nodes = 5, .First = { 13.0f, 0.0f, 0.0f }, .Head = { 13.0f, 0.0f, 1.0f } };
    const NodeTranslations mirror{ .IsRead = true, .Nodes = 5, .First = { 13.0f, 4.0f, 0.0f }, .Head = { 13.0f, 0.0f, 1.0f } };
    const Vec3 delta{ 3.0f, 0.0f, 0.0f };

    const auto distances{ ComputeMirrorDistances(mirror, game, source, delta) };

    EXPECT_TRUE(distances.HasMirrorGame);
    EXPECT_TRUE(distances.HasGameExpected);
    EXPECT_NEAR(distances.MirrorGameFirst, 4.0f, k_Tolerance);
    EXPECT_NEAR(distances.MirrorGameHead, 0.0f, k_Tolerance);
    EXPECT_NEAR(distances.GameExpectedFirst, 0.0f, k_Tolerance);
    EXPECT_NEAR(distances.GameExpectedHead, 0.0f, k_Tolerance);
}

TEST(PuppetProbeTests, ADistanceIsOnlyThereWhenBothSidesWereRead)
{
    const NodeTranslations read{ .IsRead = true, .Nodes = 1 };
    const NodeTranslations none{};

    auto distances{ ComputeMirrorDistances(none, read, read, Vec3{}) };
    EXPECT_FALSE(distances.HasMirrorGame);
    EXPECT_TRUE(distances.HasGameExpected);

    distances = ComputeMirrorDistances(read, read, none, Vec3{});
    EXPECT_TRUE(distances.HasMirrorGame);
    EXPECT_FALSE(distances.HasGameExpected);

    distances = ComputeMirrorDistances(read, none, read, Vec3{});
    EXPECT_FALSE(distances.HasMirrorGame);
    EXPECT_FALSE(distances.HasGameExpected);
}

TEST(PuppetProbeTests, TheComboPositionChoosesTheModeAndAnythingElseIsValid)
{
    EXPECT_EQ(ChooseRenderSlotMode(0), RenderSlotMode::Off);
    EXPECT_EQ(ChooseRenderSlotMode(1), RenderSlotMode::Matrices);
    EXPECT_EQ(ChooseRenderSlotMode(2), RenderSlotMode::Valid);
    EXPECT_EQ(ChooseRenderSlotMode(3), RenderSlotMode::Valid);
    EXPECT_EQ(ChooseRenderSlotMode(-1), RenderSlotMode::Valid);
}

TEST(PuppetProbeTests, AFrameOfTheSourceIsCopiedOnlyWhenTheSlotIsTheSourcesAndItIsInterpolated)
{
    constexpr std::uint32_t k_Source{ 0xE5B30001 };

    EXPECT_TRUE(IsSourceFrameCopyable(k_Source, k_Source, 0));
    EXPECT_FALSE(IsSourceFrameCopyable(k_Source, k_Source, 1));
    EXPECT_FALSE(IsSourceFrameCopyable(0xE5B30002, k_Source, 0));
    EXPECT_FALSE(IsSourceFrameCopyable(k_NoHandle, k_Source, 0));
    EXPECT_FALSE(IsSourceFrameCopyable(k_NoHandle, k_NoHandle, 0));
}

TEST(PuppetProbeTests, ThePuppetWouldInterpolateWhenEveryConditionOfTheRenderHolds)
{
    const InterpolationConditions all{ .IsRead = true, .IsPoseInterpolationOn = true, .IsInsideTick = false, .AreFramesValid = true, .IsFlagClear = true,
        .AreHandlesEqual = true, .AreTagsEqual = true };

    EXPECT_EQ(DecideInterpolationBlock(all), InterpolationBlock::None);
}

TEST(PuppetProbeTests, TheReasonIsTheFirstConditionThatFailsInTheOrderOfTheRender)
{
    InterpolationConditions conditions{};
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::Unread);

    conditions.IsRead = true;
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::PoseInterpolationOff);

    conditions.IsPoseInterpolationOn = true;
    conditions.IsInsideTick = true;
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::InsideTick);

    conditions.IsInsideTick = false;
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::FrameNotValid);

    conditions.AreFramesValid = true;
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::FlagSet);

    conditions.IsFlagClear = true;
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::HandleMismatch);

    conditions.AreHandlesEqual = true;
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::TagMismatch);

    conditions.AreTagsEqual = true;
    EXPECT_EQ(DecideInterpolationBlock(conditions), InterpolationBlock::None);
}

TEST(PuppetProbeTests, EveryReasonHasItsOwnName)
{
    std::set<std::string_view> names{};
    for (std::size_t block{ 0 }; block < k_InterpolationBlockCount; ++block) names.insert(DescribeInterpolationBlock(static_cast<InterpolationBlock>(block)));

    EXPECT_EQ(names.size(), k_InterpolationBlockCount);
    EXPECT_FALSE(names.contains("unknown"));
}

TEST(PuppetProbeTests, ASlotWriteTouchesFromTheHandleToTheEndOfTheLastMatrix)
{
    EXPECT_EQ(GetSlotSpanBytes(0), k_InterpolationSlotMatricesOffset - k_InterpolationSlotHandleOffset);
    EXPECT_EQ(GetSlotSpanBytes(3), 0x44u + (3u * sizeof(BoneMatrix)));
}

TEST(PuppetProbeTests, WritingASlotCopiesTagAndVectorsRawTranslatesTheMatricesAndTouchesNothingElse)
{
    constexpr std::size_t k_Nodes{ 3 };
    constexpr std::uint32_t k_Puppet{ 0xE5B30010 };
    constexpr std::uint8_t k_Sentinel{ 0xAA };
    const Vec3 delta{ 1.0f, -2.0f, 0.5f };

    std::vector<std::uint8_t> source(k_InterpolationSlotStride, 0);
    std::vector<std::uint8_t> destination(k_InterpolationSlotStride, k_Sentinel);

    // The source slot: its own handle, a tag, five vec3 and matrices with a different translation each.
    const std::uint32_t sourceHandle{ 0xE5B30001 };
    const std::uint32_t tag{ 0x1234ABCD };
    std::memcpy(source.data() + k_InterpolationSlotHandleOffset, &sourceHandle, sizeof(sourceHandle));
    std::memcpy(source.data() + k_InterpolationSlotTagOffset, &tag, sizeof(tag));
    std::array<float, 15> vectors{};
    for (std::size_t index{ 0 }; index < vectors.size(); ++index) vectors[index] = 100.0f + static_cast<float>(index);
    std::memcpy(source.data() + k_InterpolationSlotVectorsOffset, vectors.data(), sizeof(vectors));
    std::array<BoneMatrix, k_Nodes> matrices{};
    for (std::size_t node{ 0 }; node < k_Nodes; ++node)
    {
        matrices[node].Scale = 1.0f + static_cast<float>(node);
        matrices[node].Rotation[4] = 0.25f * static_cast<float>(node + 1);
        matrices[node].Translation = { 10.0f * static_cast<float>(node), 20.0f, 30.0f };
    }
    std::memcpy(source.data() + k_InterpolationSlotMatricesOffset, matrices.data(), sizeof(matrices));

    WriteValidSlot(reinterpret_cast<std::uintptr_t>(destination.data()), reinterpret_cast<std::uintptr_t>(source.data()), k_Puppet, delta, k_Nodes);

    std::uint32_t handle{ 0 };
    std::uint32_t writtenTag{ 0 };
    std::array<float, 15> writtenVectors{};
    std::array<BoneMatrix, k_Nodes> written{};
    std::memcpy(&handle, destination.data() + k_InterpolationSlotHandleOffset, sizeof(handle));
    std::memcpy(&writtenTag, destination.data() + k_InterpolationSlotTagOffset, sizeof(writtenTag));
    std::memcpy(writtenVectors.data(), destination.data() + k_InterpolationSlotVectorsOffset, sizeof(writtenVectors));
    std::memcpy(written.data(), destination.data() + k_InterpolationSlotMatricesOffset, sizeof(written));

    EXPECT_EQ(handle, k_Puppet);
    EXPECT_EQ(writtenTag, tag);
    EXPECT_EQ(writtenVectors, vectors);
    for (std::size_t node{ 0 }; node < k_Nodes; ++node)
    {
        EXPECT_FLOAT_EQ(written[node].Scale, matrices[node].Scale);
        EXPECT_EQ(written[node].Rotation, matrices[node].Rotation);
        EXPECT_NEAR(written[node].Translation[0], matrices[node].Translation[0] + delta.X, k_Tolerance);
        EXPECT_NEAR(written[node].Translation[1], matrices[node].Translation[1] + delta.Y, k_Tolerance);
        EXPECT_NEAR(written[node].Translation[2], matrices[node].Translation[2] + delta.Z, k_Tolerance);
    }

    // Nothing outside [+4, +4 + span) changed, and the source is as it was.
    const std::size_t end{ k_InterpolationSlotHandleOffset + GetSlotSpanBytes(k_Nodes) };
    for (std::size_t offset{ 0 }; offset < destination.size(); ++offset)
    {
        if (offset >= k_InterpolationSlotHandleOffset && offset < end) continue;

        ASSERT_EQ(destination[offset], k_Sentinel) << "offset " << offset;
    }
    EXPECT_EQ(std::memcmp(source.data() + k_InterpolationSlotMatricesOffset, matrices.data(), sizeof(matrices)), 0);
}

TEST(PuppetProbeTests, MarkingASlotValidClearsItsCopiedFlagAndSetsItsWrittenFlagAndNoOtherIndex)
{
    std::array<std::uint32_t, 8> copied{};
    std::array<std::uint32_t, 8> written{};
    copied.fill(1);
    written.fill(0);

    MarkSlotValid(reinterpret_cast<std::uintptr_t>(copied.data()), reinterpret_cast<std::uintptr_t>(written.data()), 0xE5B30003);

    for (std::size_t index{ 0 }; index < copied.size(); ++index)
    {
        EXPECT_EQ(copied[index], index == 3 ? 0u : 1u) << "index " << index;
        EXPECT_EQ(written[index], index == 3 ? 1u : 0u) << "index " << index;
    }
}

TEST(PuppetProbeTests, TheChildrenAreListedInOrderFromTheFirstChildThroughTheSiblings)
{
    const std::map<std::uint32_t, std::uint32_t> next{ { 0x10001, 0x10002 }, { 0x10002, 0x10003 }, { 0x10003, k_NoHandle } };
    const auto lookup{ [&next](std::uint32_t handle) -> std::optional<std::uint32_t> {
        const auto found{ next.find(handle) };
        return found == next.end() ? std::nullopt : std::optional<std::uint32_t>{ found->second };
    } };

    const auto children{ ListChildren(0x10001, lookup, 16) };
    EXPECT_EQ(children.Handles, (std::vector<std::uint32_t>{ 0x10001, 0x10002, 0x10003 }));
    EXPECT_FALSE(children.IsTruncated);
    EXPECT_TRUE(ListChildren(k_NoHandle, lookup, 16).Handles.empty());
}

TEST(PuppetProbeTests, AChildThatIsNotALiveObjectEndsTheWalkAndIsNotListed)
{
    const auto lookup{ [](std::uint32_t handle) -> std::optional<std::uint32_t> {
        if (handle == 0x10001) return 0x10002;
        return std::nullopt;
    } };

    const auto children{ ListChildren(0x10001, lookup, 16) };
    EXPECT_EQ(children.Handles, (std::vector<std::uint32_t>{ 0x10001 }));
    EXPECT_FALSE(children.IsTruncated);
}

TEST(PuppetProbeTests, AListThatLoopsBackOrIsLongStopsAtTheCapAndSaysSo)
{
    const auto loop{ [](std::uint32_t handle) -> std::optional<std::uint32_t> { return handle == 0x10001 ? 0x10002u : 0x10001u; } };

    const auto children{ ListChildren(0x10001, loop, 5) };
    EXPECT_EQ(children.Handles.size(), 5u);
    EXPECT_TRUE(children.IsTruncated);

    const auto exact{ ListChildren(0x10001, [](std::uint32_t handle) -> std::optional<std::uint32_t> { return handle == 0x10002 ? k_NoHandle : 0x10002u; }, 2) };
    EXPECT_EQ(exact.Handles.size(), 2u);
    EXPECT_FALSE(exact.IsTruncated);
}

TEST(PuppetProbeTests, ThePoolDeltaIsWhatWasLostAndZeroWhenThePoolGrew)
{
    EXPECT_EQ(GetPoolDelta(0x10000, 0xF000), 0x1000u);
    EXPECT_EQ(GetPoolDelta(0xF000, 0xF000), 0u);
    EXPECT_EQ(GetPoolDelta(0xF000, 0x10000), 0u);
}

TEST(PuppetProbeTests, TheFailureIsTheTableWhenItIsFullThenThePoolWhenItHasNoRoomForABipedAndOtherwiseOther)
{
    PuppetBudget budget{ .HasTable = true, .TableUsed = 1000, .TableCapacity = 2048, .HasPool = true, .PoolFree = 0x100000 };
    EXPECT_EQ(DiagnoseFailure(budget, 0x800), PuppetFailure::Other);

    budget.TableUsed = 2048;
    EXPECT_EQ(DiagnoseFailure(budget, 0x800), PuppetFailure::Table);

    budget.PoolFree = 0x10;
    EXPECT_EQ(DiagnoseFailure(budget, 0x800), PuppetFailure::Table);

    budget.TableUsed = 1000;
    EXPECT_EQ(DiagnoseFailure(budget, 0x800), PuppetFailure::Pool);

    budget.PoolFree = 0x800 + k_PoolFailureMargin;
    EXPECT_EQ(DiagnoseFailure(budget, 0x800), PuppetFailure::Other);
    budget.PoolFree = 0x800 + k_PoolFailureMargin - 1;
    EXPECT_EQ(DiagnoseFailure(budget, 0x800), PuppetFailure::Pool);
}

TEST(PuppetProbeTests, APartThatWasNotReadIsNotWhatFailed)
{
    const PuppetBudget unread{ .TableUsed = 5, .TableCapacity = 5, .PoolFree = 0 };
    EXPECT_EQ(DiagnoseFailure(unread, 0x800), PuppetFailure::Other);
}

TEST(PuppetProbeTests, EveryFailureHasItsOwnName)
{
    std::set<std::string_view> names{};
    for (const PuppetFailure failure : { PuppetFailure::None, PuppetFailure::Table, PuppetFailure::Pool, PuppetFailure::Other }) names.insert(DescribeFailure(failure));

    EXPECT_EQ(names.size(), 4u);
    EXPECT_FALSE(names.contains("unknown"));
}

TEST(PuppetProbeTests, TheNoWeaponControlIsOffByDefaultAndTheSpawnUntilFailIsTakenOnceAndDroppedByCleanup)
{
    PuppetRequestStore store{};
    EXPECT_FALSE(store.IsNoWeapon());
    EXPECT_FALSE(store.TakeSpawnUntilFail());

    store.SetNoWeapon(true);
    store.RequestSpawnUntilFail();
    EXPECT_TRUE(store.TakeSpawnUntilFail());
    EXPECT_FALSE(store.TakeSpawnUntilFail());

    store.RequestSpawnUntilFail();
    store.Cleanup();
    EXPECT_FALSE(store.TakeSpawnUntilFail());
    EXPECT_TRUE(store.IsNoWeapon());
}

TEST(PuppetProbeTests, TheStatusStoreGivesBackTheBudgetPublished)
{
    PuppetStatusStore store{};
    EXPECT_EQ(store.GetBudget().Failure, PuppetFailure::None);

    store.PublishBudget(PuppetBudget{ .HasTable = true, .TableUsed = 7, .TableCapacity = 2048, .HasPool = true, .PoolFree = 0x5000, .PoolDeltaCreated = 0x900,
        .PoolDeltaKept = 0x700, .HasHavok = true, .HavokUsed = 0x118, .HavokCapacity = 0x5DC, .Failure = PuppetFailure::Pool });

    const PuppetBudget budget{ store.GetBudget() };
    EXPECT_EQ(budget.TableUsed, 7u);
    EXPECT_EQ(budget.TableCapacity, 2048u);
    EXPECT_EQ(budget.PoolFree, 0x5000u);
    EXPECT_EQ(budget.PoolDeltaCreated, 0x900u);
    EXPECT_EQ(budget.PoolDeltaKept, 0x700u);
    EXPECT_EQ(budget.HavokUsed, 0x118);
    EXPECT_EQ(budget.HavokCapacity, 0x5DC);
    EXPECT_EQ(budget.Failure, PuppetFailure::Pool);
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
