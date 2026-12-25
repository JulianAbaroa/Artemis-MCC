#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Correction.Type;
import Animation.Correction.System;
import Tests.Support.Animation;
import std;

// AN.5b, the corrections of a clip: the second that was edited shows what was edited, the rest of the clip stays as it is, and nothing jumps between them.

namespace
{
    using Common::Math::Type::Vec3;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Player::Type::NodePose;
    using Animation::Correction::Type::ClipCorrection;
    using Animation::Correction::Type::CorrectionKey;
    using Animation::Correction::Type::CorrectionKind;
    using Animation::Correction::Type::CorrectionList;
    using Animation::Correction::Type::CorrectionReading;
    using Animation::Correction::Type::CorrectionSpan;
    using Animation::Correction::Type::NodeTurn;

    using Common::Math::System::Distance;
    using Common::Math::System::MultiplyQuaternions;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::SampleClip;
    using Animation::Correction::System::AddCorrection;
    using Animation::Correction::System::AddKey;
    using Animation::Correction::System::BindCorrections;
    using Animation::Correction::System::CorrectPose;
    using Animation::Correction::System::FormatCorrections;
    using Animation::Correction::System::MomentOf;
    using Animation::Correction::System::ParseCorrections;
    using Animation::Correction::Type::k_MaxCorrections;
    using Tests::Support::Animation::SmallRig;

    // A clip of ten seconds that moves an arm, the back and the hips all the time.
    auto MakeDance(bool isLooping) -> AnimationClip
    {
        AnimationClip clip{ .Name = "dance", .Skeleton = "spartan_reach", .IsLooping = isLooping, .Duration = 10.0 };
        for (const std::string node : { "b_r_upperarm", "b_spine2", "b_head" })
        {
            BoneTrack track{ .Node = node };
            for (int key{ 0 }; key < 10; ++key)
            {
                track.Turns.Times.push_back(key);
                track.Turns.Values.push_back(TurnOfDegrees(key % 2 == 0 ? 20.0 : -10.0, key % 3 == 0 ? 50.0 : 5.0, 0.0));
            }
            clip.Bones.push_back(std::move(track));
        }
        clip.Hips.Times = { 0.0, 5.0 };
        clip.Hips.Values = { { 0.0, 0.0, 0.0 }, { 0.02, 0.01, -0.03 } };
        return clip;
    }

    auto PoseAt(const Rig& rig, const AnimationClip& clip, const CorrectionList& list, double seconds) -> NodePose
    {
        const double time{ ClipTime(clip, seconds, 1.0) };
        NodePose pose{ SampleClip(clip, BindClip(clip, rig), rig, time) };
        CorrectPose(BindCorrections(list, rig), clip, time, pose);
        return pose;
    }

    // return: How far two poses are: the largest difference of a turn, as the length between two quaternions, or of the hips.
    auto Off(const NodePose& a, const NodePose& b) -> double
    {
        double farthest{ Distance(a.HipsOffset, b.HipsOffset) };
        for (std::size_t node{ 0 }; node < a.Turns.size(); ++node)
        {
            double plus{ 0.0 };
            double minus{ 0.0 };
            for (std::size_t index{ 0 }; index < 4; ++index)
            {
                plus += std::pow(a.Turns[node][index] + b.Turns[node][index], 2.0);
                minus += std::pow(a.Turns[node][index] - b.Turns[node][index], 2.0);
            }
            farthest = (std::max)(farthest, std::sqrt((std::min)(plus, minus)));
        }
        return farthest;
    }

    // Turns some bones of a pose a little more and moves its hips.
    auto Edited(const Rig& rig, NodePose pose, double degrees) -> NodePose
    {
        for (std::size_t node{ 0 }; node < rig.Names.size(); ++node)
        {
            if (rig.Names[node] == "b_r_upperarm" || rig.Names[node] == "b_r_hand") pose.Turns[node] = MultiplyQuaternions(pose.Turns[node], TurnOfDegrees(degrees, 0.5 * degrees, 8.0));
        }
        pose.HipsOffset.Z += 0.01f;
        return pose;
    }

    auto Named(CorrectionKind kind, double enter, double hold, double exit) -> ClipCorrection
    {
        return ClipCorrection{ .Kind = kind, .Name = "test", .Span = CorrectionSpan{ .Enter = enter, .Hold = hold, .Exit = exit } };
    }

    // Double turns with float hips.
    constexpr double k_Same{ 1e-6 };
}

TEST(AnimationCorrectionTests, TheSecondThatWasEditedShowsWhatWasEdited)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(false) };
    CorrectionList list{ .Clip = "dance", .Skeleton = "spartan_reach" };

    // One over the other, of both kinds, all of them working at the seconds of the next ones.
    double degrees{ 15.0 };
    for (const auto& [kind, seconds] : { std::pair{ CorrectionKind::Add, 3.3 }, std::pair{ CorrectionKind::Add, 3.45 }, std::pair{ CorrectionKind::Replace, 3.6 },
        std::pair{ CorrectionKind::Add, 3.5 }, std::pair{ CorrectionKind::Replace, 3.7 } })
    {
        const NodePose wanted{ Edited(rig, PoseAt(rig, clip, list, seconds), degrees) };
        const std::optional<CorrectionList> added{ AddCorrection(list, Named(kind, 0.4, 0.2, 0.4), clip, rig, seconds, wanted) };
        ASSERT_TRUE(added.has_value());
        list = *added;
        EXPECT_LT(Off(PoseAt(rig, clip, list, seconds), wanted), k_Same) << seconds;
        degrees = -degrees - 10.0;
    }

    // A key of one that is under others, inside its hold, after it and before it.
    for (const double seconds : { 3.4, 3.62, 3.2 })
    {
        const NodePose wanted{ Edited(rig, PoseAt(rig, clip, list, seconds), degrees) };
        const std::optional<CorrectionList> changed{ AddKey(list, 0, clip, rig, seconds, wanted) };
        ASSERT_TRUE(changed.has_value());
        list = *changed;
        EXPECT_LT(Off(PoseAt(rig, clip, list, seconds), wanted), k_Same) << seconds;
    }
    EXPECT_NEAR(list.Items[0].Span.At, 3.2, 1e-9);
    EXPECT_NEAR(list.Items[0].Span.Hold, 0.42, 1e-9);
    EXPECT_EQ(list.Items[0].Keys.size(), 4u);
    EXPECT_FALSE(AddKey(list, 9, clip, rig, 3.0, PoseAt(rig, clip, list, 3.0)).has_value());
}

TEST(AnimationCorrectionTests, TheClipStaysAsItIsOutsideAndNothingJumps)
{
    const Rig rig{ SmallRig() };
    const CorrectionList none{};
    for (const bool isLooping : { false, true })
    {
        const AnimationClip clip{ MakeDance(isLooping) };
        for (const CorrectionKind kind : { CorrectionKind::Add, CorrectionKind::Replace })
        {
            for (const double at : { 0.1, 4.0, 9.9 })
            {
                const std::optional<CorrectionList> list{ AddCorrection(none, Named(kind, 0.4, 0.5, 0.6), clip, rig, at, Edited(rig, PoseAt(rig, clip, none, at), 25.0)) };
                ASSERT_TRUE(list.has_value());

                constexpr double k_Step{ 0.005 };
                NodePose last{ PoseAt(rig, clip, *list, 0.0) };
                for (double time{ 0.0 }; time < (isLooping ? 20.0 : 9.99); time += k_Step)
                {
                    const NodePose now{ PoseAt(rig, clip, *list, time) };
                    EXPECT_LT(Off(last, now), 0.02) << at << " " << time;
                    last = now;
                    const double seconds{ ClipTime(clip, time, 1.0) };
                    const bool isNear{ (seconds > at - 0.401 && seconds < at + 1.101) || (isLooping && (seconds < at - 8.899 || seconds > at + 9.599)) };
                    if (!isNear) EXPECT_EQ(Off(now, PoseAt(rig, clip, none, time)), 0.0) << at << " " << time;
                }
            }
        }
    }
}

TEST(AnimationCorrectionTests, OneThatIsOffOrOfNothingDoesNothing)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(false) };
    const CorrectionList none{};
    const NodePose there{ PoseAt(rig, clip, none, 4.0) };
    EXPECT_FALSE(AddCorrection(none, Named(CorrectionKind::Add, 0.3, 0.0, 0.3), clip, rig, 4.0, there).has_value());

    CorrectionList list{ *AddCorrection(none, Named(CorrectionKind::Add, 0.0, 0.0, 0.0), clip, rig, 4.0, Edited(rig, there, 20.0)) };
    // One that takes no time is still seen at its second, which the panel holds with a float.
    EXPECT_GT(Off(PoseAt(rig, clip, list, static_cast<float>(4.0)), there), 0.05);
    EXPECT_EQ(Off(PoseAt(rig, clip, list, 4.01), PoseAt(rig, clip, none, 4.01)), 0.0);
    list.Items[0].IsOn = false;
    EXPECT_EQ(Off(PoseAt(rig, clip, list, 4.0), there), 0.0);

    // A bone that is not in the model is left out and told.
    list.Items[0].IsOn = true;
    list.Items[0].Keys[0].Turns.push_back(NodeTurn{ .Node = "b_tail", .Turn = TurnOfDegrees(10.0, 0.0, 0.0) });
    EXPECT_EQ(BindCorrections(list, rig).Items[0].Missing, std::vector<std::string>{ "b_tail" });

    list.Items.resize(k_MaxCorrections, list.Items[0]);
    EXPECT_FALSE(AddCorrection(list, Named(CorrectionKind::Replace, 0.3, 0.0, 0.3), clip, rig, 4.0, there).has_value());
}

TEST(AnimationCorrectionTests, TheFileReadsBack)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(false) };
    CorrectionList list{ .Clip = "Poses\\my \"dance\"", .Skeleton = "spartan_reach" };
    EXPECT_TRUE(ParseCorrections(FormatCorrections(list)).List.has_value());

    const NodePose wanted{ Edited(rig, PoseAt(rig, clip, list, 5.123456789), 30.0) };
    list = *AddCorrection(list, Named(CorrectionKind::Add, 0.25, 1.5, 0.0), clip, rig, 5.123456789, wanted);
    list = *AddCorrection(list, Named(CorrectionKind::Replace, 0.25, 1.5, 0.75), clip, rig, 8.0, wanted);
    list = *AddKey(list, 0, clip, rig, 6.0, Edited(rig, wanted, -10.0));
    list.Items[1].IsOn = false;

    const CorrectionReading reading{ ParseCorrections(FormatCorrections(list)) };
    ASSERT_TRUE(reading.List.has_value()) << reading.Problem;
    EXPECT_EQ(reading.List->Clip, list.Clip);
    ASSERT_EQ(reading.List->Items.size(), 2u);
    EXPECT_FALSE(reading.List->Items[1].IsOn);
    EXPECT_EQ(reading.List->Items[0].Keys.size(), 2u);
    for (double time{ 4.5 }; time < 8.0; time += 0.05) EXPECT_LT(Off(PoseAt(rig, clip, *reading.List, time), PoseAt(rig, clip, list, time)), 1e-5) << time;
    EXPECT_EQ(FormatCorrections(*reading.List), FormatCorrections(list));
}

TEST(AnimationCorrectionTests, AWrongFileSaysWhat)
{
    const auto problemOf{ [](std::string_view items) {
        const CorrectionReading reading{ ParseCorrections(std::format("{{ \"version\": 1, \"clip\": \"a\", \"skeleton\": \"b\", \"corrections\": [ {} ] }}", items)) };
        EXPECT_FALSE(reading.List.has_value()) << items;
        return reading.Problem;
    } };
    EXPECT_NE(problemOf(R"({ "kind": "twist", "at": 1, "keys": [ {} ] })").find("kind"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "keys": [ {} ] })").find("\"at\""), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": -1, "keys": [ {} ] })").find("\"at\""), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": 1, "keys": [] })").find("keys"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": 1, "speed": 2, "keys": [ {} ] })").find("speed"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": 1, "keys": [ { "at": 1 }, { "at": 1 } ] })").find("key 2"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": 1, "keys": [ { "turns": { "b_head": [0, 0, 0, 0] } } ] })").find("b_head"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": 1, "keys": [ { "turns": { "b_head": [0, 0, 1] } } ] })").find("b_head"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": 1, "keys": [ { "hips": [0, 1e30, 0] } ] })").find("hips"), std::string::npos);
    EXPECT_NE(ParseCorrections(R"({ "version": 2, "new": 1 })").Problem.find("version 2"), std::string::npos);
    EXPECT_FALSE(ParseCorrections("[]").List.has_value());
    EXPECT_FALSE(ParseCorrections("{ \"version\": 1").List.has_value());
}