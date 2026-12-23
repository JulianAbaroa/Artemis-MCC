#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.System;
import Tests.Support.Pose;
import Tests.Support.Theater;
import std;

// The track of a ghost (TV4 D2): what the camera reads of a run from the blocks of the recording. The scenes are the cases of the real ones: a flag that falls on
// its stand, one that comes back with another handle after a capture and one that is missing for a sample. A dropped flag was never seen in a recording.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;
    namespace VecMath = Common::Math::System;

    using Common::Math::Type::Vec3;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using DevTools::Viewer::Director::System::AddBlock;
    using DevTools::Viewer::Director::System::FinishTrack;
    using DevTools::Viewer::Director::System::GhostSubject;
    using DevTools::Viewer::Director::System::LiveSubject;
    using DevTools::Viewer::Director::System::MakeTrack;
    using DevTools::Viewer::Director::System::SubjectAt;
    using DevTools::Viewer::Director::Type::FollowObject;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::FollowSubject;
    using DevTools::Viewer::Director::Type::HeadNodeMap;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using Tests::Support::Pose::NodeOf;
    using Tests::Support::Pose::RotationOf;
    using Tests::Support::Theater::MakePoseBlock;

    using Common::Engine::Type::k_NoHandle;

    constexpr std::uint32_t k_Pid{ 4242 };
    constexpr std::uint32_t k_Match{ 7 };
    constexpr std::uint32_t k_Player{ 0x00010001 };
    constexpr std::uint32_t k_OtherPlayer{ 0x00020002 };
    constexpr std::uint32_t k_Biped{ 0xE0000010 };
    constexpr std::uint32_t k_BipedTag{ 0x9A4F0123 };
    constexpr std::uint32_t k_Start{ 1000 };

    // A ghost that is born at the origin is on the red side.
    constexpr Vec3 k_RedStand{ 2.0f, 0.0f, 1.0f };
    constexpr Vec3 k_BlueStand{ -10.0f, 0.0f, 1.0f };

    // The positions of a recording are steps of 1 / 2048.
    constexpr float k_Step{ 1.0f / 2048.0f };

    // The scene of a tick, made object by object.
    struct Scene
    {
        std::vector<QuantizedPoseFrame> Frames{};
        std::uint32_t MatchId{ k_Match };

        // Adds the frame of a tick with these objects.
        auto At(std::uint32_t tick, std::vector<PoseObject> objects) -> Scene&
        {
            Frames.push_back(Codec::Quantize(PoseFrame{ .MatchId = MatchId, .GameTick = tick, .MapId = 1, .Objects = std::move(objects) }));
            return *this;
        }
    };

    // return: A body with its root there and its head (node 1) half a unit over it, turned around the vertical.
    auto Body(Vec3 root, double yaw = 0.0, std::uint32_t biped = k_Biped, std::uint32_t player = k_Player, std::uint8_t team = 0) -> PoseObject
    {
        PoseObject object{ .Handle = biped, .OwnerPlayer = player, .Role = PoseRole::Biped, .Team = team, .DefinitionIndex = k_BipedTag };
        object.Nodes.push_back(NodeOf(RotationOf(0.0, 0.0, 0.0, 1.0), root.X, root.Y, root.Z));
        object.Nodes.push_back(NodeOf(RotationOf(0.0, 0.0, std::sin(yaw / 2.0), std::cos(yaw / 2.0)), root.X, root.Y, root.Z + 0.5f));
        return object;
    }

    auto Flag(std::uint8_t team, Vec3 place, std::uint32_t handle, std::uint32_t carrier = k_NoHandle) -> PoseObject
    {
        PoseObject object{ .Handle = handle, .ParentHandle = carrier, .Role = PoseRole::World, .Team = team, .DefinitionIndex = 0x7000 };
        object.Nodes.push_back(NodeOf(RotationOf(0.0, 0.0, 0.0, 1.0), place.X, place.Y, place.Z));
        return object;
    }

    auto Entry(std::uint32_t last) -> IndexEntry
    {
        return IndexEntry{ .Pid = k_Pid, .MatchId = k_Match, .TickStart = k_Start, .TickEnd = last, .Player = k_Player };
    }

    // The head is node 1 and looks along its forward.
    auto Heads() -> HeadNodeMap
    {
        HeadNodeMap heads{};
        heads[k_BipedTag] = { .Node = 1, .Look = Vec3{ 1.0f, 0.0f, 0.0f } };
        return heads;
    }

    auto TrackOf(const Scene& scene, const HeadNodeMap& heads = Heads()) -> SubjectTrack
    {
        SubjectTrack track{ MakeTrack(Entry(scene.Frames.back().GameTick)) };
        AddBlock(track, *MakePoseBlock(scene.Frames), heads);
        FinishTrack(track);
        return track;
    }

    auto SecondsAt(double tick) -> double
    {
        return (tick - k_Start) / 60.0;
    }

    auto ObjectOf(const std::optional<FollowSubject>& subject, FollowRole role) -> std::optional<FollowObject>
    {
        return subject ? subject->Objects[static_cast<std::size_t>(role) - 1] : std::nullopt;
    }

    auto ExpectNear(const Vec3& made, const Vec3& expected, float tolerance = 0.002f) -> void
    {
        EXPECT_NEAR(made.X, expected.X, tolerance);
        EXPECT_NEAR(made.Y, expected.Y, tolerance);
        EXPECT_NEAR(made.Z, expected.Z, tolerance);
    }
}

TEST(SubjectTrackTests, TheBodyIsReadAtTheHeadAndBlendedBetweenSamples)
{
    Scene scene{};
    for (std::uint32_t sample{ 0 }; sample < 5; ++sample)
    {
        scene.At(k_Start + (sample * 2), { Body(Vec3{ 50.0f, 0.0f, 0.0f }, 0.0, k_Biped + 1, k_OtherPlayer, 1),
            Body(Vec3{ static_cast<float>(sample) * 0.1f, 0.0f, 1.0f }, static_cast<double>(sample) * 0.1) });
    }
    const SubjectTrack track{ TrackOf(scene) };

    ASSERT_EQ(track.Samples.size(), 5u);
    EXPECT_EQ(track.Key, GhostSubject(Entry(k_Start + 8)));
    EXPECT_NE(track.Key, LiveSubject(k_Player));

    // Half way between the samples 2 and 3: 0.1 wu in two ticks are 3 wu per second.
    const std::optional<FollowSubject> subject{ SubjectAt(track, SecondsAt(k_Start + 5)) };
    ASSERT_TRUE(subject.has_value());
    EXPECT_EQ(subject->Key, track.Key);
    ExpectNear(subject->Eye, Vec3{ 0.25f, 0.0f, 1.5f });
    ExpectNear(subject->Aim, Vec3{ std::cos(0.25f), std::sin(0.25f), 0.0f });
    ExpectNear(subject->Velocity, Vec3{ 3.0f, 0.0f, 0.0f }, 60.0f * k_Step);
    ExpectNear(subject->RenderOffset, Vec3{});
}

TEST(SubjectTrackTests, OnlyTheTicksOfTheRunCountAndABlockTwiceAddsNothing)
{
    Scene scene{};
    for (std::uint32_t tick{ k_Start - 4 }; tick <= k_Start + 8; tick += 2) scene.At(tick, { Body(Vec3{}) });
    scene.MatchId = k_Match + 1;
    scene.At(k_Start + 10, { Body(Vec3{}) });

    SubjectTrack track{ MakeTrack(Entry(k_Start + 6)) };
    const auto block{ MakePoseBlock(scene.Frames) };
    AddBlock(track, *block, Heads());
    AddBlock(track, *block, Heads());
    FinishTrack(track);

    ASSERT_EQ(track.Samples.size(), 4u);
    EXPECT_EQ(track.Samples.front().GameTick, k_Start);
    EXPECT_FALSE(SubjectAt(track, -0.1).has_value());
    EXPECT_FALSE(SubjectAt(track, std::numeric_limits<double>::quiet_NaN()).has_value());
    EXPECT_TRUE(SubjectAt(track, SecondsAt(k_Start + 6)).has_value());
    EXPECT_FALSE(SubjectAt(track, SecondsAt(k_Start + 7)).has_value());
    EXPECT_FALSE(SubjectAt(SubjectTrack{}, 0.0).has_value());
}

TEST(SubjectTrackTests, ARunThatBeginsBeforeItsFirstSampleHasIt)
{
    Scene scene{};
    scene.At(k_Start + 1, { Body(Vec3{ 1.0f, 0.0f, 0.0f }) }).At(k_Start + 3, { Body(Vec3{ 1.1f, 0.0f, 0.0f }) });

    const std::optional<FollowSubject> subject{ SubjectAt(TrackOf(scene), 0.0) };
    ASSERT_TRUE(subject.has_value());
    ExpectNear(subject->Eye, Vec3{ 1.0f, 0.0f, 0.5f });
}

TEST(SubjectTrackTests, ADeathIsNothingAndTheNewBodyDoesNotComeFromTheOldOne)
{
    Scene scene{};
    scene.At(k_Start, { Body(Vec3{ 0.0f, 0.0f, 0.0f }) }).At(k_Start + 2, { Body(Vec3{ 0.1f, 0.0f, 0.0f }) });
    scene.At(k_Start + 4, {}).At(k_Start + 6, {});
    scene.At(k_Start + 8, { Body(Vec3{ 1.0f, 0.0f, 0.0f }, 0.0, k_Biped + 5) }).At(k_Start + 10, { Body(Vec3{ 1.1f, 0.0f, 0.0f }, 0.0, k_Biped + 5) });
    const SubjectTrack track{ TrackOf(scene) };

    ExpectNear(SubjectAt(track, SecondsAt(k_Start + 3))->Eye, Vec3{ 0.1f, 0.0f, 0.5f });
    EXPECT_FALSE(SubjectAt(track, SecondsAt(k_Start + 4)).has_value());
    EXPECT_FALSE(SubjectAt(track, SecondsAt(k_Start + 7)).has_value());

    const std::optional<FollowSubject> born{ SubjectAt(track, SecondsAt(k_Start + 8)) };
    ASSERT_TRUE(born.has_value());
    ExpectNear(track.Samples[4].Velocity, Vec3{});
    ExpectNear(born->Eye, Vec3{ 1.0f, 0.0f, 0.5f });
}

TEST(SubjectTrackTests, ATeleportIsHeldAndIsNoVelocity)
{
    // Five units in two ticks are more than the two per tick that still are a movement.
    Scene scene{};
    scene.At(k_Start, { Body(Vec3{}) }).At(k_Start + 2, { Body(Vec3{ 5.0f, 0.0f, 0.0f }) }).At(k_Start + 4, { Body(Vec3{ 5.1f, 0.0f, 0.0f }) });
    const SubjectTrack track{ TrackOf(scene) };

    ExpectNear(SubjectAt(track, SecondsAt(k_Start + 1.9))->Eye, Vec3{ 0.0f, 0.0f, 0.5f });
    ExpectNear(SubjectAt(track, SecondsAt(k_Start + 2))->Eye, Vec3{ 5.0f, 0.0f, 0.5f });
    ExpectNear(track.Samples[1].Velocity, Vec3{});
    EXPECT_NEAR(track.Samples[2].Velocity.X, 3.0f, 60.0f * k_Step);
}

TEST(SubjectTrackTests, AHoleOfTheRecordingIsHeldEightTicksAndThenNothing)
{
    Scene scene{};
    scene.At(k_Start, { Body(Vec3{}) }).At(k_Start + 20, { Body(Vec3{ 1.0f, 0.0f, 0.0f }) });
    const SubjectTrack track{ TrackOf(scene) };

    ExpectNear(SubjectAt(track, SecondsAt(k_Start + 7.9))->Eye, Vec3{ 0.0f, 0.0f, 0.5f });
    EXPECT_FALSE(SubjectAt(track, SecondsAt(k_Start + 8.1)).has_value());
    EXPECT_TRUE(SubjectAt(track, SecondsAt(k_Start + 20)).has_value());
    ExpectNear(track.Samples[1].Velocity, Vec3{});
}

TEST(SubjectTrackTests, ABodyWithNoKnownHeadLooksWhereItMoves)
{
    Scene scene{};
    scene.At(k_Start, { Body(Vec3{}) }).At(k_Start + 2, { Body(Vec3{ 0.0f, 0.1f, 0.0f }) }).At(k_Start + 4, { Body(Vec3{ 0.0f, 0.1f, 0.0f }) });
    const SubjectTrack track{ TrackOf(scene, HeadNodeMap{}) };

    ExpectNear(track.Samples[0].Eye, Vec3{});
    ExpectNear(track.Samples[0].Look, Vec3{ 1.0f, 0.0f, 0.0f });
    ExpectNear(track.Samples[1].Look, Vec3{ 0.0f, 1.0f, 0.0f });
    ExpectNear(track.Samples[2].Look, Vec3{ 0.0f, 1.0f, 0.0f });

    // A head the body does not have is no head either.
    HeadNodeMap heads{ Heads() };
    heads[k_BipedTag].Node = 40;
    ExpectNear(TrackOf(scene, heads).Samples[1].Look, Vec3{ 0.0f, 1.0f, 0.0f });
}

TEST(SubjectTrackTests, TheStandIsWhereTheFlagRestsAfterItsFall)
{
    // The flag is made 0.27 over its stand and falls, as in the recordings, and it settles by thousandths.
    Scene scene{};
    float height{ 0.27f };
    float fall{ 0.015f };
    std::uint32_t tick{ k_Start };
    for (; height > 0.0f; tick += 2)
    {
        scene.At(tick, { Body(Vec3{}), Flag(0, VecMath::Add(k_RedStand, Vec3{ 0.0f, 0.0f, height }), 0x100), Flag(1, k_BlueStand, 0x200) });
        height -= fall;
        fall += 0.005f;
    }
    for (int rest{ 0 }; rest < 4; ++rest, tick += 2)
    {
        scene.At(tick, { Body(Vec3{}), Flag(0, VecMath::Add(k_RedStand, Vec3{ 0.0f, 0.0f, static_cast<float>(rest) * 0.0005f }), 0x100), Flag(1, k_BlueStand, 0x200) });
    }

    // Somebody takes it and drops it far away, with the handle it had: that is where the flag is, never its stand.
    const Vec3 dropped{ 3.0f, 3.0f, 0.0f };
    scene.At(tick, { Body(Vec3{}), Flag(0, VecMath::Add(k_RedStand, Vec3{ 0.0f, 0.0f, 1.0f }), 0x100, k_Biped + 1), Flag(1, k_BlueStand, 0x200) });
    tick += 2;
    for (int rest{ 0 }; rest < 10; ++rest, tick += 2) scene.At(tick, { Body(Vec3{}), Flag(0, dropped, 0x100), Flag(1, k_BlueStand, 0x200) });

    const SubjectTrack track{ TrackOf(scene) };
    ASSERT_TRUE(track.Stands[0] && track.Stands[1]);
    ExpectNear(*track.Stands[0], k_RedStand);
    ExpectNear(*track.Stands[1], k_BlueStand);

    const std::optional<FollowSubject> last{ SubjectAt(track, SecondsAt(tick - 2)) };
    ExpectNear(ObjectOf(last, FollowRole::OwnFlag)->Position, dropped);
    ExpectNear(ObjectOf(last, FollowRole::OwnStand)->Position, k_RedStand);
}

TEST(SubjectTrackTests, TheOwnFlagIsTheOneOfTheSideItIsBornOnWhateverItsTeam)
{
    // The teams change sides between rounds, and the flags keep the number of their stand.
    const auto trackOf{ [](std::uint8_t team, Vec3 born)
    {
        Scene scene{};
        for (std::uint32_t tick{ k_Start }; tick <= k_Start + 4; tick += 2)
        {
            scene.At(tick, { Body(born, 0.0, k_Biped, k_Player, team), Flag(1, k_BlueStand, 0x200), Flag(0, k_RedStand, 0x100) });
        }
        return TrackOf(scene);
    } };

    for (const std::uint8_t team : { std::uint8_t{ 0 }, std::uint8_t{ 1 } })
    {
        const std::optional<FollowSubject> red{ SubjectAt(trackOf(team, Vec3{ 3.0f, 1.0f, 1.0f }), 0.0) };
        ExpectNear(ObjectOf(red, FollowRole::OwnFlag)->Position, k_RedStand);
        ExpectNear(ObjectOf(red, FollowRole::EnemyStand)->Position, k_BlueStand);

        const std::optional<FollowSubject> blue{ SubjectAt(trackOf(team, Vec3{ -9.0f, 1.0f, 1.0f }), 0.0) };
        ExpectNear(ObjectOf(blue, FollowRole::OwnFlag)->Position, k_BlueStand);
        ExpectNear(ObjectOf(blue, FollowRole::EnemyFlag)->Position, k_RedStand);
        ExpectNear(ObjectOf(blue, FollowRole::OwnStand)->Position, k_BlueStand);
    }
}

TEST(SubjectTrackTests, TheFlagItCarriesIsOfTheOthersWhereverItWasSeenFirst)
{
    // It is first seen next to the red stand and carries the red flag, and the blue one is carried by somebody else.
    Scene scene{};
    scene.At(k_Start, { Flag(0, k_RedStand, 0x100), Body(k_RedStand), Flag(1, k_BlueStand, 0x200) });
    scene.At(k_Start + 2, { Flag(1, k_BlueStand, 0x200, k_Biped + 1), Flag(0, k_RedStand, 0x100, k_Biped), Body(k_RedStand) });
    const SubjectTrack track{ TrackOf(scene) };

    ASSERT_TRUE(track.OwnFlag.has_value());
    EXPECT_EQ(*track.OwnFlag, 1u);
    ExpectNear(ObjectOf(SubjectAt(track, 0.0), FollowRole::EnemyFlag)->Position, k_RedStand);
}

TEST(SubjectTrackTests, AnyCarrierSaysWhoseTheFlagsAre)
{
    // The ghost is born next to the red stand, which the carriers say is of the others.
    for (const bool isMate : { true, false })
    {
        const std::uint8_t team{ isMate ? std::uint8_t{ 0 } : std::uint8_t{ 1 } };
        const PoseObject other{ Body(Vec3{}, 0.0, k_Biped + 1, k_OtherPlayer, team) };
        Scene scene{};
        scene.At(k_Start, { Flag(0, k_RedStand, 0x100), Flag(1, k_BlueStand, 0x200), Body(k_RedStand), other });
        scene.At(k_Start + 2, { Flag(0, k_RedStand, 0x100, isMate ? k_Biped + 1 : k_NoHandle), Flag(1, k_BlueStand, 0x200, isMate ? k_NoHandle : k_Biped + 1), Body(k_RedStand), other });
        const SubjectTrack track{ TrackOf(scene) };
        ASSERT_TRUE(track.OwnFlag.has_value());
        EXPECT_EQ(*track.OwnFlag, 1u) << isMate;
    }
}

TEST(SubjectTrackTests, ARunThatBeginsInTheMiddleOfARoundDoesNotGuessItsSide)
{
    const auto sideOf{ [](std::uint32_t firstBody, Vec3 place)
    {
        Scene scene{};
        for (std::uint32_t tick{ k_Start }; tick <= k_Start + 40; tick += 2)
        {
            std::vector<PoseObject> objects{ Flag(0, k_RedStand, 0x100), Flag(1, k_BlueStand, 0x200) };
            if (tick >= firstBody) objects.push_back(Body(place));
            scene.At(tick, std::move(objects));
        }
        return TrackOf(scene).OwnFlag;
    } };

    EXPECT_EQ(sideOf(k_Start + 2, k_BlueStand), std::optional<std::size_t>{ 1 });
    EXPECT_FALSE(sideOf(k_Start + 20, k_BlueStand).has_value());
    EXPECT_FALSE(sideOf(k_Start, Vec3{ -5.0f, 0.0f, 1.0f }).has_value());
}

TEST(SubjectTrackTests, WithoutKnowingItsSideAGhostHasNoObjectives)
{
    Scene scene{};
    scene.At(k_Start, { Body(Vec3{}), Flag(0, k_RedStand, 0x100) }).At(k_Start + 2, { Body(Vec3{}), Flag(0, k_RedStand, 0x100) });
    const std::optional<FollowSubject> none{ SubjectAt(TrackOf(scene), 0.0) };
    ASSERT_TRUE(none.has_value());
    EXPECT_FALSE(ObjectOf(none, FollowRole::OwnFlag) || ObjectOf(none, FollowRole::EnemyFlag) || ObjectOf(none, FollowRole::OwnStand));
}

TEST(SubjectTrackTests, ACapturedFlagIsHeldForItsGapAndComesBackWithoutAJourney)
{
    const Vec3 capture{ 9.0f, 0.0f, 5.0f };
    Scene scene{};
    std::uint32_t tick{ k_Start };
    for (int sample{ 0 }; sample < 3; ++sample, tick += 2) scene.At(tick, { Body(Vec3{}), Flag(1, k_BlueStand, 0x200) });
    for (int sample{ 0 }; sample < 3; ++sample, tick += 2)
    {
        scene.At(tick, { Body(Vec3{}), Flag(1, VecMath::Add(capture, Vec3{ static_cast<float>(sample - 2) * 0.1f, 0.0f, 0.0f }), 0x200, k_Biped) });
    }
    const std::uint32_t gap{ tick };
    scene.At(tick, { Body(Vec3{}) });
    tick += 2;
    for (int sample{ 0 }; sample < 3; ++sample, tick += 2) scene.At(tick, { Body(Vec3{}), Flag(1, k_BlueStand, 0x300) });
    const SubjectTrack track{ TrackOf(scene) };
    const auto flagAt{ [&track](double at) { return ObjectOf(SubjectAt(track, SecondsAt(at)), FollowRole::EnemyFlag); } };

    // Carried, it has the velocity of who carries it.
    EXPECT_NEAR(flagAt(gap - 2)->Velocity.X, 3.0f, 60.0f * k_Step);

    ExpectNear(flagAt(gap)->Position, capture);
    ExpectNear(flagAt(gap)->Velocity, Vec3{});
    ExpectNear(flagAt(gap + 1.9)->Position, capture);
    ExpectNear(flagAt(gap + 2)->Position, k_BlueStand);
    ExpectNear(flagAt(gap + 2)->Velocity, Vec3{});
    ExpectNear(*track.Stands[1], k_BlueStand);
}

TEST(SubjectTrackTests, AFlagThatIsGoneForLongIsNotThere)
{
    Scene scene{};
    scene.At(k_Start, { Body(Vec3{}), Flag(0, k_RedStand, 0x100), Flag(1, k_BlueStand, 0x200) });
    for (std::uint32_t tick{ k_Start + 2 }; tick <= k_Start + 12; tick += 2) scene.At(tick, { Body(Vec3{}) });
    const SubjectTrack track{ TrackOf(scene) };

    EXPECT_TRUE(ObjectOf(SubjectAt(track, SecondsAt(k_Start + 8)), FollowRole::OwnFlag).has_value());
    EXPECT_FALSE(ObjectOf(SubjectAt(track, SecondsAt(k_Start + 10)), FollowRole::OwnFlag).has_value());
    EXPECT_TRUE(ObjectOf(SubjectAt(track, SecondsAt(k_Start + 10)), FollowRole::OwnStand).has_value());
}

TEST(SubjectTrackTests, ARunThatStartsWithTheFlagTakenHasItsStandFromTheNextOne)
{
    Scene scene{};
    scene.At(k_Start, { Body(Vec3{}), Flag(1, Vec3{}, 0x200, k_Biped) }).At(k_Start + 2, { Body(Vec3{}), Flag(1, Vec3{}, 0x200) });
    EXPECT_FALSE(TrackOf(scene).Stands[1].has_value());

    for (std::uint32_t tick{ k_Start + 4 }; tick <= k_Start + 8; tick += 2) scene.At(tick, { Body(Vec3{}), Flag(1, k_BlueStand, 0x300) });
    const SubjectTrack track{ TrackOf(scene) };
    ASSERT_TRUE(track.Stands[1].has_value());
    ExpectNear(*track.Stands[1], k_BlueStand);
}

TEST(SubjectTrackTests, WithTwoFlagsOfATeamTheCarriedOneCounts)
{
    for (const bool isCarriedFirst : { true, false })
    {
        std::vector<PoseObject> objects{ Body(Vec3{}), Flag(1, k_BlueStand, 0x300), Flag(1, Vec3{ 1.0f, 0.0f, 0.0f }, 0x200, k_Biped) };
        if (isCarriedFirst) std::swap(objects[1], objects[2]);
        Scene scene{};
        scene.At(k_Start, std::move(objects));

        ExpectNear(ObjectOf(SubjectAt(TrackOf(scene), 0.0), FollowRole::EnemyFlag)->Position, Vec3{ 1.0f, 0.0f, 0.0f });
    }
}