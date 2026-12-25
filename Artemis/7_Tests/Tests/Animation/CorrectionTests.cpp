#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Limb.Type;
import Animation.Limb.System;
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
    using Animation::Limb::Type::ModelPose;
    using Animation::Correction::Type::ClipCorrection;
    using Animation::Correction::Type::ContactLimb;
    using Animation::Correction::Type::ContactMiss;
    using Animation::Correction::Type::ContactPlace;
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
    using Animation::Limb::System::FindLimb;
    using Animation::Limb::System::MeasurePose;
    using Animation::Correction::System::AddCorrection;
    using Animation::Correction::System::AddKey;
    using Animation::Correction::System::BindCorrections;
    using Animation::Correction::System::CorrectPose;
    using Animation::Correction::System::FindMiss;
    using Animation::Correction::System::FormatCorrections;
    using Animation::Correction::System::MomentOf;
    using Animation::Correction::System::ParseCorrections;
    using Animation::Correction::System::PlaceOf;
    using Animation::Correction::Type::k_ContactLimbs;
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
        CorrectPose(rig, BindCorrections(list, rig), clip, time, pose);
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

    // A contact that holds a limb where a pose has it, two seconds from the fourth one on.
    auto HoldLimb(const Rig& rig, const NodePose& pose, std::string_view limb, bool isTurned) -> ClipCorrection
    {
        return ClipCorrection{ .Kind = CorrectionKind::Contact, .Name = "hold", .Span = CorrectionSpan{ .At = 4.0, .Enter = 0.4, .Hold = 2.0, .Exit = 0.4 },
            .Contact = PlaceOf(rig, pose, limb, isTurned).value_or(ContactPlace{}) };
    }

    auto TurnsApart(const std::array<double, 4>& a, const std::array<double, 4>& b) -> double
    {
        return 1.0 - std::abs(std::inner_product(a.begin(), a.end(), b.begin(), 0.0));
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

TEST(AnimationCorrectionTests, AContactStaysInItsPlace)
{
    const Rig rig{ SmallRig() };
    const CorrectionList none{};
    for (const bool isLooping : { false, true })
    {
        const AnimationClip clip{ MakeDance(isLooping) };
        for (const ContactLimb& limb : k_ContactLimbs)
        {
            const std::array<std::size_t, 3> joints{ FindLimb(rig, limb.Slots).value() };
            CorrectionList list{ .Items = { HoldLimb(rig, PoseAt(rig, clip, none, 4.0), limb.Name, true) } };

            // A place the limb reaches the whole time: a little nearer to its root.
            const ModelPose start{ MeasurePose(rig, PoseAt(rig, clip, none, 4.0)) };
            Vec3& place{ list.Items[0].Contact.Position };
            place = Vec3{ place.X + 0.3f * (start.Places[joints[0]].X - place.X), place.Y + 0.3f * (start.Places[joints[0]].Y - place.Y),
                place.Z + 0.3f * (start.Places[joints[0]].Z - place.Z) };

            const std::optional<ContactMiss> miss{ FindMiss(rig, BindCorrections(list, rig), 0, clip, BindClip(clip, rig)) };
            ASSERT_TRUE(miss.has_value());
            EXPECT_LT(miss->Distance, 1e-4f) << limb.Name;

            const float upper{ Distance(start.Places[joints[0]], start.Places[joints[1]]) };
            const float lower{ Distance(start.Places[joints[1]], start.Places[joints[2]]) };
            NodePose last{ PoseAt(rig, clip, list, 3.0) };
            for (double time{ 3.0 }; time < 7.0; time += 0.005)
            {
                const NodePose now{ PoseAt(rig, clip, list, time) };
                EXPECT_LT(Off(last, now), 0.06) << limb.Name << " " << time;
                last = now;
                const ModelPose measured{ MeasurePose(rig, now) };
                EXPECT_NEAR(Distance(measured.Places[joints[0]], measured.Places[joints[1]]), upper, 1e-5f);
                EXPECT_NEAR(Distance(measured.Places[joints[1]], measured.Places[joints[2]]), lower, 1e-5f);
                if (time < 3.599 || time > 6.401) EXPECT_EQ(Off(now, PoseAt(rig, clip, none, time)), 0.0);
                if (time < 4.0 || time > 6.0) continue;

                EXPECT_LT(Distance(measured.Places[joints[2]], place), 1e-4f) << limb.Name << " " << time;
                EXPECT_LT(TurnsApart(measured.Turns[joints[2]], *list.Items[0].Contact.Turn), 1e-9) << limb.Name << " " << time;
            }
        }
    }
}

TEST(AnimationCorrectionTests, AContactTooFarIsToldAndStretchesNothing)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(false) };
    CorrectionList list{ .Items = { HoldLimb(rig, PoseAt(rig, clip, {}, 4.0), "right_hand", false) } };
    EXPECT_FALSE(list.Items[0].Contact.Turn.has_value());
    list.Items[0].Contact.Position = Vec3{ 2.0f, -0.5f, 0.5f };

    const std::array<std::size_t, 3> joints{ FindLimb(rig, k_ContactLimbs[0].Slots).value() };
    const ModelPose held{ MeasurePose(rig, PoseAt(rig, clip, list, 5.0)) };
    const float reach{ Distance(held.Places[joints[0]], held.Places[joints[1]]) + Distance(held.Places[joints[1]], held.Places[joints[2]]) };
    EXPECT_NEAR(Distance(held.Places[joints[0]], held.Places[joints[2]]), reach, 1e-3f);

    const std::optional<ContactMiss> miss{ FindMiss(rig, BindCorrections(list, rig), 0, clip, BindClip(clip, rig)) };
    ASSERT_TRUE(miss.has_value());
    EXPECT_GE(miss->Distance, Distance(held.Places[joints[2]], list.Items[0].Contact.Position) - 1e-5f);
    EXPECT_GE(miss->Seconds, 4.0);
    EXPECT_LE(miss->Seconds, 6.0);

    list.Items[0].IsOn = false;
    EXPECT_FALSE(FindMiss(rig, BindCorrections(list, rig), 0, clip, BindClip(clip, rig)).has_value());
    EXPECT_FALSE(FindMiss(rig, BindCorrections(list, rig), 5, clip, BindClip(clip, rig)).has_value());
    EXPECT_FALSE(PlaceOf(rig, PoseAt(rig, clip, {}, 4.0), "head", true).has_value());
}

TEST(AnimationCorrectionTests, ACorrectionUnderAContactDoesNotTakeWhatTheContactDoes)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(false) };
    CorrectionList list{ .Items = { HoldLimb(rig, PoseAt(rig, clip, {}, 4.0), "right_hand", true) } };

    // A place in front of the chest, which the arm reaches also with the back bent.
    const std::array<std::size_t, 3> joints{ FindLimb(rig, k_ContactLimbs[0].Slots).value() };
    const Vec3 shoulder{ MeasurePose(rig, PoseAt(rig, clip, {}, 5.0)).Places[joints[0]] };
    const Vec3 place{ shoulder.X + 0.12f, shoulder.Y + 0.02f, shoulder.Z - 0.05f };
    list.Items[0].Contact.Position = place;

    // Only the head is turned while the contact holds the hand.
    NodePose wanted{ PoseAt(rig, clip, list, 5.0) };
    const auto head{ static_cast<std::size_t>(std::ranges::find(rig.Names, "b_head") - rig.Names.begin()) };
    wanted.Turns[head] = MultiplyQuaternions(wanted.Turns[head], TurnOfDegrees(0.0, 0.0, 30.0));
    const std::optional<CorrectionList> added{ AddCorrection(list, Named(CorrectionKind::Add, 0.2, 3.0, 0.2), clip, rig, 5.0, wanted) };
    ASSERT_TRUE(added.has_value());
    ASSERT_EQ(added->Items[1].Keys[0].Turns.size(), 1u);
    EXPECT_EQ(added->Items[1].Keys[0].Turns[0].Node, "b_head");
    EXPECT_LT(Off(PoseAt(rig, clip, *added, 5.0), wanted), k_Same);

    // The back is moved too, and the hand stays where it was.
    const auto back{ static_cast<std::size_t>(std::ranges::find(rig.Names, "b_spine2") - rig.Names.begin()) };
    wanted.Turns[back] = MultiplyQuaternions(wanted.Turns[back], TurnOfDegrees(0.0, 4.0, 0.0));
    const std::optional<CorrectionList> bent{ AddCorrection(list, Named(CorrectionKind::Add, 0.2, 3.0, 0.2), clip, rig, 5.0, wanted) };
    ASSERT_TRUE(bent.has_value());
    EXPECT_LT(Distance(MeasurePose(rig, PoseAt(rig, clip, *bent, 5.0)).Places[joints[2]], place), 1e-4f);

    EXPECT_FALSE(AddKey(list, 0, clip, rig, 5.0, wanted).has_value());
    EXPECT_FALSE(AddCorrection(list, Named(CorrectionKind::Contact, 0.2, 3.0, 0.2), clip, rig, 5.0, wanted).has_value());
}

TEST(AnimationCorrectionTests, AHandTurnedInAContactIsKept)
{
    // The turn of the hand is not held, so the one that was edited is seen, with the forearm bent by the contact.
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(false) };
    for (const CorrectionKind kind : { CorrectionKind::Add, CorrectionKind::Replace })
    {
        CorrectionList list{ .Items = { HoldLimb(rig, PoseAt(rig, clip, {}, 4.0), "right_hand", false) } };
        const std::array<std::size_t, 3> joints{ FindLimb(rig, k_ContactLimbs[0].Slots).value() };
        NodePose wanted{ PoseAt(rig, clip, list, 5.0) };
        wanted.Turns[joints[2]] = MultiplyQuaternions(wanted.Turns[joints[2]], TurnOfDegrees(35.0, 0.0, 20.0));
        const std::optional<CorrectionList> added{ AddCorrection(list, Named(kind, 0.2, 0.5, 0.2), clip, rig, 5.0, wanted) };
        ASSERT_TRUE(added.has_value());
        EXPECT_LT(Off(PoseAt(rig, clip, *added, 5.0), wanted), 1e-4);
    }
}

TEST(AnimationCorrectionTests, AKeyIsNotKeptWhereItWouldNotBeSeen)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(false) };
    const auto edited{ [&](const CorrectionList& list, double seconds) { return Edited(rig, PoseAt(rig, clip, list, seconds), 20.0); } };

    // Under another one that replaces the clip then. Away from it, it is kept.
    CorrectionList list{ *AddCorrection({}, Named(CorrectionKind::Replace, 0.2, 2.0, 0.2), clip, rig, 4.0, edited({}, 4.0)) };
    list = *AddCorrection(list, Named(CorrectionKind::Replace, 0.2, 0.2, 0.2), clip, rig, 5.0, edited(list, 5.0));
    EXPECT_FALSE(AddKey(list, 0, clip, rig, 5.1, edited(list, 5.1)).has_value());
    EXPECT_TRUE(AddKey(list, 0, clip, rig, 4.5, edited(list, 4.5)).has_value());

    // One that is off is on with its new key.
    list.Items.resize(1);
    list.Items[0].IsOn = false;
    const NodePose wanted{ edited(list, 4.5) };
    const std::optional<CorrectionList> on{ AddKey(list, 0, clip, rig, 4.5, wanted) };
    ASSERT_TRUE(on.has_value());
    EXPECT_LT(Off(PoseAt(rig, clip, *on, 4.5), wanted), k_Same);

    // Never a hold the file does not take.
    list.Items[0].Span.Hold = 3600.0;
    EXPECT_FALSE(AddKey(list, 0, clip, rig, 3.0, wanted).has_value());
}

TEST(AnimationCorrectionTests, AKeyGoesAroundTheEndOfALoop)
{
    const Rig rig{ SmallRig() };
    const AnimationClip clip{ MakeDance(true) };
    const auto edited{ [&](const CorrectionList& list, double seconds) { return Edited(rig, PoseAt(rig, clip, list, seconds), 20.0); } };
    struct Case
    {
        double At{ 0.0 };
        double Key{ 0.0 };
        double NewAt{ 0.0 };
        double NewHold{ 0.0 };
    };
    for (const Case& tried : { Case{ 9.5, 0.3, 9.5, 1.0 }, Case{ 9.5, 0.8, 9.5, 1.3 }, Case{ 0.1, 9.9, 9.9, 1.2 } })
    {
        const CorrectionList list{ *AddCorrection({}, Named(CorrectionKind::Add, 0.3, 1.0, 0.3), clip, rig, tried.At, edited({}, tried.At)) };
        const NodePose wanted{ edited(list, tried.Key) };
        const std::optional<CorrectionList> changed{ AddKey(list, 0, clip, rig, tried.Key, wanted) };
        ASSERT_TRUE(changed.has_value());
        EXPECT_NEAR(changed->Items[0].Span.At, tried.NewAt, 1e-9);
        EXPECT_NEAR(changed->Items[0].Span.Hold, tried.NewHold, 1e-9);
        EXPECT_LT(Off(PoseAt(rig, clip, *changed, tried.Key), wanted), k_Same);
        EXPECT_EQ(Off(PoseAt(rig, clip, *changed, 5.0), PoseAt(rig, clip, {}, 5.0)), 0.0);
    }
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
    list.Items.push_back(HoldLimb(rig, wanted, "left_foot", true));
    list.Items.push_back(HoldLimb(rig, wanted, "right_hand", false));

    const CorrectionReading reading{ ParseCorrections(FormatCorrections(list)) };
    ASSERT_TRUE(reading.List.has_value()) << reading.Problem;
    EXPECT_EQ(reading.List->Clip, list.Clip);
    ASSERT_EQ(reading.List->Items.size(), 4u);
    EXPECT_TRUE(reading.List->Items[2].Contact.Turn.has_value());
    EXPECT_FALSE(reading.List->Items[3].Contact.Turn.has_value());
    EXPECT_EQ(reading.List->Items[3].Contact.Limb, "right_hand");
    EXPECT_FALSE(reading.List->Items[1].IsOn);
    EXPECT_EQ(reading.List->Items[0].Keys.size(), 2u);
    for (double time{ 4.5 }; time < 8.0; time += 0.05) EXPECT_LT(Off(PoseAt(rig, clip, *reading.List, time), PoseAt(rig, clip, list, time)), 1e-3) << time;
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
    EXPECT_NE(problemOf(R"({ "kind": "contact", "at": 1, "limb": "tail", "place": [0, 0, 0] })").find("limb"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "contact", "at": 1, "limb": "left_foot" })").find("place"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "contact", "at": 1, "limb": "left_foot", "place": [0, 0, 0], "keys": [ {} ] })").find("keys"), std::string::npos);
    EXPECT_NE(problemOf(R"({ "kind": "add", "at": 1, "limb": "left_foot", "keys": [ {} ] })").find("limb"), std::string::npos);
    EXPECT_NE(ParseCorrections(R"({ "version": 2, "new": 1 })").Problem.find("version 2"), std::string::npos);
    EXPECT_FALSE(ParseCorrections("[]").List.has_value());
    EXPECT_FALSE(ParseCorrections("{ \"version\": 1").List.has_value());
}