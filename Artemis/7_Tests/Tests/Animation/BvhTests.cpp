#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Animation.Bvh.Type;
import Animation.Bvh.System;
import std;

// The reader of .bvh files (AN.3): the hierarchy, the channels in any order, the pose of a frame, and the line of what is broken. Every file is written here.

namespace
{
    using Common::Math::Type::Vec3;
    using Animation::Bvh::Type::BvhPose;
    using Animation::Bvh::Type::BvhReading;

    using Common::Math::System::Turn;
    using Animation::Bvh::System::FramePose;
    using Animation::Bvh::System::OffsetPose;
    using Animation::Bvh::System::ParseBvh;

    constexpr float k_Near{ 1e-5f };

    constexpr std::string_view k_Hierarchy{ "HIERARCHY\n"
        "ROOT Hips\n"
        "{\n"
        "  OFFSET 0 90 0\n"
        "  CHANNELS 6 Xposition Yposition Zposition Zrotation Xrotation Yrotation\n"
        "  JOINT Bip01 L Arm\n"
        "  {\n"
        "    OFFSET 10 0 0\n"
        "    CHANNELS 3 Yrotation Zrotation Xrotation\n"
        "    End Site\n"
        "    {\n"
        "      OFFSET 5 0 0\n"
        "    }\n"
        "  }\n"
        "}\n" };

    auto Text(std::string_view motion) -> std::string
    {
        return std::string{ k_Hierarchy } + std::string{ motion };
    }

    auto ExpectNear(const Vec3& actual, const Vec3& expected) -> void
    {
        EXPECT_NEAR(actual.X, expected.X, k_Near);
        EXPECT_NEAR(actual.Y, expected.Y, k_Near);
        EXPECT_NEAR(actual.Z, expected.Z, k_Near);
    }
}

TEST(AnimationBvhTests, ReadsTheJointsAndTheFrames)
{
    const BvhReading reading{ ParseBvh(Text("MOTION\nFrames: 2\nFrame Time: 0.0333333\n1 2 3 0 0 0 0 0 0\n4 5 6 0 0 0 0 90 0\n")) };
    ASSERT_TRUE(reading.Motion) << reading.Problem;
    ASSERT_EQ(reading.Motion->Joints.size(), 3u);
    EXPECT_EQ(reading.Motion->Joints[1].Name, "Bip01 L Arm");
    EXPECT_EQ(reading.Motion->Joints[1].Parent, 0);
    EXPECT_EQ(reading.Motion->Joints[2].Name, "");
    EXPECT_EQ(reading.Motion->ChannelCount, 9u);
    EXPECT_EQ(reading.Motion->FrameCount, 2u);

    ExpectNear(OffsetPose(*reading.Motion).Positions[2], Vec3{ 15.0f, 90.0f, 0.0f });
    ExpectNear(FramePose(*reading.Motion, 0).Positions[2], Vec3{ 16.0f, 2.0f, 3.0f });

    // The arm turned 90 degrees about z: its end goes up.
    ExpectNear(FramePose(*reading.Motion, 1).Positions[2], Vec3{ 14.0f, 10.0f, 6.0f });
}

TEST(AnimationBvhTests, TheTurnsGoInTheOrderOfTheChannels)
{
    // Hips Z X Y, so y is the first one the body feels: x to -z by y, to y by x. The arm Y Z X.
    const BvhReading reading{ ParseBvh(Text("MOTION\nFrames: 1\nFrame Time: 0.1\n0 0 0 0 90 90 90 90 0\n")) };
    ASSERT_TRUE(reading.Motion) << reading.Problem;
    const BvhPose pose{ FramePose(*reading.Motion, 0) };
    ExpectNear(pose.Positions[1], Vec3{ 0.0f, 10.0f, 0.0f });

    // In the arm: x to y by z, and y stays by y. Then in the hips: y stays by y, to z by x.
    ExpectNear(Turn(pose.Turns[1], Vec3{ 1.0f, 0.0f, 0.0f }), Vec3{ 0.0f, 0.0f, 1.0f });
}

TEST(AnimationBvhTests, WindowsLinesCapitalsAndTabsAreRead)
{
    std::string text{ Text("Motion\nFRAMES:\t1\nframe time: 1e-2\n+1\t2 3 0 0 0\n0 0 0") };
    for (std::size_t at{ 0 }; (at = text.find('\n', at)) != std::string::npos; at += 2) text.replace(at, 1, "\r\n");
    const BvhReading reading{ ParseBvh(text) };
    ASSERT_TRUE(reading.Motion) << reading.Problem;
    EXPECT_EQ(reading.Motion->Joints[1].Name, "Bip01 L Arm");
    EXPECT_DOUBLE_EQ(reading.Motion->FrameSeconds, 0.01);
}

TEST(AnimationBvhTests, WithoutMotionItSaysSo)
{
    const BvhReading reading{ ParseBvh(k_Hierarchy) };
    EXPECT_FALSE(reading.Motion);
    EXPECT_EQ(reading.Problem, "line 16: expected MOTION and there is the end of the file");
}

TEST(AnimationBvhTests, ACutFileIsAProblemWithItsLine)
{
    const BvhReading reading{ ParseBvh(Text("MOTION\nFrames: 2\nFrame Time: 0.1\n0 0 0 0 0 0 0 0 0\n0 0 0 0")) };
    EXPECT_FALSE(reading.Motion);
    EXPECT_TRUE(reading.Problem.starts_with("line 20: frame 2 of 2, value 5 of 9")) << reading.Problem;

    // Cut anywhere, it never gives a motion and never goes out of the text.
    const std::string whole{ Text("MOTION\nFrames: 1\nFrame Time: 0.1\n0 0 0 0 0 0 0 0 7") };
    ASSERT_TRUE(ParseBvh(whole).Motion);
    for (std::size_t size{ 0 }; size < whole.size(); ++size) EXPECT_FALSE(ParseBvh(std::string_view{ whole }.substr(0, size)).Motion) << size;
}

TEST(AnimationBvhTests, WhatIsNotABvhIsRefused)
{
    for (const std::string_view text : { "", "MOTION", "HIERARCHY\nROOT\n{\n}", "HIERARCHY\nROOT a\n{\nCHANNELS 1 Wrotation\n}", "HIERARCHY\nROOT a\n{\nOFFSET 0 x 0\n}",
        "HIERARCHY\nROOT a\n{\nJOINT a\n{\n}\n}", "HIERARCHY\nROOT a\n{\nCHANNELS 2 Xrotation Xrotation\n}", "HIERARCHY\nROOT a\n{\nCHANNELS 9999999 Xrotation\n}",
        "HIERARCHY\nROOT a\n{\n}\nMOTION\nFrames: 1\nFrame Time: 0.1\n" })
    {
        EXPECT_FALSE(ParseBvh(text).Motion) << text;
        EXPECT_TRUE(ParseBvh(text).Problem.starts_with("line ")) << text;
    }
    for (const std::string_view motion : { "MOTION\nFrames: 0\nFrame Time: 0.1\n", "MOTION\nFrames: 1\nFrame Time: 0\n0 0 0 0 0 0 0 0 0",
        "MOTION\nFrames: 1\nFrame Time: 0.1\n0 0 0 0 0 0 0 0 nan", "MOTION\nFrames: 1\nFrame Time: 0.1\n0 0 0 0 0 0 0 0 0 0",
        "MOTION\nFrames: 99999999999999\nFrame Time: 0.1\n0", "MOTION\nFrames: -1\nFrame Time: 0.1\n" })
    {
        EXPECT_FALSE(ParseBvh(Text(motion)).Motion) << motion;
    }
}