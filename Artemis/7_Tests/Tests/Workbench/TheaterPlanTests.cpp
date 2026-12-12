#include <gtest/gtest.h>

import Common.Engine.Type;
import Perception.Players.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import DevTools.Workbench.TheaterPlan.System;
import std;

// The Theater tab of the launcher (Teatro v2, Diseno/28): the step a Play takes from what the game shows, the bot the recipe is captured from and the trainings
// of a runs folder.

namespace
{
    using Perception::Players::Type::Body;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::ChooseRecipeTarget;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Workbench::Theater::Type::k_MaxCaptureTries;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;

    // return: The facts of a Play on the map of the training, with the runs asked for and nothing else done yet.
    auto OnMap() -> TheaterFacts
    {
        return TheaterFacts{ .IsPlayRequested = true, .HasMapConfig = true, .IsMatchRunning = true, .IsMatchOnMap = true, .Runs = TheaterLoadState::Loading,
            .IsRunsAsked = true, .HasTarget = true, .HasFlag = true };
    }

    // return: The facts of a Play while another match runs.
    auto OffMap() -> TheaterFacts
    {
        return TheaterFacts{ .IsPlayRequested = true, .HasMapConfig = true, .IsMatchRunning = true };
    }

    // return: A player with a biped, alive or not.
    auto MakePlayer(std::uint32_t handle, std::uint32_t biped, std::optional<std::uint8_t> local, bool isAlive) -> Player
    {
        Player player{};
        player.Handle = handle;
        player.BipedHandle = biped;
        player.LocalIndex = local;
        if (isAlive) player.Body = Body{};
        return player;
    }

    // A folder of the temp folder of its own, removed at the end of the test.
    class TempFolder
    {
    public:
        TempFolder() :
            m_Path(std::filesystem::temp_directory_path() / std::format("artemis_theater_{}", std::chrono::steady_clock::now().time_since_epoch().count()))
        {
            std::filesystem::create_directories(m_Path);
        }

        ~TempFolder()
        {
            std::error_code error{};
            std::filesystem::remove_all(m_Path, error);
        }

        auto Path() const -> const std::filesystem::path&
        {
            return m_Path;
        }

        // Writes an empty file, making its folders.
        auto Touch(const std::filesystem::path& relative) const -> void
        {
            std::filesystem::create_directories((m_Path / relative).parent_path());
            std::ofstream{ m_Path / relative };
        }

    private:
        std::filesystem::path m_Path{};
    };
}

TEST(TheaterPlanTests, NothingIsDoneWithoutAPlay)
{
    EXPECT_EQ(DecideTheater(TheaterFacts{}), (TheaterDecision{ .Step = TheaterStep::Idle }));
}

TEST(TheaterPlanTests, WithoutAConfigurationItWaitsForTheMatchOfTheUser)
{
    TheaterFacts facts{ .IsPlayRequested = true };
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMatch }));
}

TEST(TheaterPlanTests, AnotherMatchIsLeftOnce)
{
    TheaterFacts facts{ OffMap() };
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::Leave, .Step = TheaterStep::Leaving }));

    facts.IsLeaveAsked = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Leaving }));
}

TEST(TheaterPlanTests, TheMatchIsLaunchedFromTheLobby)
{
    TheaterFacts facts{ OffMap() };
    facts.IsMatchRunning = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForLobby }));

    facts.IsLobbyOpen = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::Launch, .Step = TheaterStep::Launching }));

    facts.IsLaunchPending = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Launching }));
}

TEST(TheaterPlanTests, ALaunchThatNeverStartsFails)
{
    TheaterFacts facts{ OffMap() };
    facts.IsMatchRunning = false;
    facts.IsLobbyOpen = true;
    facts.LaunchTries = k_MaxLaunchTries;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::Launch }));
}

TEST(TheaterPlanTests, TheRunsAreAskedOnceOnTheMap)
{
    TheaterFacts facts{ OnMap() };
    facts.Runs = TheaterLoadState::Empty;
    facts.IsRunsAsked = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::LoadRuns, .Step = TheaterStep::CapturingRecipe }));

    facts.IsRunsAsked = true;
    EXPECT_EQ(DecideTheater(facts).Action, TheaterAction::CaptureRecipe);

    facts.Runs = TheaterLoadState::Failed;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::Runs }));
}

TEST(TheaterPlanTests, TheRecipeWaitsForABotAndForTheLastCapture)
{
    TheaterFacts facts{ OnMap() };
    facts.HasTarget = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForBot }));

    facts.HasTarget = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::CaptureRecipe, .Step = TheaterStep::CapturingRecipe }));

    facts.IsCaptureDue = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::CapturingRecipe }));

    facts.IsCaptureDue = true;
    facts.IsCaptureRunning = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::CapturingRecipe }));
}

TEST(TheaterPlanTests, ARecipeThatNeverComesFails)
{
    TheaterFacts facts{ OnMap() };
    facts.CaptureFailures = k_MaxCaptureTries;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::Recipe }));
}

TEST(TheaterPlanTests, TheFlagIsAddedOnceThenTheGhostsAreDrawn)
{
    TheaterFacts facts{ OnMap() };
    facts.HasRecipe = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::AddFlag, .Step = TheaterStep::AddingFlag }));

    facts.HasFlag = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::SkipFlag, .Step = TheaterStep::AddingFlag }));

    facts.IsFlagTried = true;
    facts.IsCaptureRunning = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::AddingFlag }));

    facts.IsCaptureRunning = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::StartEmission, .Step = TheaterStep::Playing }));

    facts.IsEmitting = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Playing }));
}

TEST(TheaterPlanTests, TheRecipeComesFromTheFollowedBotElseTheFirstOne)
{
    Players players{};
    players.Rows.push_back(MakePlayer(1, 101, std::uint8_t{ 0 }, true));
    players.Rows.push_back(MakePlayer(2, 102, std::nullopt, false));
    players.Rows.push_back(MakePlayer(3, 103, std::nullopt, true));
    players.Rows.push_back(MakePlayer(4, 104, std::nullopt, true));

    EXPECT_EQ(ChooseRecipeTarget(players, 4), 104u);
    EXPECT_EQ(ChooseRecipeTarget(players, 1), 103u);
    EXPECT_EQ(ChooseRecipeTarget(players, 2), 103u);
    EXPECT_EQ(ChooseRecipeTarget(players, k_NoHandle), 103u);
}

TEST(TheaterPlanTests, WithoutABotThereIsNoTarget)
{
    Players players{};
    players.Rows.push_back(MakePlayer(1, 101, std::uint8_t{ 0 }, true));
    players.Rows.push_back(MakePlayer(2, k_NoHandle, std::nullopt, true));
    EXPECT_EQ(ChooseRecipeTarget(players, 2), k_NoHandle);
}

TEST(TheaterPlanTests, ATrainingIsAFolderWithAnIndex)
{
    const TempFolder runs{};
    runs.Touch("b_training/b_training.gidx");
    runs.Touch("b_training/other.gidx");
    runs.Touch("a_training/later.gidx");
    runs.Touch("a_training/first.gidx");
    runs.Touch("no_index/run.gpose");
    runs.Touch("loose.gidx");

    const std::vector<TheaterTraining> trainings{ ListTrainings(runs.Path()) };
    ASSERT_EQ(trainings.size(), 2u);
    EXPECT_EQ(trainings[0].Name, "a_training");
    EXPECT_EQ(trainings[0].IndexPath, runs.Path() / "a_training" / "first.gidx");
    EXPECT_EQ(trainings[1].Name, "b_training");
    EXPECT_EQ(trainings[1].IndexPath, runs.Path() / "b_training" / "b_training.gidx");
}

TEST(TheaterPlanTests, AMissingFolderHasNoTraining)
{
    EXPECT_TRUE(ListTrainings({}).empty());
    EXPECT_TRUE(ListTrainings(std::filesystem::temp_directory_path() / "artemis_theater_missing_folder").empty());
}

TEST(TheaterPlanTests, TheMapIsTheConfigurationNamedAsTheMapOfTheRunsElseTheSavedOne)
{
    const std::vector<std::string> configs{ "Map B4", "Map B6" };

    // The runs name a configuration: it wins over the saved one.
    EXPECT_EQ(ChooseMapConfig("Map B4", "Map B6", configs), "Map B6");
    EXPECT_EQ(ChooseMapConfig(k_RunningMatchConfig, "Map B6", configs), "Map B6");
    EXPECT_EQ(ChooseMapConfig("", "Map B6", configs), "Map B6");

    // Runs without a name, or on a map no configuration is named as: the saved one.
    EXPECT_EQ(ChooseMapConfig("Map B4", "", configs), "Map B4");
    EXPECT_EQ(ChooseMapConfig("Map B4", "Map M.1", configs), "Map B4");
    EXPECT_EQ(ChooseMapConfig(k_RunningMatchConfig, "", configs), "");
    EXPECT_EQ(ChooseMapConfig("", "", configs), "");
}
