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
    using Engine::Base::Puppet::System::CountPuppetNodes;
    using Engine::Base::Puppet::System::DecidePuppetActions;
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

TEST(PuppetProbeTests, TheFirstRowStandsToTheRightOfTheSourceAtOffsetTimesColumnPlusOne)
{
    // Facing +X, the right of the source is -Y.
    const Vec3 source{ 10.0f, 20.0f, 3.0f };
    const Vec3 forward{ 1.0f, 0.0f, 0.0f };

    for (std::size_t slot{ 0 }; slot < 10; ++slot)
    {
        const Vec3 place{ PlacePuppet(source, forward, 1.5f, slot) };
        EXPECT_NEAR(place.X, 10.0f, k_Tolerance);
        EXPECT_NEAR(place.Y, 20.0f - (1.5f * static_cast<float>(slot + 1)), k_Tolerance);
        EXPECT_NEAR(place.Z, 3.0f, k_Tolerance);
    }
}

TEST(PuppetProbeTests, TheNextRowsStandBehindTheSourceAndRepeatTheColumns)
{
    // Facing +X, behind is -X. Slot 13 is column 3, row 1.
    const Vec3 place{ PlacePuppet(Vec3{ 10.0f, 20.0f, 3.0f }, Vec3{ 1.0f, 0.0f, 0.0f }, 2.0f, 13) };
    EXPECT_NEAR(place.X, 10.0f - 2.0f, k_Tolerance);
    EXPECT_NEAR(place.Y, 20.0f - (2.0f * 4.0f), k_Tolerance);
    EXPECT_NEAR(place.Z, 3.0f, k_Tolerance);

    // Slot 20 is column 0, row 2.
    const Vec3 third{ PlacePuppet(Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, 1.0f, 20) };
    EXPECT_NEAR(third.X, -2.0f, k_Tolerance);
    EXPECT_NEAR(third.Y, -1.0f, k_Tolerance);
}

TEST(PuppetProbeTests, TheRightFollowsTheForwardOnTheHorizontalPlaneAndIgnoresItsPitch)
{
    // Facing +Y (and looking up), the right is +X and behind is -Y.
    const Vec3 place{ PlacePuppet(Vec3{}, Vec3{ 0.0f, 0.6f, 0.8f }, 2.0f, 10) };
    EXPECT_NEAR(place.X, 2.0f, k_Tolerance);
    EXPECT_NEAR(place.Y, -2.0f, k_Tolerance);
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

    store.Publish(PuppetStatus{ .Alive = 7, .Requested = 10, .Created = 8, .Failed = 2, .WritesPerTick = 7, .Faults = 1, .WriteNanoseconds = 12345 });
    const PuppetStatus status{ store.Get() };

    EXPECT_EQ(status.Alive, 7u);
    EXPECT_EQ(status.Requested, 10u);
    EXPECT_EQ(status.Created, 8u);
    EXPECT_EQ(status.Failed, 2u);
    EXPECT_EQ(status.WritesPerTick, 7u);
    EXPECT_EQ(status.Faults, 1u);
    EXPECT_EQ(status.WriteNanoseconds, 12345u);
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