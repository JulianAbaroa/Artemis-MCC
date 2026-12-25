#include <gtest/gtest.h>

import Common.Log.System;
import Common.Math.Type;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import Tests.Support.Animation;
import Tests.Support.Log;
import std;

// AN.2b, the clips of the actors: the gestures over the clip in a loop, the folder of the clips read again when it changes, and the player the engine path calls.

namespace
{
    using Common::Log::System::Log;
    using Engine::Render::DrawCapture::Type::ActorClipRequest;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using Engine::Render::DrawCapture::Type::ResolveNameFunction;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::TrackCurve;
    using Animation::Player::Type::NodePose;
    using DevTools::Viewer::Animator::State::ClipStore;
    using DevTools::Viewer::Animator::State::ActorModelStore;
    using DevTools::Viewer::Animator::State::ClockStore;
    using DevTools::Viewer::Animator::State::CorrectionStore;
    using DevTools::Viewer::Animator::State::PoseEditStore;
    using DevTools::Viewer::Animator::State::PropStore;
    using DevTools::Viewer::Animator::System::ClipFolder;
    using DevTools::Viewer::Animator::System::ClipPlayerService;
    using DevTools::Viewer::Animator::Type::ActorPlayer;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::ClipRig;
    using Tests::Support::Log::CollectingSink;

    using Common::Math::System::Distance;
    using Animation::Clip::System::FormatClip;
    using Animation::Clip::System::TurnOfDegrees;
    using DevTools::Viewer::Animator::System::AdvanceActor;
    using DevTools::Viewer::Animator::System::MakeClipRig;
    using DevTools::Viewer::Animator::System::PlayerOf;
    using Tests::Support::Animation::DataFolder;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::ReadText;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanDefinition;

    constexpr double k_Step{ 1.0 / 60.0 };

    // The most a turn changes in a step when nothing jumps, as the length between two quaternions (about 9 degrees).
    constexpr double k_SmoothStep{ 0.08 };

    auto TurnTrack(std::string node, std::vector<double> times, std::vector<std::array<double, 4>> turns) -> BoneTrack
    {
        return BoneTrack{ .Node = std::move(node), .Turns = { .Curve = TrackCurve::Smooth, .Times = std::move(times), .Values = std::move(turns) } };
    }

    // A clip in a loop that sways the head and a thigh.
    auto MakeIdle() -> std::shared_ptr<const AnimationClip>
    {
        const std::vector<std::array<double, 4>> sway{ TurnOfDegrees(0.0, 0.0, 0.0), TurnOfDegrees(0.0, 6.0, 0.0) };
        return std::make_shared<const AnimationClip>(AnimationClip{ .Name = "idle", .Skeleton = "spartan_reach", .IsLooping = true, .Duration = 2.0,
            .Bones = { TurnTrack("b_head", { 0.0, 1.0 }, sway), TurnTrack("b_l_thigh", { 0.0, 1.0 }, sway) } });
    }

    // A gesture that holds the head and a thigh turned all the time, so every blend is seen.
    auto MakeGesture(std::string name, double degrees, double duration = 1.5) -> std::shared_ptr<const AnimationClip>
    {
        const std::vector<std::array<double, 4>> held{ TurnOfDegrees(0.0, 0.0, degrees) };
        return std::make_shared<const AnimationClip>(AnimationClip{ .Name = std::move(name), .Skeleton = "spartan_reach", .Duration = duration,
            .Bones = { TurnTrack("b_head", { 0.0 }, held), TurnTrack("b_l_thigh", { 0.0 }, held) } });
    }

    // An actor played frame by frame, next to another one that plays only the clip.
    class Stage
    {
    public:
        Stage() : m_Clip(MakeIdle())
        {
            const Rig small{ SmallRig() };
            m_Rig = MakeClipRig(SpartanDefinition(), small.Names, small.Parents, small.Rest);
            m_Plain = ActorPlacement{ .Id = 2, .Motion = ActorMotion::Clip };
            m_Actor = ActorPlacement{ .Id = 1, .Motion = ActorMotion::Clip };
        }

        auto Ask(std::shared_ptr<const AnimationClip> gesture) -> void
        {
            m_Gesture = std::move(gesture);
            ++m_Actor.Gesture.Serial;
        }

        // Moves both a frame on and checks that no node jumped.
        auto Step() -> void
        {
            ++m_Frame;
            const NodePose before{ m_Pose };
            m_Pose = AdvanceActor(PlayerOf(m_Players, m_Actor, m_Frame), m_Rig, m_Clip, m_Gesture, m_Actor, m_Blend, k_Step);
            m_Base = AdvanceActor(PlayerOf(m_Players, m_Plain, m_Frame), m_Rig, m_Clip, nullptr, m_Plain, m_Blend, k_Step);
            if (!before.Turns.empty()) EXPECT_LT(this->Far(before, m_Pose), k_SmoothStep) << "frame " << m_Frame;
        }

        auto Run(double seconds) -> void
        {
            for (double time{ 0.0 }; time < seconds; time += k_Step) this->Step();
        }

        // return: The farthest a node is from one pose to the other.
        auto Far(const NodePose& a, const NodePose& b) const -> double
        {
            double farthest{ 0.0 };
            for (std::size_t node{ 0 }; node < a.Turns.size(); ++node) farthest = (std::max)(farthest, Stage::Between(a.Turns[node], b.Turns[node]));
            return farthest;
        }

        // return: How far a node of the actor is from a turn.
        auto Off(std::string_view name, const std::array<double, 4>& turn) const -> double
        {
            const auto node{ std::ranges::find(m_Rig.Body->Names, name) - m_Rig.Body->Names.begin() };
            return Stage::Between(m_Pose.Turns[static_cast<std::size_t>(node)], turn);
        }

        auto BaseOf(std::string_view name) const -> std::array<double, 4>
        {
            const auto node{ std::ranges::find(m_Rig.Body->Names, name) - m_Rig.Body->Names.begin() };
            return m_Base.Turns[static_cast<std::size_t>(node)];
        }

        ClipRig m_Rig{};
        std::shared_ptr<const AnimationClip> m_Clip{};
        std::shared_ptr<const AnimationClip> m_Gesture{};
        ActorPlacement m_Actor{};
        ActorPlacement m_Plain{};
        GestureBlend m_Blend{};
        std::vector<ActorPlayer> m_Players{};
        std::uint64_t m_Frame{ 0 };
        NodePose m_Pose{};
        NodePose m_Base{};

    private:
        static auto Between(const std::array<double, 4>& a, const std::array<double, 4>& b) -> double
        {
            double same{ 0.0 };
            double opposite{ 0.0 };
            for (std::size_t index{ 0 }; index < 4; ++index)
            {
                same += (a[index] - b[index]) * (a[index] - b[index]);
                opposite += (a[index] + b[index]) * (a[index] + b[index]);
            }
            return std::sqrt((std::min)(same, opposite));
        }
    };

    // A folder of the Animator on disk, deleted at the end.
    class ScratchFolder
    {
    public:
        ScratchFolder() : m_Path(std::filesystem::temp_directory_path() / std::format("artemis_clips_{}", std::chrono::steady_clock::now().time_since_epoch().count()))
        {
            std::filesystem::create_directories(m_Path / "Clips");
            std::filesystem::create_directories(m_Path / "Skeletons");
        }
        ~ScratchFolder()
        {
            std::error_code error{};
            std::filesystem::remove_all(m_Path, error);
        }

        ScratchFolder(const ScratchFolder&) = delete;
        auto operator=(const ScratchFolder&) -> ScratchFolder& = delete;

        // Writes a file with a time of its own, for two writes in a test can be in the same tick of the clock of the disk.
        auto Write(const std::filesystem::path& name, std::string_view text) -> void
        {
            {
                std::ofstream stream{ m_Path / name, std::ios::binary | std::ios::trunc };
                stream << text;
            }
            m_Time += std::chrono::seconds{ 1 };
            std::filesystem::last_write_time(m_Path / name, m_Time);
        }

        auto WriteSkeleton() -> void
        {
            this->Write("Skeletons/spartan_reach.json", ReadText(DataFolder("Skeletons") / "spartan_reach.json"));
        }

        std::filesystem::path m_Path{};

    private:
        std::filesystem::file_time_type m_Time{ std::filesystem::file_time_type::clock::now() };
    };
}

TEST(AnimatorClipTests, AGestureComesInRunsAndGoesBackToTheClip)
{
    Stage stage{};
    ASSERT_TRUE(stage.m_Rig.Body->IsValid) << stage.m_Rig.Body->Reason;
    stage.Run(0.5);
    EXPECT_EQ(stage.Far(stage.m_Pose, stage.m_Base), 0.0);

    const std::array<double, 4> turned{ TurnOfDegrees(0.0, 0.0, 40.0) };
    stage.Ask(MakeGesture("turn", 40.0));
    stage.Step();
    EXPECT_LT(stage.Far(stage.m_Pose, stage.m_Base), 0.01);
    stage.Run(0.6);
    EXPECT_LT(stage.Off("b_head", turned), 1e-6);
    // The legs stay with the clip.
    EXPECT_EQ(stage.Off("b_l_thigh", stage.BaseOf("b_l_thigh")), 0.0);

    // Halfway out it is between the two, and at its own end only the clip is left.
    stage.Run(0.72);
    EXPECT_GT(stage.Off("b_head", turned), 0.05);
    EXPECT_GT(stage.Off("b_head", stage.BaseOf("b_head")), 0.05);
    stage.Run(0.3);
    EXPECT_EQ(stage.Far(stage.m_Pose, stage.m_Base), 0.0);
    stage.Run(2.0);
    EXPECT_EQ(stage.Far(stage.m_Pose, stage.m_Base), 0.0);
}

TEST(AnimatorClipTests, AGestureOverAnotherOneStartsFromThePoseThereIs)
{
    // At every moment of the first one: while it comes in, runs and goes out. Step checks that nothing jumps.
    for (const double moment : { 0.05, 0.12, 0.6, 1.3, 1.45 })
    {
        for (const double length : { 1.5, 0.1 })
        {
            Stage stage{};
            stage.Run(0.3);
            stage.Ask(MakeGesture("left", 40.0));
            stage.Run(moment);

            const NodePose before{ stage.m_Pose };
            stage.Ask(MakeGesture("right", -40.0, length));
            stage.Step();
            EXPECT_EQ(stage.Far(before, stage.m_Pose), 0.0) << moment;

            if (length > 1.0)
            {
                stage.Run(0.5);
                EXPECT_LT(stage.Off("b_head", TurnOfDegrees(0.0, 0.0, -40.0)), 1e-6) << moment;
            }
            stage.Run(2.0);
            EXPECT_EQ(stage.Far(stage.m_Pose, stage.m_Base), 0.0) << moment;
        }
    }
}

TEST(AnimatorClipTests, AGestureOfTheWholeBodyMovesTheLegsToo)
{
    Stage stage{};
    stage.m_Blend.IsWaistUp = false;
    stage.Step();
    stage.Ask(MakeGesture("turn", 40.0));
    stage.Run(0.6);
    EXPECT_LT(stage.Off("b_l_thigh", TurnOfDegrees(0.0, 0.0, 40.0)), 1e-6);
}

TEST(AnimatorClipTests, AnActorThatWasAwayDoesNotRepeatItsGesture)
{
    Stage stage{};
    stage.Run(0.2);
    stage.Ask(MakeGesture("turn", 40.0));
    // Asked while it was not drawn: the frames go on without it.
    stage.m_Frame += 5;
    stage.m_Pose = NodePose{};
    stage.Run(0.5);
    EXPECT_EQ(stage.Far(stage.m_Pose, stage.m_Base), 0.0);
    EXPECT_EQ(stage.m_Players.size(), 2u);
}

TEST(AnimatorClipTests, AChangeOfTheBlendWaitsForTheNextGesture)
{
    // Late in a gesture and in one that took the place of another. Step checks that nothing jumps.
    for (const bool isOverAnother : { false, true })
    {
        Stage stage{};
        stage.Run(0.3);
        stage.Ask(MakeGesture("left", 40.0));
        stage.Run(0.5);
        if (isOverAnother) stage.Ask(MakeGesture("right", -40.0));
        stage.Run(0.5);

        stage.m_Blend = GestureBlend{ .EnterSeconds = 2.0f, .ExitSeconds = 2.0f, .IsWaistUp = false };
        stage.Run(2.0);
        EXPECT_EQ(stage.Far(stage.m_Pose, stage.m_Base), 0.0);
    }
}

TEST(AnimatorClipTests, APoseOfAnotherModelIsNotBlended)
{
    Stage stage{};
    stage.Run(0.2);
    stage.Ask(MakeGesture("left", 40.0));
    stage.Run(0.4);
    stage.Ask(MakeGesture("right", -40.0));
    stage.Step();
    ASSERT_TRUE(stage.m_Players.front().From.has_value());
    stage.m_Players.front().From->Turns.pop_back();
    stage.m_Pose = NodePose{};
    stage.Step();
    EXPECT_EQ(stage.m_Pose.Turns.size(), stage.m_Rig.Body->Names.size());
}

TEST(AnimatorClipTests, TheSpeedMovesTheClipAndAChangeOfItDoesNotJump)
{
    Stage stage{};
    stage.m_Actor.ClipSpeed = 0.0f;
    stage.Run(0.7);
    EXPECT_LT(stage.Off("b_head", TurnOfDegrees(0.0, 0.0, 0.0)), 1e-9);
    stage.m_Actor.ClipSpeed = 2.0f;
    stage.Run(0.5);
    EXPECT_LT(stage.Off("b_head", TurnOfDegrees(0.0, 6.0, 0.0)), 2e-3);
    stage.m_Actor.ClipSpeed = 0.1f;
    stage.Run(0.2);
}

TEST(AnimatorClipTests, TheFolderIsReadAgainOnlyWhenItChanges)
{
    ScratchFolder disk{};
    ClipFolder folder{};
    const std::optional<ClipLibrary> none{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(none->Files.empty());
    EXPECT_FALSE(none->Skeleton);
    EXPECT_FALSE(none->SkeletonProblem.empty());
    EXPECT_FALSE(folder.Read(disk.m_Path).has_value());

    disk.WriteSkeleton();
    disk.Write("Clips/turn.gclip", FormatClip(*MakeGesture("turn", 40.0)));
    disk.Write("Clips/idle.gclip", FormatClip(*MakeIdle()));
    disk.Write("Clips/notes.txt", "not a clip");
    const std::optional<ClipLibrary> first{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(first.has_value());
    EXPECT_TRUE(first->Skeleton);
    EXPECT_TRUE(first->SkeletonProblem.empty());
    ASSERT_EQ(first->Files.size(), 2u);
    EXPECT_EQ(first->Files[0].Name, "idle");
    EXPECT_EQ(first->Files[1].Name, "turn");
    EXPECT_FALSE(folder.Read(disk.m_Path).has_value());

    // Only the one that changed is another clip.
    disk.Write("Clips/turn.gclip", FormatClip(*MakeGesture("turn", 20.0, 0.5)));
    const std::optional<ClipLibrary> second{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->Files[0].Clip, first->Files[0].Clip);
    ASSERT_TRUE(second->Files[1].Clip);
    EXPECT_EQ(second->Files[1].Clip->Duration, 0.5);
}

TEST(AnimatorClipTests, ABrokenClipSaysWhereAndKeepsTheLastGoodOne)
{
    ScratchFolder disk{};
    disk.WriteSkeleton();
    disk.Write("Clips/idle.gclip", FormatClip(*MakeIdle()));
    disk.Write("Clips/new.gclip", "{ \"version\": 1 ");
    ClipFolder folder{};
    const std::optional<ClipLibrary> first{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(first.has_value());
    ASSERT_EQ(first->Files.size(), 2u);
    EXPECT_FALSE(first->Files[1].Clip);
    EXPECT_FALSE(first->Files[1].Problem.empty());

    std::string broken{ FormatClip(*MakeIdle()) };
    broken.insert(broken.find("b_head") + 6, "\" oops");
    disk.Write("Clips/idle.gclip", broken);
    const std::optional<ClipLibrary> second{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->Files[0].Clip, first->Files[0].Clip);
    EXPECT_NE(second->Files[0].Problem.find("line"), std::string::npos) << second->Files[0].Problem;

    AnimationClip other{ *MakeIdle() };
    other.Skeleton = "elite";
    disk.Write("Clips/idle.gclip", FormatClip(other));
    const std::optional<ClipLibrary> third{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(third.has_value());
    EXPECT_EQ(third->Files[0].Clip, first->Files[0].Clip);
    EXPECT_NE(third->Files[0].Problem.find("elite"), std::string::npos);

    disk.Write("Clips/idle.gclip", FormatClip(*MakeIdle()));
    const std::optional<ClipLibrary> fixed{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(fixed.has_value());
    EXPECT_TRUE(fixed->Files[0].Problem.empty());
}

TEST(AnimatorClipTests, AClipThatIsGoneForAMomentStays)
{
    ScratchFolder disk{};
    disk.Write("Clips/idle.gclip", FormatClip(*MakeIdle()));
    ClipFolder folder{};
    ASSERT_TRUE(folder.Read(disk.m_Path).has_value());

    std::filesystem::rename(disk.m_Path / "Clips/idle.gclip", disk.m_Path / "Clips/idle.tmp");
    EXPECT_FALSE(folder.Read(disk.m_Path).has_value());
    std::filesystem::rename(disk.m_Path / "Clips/idle.tmp", disk.m_Path / "Clips/idle.gclip");
    EXPECT_FALSE(folder.Read(disk.m_Path).has_value());

    std::filesystem::remove(disk.m_Path / "Clips/idle.gclip");
    EXPECT_FALSE(folder.Read(disk.m_Path).has_value());
    const std::optional<ClipLibrary> after{ folder.Read(disk.m_Path) };
    ASSERT_TRUE(after.has_value());
    EXPECT_TRUE(after->Files.empty());
}

TEST(AnimatorClipTests, ThePlayerSaysWhyAModelCannotPlay)
{
    CollectingSink sink{};
    Log log{ sink };
    ClipStore store{};
    PoseEditStore edits{};
    PropStore props{};
    ClockStore clocks{};
    ActorModelStore models{};
    CorrectionStore corrections{};
    ClipPlayerService service{ log, store, edits, props, clocks, models, corrections };

    const Rig small{ SmallRig() };
    std::vector<std::uint32_t> ids(small.Names.size());
    std::iota(ids.begin(), ids.end(), 0u);
    const ResolveNameFunction resolve{ [&small](std::uint32_t id) { return small.Names[id]; } };
    const ResolveNameFunction unknown{ [](std::uint32_t) { return std::string{ "other" }; } };
    ActorPlacement actor{ .Id = 1, .Motion = ActorMotion::Clip, .Clip = "idle" };
    const GestureBlend blend{};
    std::vector<BoneMatrix> nodes(small.Rest);
    std::uint64_t frame{ 0 };
    const auto play{ [&](const ResolveNameFunction& names, std::uint32_t match) {
        return service.Play(ActorClipRequest{ .Actor = actor, .Blend = blend, .Match = match, .Frame = ++frame, .Seconds = 0.05, .Definition = 7, .Names = ids,
            .Parents = small.Parents, .Rest = small.Rest, .ResolveName = names, .Root = Origin() }, nodes); } };

    EXPECT_NE(play(resolve, 0).find("not read yet"), std::string::npos);

    ClipLibrary library{ .Skeleton = std::make_shared<const SkeletonDefinition>(SpartanDefinition()), .Files = { ClipFile{ .Name = "idle", .Clip = MakeIdle() } } };
    store.Publish(library);
    EXPECT_NE(play(unknown, 0).find("cannot play clips"), std::string::npos);
    for (std::size_t node{ 0 }; node < nodes.size(); ++node) EXPECT_EQ(nodes[node].Translation, small.Rest[node].Translation);

    // Another match is another map, so the model is joined again.
    EXPECT_EQ(play(resolve, 1), "");
    for (int step{ 0 }; step < 20; ++step) EXPECT_EQ(play(resolve, 1), "");
    const auto helmet{ static_cast<std::size_t>(std::ranges::find(small.Names, "b_helmet") - small.Names.begin()) };
    EXPECT_GT(Distance(PositionOf(nodes[helmet]), PositionOf(small.Rest[helmet])), 0.001f);

    actor.Clip = "gone";
    EXPECT_NE(play(resolve, 1).find("'gone'"), std::string::npos);
}