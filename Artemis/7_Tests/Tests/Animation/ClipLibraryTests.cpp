#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Player.System;
import Tests.Support.Animation;
import std;

// The clips of Data/Animations: every one can be read, moves only nodes of the spartan, has no jump and keeps both feet on the floor, and the gestures start and
// end with the arms of the loop they go over. How they look is judged
// with Tools/clip.py.

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::ClipReading;
    using Animation::Player::Type::ClipBinding;
    using Tests::Support::Animation::LoadedRig;

    using Common::Math::System::Distance;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Clip::System::ParseClip;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::SampleClip;
    using Tests::Support::Animation::DataFolder;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::ReadText;
    using Tests::Support::Animation::SpartanRig;

    constexpr double k_Step{ 1.0 / 60.0 };

    // World units a node of a calm clip moves in a step, at most (3.7 m/s).
    constexpr float k_CalmStep{ 0.02f };

    // How far a standing foot slides or sinks, at most (6 mm).
    constexpr float k_FootSlack{ 0.002f };

    // The clips whose feet are not under the body as at rest. They stay in one place too, and not under the floor.
    constexpr std::array<std::string_view, 4> k_SeatedClips{ "sit_back", "sit_get_a_load", "sit_chair", "sit_chair_get_a_load" };

    // The clips with a hand that comes up suddenly (the thumb of the video, 0.2 s), and what a node of them moves in a step, at most (7.3 m/s).
    constexpr std::array<std::string_view, 2> k_SuddenClips{ "get_a_load", "sit_chair_get_a_load" };
    constexpr float k_SuddenStep{ 0.04f };

    // A gesture and the loop it goes over.
    constexpr std::array<std::pair<std::string_view, std::string_view>, 7> k_Gestures{ { { "look_side", "idle" }, { "explain", "idle" }, { "arms_crossed", "idle" },
        { "point", "idle" }, { "get_a_load", "idle" }, { "sit_get_a_load", "sit_back" }, { "sit_chair_get_a_load", "sit_chair" } } };

    // How far a finger of a gesture is from the one of the loop at the start and at the end (6 mm).
    constexpr float k_ArmSlack{ 0.002f };

    auto LoadClips() -> std::map<std::string, ClipReading>
    {
        std::map<std::string, ClipReading> clips{};
        for (const std::filesystem::directory_entry& file : std::filesystem::directory_iterator{ DataFolder("Animations") })
        {
            if (file.path().extension() == ".gclip") clips.emplace(file.path().stem().string(), ParseClip(ReadText(file.path())));
        }
        return clips;
    }
}

TEST(AnimationClipLibraryTests, EveryClipCanBeReadAndHasTheNameOfItsFile)
{
    const std::map<std::string, ClipReading> clips{ LoadClips() };
    for (const std::string_view name : { "idle", "look_side", "explain", "arms_crossed", "point", "get_a_load", "sit_back", "sit_get_a_load", "sit_chair",
        "sit_chair_get_a_load" }) EXPECT_TRUE(clips.contains(std::string{ name })) << name;

    for (const auto& [name, reading] : clips)
    {
        ASSERT_TRUE(reading.Clip) << name << ": " << reading.Problem;
        EXPECT_EQ(reading.Clip->Name, name);
        EXPECT_EQ(reading.Clip->Skeleton, "spartan_reach");
        EXPECT_FALSE(reading.Clip->Description.empty()) << name;
        EXPECT_FALSE(reading.Clip->Bones.empty()) << name;
    }
}

TEST(AnimationClipLibraryTests, EveryClipPlaysOnTheSpartanWithoutAJumpAndWithItsFeetOnTheFloor)
{
    const LoadedRig& spartan{ SpartanRig() };
    if (!spartan.Reason.empty()) GTEST_SKIP() << spartan.Reason;

    const Rig& rig{ spartan.Body };
    for (const auto& [name, reading] : LoadClips())
    {
        ASSERT_TRUE(reading.Clip) << name << ": " << reading.Problem;
        const AnimationClip& clip{ *reading.Clip };
        const ClipBinding binding{ BindClip(clip, rig) };
        EXPECT_TRUE(binding.Missing.empty()) << name << ": " << binding.Missing.front();

        // One second past the end: a loop goes through its seam and the others hold.
        const float calm{ std::ranges::contains(k_SuddenClips, name) ? k_SuddenStep : k_CalmStep };
        const bool isSeated{ std::ranges::contains(k_SeatedClips, name) };
        std::vector<BoneMatrix> first(rig.Names.size());
        ASSERT_TRUE(ComposePose(rig, SampleClip(clip, binding, rig, 0.0), Origin(), first));
        std::vector<BoneMatrix> before{};
        std::vector<BoneMatrix> nodes(rig.Names.size());
        for (double seconds{ 0.0 }; seconds < clip.Duration + 1.0; seconds += k_Step)
        {
            ASSERT_TRUE(ComposePose(rig, SampleClip(clip, binding, rig, ClipTime(clip, seconds, 1.0)), Origin(), nodes));
            for (std::size_t node{ 0 }; node < before.size(); ++node)
            {
                ASSERT_LT(Distance(PositionOf(nodes[node]), PositionOf(before[node])), calm) << name << " " << rig.Names[node] << " at " << seconds;
            }
            for (const std::string_view slot : { "left_foot", "right_foot", "left_toes", "right_toes" })
            {
                const auto foot{ static_cast<std::size_t>(FindSlot(rig, slot)) };
                ASSERT_LT(Distance(PositionOf(nodes[foot]), PositionOf(isSeated ? first[foot] : rig.Rest[foot])), k_FootSlack) << name << " " << slot << " at " << seconds;
                ASSERT_GT(PositionOf(nodes[foot]).Z, PositionOf(rig.Rest[foot]).Z - k_FootSlack) << name << " " << slot << " at " << seconds;
            }
            before = nodes;
        }
    }
}

TEST(AnimationClipLibraryTests, TheGesturesStartAndEndWithTheArmsOfTheLoop)
{
    const LoadedRig& spartan{ SpartanRig() };
    if (!spartan.Reason.empty()) GTEST_SKIP() << spartan.Reason;

    const Rig& rig{ spartan.Body };
    const std::map<std::string, ClipReading> clips{ LoadClips() };
    const auto nodesOf = [&](const AnimationClip& clip, double time) -> std::vector<BoneMatrix>
    {
        std::vector<BoneMatrix> nodes(rig.Names.size());
        EXPECT_TRUE(ComposePose(rig, SampleClip(clip, BindClip(clip, rig), rig, time), Origin(), nodes));
        return nodes;
    };

    for (const auto& [name, under] : k_Gestures)
    {
        const std::vector<BoneMatrix> loop{ nodesOf(*clips.at(std::string{ under }).Clip, 0.0) };
        const AnimationClip& clip{ *clips.at(std::string{ name }).Clip };
        for (const double time : { 0.0, clip.Duration })
        {
            const std::vector<BoneMatrix> nodes{ nodesOf(clip, time) };
            for (const std::string_view slot : { "left_lower_arm", "right_lower_arm", "left_hand", "right_hand", "left_index_distal", "right_index_distal", "left_thumb_distal", "right_thumb_distal" })
            {
                const std::int16_t node{ FindSlot(rig, slot) };
                ASSERT_GE(node, 0) << slot;
                const auto index{ static_cast<std::size_t>(node) };
                EXPECT_LT(Distance(PositionOf(nodes[index]), PositionOf(loop[index])), k_ArmSlack) << name << " " << slot << " at " << time;
            }
        }
    }
}