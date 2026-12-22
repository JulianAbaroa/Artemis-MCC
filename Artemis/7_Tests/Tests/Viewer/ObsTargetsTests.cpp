#include <gtest/gtest.h>

import Common.Math.Type;
import Common.Semantic.Type;
import Common.Engine.Type;
import Common.Team.Type;
import Blam.Runtime.Interaction.Type;
import Perception.Details.Type;
import Perception.Players.Type;
import Views.View.Type;
import Views.View.System;
import DevTools.Viewer.Format.System;
import DevTools.Viewer.Options.State;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Roster.System;
import DevTools.Viewer.Roster.Type;
import std;

// The two arrows of the observation of an agent (VW.17), as the pure functions the Viewer layer draws them from. They mirror ObserveBatch in ctf.py.

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Blam::Runtime::Interaction::Type::Alive::InteractionDetail;
    using Blam::Runtime::Interaction::Type::Alive::InteractionKind;
    using DevTools::Viewer::Format::System::InteractionFormater;
    using Common::Semantic::Type::FlagState;
    using Common::Team::Type::Team;
    using Perception::Details::Type::ObjectiveDetails;
    using Perception::Details::Type::StandDetail;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using Views::View::Type::InteractionMark;
    using Views::View::Type::ObsArrowStyle;
    using Views::View::Type::ViewInteraction;
    using Views::View::Type::ObsTargets;
    using Views::View::Type::k_ObsDistanceScale;
    using Views::View::Type::View;
    using Views::View::System::InteractionMarkOf;
    using Views::View::System::ObsArrowEnd;
    using Views::View::System::ObsObjectiveEnd;
    using Views::View::System::ObsPolicyLength;
    using Views::View::System::ObsTargetsOf;
    using Views::View::System::RivalTeamOf;
    using DevTools::Viewer::Options::State::OptionsStore;
    using DevTools::Viewer::Options::Type::DecideAllViewsWanted;
    using DevTools::Viewer::Options::Type::DecideScenePasses;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::IsViewBlockInObs;
    using DevTools::Viewer::Options::Type::ViewBlockFactorOf;
    using DevTools::Viewer::Options::Type::ViewFocus;
    using DevTools::Viewer::Options::Type::k_Flags;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::ObjectiveArrows;
    using DevTools::Viewer::Options::Type::Level;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Options::Type::ScenePasses;
    using DevTools::Viewer::Options::Type::k_Layers;
    using DevTools::Viewer::Options::Type::k_Scalars;
    using DevTools::Viewer::Options::Type::CollidableDraw;
    using DevTools::Viewer::Options::Type::DecideCollidableDraw;
    using DevTools::Viewer::Options::Type::IsAnyLineLayerOn;
    using DevTools::Viewer::Roster::System::AgentRowsOf;
    using DevTools::Viewer::Roster::Type::RosterEntry;

    constexpr Vec3 k_Feet{ 12.0f, -7.0f, 1.5f };
    constexpr Vec3 k_EnemyFlag{ 40.0f, 25.0f, 3.0f };
    constexpr Vec3 k_OwnStand{ -30.0f, 10.0f, 0.5f };
    constexpr Vec3 k_OwnFlag{ -28.0f, 11.0f, 0.5f };
    constexpr Vec3 k_EnemyStand{ 45.0f, 20.0f, 2.0f };

    // A View of a red agent on the red side, with a body, both flags and both stands.
    auto SidedView() -> View
    {
        View view{};
        view.Head.IsComputed = true;
        view.Head.HasBody = true;
        view.Head.Team = Team::Red;
        view.Head.Side = Team::Red;
        view.Self.Feet = k_Feet;
        view.Flags[0].HasFlag = true;
        view.Flags[0].Position = k_OwnFlag;
        view.Flags[0].StandPosition = k_OwnStand;
        view.Flags[1].HasFlag = true;
        view.Flags[1].Position = k_EnemyFlag;
        view.Flags[1].StandPosition = k_EnemyStand;
        return view;
    }

    auto IsAt(const Vec3& a, const Vec3& b) -> bool
    {
        return a.X == b.X && a.Y == b.Y && a.Z == b.Z;
    }

    auto StandOf(std::uint32_t handle, Team baseTeam, Team ownerTeam) -> std::pair<std::uint32_t, StandDetail>
    {
        return { handle, StandDetail{ .Handle = handle, .BaseTeam = baseTeam, .OwnerTeam = ownerTeam } };
    }
}

TEST(ObsTargetsTests, AViewThatIsNotComputedHasNoArrows)
{
    View view{ SidedView() };
    view.Head.IsComputed = false;

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_FALSE(targets.HasEnemyFlag);
    EXPECT_FALSE(targets.HasOwnStand);
}

TEST(ObsTargetsTests, AViewWithoutABodyHasNoArrows)
{
    View view{ SidedView() };
    view.Head.HasBody = false;

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_FALSE(targets.HasEnemyFlag);
    EXPECT_FALSE(targets.HasOwnStand);
}

TEST(ObsTargetsTests, TheArrowsStartAtTheFeetAndEndAtTheEnemyFlagAndTheOwnStand)
{
    const ObsTargets targets{ ObsTargetsOf(SidedView()) };

    EXPECT_TRUE(targets.HasEnemyFlag);
    EXPECT_TRUE(targets.HasOwnStand);
    EXPECT_TRUE(IsAt(targets.From, k_Feet));
    EXPECT_TRUE(IsAt(targets.EnemyFlag, k_EnemyFlag));
    EXPECT_TRUE(IsAt(targets.OwnStand, k_OwnStand));
}

TEST(ObsTargetsTests, TheOwnFlagAndTheEnemyStandAreTheOtherTwoTargets)
{
    const ObsTargets targets{ ObsTargetsOf(SidedView()) };

    EXPECT_TRUE(targets.HasOwnFlag);
    EXPECT_TRUE(targets.HasEnemyStand);
    EXPECT_TRUE(IsAt(targets.OwnFlag, k_OwnFlag));
    EXPECT_TRUE(IsAt(targets.EnemyStand, k_EnemyStand));
}

TEST(ObsTargetsTests, TheOwnFlagNeedsItsRowAndTheEnemyStandNeedsAPlacedStand)
{
    View view{ SidedView() };
    view.Flags[0].HasFlag = false;
    view.Flags[0].Position = Vec3{};
    view.Flags[1].StandPosition = Vec3{};

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_FALSE(targets.HasOwnFlag);
    EXPECT_FALSE(targets.HasEnemyStand);
    EXPECT_TRUE(targets.HasEnemyFlag);
    EXPECT_TRUE(targets.HasOwnStand);
}

TEST(ObsTargetsTests, WithoutTheEnemyFlagOnlyTheStandIsDrawn)
{
    View view{ SidedView() };
    view.Flags[1].HasFlag = false;
    view.Flags[1].Position = Vec3{};

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_FALSE(targets.HasEnemyFlag);
    EXPECT_TRUE(targets.HasOwnStand);
    EXPECT_TRUE(IsAt(targets.OwnStand, k_OwnStand));
}

TEST(ObsTargetsTests, ATeamWithNoSideHasNeitherArrowButKeepsTheFeet)
{
    View view{ SidedView() };
    view.Head.Side = Team::Neutral;

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_FALSE(targets.HasEnemyFlag);
    EXPECT_FALSE(targets.HasOwnStand);
    EXPECT_FALSE(targets.HasOwnFlag);
    EXPECT_FALSE(targets.HasEnemyStand);
    EXPECT_TRUE(IsAt(targets.From, k_Feet));
}

TEST(ObsTargetsTests, AStandAtZeroIsNoStand)
{
    View view{ SidedView() };
    view.Flags[0].StandPosition = Vec3{};

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_TRUE(targets.HasEnemyFlag);
    EXPECT_FALSE(targets.HasOwnStand);
}

TEST(ObsTargetsTests, TheStandOfTheOwnFlagCountsEvenWhileTheOwnFlagIsRecreated)
{
    View view{ SidedView() };
    view.Flags[0].HasFlag = false;

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_TRUE(targets.HasOwnStand);
    EXPECT_TRUE(IsAt(targets.OwnStand, k_OwnStand));
}

TEST(ObsTargetsTests, ACarriedEnemyFlagIsWhereItsCarrierIs)
{
    View view{ SidedView() };
    const Vec3 carrier{ 55.0f, -3.0f, 1.0f };
    view.Flags[1].State = Common::Semantic::Type::FlagState::Carried;
    view.Flags[1].Position = carrier;

    const ObsTargets targets{ ObsTargetsOf(view) };

    EXPECT_TRUE(targets.HasEnemyFlag);
    EXPECT_TRUE(IsAt(targets.EnemyFlag, carrier));
}

TEST(ObsTargetsTests, TheRivalTeamOwnsTheOtherStand)
{
    ObjectiveDetails objectives{};
    objectives.Stands.insert(StandOf(10, Team::Red, Team::Blue));
    objectives.Stands.insert(StandOf(11, Team::Blue, Team::Red));

    EXPECT_EQ(RivalTeamOf(objectives, Team::Red), Team::Blue);
    EXPECT_EQ(RivalTeamOf(objectives, Team::Blue), Team::Red);
}

TEST(ObsTargetsTests, ATeamWithNoSideOrNoRivalStandHasNoRivalTeam)
{
    ObjectiveDetails objectives{};
    EXPECT_EQ(RivalTeamOf(objectives, Team::Red), Team::Neutral);

    objectives.Stands.insert(StandOf(10, Team::Red, Team::Red));
    EXPECT_EQ(RivalTeamOf(objectives, Team::Red), Team::Neutral);
    EXPECT_EQ(RivalTeamOf(objectives, Team::Neutral), Team::Neutral);
}

TEST(ObsTargetsTests, OnlyTheBotsOfTheRosterAreAgentRows)
{
    Players players{};
    for (const std::uint32_t handle : { 100u, 200u, 300u, 400u })
    {
        Player player{};
        player.Handle = handle;
        players.Rows.push_back(player);
    }

    // 100 is the local human (no bot number), 300 is not in the roster at all.
    const std::vector<RosterEntry> roster{
        RosterEntry{ .Handle = 100 },
        RosterEntry{ .Handle = 200, .BotNumber = 1 },
        RosterEntry{ .Handle = 400, .BotNumber = 2 } };

    EXPECT_EQ(AgentRowsOf(roster, players), (std::vector<std::size_t>{ 1, 3 }));
    EXPECT_TRUE(AgentRowsOf({}, players).empty());
}

TEST(ObsTargetsTests, OnlyTheEngineInteractionLayerStartsOff)
{
    for (const auto& info : k_Layers) EXPECT_EQ(info.Default, info.Id == Layer::EngineInteraction ? Level::Off : Level::Custom) << info.Key;
}

TEST(ObsTargetsTests, TheMasterSwitchAloneDecidesTheScenePasses)
{
    // DA0387: on, every pass and label runs by its layer and the game keeps the mask copies. Off, nothing runs, the observation layer included.
    const ScenePasses on{ DecideScenePasses(true) };
    EXPECT_TRUE(on.DrawScene);
    EXPECT_TRUE(on.NeedMask);

    const ScenePasses off{ DecideScenePasses(false) };
    EXPECT_FALSE(off.DrawScene);
    EXPECT_FALSE(off.NeedMask);
}

TEST(ObsTargetsTests, TheViewerWantsAllViewsOnlyActiveWithoutFocusAndWithPerceptionOn)
{
    // Active, no focus, the layer on: yes.
    EXPECT_TRUE(DecideAllViewsWanted(true, false, Level::Custom));
    EXPECT_TRUE(DecideAllViewsWanted(true, false, Level::Full));

    // The layer off, a focus, or an inactive Viewer: no.
    EXPECT_FALSE(DecideAllViewsWanted(true, false, Level::Off));
    EXPECT_FALSE(DecideAllViewsWanted(true, true, Level::Full));
    EXPECT_FALSE(DecideAllViewsWanted(false, false, Level::Full));
}

TEST(ObsTargetsTests, AnArrowReachesItsTargetOrIsCutAtTheChosenLength)
{
    const Vec3 from{ 1.0f, 2.0f, 3.0f };
    const Vec3 target{ 1.0f, 2.0f, 13.0f };

    // Length 0 (today): the target. A target nearer than the length, or exactly at it: the target.
    EXPECT_FLOAT_EQ(ObsArrowEnd(from, target, 0.0f).Z, 13.0f);
    EXPECT_FLOAT_EQ(ObsArrowEnd(from, target, 10.0f).Z, 13.0f);
    EXPECT_FLOAT_EQ(ObsArrowEnd(from, target, 25.0f).Z, 13.0f);

    // A shorter length: that far along the direction of the target.
    const Vec3 cut{ ObsArrowEnd(from, target, 4.0f) };
    EXPECT_FLOAT_EQ(cut.X, 1.0f);
    EXPECT_FLOAT_EQ(cut.Y, 2.0f);
    EXPECT_FLOAT_EQ(cut.Z, 7.0f);

    // A target on top of the start gives itself (no direction to cut along).
    EXPECT_FLOAT_EQ(ObsArrowEnd(from, from, 3.0f).Z, 3.0f);
}

TEST(ObsTargetsTests, TheObservationArrowLengthHasItsDefaultKeyAndRange)
{
    OptionsStore store{};
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::ObsArrowLength), 0.0f);

    const auto& info{ k_Scalars[static_cast<std::size_t>(Scalar::ObsArrowLength)] };
    EXPECT_STREQ(info.Key, "ObsArrowLength");
    EXPECT_STREQ(info.Label, "Obs arrow length");
    EXPECT_EQ(info.Owner, Layer::Perception);
    EXPECT_FLOAT_EQ(info.Min, 0.0f);
    EXPECT_FLOAT_EQ(info.Max, 20.0f);

    store.Load("ObsArrowLength", "5");
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::ObsArrowLength), 5.0f);
    store.SetScalar(Scalar::ObsArrowLength, 99.0f);
    EXPECT_FLOAT_EQ(store.GetScalar(Scalar::ObsArrowLength), 20.0f);
}

TEST(ObsTargetsTests, TheModelsOfTheObjectsAndTheBodiesOfThePlayersHaveTheirOwnLayer)
{
    // Shields are Fixtures: visible whatever the other two say. Bodies follow Players, every other object follows Objects.
    EXPECT_EQ(DecideCollidableDraw(true, false, false, false, false), CollidableDraw::Visible);
    EXPECT_EQ(DecideCollidableDraw(false, true, false, true, false), CollidableDraw::Visible);
    EXPECT_EQ(DecideCollidableDraw(false, false, true, false, false), CollidableDraw::Visible);

    // Not shown: nothing without a layer of lines, depth only with one (so a Forge block still hides the arrows behind it).
    EXPECT_EQ(DecideCollidableDraw(false, true, true, false, false), CollidableDraw::None);
    EXPECT_EQ(DecideCollidableDraw(false, true, true, false, true), CollidableDraw::DepthOnly);
    EXPECT_EQ(DecideCollidableDraw(false, false, false, true, true), CollidableDraw::DepthOnly);
    EXPECT_EQ(DecideCollidableDraw(false, false, false, true, false), CollidableDraw::None);
}

TEST(ObsTargetsTests, AnyLayerOfLinesAsksForTheDepthOfTheObjects)
{
    EXPECT_FALSE(IsAnyLineLayerOn(Level::Off, Level::Off, Level::Off, Level::Off, Level::Off));
    EXPECT_TRUE(IsAnyLineLayerOn(Level::Off, Level::Custom, Level::Off, Level::Off, Level::Off));
    EXPECT_TRUE(IsAnyLineLayerOn(Level::Off, Level::Off, Level::Off, Level::Off, Level::Full));
}

TEST(ObsTargetsTests, TheNewFlagsBelongToTheirLayersAndAreOnByDefault)
{
    OptionsStore store{};

    // Every layer at Custom reproduces today's look: all of them on.
    EXPECT_TRUE(store.IsEnabled(Flag::PlayerBodies));
    EXPECT_TRUE(store.IsEnabled(Flag::ObjectModels));
    EXPECT_TRUE(store.IsEnabled(Flag::ObjectLabels));
    EXPECT_TRUE(store.IsEnabled(Flag::ViewNavigation));
    EXPECT_TRUE(store.IsEnabled(Flag::FixtureZones));

    // A layer Off turns its flags off: Objects Off is no models and no labels of objects, Players Off no bodies.
    store.SetLevel(Layer::Objects, Level::Off);
    EXPECT_FALSE(store.IsEnabled(Flag::ObjectModels));
    EXPECT_FALSE(store.IsEnabled(Flag::ObjectLabels));
    EXPECT_TRUE(store.IsEnabled(Flag::PlayerBodies));
    store.SetLevel(Layer::Players, Level::Off);
    EXPECT_FALSE(store.IsEnabled(Flag::PlayerBodies));
    store.SetLevel(Layer::Perception, Level::Off);
    EXPECT_FALSE(store.IsEnabled(Flag::ViewNavigation));
    store.SetLevel(Layer::Fixtures, Level::Off);
    EXPECT_FALSE(store.IsEnabled(Flag::FixtureZones));

    // Their keys are not saved (a flag of a layer is derived from its level).
    std::ostringstream saved{};
    store.Save(saved);
    EXPECT_EQ(saved.str().find("Viewer_ObjectModels"), std::string::npos);
}

TEST(ObsTargetsTests, TheStateOfEachFlagTravelsWithItsTarget)
{
    View view{ SidedView() };
    view.Flags[0].State = FlagState::Dropped;
    view.Flags[1].State = FlagState::Carried;

    const ObsTargets targets{ ObsTargetsOf(view) };
    EXPECT_EQ(targets.OwnFlagState, FlagState::Dropped);
    EXPECT_EQ(targets.EnemyFlagState, FlagState::Carried);

    // A flag that does not apply keeps the state of a flag at home, like a zero row.
    view.Flags[1].HasFlag = false;
    view.Flags[1].State = FlagState::Dropped;
    EXPECT_EQ(ObsTargetsOf(view).EnemyFlagState, FlagState::Home);
}

TEST(ObsTargetsTests, ThePolicyLengthIsTheMaximumTimesTheTanhOfTheDistanceOverTheScale)
{
    // The scale is the one of the observation (DISTANCE_SCALE in ctf.py, compared by test_ctf.py).
    EXPECT_FLOAT_EQ(k_ObsDistanceScale, 15.0f);

    EXPECT_FLOAT_EQ(ObsPolicyLength(0.0f, 30.0f), 0.0f);
    EXPECT_NEAR(ObsPolicyLength(15.0f, 30.0f), 30.0f * std::tanh(1.0f), 1e-4f);
    EXPECT_NEAR(ObsPolicyLength(15.0f, 30.0f), 22.848f, 1e-2f);
    EXPECT_NEAR(ObsPolicyLength(500.0f, 30.0f), 30.0f, 1e-3f);
    EXPECT_LT(ObsPolicyLength(34.0f, 30.0f), 30.0f);
    EXPECT_NEAR(ObsPolicyLength(10.0f, 40.0f), 40.0f * std::tanh(10.0f / 15.0f), 1e-4f);
}

TEST(ObsTargetsTests, NormalizedKeepsTheFlagLengthAndAlwaysReachesTheStand)
{
    const Vec3 from{ 0.0f, 0.0f, 0.0f };
    const Vec3 target{ 100.0f, 0.0f, 0.0f };
    const ObsArrowStyle shortFlags{ .IsPolicy = false, .FlagLength = 4.0f, .PolicyLength = 30.0f };
    const ObsArrowStyle fullFlags{ .IsPolicy = false, .FlagLength = 0.0f, .PolicyLength = 30.0f };

    EXPECT_FLOAT_EQ(ObsObjectiveEnd(from, target, 100.0f, false, shortFlags).X, 4.0f);
    EXPECT_FLOAT_EQ(ObsObjectiveEnd(from, target, 100.0f, false, fullFlags).X, 100.0f);

    // The stand is not cut by the flag length.
    EXPECT_FLOAT_EQ(ObsObjectiveEnd(from, target, 100.0f, true, shortFlags).X, 100.0f);
    EXPECT_FLOAT_EQ(ObsObjectiveEnd(from, target, 100.0f, true, fullFlags).X, 100.0f);
}

TEST(ObsTargetsTests, PolicyCutsTheFourArrowsAtTheLengthOfWhatThePolicyReceives)
{
    const Vec3 from{ 0.0f, 0.0f, 0.0f };
    const Vec3 far{ 100.0f, 0.0f, 0.0f };
    const Vec3 near{ 10.0f, 0.0f, 0.0f };
    const ObsArrowStyle style{ .IsPolicy = true, .FlagLength = 4.0f, .PolicyLength = 30.0f };

    for (const bool isStand : { false, true })
    {
        // A far target saturates close to L, whatever the flag length says.
        EXPECT_NEAR(ObsObjectiveEnd(from, far, 100.0f, isStand, style).X, ObsPolicyLength(100.0f, 30.0f), 1e-3f);
        EXPECT_LT(ObsObjectiveEnd(from, far, 100.0f, isStand, style).X, 30.0f);

        // A target nearer than the length is reached.
        EXPECT_FLOAT_EQ(ObsObjectiveEnd(from, near, 10.0f, isStand, style).X, 10.0f);
    }

    // The length follows the distance given (the one of the observation, from the feet), along the direction from the start of the arrow.
    const Vec3 raised{ 0.0f, 0.0f, 0.6f };
    const Vec3 tip{ ObsObjectiveEnd(raised, far, 30.0f, false, style) };
    EXPECT_NEAR(std::sqrt(tip.X * tip.X + (tip.Z - 0.6f) * (tip.Z - 0.6f)), ObsPolicyLength(30.0f, 30.0f), 1e-3f);
}

TEST(ObsTargetsTests, TheObjectiveArrowsModeAndThePolicyLengthAreSavedByTheirKeys)
{
    OptionsStore store{};
    EXPECT_EQ(store.GetObjectiveArrows(), ObjectiveArrows::Normalized);
    EXPECT_FALSE(store.GetObsArrowStyle().IsPolicy);
    EXPECT_FLOAT_EQ(store.GetObsArrowStyle().PolicyLength, 30.0f);
    EXPECT_FLOAT_EQ(store.GetObsArrowStyle().FlagLength, 0.0f);

    const auto& info{ k_Scalars[static_cast<std::size_t>(Scalar::PolicyArrowLength)] };
    EXPECT_STREQ(info.Key, "PolicyArrowLength");
    EXPECT_STREQ(info.Label, "Policy arrow length");
    EXPECT_EQ(info.Owner, Layer::Perception);
    EXPECT_FLOAT_EQ(info.Default, 30.0f);

    store.SetObjectiveArrows(ObjectiveArrows::Policy);
    store.SetScalar(Scalar::PolicyArrowLength, 40.0f);
    store.SetScalar(Scalar::ObsArrowLength, 5.0f);
    std::ostringstream saved{};
    store.Save(saved);
    EXPECT_NE(saved.str().find("Viewer_ObjectiveArrows=1\n"), std::string::npos);
    EXPECT_NE(saved.str().find("Viewer_PolicyArrowLength=40.000\n"), std::string::npos);

    const ObsArrowStyle style{ store.GetObsArrowStyle() };
    EXPECT_TRUE(style.IsPolicy);
    EXPECT_FLOAT_EQ(style.PolicyLength, 40.0f);
    EXPECT_FLOAT_EQ(style.FlagLength, 5.0f);

    // A value out of range or text loads as Normalized, and a reset goes back to it.
    OptionsStore restored{};
    restored.Load("ObjectiveArrows", "1");
    EXPECT_EQ(restored.GetObjectiveArrows(), ObjectiveArrows::Policy);
    restored.Load("ObjectiveArrows", "2");
    EXPECT_EQ(restored.GetObjectiveArrows(), ObjectiveArrows::Normalized);
    restored.Load("ObjectiveArrows", "1");
    restored.Load("ObjectiveArrows", "x");
    EXPECT_EQ(restored.GetObjectiveArrows(), ObjectiveArrows::Normalized);
    restored.SetObjectiveArrows(ObjectiveArrows::Policy);
    restored.ResetToDefaults();
    EXPECT_EQ(restored.GetObjectiveArrows(), ObjectiveArrows::Normalized);
}

TEST(ObsTargetsTests, WithoutAKindThereIsNothingToDraw)
{
    for (const bool isPlaced : { false, true })
    {
        const InteractionMark mark{ InteractionMarkOf(ViewInteraction{ .Kind = InteractionKind::None, .Detail = InteractionDetail::None, .TargetHandle = k_NoHandle }, isPlaced) };
        EXPECT_FALSE(mark.HasLabel);
        EXPECT_FALSE(mark.HasTarget);

        // A handle without a kind is not an interaction either.
        const InteractionMark stale{ InteractionMarkOf(ViewInteraction{ .Kind = InteractionKind::None, .TargetHandle = 0xE5000001u }, isPlaced) };
        EXPECT_FALSE(stale.HasLabel);
        EXPECT_FALSE(stale.HasTarget);
    }
}

TEST(ObsTargetsTests, AKindWithItsTargetInTheTickHasTheLabelTheLineAndTheRing)
{
    const InteractionMark mark{ InteractionMarkOf(ViewInteraction{ .Kind = InteractionKind::GrabObjective, .Detail = InteractionDetail::None, .TargetHandle = 0xE5A00002u }, true) };

    EXPECT_TRUE(mark.HasLabel);
    EXPECT_TRUE(mark.HasTarget);
}

TEST(ObsTargetsTests, AKindWhoseTargetIsNotInTheTickHasOnlyTheLabel)
{
    // The entity is not in Entities.
    const InteractionMark missing{ InteractionMarkOf(ViewInteraction{ .Kind = InteractionKind::EnterVehicle, .TargetHandle = 0xE5000009u }, false) };
    EXPECT_TRUE(missing.HasLabel);
    EXPECT_FALSE(missing.HasTarget);

    // No target handle at all, even if something says it is placed.
    const InteractionMark none{ InteractionMarkOf(ViewInteraction{ .Kind = InteractionKind::GrabWeapon, .TargetHandle = k_NoHandle }, true) };
    EXPECT_TRUE(none.HasLabel);
    EXPECT_FALSE(none.HasTarget);
}

TEST(ObsTargetsTests, EveryKindOfInteractionHasATextAndTheOnesWithoutOneAreUnknown)
{
    // Every value of the enum, each with its own short text.
    constexpr std::array<InteractionKind, 7> k_Kinds{ InteractionKind::None, InteractionKind::GrabWeapon, InteractionKind::GrabArmorAbility,
        InteractionKind::TakeHealthStation, InteractionKind::EnterVehicle, InteractionKind::Hijack, InteractionKind::GrabObjective };

    std::set<std::string> texts{};

    for (const InteractionKind kind : k_Kinds)
    {
        const std::string text{ InteractionFormater::InteractionKindLabel(kind) };
        EXPECT_FALSE(text.empty());
        EXPECT_NE(text, "Unknown") << static_cast<int>(kind);
        texts.insert(text);
    }

    EXPECT_EQ(texts.size(), k_Kinds.size());
    EXPECT_STREQ(InteractionFormater::InteractionKindLabel(InteractionKind::GrabObjective), "Grab objective");
    EXPECT_STREQ(InteractionFormater::InteractionKindLabel(InteractionKind::EnterVehicle), "Enter vehicle");
    EXPECT_STREQ(InteractionFormater::InteractionKindLabel(static_cast<InteractionKind>(0x7F)), "Unknown");
}

TEST(ObsTargetsTests, TheInteractionBlockIsInTheObservationAndOnByDefault)
{
    OptionsStore store{};
    EXPECT_TRUE(store.IsEnabled(Flag::ViewInteraction));
    EXPECT_STREQ(k_Flags[static_cast<std::size_t>(Flag::ViewInteraction)].Label, "Agent interaction");
    EXPECT_TRUE(IsViewBlockInObs(ViewFocus::Interaction));
    EXPECT_EQ(ViewBlockFactorOf(ViewFocus::Sounds, ViewFocus::Interaction, 0.25f), 0.25f);
    EXPECT_EQ(ViewBlockFactorOf(ViewFocus::Interaction, ViewFocus::Interaction, 0.25f), 1.0f);
    EXPECT_EQ(ViewBlockFactorOf(ViewFocus::ObsOnly, ViewFocus::Interaction, 0.25f), 1.0f);
}