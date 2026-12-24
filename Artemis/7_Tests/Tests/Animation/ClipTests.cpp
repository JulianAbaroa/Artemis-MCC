#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import std;

// The .gclip files (AN.2, DA0468): written and read back, by hand with degrees, and the mistakes that are said instead of ignored.

namespace
{
    using Common::Math::Type::Vec3;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::ClipReading;
    using Animation::Clip::Type::ClipTrack;
    using Animation::Clip::Type::TrackCurve;

    using Common::Math::System::Turn;
    using Animation::Clip::System::FormatClip;
    using Animation::Clip::System::ParseClip;
    using Animation::Clip::System::TurnOfDegrees;

    constexpr double k_Near{ 2e-6 };

    template <std::size_t N>
    auto ExpectSameTrack(const ClipTrack<N>& actual, const ClipTrack<N>& expected) -> void
    {
        EXPECT_EQ(actual.Curve, expected.Curve);
        EXPECT_EQ(actual.IsSampled, expected.IsSampled);
        EXPECT_EQ(actual.Times, expected.Times);
        ASSERT_EQ(actual.Values.size(), expected.Values.size());
        for (std::size_t index{ 0 }; index < actual.Values.size(); ++index)
        {
            for (std::size_t axis{ 0 }; axis < N; ++axis) EXPECT_NEAR(actual.Values[index][axis], expected.Values[index][axis], k_Near);
        }
    }

    auto ExpectSameClip(const AnimationClip& actual, const AnimationClip& expected) -> void
    {
        EXPECT_EQ(actual.Name, expected.Name);
        EXPECT_EQ(actual.Description, expected.Description);
        EXPECT_EQ(actual.Skeleton, expected.Skeleton);
        EXPECT_EQ(actual.IsLooping, expected.IsLooping);
        EXPECT_DOUBLE_EQ(actual.Duration, expected.Duration);
        EXPECT_DOUBLE_EQ(actual.Fps, expected.Fps);
        ExpectSameTrack(actual.Hips, expected.Hips);
        ASSERT_EQ(actual.Bones.size(), expected.Bones.size());
        for (std::size_t bone{ 0 }; bone < actual.Bones.size(); ++bone)
        {
            EXPECT_EQ(actual.Bones[bone].Node, expected.Bones[bone].Node);
            ExpectSameTrack(actual.Bones[bone].Turns, expected.Bones[bone].Turns);
        }
    }

    // return: The problem of a clip with a body after its version.
    auto ProblemOf(std::string_view body) -> std::string
    {
        const ClipReading reading{ ParseClip(std::format("{{\"version\": 1, {}}}", body)) };
        EXPECT_FALSE(reading.Clip) << body;
        return reading.Problem;
    }
}

TEST(AnimationClipTests, AClipOfKeysComesBackFromItsText)
{
    const AnimationClip clip{ .Name = "a \"wave\"", .Description = "by hand", .Skeleton = "spartan_reach", .IsLooping = true, .Duration = 2.5,
        .Bones = { BoneTrack{ .Node = "b_head", .Turns = { .Curve = TrackCurve::Cubic, .Times = { 0.0, 1.25 },
                       .Values = { TurnOfDegrees(0, 0, 30), TurnOfDegrees(10, -20, 5) } } },
            BoneTrack{ .Node = "b_l_hand", .Turns = { .Curve = TrackCurve::Linear, .Times = { 0.1 }, .Values = { TurnOfDegrees(90, 0, 0) } } } },
        .Hips = { .Curve = TrackCurve::Smooth, .Times = { 0.0, 1.0 }, .Values = { { 0.0, 0.0, 0.0 }, { 0.01, -0.02, 0.003 } } } };

    const ClipReading reading{ ParseClip(FormatClip(clip)) };
    ASSERT_TRUE(reading.Clip) << reading.Problem;
    ExpectSameClip(*reading.Clip, clip);
}

TEST(AnimationClipTests, ASampledClipComesBackFromItsText)
{
    for (const bool isLooping : { false, true })
    {
        const AnimationClip clip{ .Name = "dance", .IsLooping = isLooping, .Duration = (isLooping ? 3.0 : 2.0) / 30.0, .Fps = 30.0,
            .Bones = { BoneTrack{ .Node = "b_head", .Turns = { .Curve = TrackCurve::Linear, .IsSampled = true,
                .Values = { TurnOfDegrees(0, 0, 0), TurnOfDegrees(0, 0, 3), TurnOfDegrees(0, 0, 6) } } } },
            .Hips = { .Curve = TrackCurve::Linear, .IsSampled = true, .Values = { { 0, 0, 0 }, { 0.1, 0, 0 }, { 0.2, 0, 0 } } } };
        const ClipReading reading{ ParseClip(FormatClip(clip)) };
        ASSERT_TRUE(reading.Clip) << reading.Problem;
        ExpectSameClip(*reading.Clip, clip);
    }
}

TEST(AnimationClipTests, AClipByHandNeedsLittle)
{
    const ClipReading reading{ ParseClip(R"({
        "version": 1, "duration": 3, "curve": "linear",
        "bones": { "b_head": { "keys": [ {"t": 0, "r": [0, 0, 0]}, {"t": 1, "r": [0, 0, 90]}, {"t": 2, "r": [0, 90, 0]} ] } } })") };
    ASSERT_TRUE(reading.Clip) << reading.Problem;
    const ClipTrack<4>& track{ reading.Clip->Bones[0].Turns };
    EXPECT_EQ(track.Curve, TrackCurve::Linear);
    EXPECT_FALSE(reading.Clip->IsLooping);

    // z positive looks to the left (+y), y positive looks down (-z).
    const Vec3 left{ Turn(track.Values[1], Vec3{ 1.0f, 0.0f, 0.0f }) };
    EXPECT_NEAR(left.Y, 1.0f, 1e-6f);
    const Vec3 down{ Turn(track.Values[2], Vec3{ 1.0f, 0.0f, 0.0f }) };
    EXPECT_NEAR(down.Z, -1.0f, 1e-6f);
}

TEST(AnimationClipTests, TheAnglesTurnXFirstAndZLast)
{
    // y goes up by x, stays by y (now along z it goes to x) and to the left by z.
    const Vec3 turned{ Turn(TurnOfDegrees(90, 90, 90), Vec3{ 0.0f, 1.0f, 0.0f }) };
    EXPECT_NEAR(turned.X, 0.0f, 1e-6f);
    EXPECT_NEAR(turned.Y, 1.0f, 1e-6f);
    EXPECT_NEAR(turned.Z, 0.0f, 1e-6f);
}

TEST(AnimationClipTests, AnotherVersionIsRefusedBeforeAnythingElse)
{
    EXPECT_NE(ParseClip(R"({"version": 2, "wings": 4})").Problem.find("version 2"), std::string::npos);
    EXPECT_FALSE(ParseClip(R"({"duration": 1})").Clip);
    EXPECT_FALSE(ParseClip("[]").Clip);
    EXPECT_TRUE(ParseClip("{\n\"version\": 1,\n").Problem.starts_with("line 3")) << ParseClip("{\n\"version\": 1,\n").Problem;
}

TEST(AnimationClipTests, AMistakeIsSaidWithItsPlace)
{
    EXPECT_NE(ProblemOf(R"("duration": 1, "bonez": {})").find("bonez"), std::string::npos);
    EXPECT_NE(ProblemOf(R"("duration": 1, "bones": {"b_head": {"keys": [{"t": 0, "r": [0, 0]}]}})").find("key 1 of b_head"), std::string::npos);
    EXPECT_NE(ProblemOf(R"("duration": 1, "bones": {"b_head": {"keys": [{"t": 0, "r": [0,0,0]}, {"t": 0, "r": [0,0,0]}]}})").find("key 2 of b_head"), std::string::npos);
    EXPECT_FALSE(ProblemOf(R"("duration": 1, "bones": {"b_head": {"keys": [{"t": 0}]}})").empty());
    EXPECT_FALSE(ProblemOf(R"("duration": 1, "bones": {"b_head": {"keys": []}})").empty());
    EXPECT_FALSE(ProblemOf(R"("duration": 1, "bones": {"b_head": {"keys": [{"t": 0, "q": [0,0,0,0]}]}})").empty());
    EXPECT_FALSE(ProblemOf(R"("duration": 1, "curve": "wavy", "bones": {})").empty());
    EXPECT_FALSE(ProblemOf(R"("duration": 1, "hips": {"keys": [{"t": 2, "p": [0,0,0]}]})").empty());
    EXPECT_FALSE(ProblemOf(R"("bones": {})").empty());
    EXPECT_FALSE(ProblemOf(R"("bones": {"b_head": {"samples": [[0,0,0,1]]}})").empty());
    EXPECT_FALSE(ProblemOf(R"("fps": 30, "bones": {"a": {"samples": [[0,0,0,1]]}, "b": {"samples": [[0,0,0,1],[0,0,0,1]]}})").empty());
    EXPECT_FALSE(ProblemOf(R"("fps": 30, "duration": 9, "bones": {"a": {"samples": [[0,0,0,1],[0,0,0,1]]}})").empty());

    // A key at the end of a loop would make it jump.
    EXPECT_NE(ProblemOf(R"("duration": 1, "loop": true, "hips": {"keys": [{"t": 0, "p": [0,0,0]}, {"t": 1, "p": [1,0,0]}]})").find("loop"), std::string::npos);
}