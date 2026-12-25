#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Log.System;
import Common.Math.Type;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Animator.System;
import Tests.Support.Animation;
import Tests.Support.Log;
import std;

// AN.3e, the objects of the scenes: where they are by the time of their actor, how they pass from one stretch to the next, and when they are not drawn.

namespace
{
    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::State::ActorFrameStore;
    using Engine::Render::DrawCapture::System::ChooseGhostSource;
    using Engine::Render::DrawCapture::System::EntryInjectionService;
    using Engine::Render::DrawCapture::System::MoveWithNode;
    using Engine::Render::DrawCapture::System::NodeOffsetOf;
    using Engine::Render::DrawCapture::System::PlaceNodes;
    using Engine::Render::DrawCapture::System::WhyNoProp;
    using Engine::Render::DrawCapture::Type::ActorClipRequest;
    using Engine::Render::DrawCapture::Type::ActorFrame;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using Engine::Render::DrawCapture::Type::GestureRequest;
    using Engine::Render::DrawCapture::Type::GhostSource;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PropPlace;
    using Engine::Render::DrawCapture::Type::PropPlacement;
    using Engine::Render::DrawCapture::Type::PropRequest;
    using Engine::Render::DrawCapture::Type::ResolveNameFunction;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using DevTools::Viewer::Animator::State::AnimatorStore;
    using DevTools::Viewer::Animator::State::ClipStore;
    using DevTools::Viewer::Animator::State::ActorModelStore;
    using DevTools::Viewer::Animator::State::ClockStore;
    using DevTools::Viewer::Animator::State::CorrectionStore;
    using DevTools::Viewer::Animator::State::PoseEditStore;
    using DevTools::Viewer::Animator::State::PropStore;
    using DevTools::Viewer::Animator::System::ClipPlayerService;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::ActorHold;
    using DevTools::Viewer::Animator::Type::ActorModel;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::ClipSection;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropCandidate;
    using DevTools::Viewer::Animator::Type::PropMoment;
    using DevTools::Viewer::Animator::Type::PropStretch;
    using DevTools::Viewer::Animator::Type::PropView;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Animator::Type::SceneReading;
    using DevTools::Viewer::Animator::Type::StretchKind;
    using Tests::Support::Log::CollectingSink;

    using Common::Engine::Type::k_NoHandle;
    using Common::Math::System::Distance;
    using Engine::Render::DrawCapture::Type::k_FakeObjectIndex;
    using Engine::Render::DrawCapture::Type::k_FakeObjectSalt;
    using Engine::Render::DrawCapture::Type::k_RenderStateMaterialObjectOffset;
    using Animation::Skeleton::System::FindNode;
    using Animation::Clip::System::TurnOfDegrees;
    using Animation::Player::System::MakeRestPose;
    using DevTools::Viewer::Animator::System::ChooseProp;
    using DevTools::Viewer::Animator::System::DegreesOf;
    using DevTools::Viewer::Animator::System::FormatScene;
    using DevTools::Viewer::Animator::System::GrabAt;
    using DevTools::Viewer::Animator::System::NodesAt;
    using DevTools::Viewer::Animator::System::ParseScene;
    using DevTools::Viewer::Animator::System::PlaceAt;
    using DevTools::Viewer::Animator::System::PlaceProp;
    using DevTools::Viewer::Animator::System::PutInNode;
    using DevTools::Viewer::Animator::System::PutStretch;
    using DevTools::Viewer::Animator::System::StretchAt;
    using DevTools::Viewer::Animator::Type::k_MaxProps;
    using DevTools::Viewer::Animator::Type::k_MaxStretches;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::SmallRig;
    using Tests::Support::Animation::SpartanDefinition;

    constexpr double k_Step{ 0.02 };

    // Floats of positions near the origin, after a few turns.
    constexpr float k_Same{ 2e-5f };

    // return: The farthest a corner of a box of one unit is from one place to the other, so a turn counts too.
    auto Off(const BoneMatrix& a, const BoneMatrix& b) -> float
    {
        float farthest{ 0.0f };
        for (const Vec3& corner : { Vec3{}, Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f } })
        {
            const auto at = [&corner](const BoneMatrix& place)
            {
                BoneMatrix point{ PlaceAt(corner, Vec3{}) };
                const std::vector<BoneMatrix> moved{ PlaceNodes(std::span{ &point, 1 }, place) };
                return PositionOf(moved.front());
            };
            farthest = (std::max)(farthest, Distance(at(a), at(b)));
        }
        return farthest;
    }

    // A clip that turns the arm of a hand from its rest and back, in 2 seconds.
    auto MakeArmClip(std::string name, bool isLooping, double degrees) -> std::shared_ptr<const AnimationClip>
    {
        return std::make_shared<const AnimationClip>(AnimationClip{ .Name = std::move(name), .Skeleton = "spartan_reach", .IsLooping = isLooping, .Duration = 2.0,
            .Bones = { BoneTrack{ .Node = "b_r_upperarm", .Turns = { .Times = { 0.0, 1.0, 2.0 },
                .Values = { TurnOfDegrees(0.0, 0.0, 0.0), TurnOfDegrees(0.0, degrees, 0.0), TurnOfDegrees(0.0, 0.0, 0.0) } } } } });
    }

    // An actor of the size of a Spartan with one object, drawn frame by frame as the engine path does.
    class Stage
    {
    public:
        Stage() : m_Service(m_Log, m_Clips, m_Edits, m_Props, m_Clocks, m_Models, m_Corrections)
        {
            m_Clips.Publish(ClipLibrary{ .Skeleton = std::make_shared<const SkeletonDefinition>(SpartanDefinition()),
                .Files = { ClipFile{ .Name = "idle", .Clip = MakeArmClip("idle", true, 40.0) }, ClipFile{ .Name = "reach", .Clip = MakeArmClip("reach", false, 80.0) } } });
            m_Ids.resize(m_Rig.Names.size());
            std::iota(m_Ids.begin(), m_Ids.end(), 0u);
            m_Prop.Id = 9;
            m_Prop.Actor = 1;
        }

        // Moves the actor a frame on and places the object.
        auto Step(double seconds = k_Step) -> PropPlace
        {
            m_Props.Publish({ m_Prop });
            const ActorClipRequest request{ .Actor = m_Actor, .Blend = m_Blend, .Match = 1, .Frame = ++m_Frame, .Seconds = seconds, .Definition = 7, .Names = m_Ids,
                .Parents = m_Rig.Parents, .Rest = m_Rig.Rest, .ResolveName = m_Resolve, .Root = m_Root };
            m_Nodes = m_Rig.Rest;
            EXPECT_EQ(m_Service.Play(request, m_Nodes), "");
            return m_Service.Place(PropRequest{ .Prop = m_Prop.Id, .Actor = &request, .Nodes = m_Nodes, .Camera = Vec3{ 5.0f, 5.0f, 2.0f } });
        }

        auto Run(double seconds) -> PropPlace
        {
            PropPlace last{};
            for (double time{ 0.0 }; time < seconds; time += k_Step) last = this->Step();
            return last;
        }

        auto Play(std::string gesture) -> void
        {
            m_Actor.Gesture = GestureRequest{ .Serial = m_Actor.Gesture.Serial + 1, .Clip = std::move(gesture) };
        }

        auto NodeAt(std::string_view name) const -> const BoneMatrix&
        {
            return m_Nodes[static_cast<std::size_t>(FindNode(m_Rig, name))];
        }

        auto Now() const -> PropMoment
        {
            return m_Props.GetMoment(m_Prop.Id).value_or(PropMoment{});
        }

        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        ClipStore m_Clips{};
        PoseEditStore m_Edits{};
        PropStore m_Props{};
        ClockStore m_Clocks{};
        ActorModelStore m_Models{};
        CorrectionStore m_Corrections{};
        ClipPlayerService m_Service;
        Rig m_Rig{ SmallRig() };
        std::vector<std::uint32_t> m_Ids{};
        ResolveNameFunction m_Resolve{ [this](std::uint32_t id) { return m_Rig.Names[id]; } };
        GestureBlend m_Blend{};
        ActorPlacement m_Actor{ .Id = 1, .Motion = ActorMotion::Clip, .Clip = "idle" };
        Prop m_Prop{ .Position = { 3.4f, -1.8f, 1.5f }, .Turn = { 10.0f, 20.0f, -60.0f } };
        std::vector<BoneMatrix> m_Nodes{};
        BoneMatrix m_Root{ PlaceAt(Vec3{ 3.0f, -2.0f, 1.0f }, Vec3{ 0.0f, 0.0f, 35.0f }) };
        std::uint64_t m_Frame{ 0 };
    };

    auto MakeView(double seconds) -> PropView
    {
        return PropView{ .Seconds = seconds, .Camera = Vec3{ 4.0f, 0.0f, 2.0f } };
    }
}

TEST(PropTests, ATurnInDegreesReadsBack)
{
    const Vec3 position{ 1.0f, 2.0f, 3.0f };
    for (const Vec3& turn : { Vec3{ 10.0f, 20.0f, 30.0f }, Vec3{ -170.0f, 80.0f, 95.0f }, Vec3{ 0.0f, 90.0f, 40.0f }, Vec3{ 25.0f, -90.0f, 100.0f }, Vec3{ 180.0f, 0.0f, -90.0f } })
    {
        const BoneMatrix place{ PlaceAt(position, turn) };
        EXPECT_LT(Off(place, PlaceAt(position, DegreesOf(place))), 1e-4f) << turn.X << " " << turn.Y << " " << turn.Z;
    }

    // A yaw of 90 looks toward +y, and a positive pitch looks down.
    EXPECT_NEAR(PlaceAt(position, Vec3{ 0.0f, 0.0f, 90.0f }).Rotation[1], 1.0f, 1e-6f);
    EXPECT_LT(PlaceAt(position, Vec3{ 0.0f, 30.0f, 0.0f }).Rotation[2], -0.4f);
}

TEST(PropTests, AnAttachedObjectFollowsItsNode)
{
    Stage stage{};
    stage.m_Prop.Stretches = { PropStretch{ .Kind = StretchKind::Attached, .Node = "b_r_hand", .Position = { 0.1f, 0.0f, 0.05f }, .Turn = { 0.0f, 30.0f, 0.0f } } };

    const BoneMatrix offset{ PlaceAt(stage.m_Prop.Stretches[0].Position, stage.m_Prop.Stretches[0].Turn) };
    Vec3 first{};
    float farthest{ 0.0f };
    for (int frame{ 0 }; frame < 90; ++frame)
    {
        const PropPlace found{ stage.Step() };
        ASSERT_TRUE(found.Place.has_value()) << found.Problem;
        const std::vector<BoneMatrix> expected{ PlaceNodes(std::span{ &offset, 1 }, stage.NodeAt("b_r_hand")) };
        EXPECT_LT(Off(*found.Place, expected.front()), k_Same);
        if (frame == 0) first = PositionOf(*found.Place);
        farthest = (std::max)(farthest, Distance(first, PositionOf(*found.Place)));
    }
    EXPECT_GT(farthest, 0.02f);
}

TEST(PropTests, GrabbingAndLettingGoDoNotJump)
{
    Stage stage{};
    stage.Run(0.7);
    const BoneMatrix lying{ *stage.Now().Place };
    const std::optional<PropStretch> grab{ GrabAt(stage.Now(), "b_r_hand") };
    ASSERT_TRUE(grab.has_value());
    EXPECT_FALSE(GrabAt(stage.Now(), "no_such_node").has_value());
    ASSERT_TRUE(PutStretch(stage.m_Prop, *grab));

    // The same instant with the stretch in place: nothing moved.
    const PropPlace held{ stage.Step(0.0) };
    ASSERT_EQ(StretchAt(stage.m_Prop, stage.Now().Clock.Seconds), 0u);
    EXPECT_LT(Off(*held.Place, lying), k_Same);

    const BoneMatrix carried{ *stage.Run(0.5).Place };
    EXPECT_GT(Off(carried, lying), 0.01f);
    ASSERT_TRUE(PutStretch(stage.m_Prop, PropStretch{ .Start = static_cast<float>(stage.Now().Clock.Seconds), .Kind = StretchKind::Stay }));
    EXPECT_LT(Off(*stage.Step(0.0).Place, carried), k_Same);
    // It stays there while the hand goes on.
    EXPECT_LT(Off(*stage.Run(0.5).Place, carried), k_Same);
}

TEST(PropTests, AnObjectIsPutInTheHand)
{
    // From far away, and also one that is not seen at that second.
    for (const StretchKind before : { StretchKind::Loose, StretchKind::Hidden })
    {
        Stage stage{};
        stage.m_Prop.Stretches = { PropStretch{ .Kind = before, .Position = { 20.0f, 5.0f, 1.0f } } };
        stage.Run(0.7);
        EXPECT_FALSE(PutInNode(stage.Now(), "no_such_node").has_value());
        const std::optional<PropStretch> put{ PutInNode(stage.Now(), "b_l_hand") };
        ASSERT_TRUE(put.has_value());
        ASSERT_TRUE(PutStretch(stage.m_Prop, *put));

        for (int frame{ 0 }; frame < 20; ++frame)
        {
            const PropPlace held{ stage.Step(frame == 0 ? 0.0 : k_Step) };
            ASSERT_TRUE(held.Place.has_value()) << held.Problem;
            EXPECT_LT(Off(*held.Place, stage.NodeAt("b_l_hand")), k_Same);
        }
    }
    EXPECT_FALSE(PutInNode(PropMoment{}, "b_l_hand").has_value());
}

TEST(PropTests, NothingJumpsWhenAStretchStartsBetweenTwoFrames)
{
    // The gesture runs over the clip and the clip at another speed, so where the hand was at the start is the mix of both at that moment.
    Stage stage{};
    stage.m_Actor.ClipSpeed = 0.7f;
    stage.m_Prop.Gesture = "reach";
    stage.m_Prop.Stretches = { PropStretch{ .Start = 0.0f, .Kind = StretchKind::Attached, .Node = "b_r_hand" },
        PropStretch{ .Start = 0.813f, .Kind = StretchKind::Flight, .Position = { 5.0f, 0.0f, 1.0f }, .Seconds = 0.5f, .Arc = 0.3f, .Spin = 1.0f },
        PropStretch{ .Start = 1.55f, .Kind = StretchKind::Attached, .Node = "b_r_hand" }, PropStretch{ .Start = 1.707f, .Kind = StretchKind::Stay } };
    stage.Run(0.37);
    stage.Play("reach");

    // What the hand moves in 2 ms while the gesture comes in, at its fastest.
    constexpr float k_Frame{ 0.006f };
    std::optional<BoneMatrix> before{};
    std::optional<std::size_t> last{};
    std::optional<BoneMatrix> left{};
    for (double time{ 0.0 }; time < 1.9; time += 0.002)
    {
        const PropPlace found{ stage.Step(0.002) };
        ASSERT_TRUE(found.Place.has_value()) << found.Problem;
        const std::optional<std::size_t> index{ StretchAt(stage.m_Prop, stage.Now().Clock.Seconds) };
        // note: Only the third one is meant to jump, for it is taken from far without an offset. A flight goes 2 units and turns once in a second.
        if (before && (index != 2u || last == 2u)) EXPECT_LT(Off(*before, *found.Place), index == 1u ? 0.035f : k_Frame) << "at " << stage.Now().Clock.Seconds;
        // The flight leaves from where the hand was, up to what it flew since.
        if (index == 1u && last == 0u)
        {
            Prop still{ stage.m_Prop };
            still.Stretches[1] = PropStretch{ .Start = 0.813f, .Kind = StretchKind::Stay };
            stage.m_Props.Publish({ still });
            std::swap(stage.m_Prop, still);
            EXPECT_LT(Off(*before, *stage.Step(0.0).Place), k_Frame);
            std::swap(stage.m_Prop, still);
        }
        if (index == 3u && !left) left = found.Place;
        if (left) EXPECT_LT(Off(*left, *found.Place), 1e-4f);
        before = found.Place;
        last = index;
    }
    EXPECT_EQ(last, 3u);
}

TEST(PropTests, AFlightStartsAndEndsWhereItSays)
{
    Prop prop{ .Position = { 1.0f, 2.0f, 0.5f }, .Turn = { 0.0f, 0.0f, 45.0f } };
    prop.Stretches = { PropStretch{ .Start = 1.0f, .Kind = StretchKind::Flight, .Position = { 5.0f, 2.0f, 1.5f }, .Seconds = 2.0f, .Arc = 0.75f, .Spin = 0.5f } };

    const BoneMatrix start{ PlaceAt(prop.Position, prop.Turn) };
    EXPECT_LT(Off(*PlaceProp(prop, MakeView(0.2)).Place, start), k_Same);
    EXPECT_LT(Off(*PlaceProp(prop, MakeView(1.0)).Place, start), k_Same);
    const Vec3 middle{ PositionOf(*PlaceProp(prop, MakeView(2.0)).Place) };
    EXPECT_LT(Distance(middle, Vec3{ 3.0f, 2.0f, 1.75f }), k_Same);
    // One turn in the two seconds: it lands as it left, and stays.
    for (const double seconds : { 3.0, 4.0, 50.0 })
    {
        const BoneMatrix end{ *PlaceProp(prop, MakeView(seconds)).Place };
        EXPECT_LT(Off(end, PlaceAt(Vec3{ 5.0f, 2.0f, 1.5f }, prop.Turn)), 1e-4f);
    }
    // Half way it is upside down, its top turned the way it flies.
    EXPECT_NEAR(PlaceProp(prop, MakeView(2.0)).Place->Rotation[8], -1.0f, 1e-4f);
    EXPECT_GT(PlaceProp(prop, MakeView(1.5)).Place->Rotation[6], 0.9f);

    prop.Stretches[0].IsToCamera = true;
    EXPECT_LT(Distance(PositionOf(*PlaceProp(prop, MakeView(3.0)).Place), Vec3{ 4.0f, 0.0f, 2.0f }), k_Same);
    prop.Stretches[0].IsGone = true;
    EXPECT_TRUE(PlaceProp(prop, MakeView(2.9)).Place.has_value());
    const PropPlace gone{ PlaceProp(prop, MakeView(3.0)) };
    EXPECT_FALSE(gone.Place.has_value());
    EXPECT_EQ(gone.Problem, "");

    // One that takes no time is there at once, and one straight up turns too.
    prop.Stretches[0] = PropStretch{ .Start = 1.0f, .Kind = StretchKind::Flight, .Position = { 1.0f, 2.0f, 3.0f }, .Seconds = 0.0f };
    EXPECT_LT(Distance(PositionOf(*PlaceProp(prop, MakeView(1.0)).Place), Vec3{ 1.0f, 2.0f, 3.0f }), k_Same);
    prop.Stretches[0].Seconds = 1.0f;
    EXPECT_LT(PlaceProp(prop, MakeView(1.5)).Place->Rotation[8], -0.99f);
}

TEST(PropTests, AHiddenObjectComesBackWhereItWas)
{
    Prop prop{ .Position = { 1.0f, 2.0f, 0.5f } };
    prop.Stretches = { PropStretch{ .Start = 1.0f, .Kind = StretchKind::Loose, .Position = { 7.0f, 0.0f, 0.0f } }, PropStretch{ .Start = 2.0f, .Kind = StretchKind::Hidden },
        PropStretch{ .Start = 3.0f, .Kind = StretchKind::Stay } };
    EXPECT_EQ(PositionOf(*PlaceProp(prop, MakeView(1.0)).Place).X, 7.0f);
    EXPECT_FALSE(PlaceProp(prop, MakeView(2.5)).Place.has_value());
    EXPECT_EQ(PositionOf(*PlaceProp(prop, MakeView(3.5)).Place).X, 7.0f);
}

TEST(PropTests, TheLoopRepeatsTheSame)
{
    Stage stage{};
    stage.m_Prop.Stretches = { PropStretch{ .Start = 0.4f, .Kind = StretchKind::Attached, .Node = "b_r_hand", .Position = { 0.1f, 0.0f, 0.0f } },
        PropStretch{ .Start = 1.1f, .Kind = StretchKind::Flight, .Position = { 6.0f, 0.0f, 0.0f }, .Seconds = 0.5f } };

    std::vector<BoneMatrix> first{};
    for (int frame{ 0 }; frame < 100; ++frame) first.push_back(*stage.Step().Place);
    for (int turn{ 0 }; turn < 3; ++turn)
    {
        for (int frame{ 0 }; frame < 100; ++frame)
        {
            // note: At the turn of the loop a rounded time can be on either side.
            const BoneMatrix place{ *stage.Step().Place };
            const double seconds{ stage.Now().Clock.Seconds };
            const bool isAtEdge{ std::ranges::any_of(std::array{ 0.0, 0.4, 1.1, 2.0 }, [seconds](double edge) { return std::abs(seconds - edge) < k_Step / 2.0; }) };
            if (!isAtEdge) EXPECT_LT(Off(place, first[static_cast<std::size_t>(frame)]), 1e-3f) << "turn " << turn << " frame " << frame;
        }
    }
}

TEST(PropTests, AGestureStartsTheTimeAgainEachTimeItIsPlayed)
{
    Stage stage{};
    stage.m_Prop.Gesture = "reach";
    stage.m_Prop.Stretches = { PropStretch{ .Start = 1.0f, .Kind = StretchKind::Loose, .Position = { 9.0f, 0.0f, 0.0f } } };
    const auto isMoved{ [](const PropPlace& found) { return PositionOf(*found.Place).X == 9.0f; } };

    // Before it is played the time stands at 0, and after it at its end.
    EXPECT_FALSE(isMoved(stage.Run(1.5)));
    EXPECT_EQ(stage.Now().Clock.Seconds, 0.0);
    stage.Play("reach");
    EXPECT_FALSE(isMoved(stage.Run(0.9)));
    EXPECT_TRUE(isMoved(stage.Run(0.3)));
    EXPECT_TRUE(isMoved(stage.Run(5.0)));
    EXPECT_EQ(stage.Now().Clock.Seconds, 2.0);
    stage.Play("reach");
    EXPECT_FALSE(isMoved(stage.Run(0.5)));
}

TEST(PropTests, AThrowAtTheEndOfAGestureArrives)
{
    // The gesture lasts 2 seconds and the flight ends at 2.4.
    Stage stage{};
    stage.m_Prop.Gesture = "reach";
    stage.m_Prop.Stretches = { PropStretch{ .Kind = StretchKind::Attached, .Node = "b_r_hand" },
        PropStretch{ .Start = 1.8f, .Kind = StretchKind::Flight, .Seconds = 0.6f, .IsToCamera = true, .IsGone = true } };
    stage.Step();
    stage.Play("reach");
    stage.Run(2.2);
    const Vec3 camera{ 5.0f, 5.0f, 2.0f };
    const float middle{ Distance(PositionOf(*stage.Now().Place), camera) };
    EXPECT_LT(Distance(PositionOf(*stage.Run(0.14).Place), camera), middle - 1.0f);
    const PropPlace gone{ stage.Run(0.2) };
    EXPECT_FALSE(gone.Place.has_value());
    EXPECT_EQ(gone.Problem, "");

    // One that is not gone stays where it got.
    stage.m_Prop.Stretches[1].IsGone = false;
    EXPECT_LT(Distance(PositionOf(*stage.Run(3.0).Place), camera), 1e-3f);

    // Played again, it is back in the hand.
    stage.Play("reach");
    EXPECT_LT(Off(*stage.Step().Place, stage.NodeAt("b_r_hand")), k_Same);
}

TEST(PropTests, TheTimeCanBeHeld)
{
    Stage stage{};
    stage.m_Prop.Gesture = "reach";
    stage.m_Prop.Stretches = { PropStretch{ .Start = 0.5f, .Kind = StretchKind::Attached, .Node = "b_r_hand" } };
    stage.m_Clocks.Stop(ActorHold{ .Actor = 1, .Gesture = "reach", .Seconds = 1.0 });
    const BoneMatrix held{ *stage.Run(0.5).Place };
    EXPECT_EQ(stage.Now().Clock.Seconds, 1.0);
    EXPECT_LT(Off(*stage.Run(0.5).Place, held), k_Same);

    // The arm is where the gesture has it at that second.
    stage.m_Clocks.Stop(ActorHold{ .Actor = 1, .Gesture = "reach", .Seconds = 0.5 });
    EXPECT_GT(Off(*stage.Step().Place, held), 0.02f);

    // Held at its end, or a little over it, it is not past it.
    stage.m_Clocks.Stop(ActorHold{ .Actor = 1, .Gesture = "reach", .Seconds = 2.001 });
    stage.Step();
    EXPECT_EQ(stage.Now().Clock.Seconds, 2.0);
    EXPECT_EQ(stage.Now().Clock.Elapsed, 2.0);

    stage.m_Clocks.Stop(ActorHold{ .Actor = 1, .Gesture = "reach", .Seconds = 0.5 });
    stage.Step();
    stage.m_Clocks.GoOn(1);
    stage.Run(0.4);
    EXPECT_NEAR(stage.Now().Clock.Seconds, 0.9, 0.03);
}

TEST(PropTests, TheTimeOfAnActorStartsWhereItIsAsked)
{
    Stage stage{};
    stage.m_Prop.Stretches = { PropStretch{ .Kind = StretchKind::Attached, .Node = "b_r_hand" } };
    EXPECT_FALSE(stage.m_Clocks.GetClock(1).has_value());
    stage.Run(0.7);
    EXPECT_NEAR(stage.m_Clocks.GetClock(1)->Seconds, 0.7, 0.03);

    // Asked, it says so before the actor is drawn again, and the next frame is at that very second, with no gesture.
    std::vector<std::vector<Vec3>> passes{};
    for (const char* const gesture : { "", "reach" })
    {
        if (*gesture != '\0') stage.Play(gesture);
        stage.Run(0.31);
        stage.m_Clocks.PlayFrom(1, 0.5);
        EXPECT_EQ(stage.m_Clocks.GetClock(1)->Seconds, 0.5);
        stage.Step();
        EXPECT_EQ(stage.m_Clocks.GetClock(1)->Seconds, 0.5);
        EXPECT_EQ(stage.m_Clocks.GetClock(1)->Length, 2.0);

        std::vector<Vec3>& pass{ passes.emplace_back() };
        for (int frame{ 0 }; frame < 60; ++frame) pass.push_back(PositionOf(*stage.Step().Place));
    }
    for (std::size_t frame{ 0 }; frame < passes[0].size(); ++frame) EXPECT_EQ(Distance(passes[0][frame], passes[1][frame]), 0.0f) << frame;

    // It lets go a time that is held, and what is not a second is the start.
    stage.m_Clocks.Stop(ActorHold{ .Actor = 1, .Seconds = 1.5 });
    stage.Run(0.2);
    EXPECT_EQ(stage.m_Clocks.GetClock(1)->Seconds, 1.5);
    stage.m_Clocks.PlayFrom(1, -3.0);
    EXPECT_FALSE(stage.m_Clocks.GetHold(1).has_value());
    stage.Run(0.3);
    EXPECT_NEAR(stage.m_Clocks.GetClock(1)->Seconds, 0.28, 0.03);

    // Of another clip, it waits for it.
    stage.m_Clocks.PlayFrom(1, 1.2, "reach");
    stage.Run(0.1);
    stage.m_Actor.Clip = "reach";
    stage.Step();
    EXPECT_EQ(stage.m_Clocks.GetClock(1)->Seconds, 1.2);
    stage.m_Actor.Clip = "idle";
    stage.Run(0.3);

    // The time of another actor is its own, and one that is gone is forgotten.
    const double before{ stage.m_Clocks.GetClock(1)->Seconds };
    stage.m_Clocks.Stop(ActorHold{ .Actor = 2, .Seconds = 1.0 });
    stage.Run(0.2);
    EXPECT_NEAR(stage.m_Clocks.GetClock(1)->Seconds, before + 0.2, 0.03);
    stage.m_Clocks.Keep(std::array{ 1u });
    EXPECT_FALSE(stage.m_Clocks.GetHold(2).has_value());
    EXPECT_TRUE(stage.m_Clocks.GetClock(1).has_value());

    // One that is drawn a last time after it is gone does not come back.
    stage.m_Clocks.Keep({});
    stage.Step();
    EXPECT_FALSE(stage.m_Clocks.GetClock(1).has_value());
}

TEST(PropTests, APartOfTheClipIsRepeated)
{
    for (const char* const clip : { "idle", "reach" })
    {
        Stage stage{};
        stage.m_Actor.Clip = clip;
        stage.m_Clocks.SetSection(1, ClipSection{ .First = 0.5, .Last = 0.52 });
        EXPECT_FALSE(stage.m_Clocks.GetSection(1).has_value());
        stage.m_Clocks.SetSection(1, ClipSection{ .First = 0.5, .Last = 0.9 });
        int turns{ 0 };
        double before{ 0.0 };
        for (int frame{ 0 }; frame < 100; ++frame)
        {
            stage.Step();
            const double now{ stage.m_Clocks.GetClock(1)->Seconds };
            EXPECT_GE(now, 0.5);
            EXPECT_LT(now, 0.9);
            turns += now < before ? 1 : 0;
            before = now;
        }
        // 2 seconds of a part of 0.4.
        EXPECT_NEAR(turns, 5, 1) << clip;

        // Stopped outside the part it stays there, and it comes back to it when it goes on.
        stage.m_Clocks.Stop(ActorHold{ .Actor = 1, .Seconds = 1.7 });
        stage.Run(0.2);
        EXPECT_EQ(stage.m_Clocks.GetClock(1)->Seconds, 1.7);
        stage.m_Clocks.GoOn(1);
        stage.Step();
        EXPECT_LT(stage.m_Clocks.GetClock(1)->Seconds, 0.9);

        // Up to the very end of the clip.
        stage.m_Clocks.SetSection(1, ClipSection{ .First = 1.6, .Last = 2.0 });
        for (int frame{ 0 }; frame < 60; ++frame)
        {
            stage.Step();
            EXPECT_GE(stage.m_Clocks.GetClock(1)->Seconds, 1.6) << clip;
        }
        // A part past the end of the clip does not stop it.
        stage.m_Clocks.SetSection(1, ClipSection{ .First = 2.5, .Last = 3.0 });
        stage.m_Clocks.Stop(ActorHold{ .Actor = 1, .Seconds = 0.4 });
        stage.Step();
        stage.m_Clocks.GoOn(1);
        stage.Run(0.3);
        EXPECT_NEAR(stage.m_Clocks.GetClock(1)->Seconds, 0.7, 0.03) << clip;
        stage.m_Clocks.SetSection(1, std::nullopt);
        stage.m_Clocks.PlayFrom(1, 0.0);
        stage.Run(0.3);
        EXPECT_NEAR(stage.m_Clocks.GetClock(1)->Seconds, 0.28, 0.03);
    }
}

TEST(PropTests, AClipThatIsNotALoopStaysAtItsEnd)
{
    Stage stage{};
    stage.m_Actor.Clip = "reach";
    stage.m_Prop.Stretches = { PropStretch{ .Kind = StretchKind::Attached, .Node = "b_r_hand" },
        PropStretch{ .Start = 1.8f, .Kind = StretchKind::Flight, .Seconds = 0.6f, .IsToCamera = true, .IsGone = true } };
    stage.Run(2.1);
    EXPECT_EQ(stage.m_Clocks.GetClock(1)->Seconds, 2.0);
    // What was thrown near the end gets where it goes.
    EXPECT_TRUE(stage.Step().Place.has_value());
    EXPECT_FALSE(stage.Run(0.5).Place.has_value());
    EXPECT_EQ(stage.m_Clocks.GetClock(1)->Seconds, 2.0);

    // Another clip starts from its start.
    stage.m_Actor.Clip = "idle";
    stage.Step();
    EXPECT_NEAR(stage.m_Clocks.GetClock(1)->Seconds, 0.0, 0.03);
}

TEST(PropTests, ThePoseOfAnActorIsKnownAtAnySecond)
{
    Stage stage{};
    EXPECT_EQ(stage.m_Models.Find(1), nullptr);
    stage.Step();
    const std::shared_ptr<const ActorModel> model{ stage.m_Models.Find(1) };
    ASSERT_NE(model, nullptr);

    // What is drawn at a second is what was said of it before, node by node and to the bit. The model is the same one all along.
    for (const double second : { 0.3, 1.0, 1.7 })
    {
        const std::vector<BoneMatrix> said{ NodesAt(*model, second) };
        stage.m_Clocks.PlayFrom(1, second);
        stage.Step();
        ASSERT_EQ(said.size(), stage.m_Nodes.size());
        for (std::size_t node{ 0 }; node < said.size(); ++node)
        {
            EXPECT_EQ(said[node].Translation, stage.m_Nodes[node].Translation) << second << " " << node;
            EXPECT_EQ(said[node].Rotation, stage.m_Nodes[node].Rotation) << second << " " << node;
        }
    }
    EXPECT_EQ(stage.m_Models.Find(1), model);

    // Another clip, the same one read again, and another place are another number. The model that is held does not change.
    std::set<std::uint64_t> stamps{ model->Stamp };
    stage.m_Actor.Clip = "reach";
    stage.Step();
    EXPECT_TRUE(stamps.insert(stage.m_Models.Find(1)->Stamp).second);
    ClipLibrary library{ *stage.m_Clips.Share() };
    for (ClipFile& file : library.Files) file.Clip = std::make_shared<const AnimationClip>(*file.Clip);
    stage.m_Clips.Publish(library);
    stage.Step();
    EXPECT_TRUE(stamps.insert(stage.m_Models.Find(1)->Stamp).second);
    stage.m_Root.Translation[0] += 1.0f;
    stage.Step();
    EXPECT_TRUE(stamps.insert(stage.m_Models.Find(1)->Stamp).second);
    EXPECT_EQ(model->Clip.Clip->Name, "idle");

    // One that is moved by a pose has its model too, at rest, and its nodes are not touched.
    stage.m_Actor.Motion = ActorMotion::Pose;
    stage.Step();
    EXPECT_TRUE(stamps.insert(stage.m_Models.Find(1)->Stamp).second);
    EXPECT_EQ(stage.m_Models.Find(1)->Clip.Clip, nullptr);
    EXPECT_EQ(stage.NodeAt("b_r_hand").Translation, stage.m_Rig.Rest[static_cast<std::size_t>(FindNode(stage.m_Rig, "b_r_hand"))].Translation);
    const std::vector<BoneMatrix> rest{ NodesAt(*stage.m_Models.Find(1), 5.0) };
    const std::vector<BoneMatrix> expected{ PlaceNodes(stage.m_Rig.Rest, stage.m_Root) };
    for (std::size_t node{ 0 }; node < rest.size(); ++node) EXPECT_LT(Off(rest[node], expected[node]), k_Same) << node;

    stage.m_Models.Keep(std::array{ 2u });
    EXPECT_EQ(stage.m_Models.Find(1), nullptr);
    stage.Step();
    EXPECT_EQ(stage.m_Models.Find(1), nullptr);
}

TEST(PropTests, AnObjectIsPlacedWhileAPoseIsEdited)
{
    Stage stage{};
    stage.m_Prop.Stretches = { PropStretch{ .Kind = StretchKind::Attached, .Node = "b_r_hand" } };
    stage.Run(0.8);
    const double before{ stage.Now().Clock.Seconds };
    stage.m_Edits.Begin(1);
    stage.Run(0.3);
    EXPECT_EQ(stage.Now().Clock.Seconds, before);

    // It goes with the hand of the pose that is edited.
    auto pose{ MakeRestPose(stage.m_Rig) };
    pose.Turns[static_cast<std::size_t>(FindNode(stage.m_Rig, "b_r_upperarm"))] = TurnOfDegrees(0.0, -70.0, 0.0);
    const BoneMatrix old{ *stage.Now().Place };
    stage.m_Edits.SetPose(pose);
    const PropPlace found{ stage.Step() };
    EXPECT_LT(Off(*found.Place, stage.NodeAt("b_r_hand")), k_Same);
    EXPECT_GT(Off(*found.Place, old), 0.05f);

    stage.m_Edits.End();
    stage.Run(0.2);
    EXPECT_NEAR(stage.Now().Clock.Seconds, before + 0.2, 0.03);
}

TEST(PropTests, AnObjectThatCannotBePlacedSaysWhy)
{
    Stage stage{};
    stage.m_Prop.Stretches = { PropStretch{ .Kind = StretchKind::Attached, .Node = "b_tail" } };
    const PropPlace unknown{ stage.Step() };
    EXPECT_FALSE(unknown.Place.has_value());
    EXPECT_NE(unknown.Problem.find("'b_tail'"), std::string::npos);

    // Its actor is not drawn.
    stage.m_Prop.Stretches[0].Node = "b_r_hand";
    stage.m_Props.Publish({ stage.m_Prop });
    EXPECT_NE(stage.m_Service.Place(PropRequest{ .Prop = 9 }).Problem, "");
    // One that is not in the scene any more.
    EXPECT_FALSE(stage.m_Service.Place(PropRequest{ .Prop = 10 }).Place.has_value());

    EXPECT_NE(WhyNoProp(ModeLayout{}), "");
    EXPECT_NE(WhyNoProp(ModeLayout{ .Status = ModeStatus::Ok }), "");
    EXPECT_NE(WhyNoProp(ModeLayout{ .Status = ModeStatus::Ok, .NodeCount = 2, .Inverses = std::vector<BoneMatrix>(1) }), "");
    EXPECT_EQ(WhyNoProp(ModeLayout{ .Status = ModeStatus::Ok, .NodeCount = 1, .Inverses = std::vector<BoneMatrix>(1) }), "");
}

TEST(PropTests, TheMaterialsOfAnObjectAskNoObjectOfTheMatch)
{
    std::vector<std::uint8_t> block(0x200, 0x5A);
    const auto handleOf{ [&block] {
        std::uint32_t handle{ 0 };
        std::memcpy(&handle, block.data() + k_RenderStateMaterialObjectOffset, sizeof(handle));
        return handle; } };

    EntryInjectionService::WriteMaterialObject(block, 3, true);
    EXPECT_EQ(handleOf(), k_NoHandle);
    // After the draw it is what the engine writes there for the object of the slot.
    EntryInjectionService::WriteMaterialObject(block, 3, false);
    EXPECT_EQ(handleOf(), (k_FakeObjectSalt << 16 | (k_FakeObjectIndex + 3)));
    EXPECT_TRUE(std::all_of(block.begin() + k_RenderStateMaterialObjectOffset + 4, block.end(), [](std::uint8_t byte) { return byte == 0x5A; }));
}

TEST(PropTests, TheNodesAndTheMiddleOfADatumAreChecked)
{
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    std::vector<std::uint8_t> datum(0x400);
    const auto write{ [&datum](std::size_t offset, std::int16_t value) { std::memcpy(datum.data() + offset, &value, sizeof(value)); } };
    write(ObjeOffset::k_NodeMatricesSize, static_cast<std::int16_t>(2 * sizeof(BoneMatrix)));
    write(ObjeOffset::k_NodeMatricesOffset, 0x300);
    EXPECT_EQ(NodeOffsetOf(datum, 2), 0x300u);
    EXPECT_FALSE(NodeOffsetOf(datum, 3).has_value());
    EXPECT_FALSE(NodeOffsetOf(datum, 0).has_value());
    EXPECT_FALSE(NodeOffsetOf(std::span{ datum }.first(0x310), 2).has_value());
    EXPECT_FALSE(NodeOffsetOf({}, 2).has_value());

    // The middle of an object goes with its first node.
    const BoneMatrix from{ PlaceAt(Vec3{ 10.0f, 0.0f, 0.0f }, Vec3{}) };
    const BoneMatrix to{ PlaceAt(Vec3{ 0.0f, 5.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 90.0f }) };
    EXPECT_LT(Distance(MoveWithNode(from, to, Vec3{ 12.0f, 0.0f, 1.0f }), Vec3{ 0.0f, 7.0f, 1.0f }), k_Same);
}

TEST(PropTests, AFrameWithOnlyObjectsIsDrawn)
{
    ActorFrameStore store{};
    EXPECT_FALSE(store.HasActors());
    store.Publish(ActorFrame{ .Props = { PropPlacement{ .Id = 1 } } });
    EXPECT_TRUE(store.HasActors());
    EXPECT_EQ(ChooseGhostSource(false, false, 1), GhostSource::Actors);
    store.Publish(ActorFrame{});
    EXPECT_FALSE(store.HasActors());
}

TEST(PropTests, ASceneWithObjectsReadsBack)
{
    Scene scene{ .Name = "Chika", .Actors = { Actor{ .Id = 41, .Name = "Uno" }, Actor{ .Id = 52, .Name = "Dos" } } };
    Prop held{ .Id = 60, .Name = "Taza \"1\"", .Tag = "objects\\levels\\mug", .Group = "bloc", .Definition = 5, .Actor = 52, .Gesture = "throw", .Position = { 1.5f, -2.0f, 3.25f },
        .Turn = { 1.0f, 2.0f, 3.0f }, .IsVisible = false };
    held.Stretches = { PropStretch{ .Start = 0.25f, .Kind = StretchKind::Attached, .Node = "b_r_hand", .Position = { 0.1f, 0.2f, 0.3f }, .Turn = { 4.0f, 5.0f, 6.0f } },
        PropStretch{ .Start = 1.0f, .Kind = StretchKind::Flight, .Seconds = 0.9f, .IsToCamera = true, .Arc = 0.7f, .Spin = 2.5f, .IsGone = true },
        PropStretch{ .Start = 2.0f, .Kind = StretchKind::Hidden }, PropStretch{ .Start = 3.0f, .Kind = StretchKind::Stay } };
    scene.Props = { held, Prop{ .Id = 61, .Name = "Mesa" } };

    const SceneReading reading{ ParseScene(FormatScene(scene)) };
    ASSERT_TRUE(reading.Read.has_value()) << reading.Problem;
    ASSERT_EQ(reading.Read->Props.size(), 2u);
    const Prop& read{ reading.Read->Props[0] };
    EXPECT_EQ(read.Name, held.Name);
    EXPECT_EQ(read.Tag, held.Tag);
    EXPECT_EQ(read.Group, held.Group);
    EXPECT_EQ(read.Gesture, held.Gesture);
    EXPECT_EQ(read.Definition, 0u);
    EXPECT_EQ(read.Position.Z, held.Position.Z);
    EXPECT_EQ(read.Turn.Y, held.Turn.Y);
    EXPECT_FALSE(read.IsVisible);
    ASSERT_EQ(read.Stretches.size(), 4u);
    EXPECT_EQ(read.Stretches[0].Kind, StretchKind::Attached);
    EXPECT_EQ(read.Stretches[0].Node, "b_r_hand");
    EXPECT_EQ(read.Stretches[0].Position.Y, 0.2f);
    EXPECT_EQ(read.Stretches[0].Turn.Z, 6.0f);
    EXPECT_EQ(read.Stretches[1].Kind, StretchKind::Flight);
    EXPECT_EQ(read.Stretches[1].Seconds, 0.9f);
    EXPECT_EQ(read.Stretches[1].Arc, 0.7f);
    EXPECT_EQ(read.Stretches[1].Spin, 2.5f);
    EXPECT_TRUE(read.Stretches[1].IsToCamera);
    EXPECT_TRUE(read.Stretches[1].IsGone);
    EXPECT_EQ(read.Stretches[2].Kind, StretchKind::Hidden);
    EXPECT_EQ(read.Stretches[3].Kind, StretchKind::Stay);

    // On the stage each object goes with its actor, whatever the new ids are.
    AnimatorStore store{};
    store.AddActor(Actor{});
    store.SetScene(*reading.Read);
    const Scene staged{ store.CopyScene() };
    EXPECT_EQ(staged.Props[0].Actor, staged.Actors[1].Id);
    EXPECT_EQ(staged.Props[1].Actor, 0u);
    EXPECT_NE(staged.Props[0].Id, staged.Props[1].Id);
    store.RemoveActor(staged.Actors[1].Id);
    EXPECT_EQ(store.CopyScene().Props[0].Actor, 0u);
}

TEST(PropTests, ASceneFromBeforeTheObjectsLoadsTheSame)
{
    const Scene scene{ .Name = "s", .Actors = { Actor{ .Name = "a" } } };
    EXPECT_EQ(FormatScene(scene).find("props"), std::string::npos);
    const SceneReading reading{ ParseScene(FormatScene(scene)) };
    ASSERT_TRUE(reading.Read.has_value());
    EXPECT_EQ(reading.Read->Actors.size(), 1u);
    EXPECT_TRUE(reading.Read->Props.empty());

    const auto readProp{ [](std::string_view prop) { return ParseScene(std::format(R"({{ "version": 1, "actors": [ {{ "name": "a" }} ], "props": [ {} ] }})", prop)).Read.has_value(); } };
    EXPECT_TRUE(readProp(R"({ "tag": "a\\b", "actor": 0, "mood": 1 })"));
    EXPECT_FALSE(readProp(R"({ "actor": 1 })"));
    EXPECT_FALSE(readProp(R"({ "actor": -1 })"));
    EXPECT_FALSE(readProp(R"({ "stretches": [ { "kind": "magic" } ] })"));
    EXPECT_FALSE(readProp(R"({ "stretches": [ { "start": -1 } ] })"));
    EXPECT_FALSE(readProp(R"({ "stretches": [ { "start": 2 }, { "start": 1 } ] })"));
    EXPECT_FALSE(readProp(R"({ "position": [1, 2] })"));
    EXPECT_FALSE(readProp("7"));
}

TEST(PropTests, AnObjectIsOnlyDrawnOnceItWasAskedFor)
{
    AnimatorStore store{};
    const std::uint32_t mug{ store.AddProp(Prop{ .Tag = "mug", .Group = "bloc" }) };
    const std::uint32_t other{ store.AddProp(Prop{ .Tag = "mug", .Group = "bloc" }) };
    const std::uint32_t chair{ store.AddProp(Prop{ .Tag = "chair", .Group = "bloc" }) };
    const auto isTried{ [&store](std::uint32_t id) {
        const Scene scene{ store.CopyScene() };
        return store.IsTried(*std::ranges::find(scene.Props, id, &Prop::Id)); } };
    EXPECT_FALSE(isTried(mug));

    const std::uint64_t before{ store.GetRevision() };
    store.TryProp(mug);
    EXPECT_GT(store.GetRevision(), before);
    EXPECT_TRUE(isTried(mug));
    EXPECT_TRUE(isTried(other));
    EXPECT_FALSE(isTried(chair));

    // The definition is of the map, and an edit of the panel does not bring an old one back.
    Prop edited{ store.CopyScene().Props[0] };
    store.SetPropDefinition(mug, 77);
    edited.Position.X = 4.0f;
    store.EditProp(edited);
    EXPECT_EQ(store.CopyScene().Props[0].Definition, 77u);
    EXPECT_EQ(store.CopyScene().Props[0].Position.X, 4.0f);
    edited.Position.X = std::numeric_limits<float>::quiet_NaN();
    store.EditProp(edited);
    EXPECT_EQ(store.CopyScene().Props[0].Position.X, 4.0f);
    store.Cleanup();
    EXPECT_EQ(store.CopyScene().Props[0].Definition, 0u);

    store.ForgetTries();
    EXPECT_FALSE(isTried(mug));
    EXPECT_EQ(store.AddProp(Prop{ .Position = { std::numeric_limits<float>::infinity(), 0.0f, 0.0f } }), 0u);
    while (store.AddProp(Prop{}) != 0) {}
    EXPECT_EQ(store.CopyScene().Props.size(), k_MaxProps);
}

TEST(PropTests, TheStretchesStayInOrder)
{
    Prop prop{};
    EXPECT_TRUE(PutStretch(prop, PropStretch{ .Start = 2.0f }));
    EXPECT_TRUE(PutStretch(prop, PropStretch{ .Start = 1.0f }));
    EXPECT_TRUE(PutStretch(prop, PropStretch{ .Start = 1.001f, .Kind = StretchKind::Stay }));
    ASSERT_EQ(prop.Stretches.size(), 2u);
    EXPECT_EQ(prop.Stretches[0].Kind, StretchKind::Stay);
    EXPECT_FALSE(StretchAt(prop, 0.5).has_value());
    EXPECT_EQ(StretchAt(prop, 1.5), 0u);
    EXPECT_EQ(StretchAt(prop, 2.0), 1u);

    for (std::size_t index{ 2 }; index < k_MaxStretches; ++index) EXPECT_TRUE(PutStretch(prop, PropStretch{ .Start = static_cast<float>(index) + 1.0f }));
    EXPECT_FALSE(PutStretch(prop, PropStretch{ .Start = 0.5f }));
    EXPECT_TRUE(AnimatorStore::IsValidProp(prop));
}

TEST(PropTests, TheObjectTheCameraLooksAtIsChosen)
{
    const Vec3 origin{};
    const Vec3 ahead{ 1.0f, 0.0f, 0.0f };
    const PropCandidate rock{ .Handle = 1, .Center = { 12.0f, 0.0f, 0.0f }, .Radius = 40.0f, .HasModel = true };
    const PropCandidate crate{ .Handle = 2, .Center = { 5.0f, 0.2f, 0.0f }, .Radius = 0.5f, .HasModel = true };
    const PropCandidate mark{ .Handle = 3, .Center = { 4.0f, 0.0f, 0.0f }, .Radius = 0.1f };
    const PropCandidate far{ .Handle = 4, .Center = { 30.0f, 0.0f, 0.0f }, .Radius = 0.3f, .HasModel = true };
    const PropCandidate beside{ .Handle = 5, .Center = { 6.0f, 0.9f, 0.0f }, .Radius = 0.4f, .HasModel = true };
    const PropCandidate back{ .Handle = 6, .Center = { -3.0f, 0.0f, 0.0f }, .Radius = 0.3f, .HasModel = true };

    // The small one in front of the wall, not the rock it stands on, the mark that is not seen nor what is behind the wall.
    const std::array all{ rock, crate, mark, far, beside, back };
    EXPECT_EQ(ChooseProp(all, origin, ahead, 10.0f, 1), 2u);
    // Nothing small in the way: what the ray hit.
    EXPECT_EQ(ChooseProp(std::array{ rock, far, back }, origin, ahead, 10.0f, 1), 1u);
    // Nothing on the line: the nearest to it, but not one far from it.
    EXPECT_EQ(ChooseProp(std::array{ beside, back }, origin, ahead, 10.0f, k_NoHandle), 5u);
    EXPECT_EQ(ChooseProp(std::array{ beside, back }, origin, Vec3{ 0.0f, -1.0f, 0.0f }, 10.0f, k_NoHandle), k_NoHandle);
    EXPECT_EQ(ChooseProp({}, origin, ahead, 10.0f, 7), k_NoHandle);
}