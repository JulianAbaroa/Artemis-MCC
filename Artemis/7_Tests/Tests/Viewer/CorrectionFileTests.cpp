#include <gtest/gtest.h>

import Common.Log.System;
import Common.Math.Type;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Correction.Type;
import Animation.Correction.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import Tests.Support.Animation;
import Tests.Support.Log;
import std;

// AN.5b in the Viewer: a correction made of the pose that is edited is what is drawn at that second and what NodesAt gives, and its file is never lost.

namespace
{
    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::ActorClipRequest;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Player::Type::NodePose;
    using Animation::Correction::Type::ClipCorrection;
    using Animation::Correction::Type::CorrectionKey;
    using Animation::Correction::Type::CorrectionList;
    using Animation::Correction::Type::CorrectionSpan;
    using DevTools::Viewer::Animator::State::ActorModelStore;
    using DevTools::Viewer::Animator::State::ClipStore;
    using DevTools::Viewer::Animator::State::ClockStore;
    using DevTools::Viewer::Animator::State::CorrectionStore;
    using DevTools::Viewer::Animator::State::PoseEditStore;
    using DevTools::Viewer::Animator::State::PropStore;
    using DevTools::Viewer::Animator::System::ClipPlayerService;
    using DevTools::Viewer::Animator::System::CorrectionFolder;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ActorModel;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::CorrectionFile;
    using DevTools::Viewer::Animator::Type::CorrectionWriting;
    using Tests::Support::Log::CollectingSink;

    using Common::Math::System::Distance;
    using Animation::Skeleton::System::FindNode;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Correction::System::AddCorrection;
    using Animation::Correction::System::FormatCorrections;
    using DevTools::Viewer::Animator::System::NodesAt;
    using DevTools::Viewer::Animator::System::ReadWhole;
    using DevTools::Viewer::Animator::System::WriteWhole;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanDefinition;

    auto ListOf(std::string clip, double at) -> CorrectionList
    {
        return CorrectionList{ .Clip = std::move(clip), .Skeleton = "spartan_reach",
            .Items = { ClipCorrection{ .Span = CorrectionSpan{ .At = at }, .Keys = { CorrectionKey{ .Hips = Vec3{ 0.0f, 0.0f, 0.1f } } } } } };
    }

    // A folder of the Animator that is gone at the end of the test.
    class Disk
    {
    public:
        Disk() : m_Path(std::filesystem::temp_directory_path() / std::format("artemis_corrections_{}", std::random_device{}())) {}
        ~Disk()
        {
            std::error_code error{};
            std::filesystem::remove_all(m_Path, error);
        }
        Disk(const Disk&) = delete;
        auto operator=(const Disk&) -> Disk& = delete;

        auto PathOf(std::string_view clip) const -> std::filesystem::path
        {
            return m_Path / "Corrections" / std::format("{}.json", clip);
        }

        std::filesystem::path m_Path{};
    };
}

TEST(AnimatorCorrectionTests, ACorrectionIsDrawnAndGivenToTheCameras)
{
    CollectingSink sink{};
    Log log{ sink };
    ClipStore clips{};
    const auto clip{ std::make_shared<const AnimationClip>(AnimationClip{ .Name = "inner name", .Skeleton = "spartan_reach", .IsLooping = true, .Duration = 4.0,
        .Bones = { BoneTrack{ .Node = "b_r_upperarm", .Turns = { .Times = { 0.0, 2.0 }, .Values = { TurnOfDegrees(0.0, 0.0, 0.0), TurnOfDegrees(0.0, 60.0, 0.0) } } } } }) };
    clips.Publish(ClipLibrary{ .Skeleton = std::make_shared<const SkeletonDefinition>(SpartanDefinition()), .Files = { ClipFile{ .Name = "wave", .Clip = clip } } });
    PoseEditStore edits{};
    PropStore props{};
    ClockStore clocks{};
    ActorModelStore models{};
    CorrectionStore corrections{};
    corrections.Publish({});
    ClipPlayerService service{ log, clips, edits, props, clocks, models, corrections };

    const Rig small{ SmallRig() };
    const auto hand{ static_cast<std::size_t>(FindNode(small, "b_r_hand")) };
    std::vector<std::uint32_t> ids(small.Names.size());
    std::iota(ids.begin(), ids.end(), 0u);
    const GestureBlend blend{};
    std::uint64_t frame{ 0 };
    const auto handNow{ [&](double seconds) -> Vec3 {
        std::vector<BoneMatrix> nodes(small.Rest);
        const ActorPlacement actor{ .Id = 1, .Motion = ActorMotion::Clip, .Clip = "wave" };
        EXPECT_EQ(service.Play(ActorClipRequest{ .Actor = actor, .Blend = blend, .Match = 1, .Frame = ++frame, .Seconds = seconds, .Definition = 7, .Names = ids,
            .Parents = small.Parents, .Rest = small.Rest, .ResolveName = [&small](std::uint32_t name) { return small.Names[name]; }, .Root = Origin() }, nodes), "");
        return PositionOf(nodes[hand]);
    } };
    const auto givenHand{ [&](double seconds) { return PositionOf(NodesAt(*models.Find(1), seconds)[hand]); } };

    // The time is stopped in the same frame the edit starts in, after others that were somewhere else.
    for (int step{ 0 }; step < 20; ++step) handNow(0.05);
    clocks.Stop(ActorHold{ .Actor = 1, .Seconds = 1.5 });
    edits.Begin(1);
    const Vec3 before{ handNow(0.05) };
    ASSERT_TRUE(edits.Share()->Moment.has_value());
    EXPECT_EQ(edits.Share()->Moment->Clip, "wave");
    EXPECT_NEAR(edits.Share()->Moment->Seconds, 1.5, 1e-9);
    EXPECT_LT(Distance(before, givenHand(1.5)), 1e-6f);

    NodePose pose{ *edits.Share()->Pose };
    pose.Turns[static_cast<std::size_t>(FindNode(small, "b_r_forearm"))] = TurnOfDegrees(0.0, 0.0, 40.0);
    edits.SetPose(pose);
    ASSERT_TRUE(edits.Share()->Moment.has_value());
    const Vec3 wanted{ handNow(0.05) };
    EXPECT_GT(Distance(wanted, before), 0.01f);

    const std::uint64_t stamp{ models.Find(1)->Stamp };
    const std::optional<CorrectionList> list{ AddCorrection(CorrectionList{ .Clip = "wave", .Skeleton = "spartan_reach" }, ClipCorrection{}, *clip,
        *edits.GetModel().Body, edits.Share()->Moment->Seconds, *edits.Share()->Pose) };
    ASSERT_TRUE(list.has_value());
    ASSERT_TRUE(corrections.Edit("wave", nullptr, *list));
    edits.End();
    EXPECT_LT(Distance(handNow(0.05), wanted), 1e-5f);
    EXPECT_LT(Distance(givenHand(1.5), wanted), 1e-5f);
    EXPECT_NE(models.Find(1)->Stamp, stamp);

    // Away from it the clip is the one it was, and the stamp stays while nothing changes, also when the corrections of another clip do.
    const std::uint64_t corrected{ models.Find(1)->Stamp };
    corrections.Publish({ CorrectionFile{ .Clip = "other", .List = std::make_shared<const CorrectionList>(ListOf("other", 1.0)) } });
    clocks.GoOn(1);
    for (int step{ 0 }; step < 100; ++step)
    {
        const Vec3 drawn{ handNow(0.03) };
        EXPECT_LT(Distance(drawn, givenHand(clocks.GetClock(1)->Seconds)), 1e-6f);
    }
    EXPECT_EQ(models.Find(1)->Stamp, corrected);
}

TEST(AnimatorCorrectionTests, TheStoreGivesEachEditOnce)
{
    CorrectionStore store{};
    const auto listNow{ [&store]() -> std::shared_ptr<const CorrectionList> {
        const std::vector<CorrectionFile> files{ store.Share()->Files };
        const auto file{ std::ranges::find(files, "dance", &CorrectionFile::Clip) };
        return file != files.end() ? file->List : nullptr;
    } };
    EXPECT_FALSE(store.Edit("dance", nullptr, ListOf("dance", 1.0)));
    store.Publish({ CorrectionFile{ .Clip = "broken", .Problem = "it is broken" } });
    EXPECT_FALSE(store.Edit("broken", nullptr, ListOf("broken", 1.0)));
    EXPECT_TRUE(store.TakeEdits(true).empty());

    ASSERT_TRUE(store.Edit("dance", nullptr, ListOf("dance", 1.0)));
    ASSERT_TRUE(store.Edit("dance", listNow(), ListOf("dance", 2.0)));
    EXPECT_TRUE(store.TakeEdits(false).empty());
    const std::vector<CorrectionFile> taken{ store.TakeEdits(true) };
    ASSERT_EQ(taken.size(), 1u);
    EXPECT_EQ(taken[0].List->Items[0].Span.At, 2.0);
    EXPECT_TRUE(store.TakeEdits(true).empty());
    store.Retry("dance");
    EXPECT_EQ(store.TakeEdits(true).size(), 1u);

    // What is read from the disk wins, also over an edit of the list there was before.
    const std::shared_ptr<const CorrectionList> before{ listNow() };
    ASSERT_TRUE(store.Edit("dance", listNow(), ListOf("dance", 3.0)));
    store.Publish({ CorrectionFile{ .Clip = "dance", .List = std::make_shared<const CorrectionList>(ListOf("dance", 4.0)) } });
    EXPECT_TRUE(store.TakeEdits(true).empty());
    EXPECT_FALSE(store.GetNote("dance").empty());
    EXPECT_TRUE(store.GetNote("broken").empty());
    EXPECT_FALSE(store.Edit("dance", before, ListOf("dance", 5.0)));
    EXPECT_TRUE(store.TakeEdits(true).empty());
    EXPECT_EQ(listNow()->Items[0].Span.At, 4.0);
    EXPECT_TRUE(store.SetNote("dance", ""));
    EXPECT_FALSE(store.SetNote("dance", ""));
}

TEST(AnimatorCorrectionTests, AFileIsNeverLost)
{
    const Disk disk{};
    CorrectionFolder folder{};
    const std::vector<ClipFile> clips{ ClipFile{ .Name = "Poses\\sit" }, ClipFile{ .Name = "dance" } };
    EXPECT_TRUE(folder.Read(disk.m_Path, clips).empty());

    const CorrectionFile mine{ .Clip = "dance", .List = std::make_shared<const CorrectionList>(ListOf("dance", 1.0)) };
    const CorrectionFile sitting{ .Clip = "Poses\\sit", .List = std::make_shared<const CorrectionList>(ListOf("Poses\\sit", 0.5)) };
    for (const CorrectionFile& file : { mine, sitting })
    {
        const CorrectionWriting writing{ folder.Write(disk.m_Path, file) };
        EXPECT_TRUE(writing.Problem.empty() && !writing.Found) << writing.Problem;
    }
    EXPECT_TRUE(std::filesystem::exists(disk.PathOf("Poses/sit")));
    // What was written here is not read again, and another start reads it.
    EXPECT_TRUE(folder.Read(disk.m_Path, clips).empty());
    EXPECT_EQ(CorrectionFolder{}.Read(disk.m_Path, clips).size(), 2u);

    // Somebody else wrote it, broken: it stays as it is, and is told.
    const std::string broken{ "{ \"version\": 1, \"oops\" " };
    ASSERT_TRUE(WriteWhole(disk.PathOf("dance"), broken));
    const CorrectionWriting refused{ folder.Write(disk.m_Path, mine) };
    ASSERT_TRUE(refused.Found.has_value());
    EXPECT_FALSE(refused.Found->Problem.empty());
    EXPECT_FALSE(refused.Found->List);
    EXPECT_EQ(ReadWhole(disk.PathOf("dance")), broken);

    // One that was there before anything was read is not written over either.
    ASSERT_TRUE(WriteWhole(disk.PathOf("dance"), FormatCorrections(ListOf("dance", 7.0))));
    const CorrectionWriting found{ CorrectionFolder{}.Write(disk.m_Path, mine) };
    ASSERT_TRUE(found.Found && found.Found->List);
    EXPECT_EQ(found.Found->List->Items[0].Span.At, 7.0);

    CorrectionList other{ ListOf("dance", 7.0) };
    other.Skeleton = "elite";
    ASSERT_TRUE(WriteWhole(disk.PathOf("dance"), FormatCorrections(other)));
    const std::vector<CorrectionFile> wrong{ folder.Read(disk.m_Path, clips) };
    ASSERT_EQ(wrong.size(), 1u);
    EXPECT_NE(wrong[0].Problem.find("elite"), std::string::npos);

    // One that is gone is only taken as gone the second time.
    std::filesystem::remove(disk.PathOf("dance"));
    EXPECT_TRUE(folder.Read(disk.m_Path, clips).empty());
    const std::vector<CorrectionFile> gone{ folder.Read(disk.m_Path, clips) };
    ASSERT_EQ(gone.size(), 1u);
    EXPECT_TRUE(!gone[0].List && gone[0].Problem.empty());
    EXPECT_TRUE(folder.Read(disk.m_Path, clips).empty());
}