#include <gtest/gtest.h>

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import std;

// The validation of the game camera read from s_render_projection (VW.5a, DA0323): a buffer of 0x30 floats, no game needed.

namespace
{
    using Engine::Base::Memory::System::GameCameraService;
    using Engine::Base::Memory::Type::GameCamera::k_ProjectionFloatCount;

    using Common::Math::Type::Vec3;
    using Engine::Base::Memory::State::CameraOverrideStore;
    using Engine::Base::Memory::State::PresentBeatStore;
    using Engine::Base::Memory::System::ApplyPose;
    using Engine::Base::Memory::System::ObserverFovOf;
    using Engine::Base::Memory::System::RestorePose;
    using Engine::Base::Memory::Type::ObserverCamera::CameraOverride;
    using Engine::Base::Memory::Type::ObserverCamera::WorkBackup;
    using Engine::Base::Memory::Type::Store::ReaderStallClock;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverUserStride;
    using Engine::Base::Memory::Type::Store::k_ReaderStallNanoseconds;

    using Floats = std::array<float, k_ProjectionFloatCount>;

    // A camera at (1, 2, 3) looking along +X with +Z up: right = -Y, forward = X (the view_to_world block holds minus forward).
    auto MakeFloats() -> Floats
    {
        Floats floats{};
        floats[0x0D] = 1.0f;
        floats[0x0E] = 0.0f; floats[0x0F] = -1.0f; floats[0x10] = 0.0f;
        floats[0x11] = 0.0f; floats[0x12] = 0.0f; floats[0x13] = 1.0f;
        floats[0x14] = -1.0f; floats[0x15] = 0.0f; floats[0x16] = 0.0f;
        floats[0x17] = 1.0f; floats[0x18] = 2.0f; floats[0x19] = 3.0f;
        floats[0x1E] = 0.75f;
        floats[0x23] = 1.0f;
        floats[0x26] = 0.01f;
        floats[0x27] = -0.02f;
        floats[0x28] = 0.0005f;
        floats[0x29] = -1.0f;
        floats[0x2C] = 0.25f;
        return floats;
    }
}

TEST(GameCameraTests, AValidBufferGivesTheCamera)
{
    const auto camera{ GameCameraService::Parse(MakeFloats()) };

    ASSERT_TRUE(camera.has_value());
    EXPECT_FLOAT_EQ(camera->Position.X, 1.0f);
    EXPECT_FLOAT_EQ(camera->Position.Y, 2.0f);
    EXPECT_FLOAT_EQ(camera->Position.Z, 3.0f);
    EXPECT_FLOAT_EQ(camera->Forward.X, 1.0f);
    EXPECT_FLOAT_EQ(camera->Right.Y, -1.0f);
    EXPECT_FLOAT_EQ(camera->Up.Z, 1.0f);
    EXPECT_FLOAT_EQ(camera->M00, 0.75f);
    EXPECT_FLOAT_EQ(camera->M11, 1.0f);
    EXPECT_FLOAT_EQ(camera->M20, 0.01f);
    EXPECT_FLOAT_EQ(camera->M21, -0.02f);
    EXPECT_FLOAT_EQ(camera->M22, 0.0005f);
    EXPECT_FLOAT_EQ(camera->M32, 0.25f);
}

TEST(GameCameraTests, ANotFiniteFloatGivesNothing)
{
    for (const std::size_t index : { std::size_t{ 0x0E }, std::size_t{ 0x19 }, std::size_t{ 0x1E }, std::size_t{ 0x27 }, std::size_t{ 0x28 }, std::size_t{ 0x2C } })
    {
        Floats floats{ MakeFloats() };
        floats[index] = std::numeric_limits<float>::quiet_NaN();
        EXPECT_FALSE(GameCameraService::Parse(floats).has_value()) << index;

        floats[index] = std::numeric_limits<float>::infinity();
        EXPECT_FALSE(GameCameraService::Parse(floats).has_value()) << index;
    }
}

TEST(GameCameraTests, AxesThatAreNotOrthonormalGiveNothing)
{
    Floats longAxis{ MakeFloats() };
    longAxis[0x0F] = -1.01f;
    EXPECT_FALSE(GameCameraService::Parse(longAxis).has_value());

    Floats skewed{ MakeFloats() };
    skewed[0x11] = 0.01f;
    EXPECT_FALSE(GameCameraService::Parse(skewed).has_value());

    const Floats zero{};
    EXPECT_FALSE(GameCameraService::Parse(zero).has_value());
}

TEST(GameCameraTests, AProjectionThatIsNotPositiveGivesNothing)
{
    Floats noWidth{ MakeFloats() };
    noWidth[0x1E] = 0.0f;
    EXPECT_FALSE(GameCameraService::Parse(noWidth).has_value());

    Floats negativeHeight{ MakeFloats() };
    negativeHeight[0x23] = -1.0f;
    EXPECT_FALSE(GameCameraService::Parse(negativeHeight).has_value());
}

// The override of the game camera (VW.5b): the validation of a requested pose and the seqlock that carries it to the game thread.

namespace
{
    // At (10, 20, 30) looking along +X with +Z up.
    auto MakePose() -> CameraOverride
    {
        return CameraOverride{ .Eye = Vec3{ 10.0f, 20.0f, 30.0f }, .Forward = Vec3{ 1.0f, 0.0f, 0.0f }, .Up = Vec3{ 0.0f, 0.0f, 1.0f } };
    }
}

TEST(GameCameraTests, AnOrthonormalPoseInsideTheLimitIsValid)
{
    EXPECT_TRUE(GameCameraService::IsValidOverride(MakePose()));

    // A tilted pair is still valid when it is orthonormal.
    CameraOverride tilted{ MakePose() };
    tilted.Forward = Vec3{ 0.6f, 0.8f, 0.0f };
    tilted.Up = Vec3{ 0.0f, 0.0f, 1.0f };
    EXPECT_TRUE(GameCameraService::IsValidOverride(tilted));
}

TEST(GameCameraTests, APoseThatIsNotFiniteIsNotValid)
{
    const float nan{ std::numeric_limits<float>::quiet_NaN() };
    const float inf{ std::numeric_limits<float>::infinity() };

    CameraOverride eye{ MakePose() };
    eye.Eye.Y = nan;
    EXPECT_FALSE(GameCameraService::IsValidOverride(eye));

    CameraOverride forward{ MakePose() };
    forward.Forward.X = inf;
    EXPECT_FALSE(GameCameraService::IsValidOverride(forward));

    CameraOverride up{ MakePose() };
    up.Up.Z = nan;
    EXPECT_FALSE(GameCameraService::IsValidOverride(up));
}

TEST(GameCameraTests, AnAxisThatIsNotUnitOrPerpendicularIsNotValid)
{
    CameraOverride longForward{ MakePose() };
    longForward.Forward = Vec3{ 2.0f, 0.0f, 0.0f };
    EXPECT_FALSE(GameCameraService::IsValidOverride(longForward));

    CameraOverride zeroUp{ MakePose() };
    zeroUp.Up = Vec3{ 0.0f, 0.0f, 0.0f };
    EXPECT_FALSE(GameCameraService::IsValidOverride(zeroUp));

    CameraOverride skewed{ MakePose() };
    skewed.Up = Vec3{ 0.6f, 0.0f, 0.8f };
    EXPECT_FALSE(GameCameraService::IsValidOverride(skewed));
}

TEST(GameCameraTests, AnEyeFarFromTheOriginIsNotValid)
{
    CameraOverride far{ MakePose() };
    far.Eye = Vec3{ 50000.0f, 0.0f, 0.0f };
    EXPECT_FALSE(GameCameraService::IsValidOverride(far));

    far.Eye = Vec3{ 40000.0f, 40000.0f, 0.0f };
    EXPECT_FALSE(GameCameraService::IsValidOverride(far));

    far.Eye = Vec3{ 49000.0f, 0.0f, 0.0f };
    EXPECT_TRUE(GameCameraService::IsValidOverride(far));
}

TEST(GameCameraTests, TheOverrideStoreGivesWhatWasPublishedUntilItIsCleared)
{
    PresentBeatStore beats{};
    CameraOverrideStore store{ beats };
    EXPECT_FALSE(store.IsActive());
    EXPECT_FALSE(store.Read().has_value());

    store.Publish(MakePose());
    EXPECT_TRUE(store.IsActive());

    const std::optional<CameraOverride> pose{ store.Read() };
    ASSERT_TRUE(pose.has_value());
    EXPECT_EQ(pose->Eye.X, 10.0f);
    EXPECT_EQ(pose->Eye.Z, 30.0f);
    EXPECT_EQ(pose->Forward.X, 1.0f);
    EXPECT_EQ(pose->Up.Z, 1.0f);

    store.Clear();
    EXPECT_FALSE(store.IsActive());
    EXPECT_FALSE(store.Read().has_value());
}

TEST(GameCameraTests, APoseHoldsWithASlowPresentAndEndsWithASilentViewer)
{
    PresentBeatStore beats{};
    CameraOverrideStore store{ beats };
    beats.Beat(1);
    store.Publish(MakePose());

    std::this_thread::sleep_for(std::chrono::milliseconds{ 120 });

    beats.Beat(1);
    EXPECT_TRUE(store.Read().has_value());

    beats.Beat(1);
    beats.Beat(1);
    EXPECT_FALSE(store.Read().has_value());

    // A new pose holds again.
    store.Publish(MakePose());
    EXPECT_TRUE(store.Read().has_value());
}

TEST(GameCameraTests, AStallOfTheReaderDoesNotEndThePose)
{
    // The game thread stood still (DA0379): the pose is not older for it, even with frames of Present in between.
    PresentBeatStore beats{};
    CameraOverrideStore store{ beats };
    store.Publish(MakePose());
    EXPECT_TRUE(store.Read().has_value());

    std::this_thread::sleep_for(std::chrono::milliseconds{ 250 });
    for (int frame{ 0 }; frame < 5; ++frame) beats.Beat(1);

    EXPECT_TRUE(store.Read().has_value());
}

TEST(GameCameraTests, TheReaderStallClockCountsOnlyGapsLongerThanAFrame)
{
    constexpr std::int64_t start{ 1'000'000'000 };
    constexpr std::int64_t frame{ 16'000'000 };
    constexpr std::int64_t stall{ k_ReaderStallNanoseconds + 1 };

    ReaderStallClock clock{};
    EXPECT_EQ(clock.Read(start), 0);
    EXPECT_EQ(clock.Read(start + frame), 0);
    EXPECT_EQ(clock.Read(start + frame + stall), stall);
    EXPECT_EQ(clock.Read(start + 2 * frame + stall), stall);

    // A new value forgets the stalls.
    clock.Reset();
    EXPECT_EQ(clock.Read(start + 3 * frame + stall), 0);
}

TEST(GameCameraTests, TheOverrideStoreCountsFaults)
{
    PresentBeatStore beats{};
    CameraOverrideStore store{ beats };
    EXPECT_EQ(store.GetFaultCount(), 0u);

    store.CountFault();
    store.CountFault();
    EXPECT_EQ(store.GetFaultCount(), 2u);
}

TEST(GameCameraTests, SettingAnInvalidOverrideClearsTheOneThatWasSet)
{
    PresentBeatStore beats{};
    CameraOverrideStore store{ beats };
    Engine::Base::Memory::System::MemoryReaderService reader{};
    GameCameraService service{ reader, store };

    EXPECT_TRUE(service.SetOverride(Vec3{ 1.0f, 2.0f, 3.0f }, Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f }));
    EXPECT_TRUE(service.IsOverrideActive());

    EXPECT_FALSE(service.SetOverride(Vec3{ 1.0f, 2.0f, 3.0f }, Vec3{ 2.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f }));
    EXPECT_FALSE(service.IsOverrideActive());

    EXPECT_TRUE(service.SetOverride(Vec3{ 1.0f, 2.0f, 3.0f }, Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f }));
    service.ClearOverride();
    EXPECT_FALSE(service.IsOverrideActive());
}

TEST(GameCameraTests, TheOverrideStoreNeverGivesATornPose)
{
    PresentBeatStore beats{};
    CameraOverrideStore store{ beats };
    std::atomic<bool> isDone{ false };

    // The writer alternates two poses whose ten floats are all the same value each, so a mix of two writes shows as different floats.
    std::thread writer{ [&] {
        for (int i{ 0 }; i < 200000; ++i)
        {
            const float value{ (i % 2 == 0) ? 1.0f : 2.0f };
            store.Publish(CameraOverride{ .Eye = Vec3{ value, value, value }, .Forward = Vec3{ value, value, value }, .Up = Vec3{ value, value, value }, .Fov = value });
        }
        isDone.store(true);
    } };

    int torn{ 0 };
    while (!isDone.load())
    {
        const std::optional<CameraOverride> pose{ store.Read() };
        if (!pose) continue;

        const float value{ pose->Eye.X };
        if (pose->Eye.Y != value || pose->Eye.Z != value || pose->Forward.X != value || pose->Forward.Y != value ||
            pose->Forward.Z != value || pose->Up.X != value || pose->Up.Y != value || pose->Up.Z != value || pose->Fov != value) ++torn;
    }

    writer.join();
    EXPECT_EQ(torn, 0);
}

// The bytes of the observer the hook writes and puts back, with a block of the test in the place of the one of the engine.

namespace
{
    constexpr std::size_t k_FovAt{ 0x1EC };
    constexpr float k_EngineFov{ 1.3f };

    // An observer full of bytes that are not zero, with its command.
    struct FakeObserver
    {
        alignas(8) std::array<std::uint8_t, k_ObserverUserStride> Bytes{};
        alignas(8) std::array<std::uint32_t, 4> Command{};

        explicit FakeObserver(std::uint32_t flags)
        {
            for (std::size_t i{ 0 }; i < Bytes.size(); ++i) Bytes[i] = static_cast<std::uint8_t>(i * 7 + 1);
            Command[0] = flags;
            this->Put(0x10, reinterpret_cast<std::uintptr_t>(Command.data()));
            this->Put(k_FovAt, k_EngineFov);
        }

        template <typename Value>
        auto Put(std::size_t offset, Value value) -> void
        {
            std::memcpy(Bytes.data() + offset, &value, sizeof(value));
        }

        auto FloatAt(std::size_t offset) const -> float
        {
            float value{ 0.0f };
            std::memcpy(&value, Bytes.data() + offset, sizeof(value));
            return value;
        }
    };
}

TEST(GameCameraTests, TheFieldOfViewIsWrittenOnlyWhenTheCommandFixesItAndEveryByteComesBack)
{
    CameraOverride pose{ MakePose() };
    pose.Fov = 0.7f;

    // The flags of the own camera of the engine flying (A21 sec. 10).
    FakeObserver fixed{ 0x1001 };
    const auto before{ fixed.Bytes };
    WorkBackup backup{};
    ASSERT_TRUE(ApplyPose(fixed.Bytes.data(), pose, backup));
    EXPECT_TRUE(backup.IsFovSaved);
    EXPECT_EQ(fixed.FloatAt(k_FovAt), 0.7f);
    EXPECT_EQ(fixed.FloatAt(0x1C8), 10.0f);
    EXPECT_EQ(fixed.FloatAt(0x1E8), 0.0f);

    // Nothing else changed: focus and offset, the parent flag, distance, field of view and axes.
    for (std::size_t i{ 0 }; i < before.size(); ++i)
    {
        const bool isOurs{ i == 0x11E || (i >= 0x1C8 && i < 0x1E0) || (i >= 0x1E8 && i < 0x208) };
        if (!isOurs) EXPECT_EQ(fixed.Bytes[i], before[i]) << i;
    }

    // The engine clamps the one it finds during its call, and the one that was there comes back all the same.
    fixed.Put(k_FovAt, 0.8f);
    ASSERT_TRUE(RestorePose(fixed.Bytes.data(), backup));
    EXPECT_EQ(fixed.Bytes, before);

    // The engine would replace it, so it is not touched.
    FakeObserver loose{ 0x0041 };
    WorkBackup other{};
    ASSERT_TRUE(ApplyPose(loose.Bytes.data(), pose, other));
    EXPECT_FALSE(other.IsFovSaved);
    EXPECT_EQ(loose.FloatAt(k_FovAt), k_EngineFov);
}

TEST(GameCameraTests, WithoutAFieldOfViewOrACommandTheOneOfTheEngineStays)
{
    FakeObserver plain{ 0x1001 };
    const auto before{ plain.Bytes };
    WorkBackup backup{};
    ASSERT_TRUE(ApplyPose(plain.Bytes.data(), MakePose(), backup));
    EXPECT_FALSE(backup.IsFovSaved);
    EXPECT_EQ(plain.FloatAt(k_FovAt), k_EngineFov);

    // What the engine writes there during its call stays when it is not ours.
    plain.Put(k_FovAt, 0.9f);
    ASSERT_TRUE(RestorePose(plain.Bytes.data(), backup));
    EXPECT_EQ(plain.FloatAt(k_FovAt), 0.9f);
    plain.Put(k_FovAt, k_EngineFov);
    EXPECT_EQ(plain.Bytes, before);

    // A command that is not there, not aligned, or that cannot be read loses the field of view and not the pose.
    CameraOverride pose{ MakePose() };
    pose.Fov = 0.7f;
    for (const std::uintptr_t command : { std::uintptr_t{ 0 }, std::uintptr_t{ 0x1003 }, std::uintptr_t{ 0x1000 } })
    {
        FakeObserver broken{ 0x1001 };
        broken.Put(0x10, command);
        WorkBackup saved{};
        ASSERT_TRUE(ApplyPose(broken.Bytes.data(), pose, saved)) << command;
        EXPECT_FALSE(saved.IsFovSaved) << command;
        EXPECT_EQ(broken.FloatAt(0x1C8), 10.0f) << command;
    }

    for (const float fov : { std::numeric_limits<float>::quiet_NaN(), 0.0f, 3.0f })
    {
        FakeObserver wrong{ 0x1001 };
        pose.Fov = fov;
        WorkBackup saved{};
        ASSERT_TRUE(ApplyPose(wrong.Bytes.data(), pose, saved));
        EXPECT_FALSE(saved.IsFovSaved);
    }
}

TEST(GameCameraTests, TheFieldOfViewOfThePictureIsTheOneMeasuredInTheGame)
{
    constexpr float k_Degree{ 0.0174533f };

    // VW.5a: with 78 degrees in the settings the projection of the game had 49.1 vertical.
    const std::optional<float> horizontal{ ObserverFovOf(49.1f * k_Degree) };
    ASSERT_TRUE(horizontal.has_value());
    EXPECT_NEAR(*horizontal / k_Degree, 78.0f, 0.1f);

    EXPECT_LT(*ObserverFovOf(20.0f * k_Degree), *ObserverFovOf(40.0f * k_Degree));
    EXPECT_TRUE(ObserverFovOf(5.0f * k_Degree).has_value());
    EXPECT_TRUE(ObserverFovOf(100.0f * k_Degree).has_value());
    for (const float wrong : { 0.0f, -1.0f, 3.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() }) EXPECT_FALSE(ObserverFovOf(wrong).has_value());
}

TEST(GameCameraTests, TheStoreCarriesTheFieldOfViewAndOneThatCannotBeShownIsLeftOut)
{
    PresentBeatStore beats{};
    CameraOverrideStore store{ beats };
    Engine::Base::Memory::System::MemoryReaderService reader{};
    GameCameraService service{ reader, store };
    const Vec3 eye{ 1.0f, 2.0f, 3.0f };
    const Vec3 forward{ 1.0f, 0.0f, 0.0f };
    const Vec3 up{ 0.0f, 0.0f, 1.0f };

    EXPECT_TRUE(service.SetOverride(eye, forward, up, 0.8f));
    EXPECT_EQ(store.Read()->Fov, ObserverFovOf(0.8f));

    EXPECT_TRUE(service.SetOverride(eye, forward, up));
    EXPECT_FALSE(store.Read()->Fov.has_value());

    EXPECT_TRUE(service.SetOverride(eye, forward, up, 3.0f));
    ASSERT_TRUE(store.Read().has_value());
    EXPECT_FALSE(store.Read()->Fov.has_value());
}