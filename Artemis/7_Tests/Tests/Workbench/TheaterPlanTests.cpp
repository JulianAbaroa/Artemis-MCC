#include <gtest/gtest.h>

import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import DevTools.Workbench.TheaterPlan.System;
import std;

// The Theater tab of the launcher (Teatro v2, Diseno/28): the step a Play takes from what the game shows and the trainings of a runs folder.

namespace
{
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterAutoStartFacts;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;
    using DevTools::Workbench::TheaterPlan::System::ShouldStartWithEngine;

    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;

    // return: The facts of a Play on the map of the training, with the runs asked for and nothing else done yet.
    auto OnMap() -> TheaterFacts
    {
        return TheaterFacts{ .IsPlayRequested = true, .HasMapConfig = true, .IsMatchRunning = true, .IsMatchOnMap = true, .Runs = TheaterLoadState::Loading,
            .IsRunsAsked = true };
    }

    // return: The facts of a Play while another match runs.
    auto OffMap() -> TheaterFacts
    {
        return TheaterFacts{ .IsPlayRequested = true, .HasMapConfig = true, .IsMatchRunning = true };
    }

    // return: The facts of a match that just started on the map of the runs, with Start when game engine starts on and nothing handled yet.
    auto MatchStarted() -> TheaterAutoStartFacts
    {
        return TheaterAutoStartFacts{ .IsOptionOn = true, .HasTraining = true, .IsMatchRunning = true, .EngineStarts = 5, .HandledStart = 4, .IsGameMapKnown = true,
            .RunsMapVariant = "Map B6", .GameMapVariant = "Map B6" };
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
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::LoadRuns, .Step = TheaterStep::LoadingRuns }));

    facts.IsRunsAsked = true;
    EXPECT_EQ(DecideTheater(facts).Action, TheaterAction::DrawGhosts);

    facts.Runs = TheaterLoadState::Failed;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::Runs }));
}

TEST(TheaterPlanTests, TheGhostsAreTurnedOnOnceAndPlayOnceTheRunsAreLoaded)
{
    TheaterFacts facts{ OnMap() };
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::DrawGhosts, .Step = TheaterStep::LoadingRuns }));

    facts.IsDrawingGhosts = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::LoadingRuns }));

    facts.Runs = TheaterLoadState::Loaded;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Playing }));

    facts.IsDrawingGhosts = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::DrawGhosts, .Step = TheaterStep::Playing }));
}

TEST(TheaterPlanTests, APlayStopsWhenItsMatchEnds)
{
    TheaterFacts facts{ OnMap() };
    facts.Runs = TheaterLoadState::Loaded;
    facts.IsDrawingGhosts = true;
    facts.IsMatchEnded = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::Stop, .Step = TheaterStep::Idle }));

    // Also after a failure, and never by relaunching the match of the training from the lobby.
    facts.Runs = TheaterLoadState::Failed;
    facts.IsMatchRunning = false;
    facts.IsMatchOnMap = false;
    facts.IsLobbyOpen = true;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::Stop, .Step = TheaterStep::Idle }));
}

TEST(TheaterPlanTests, APlayStartsWithAMatchOnTheMapOfTheRuns)
{
    EXPECT_TRUE(ShouldStartWithEngine(MatchStarted()));

    // Runs recorded without the name, or a match whose map has none: any map.
    TheaterAutoStartFacts facts{ MatchStarted() };
    facts.RunsMapVariant = "";
    facts.GameMapVariant = "Map B4";
    EXPECT_TRUE(ShouldStartWithEngine(facts));

    facts = MatchStarted();
    facts.GameMapVariant = "";
    EXPECT_TRUE(ShouldStartWithEngine(facts));

    facts = MatchStarted();
    facts.GameMapVariant = "Map B4";
    EXPECT_FALSE(ShouldStartWithEngine(facts));
}

TEST(TheaterPlanTests, APlayDoesNotStartByItselfWithoutTheOptionAMatchOrAFreshMap)
{
    TheaterAutoStartFacts facts{ MatchStarted() };
    facts.IsOptionOn = false;
    EXPECT_FALSE(ShouldStartWithEngine(facts));

    facts = MatchStarted();
    facts.HasTraining = false;
    EXPECT_FALSE(ShouldStartWithEngine(facts));

    facts = MatchStarted();
    facts.IsPlayRequested = true;
    EXPECT_FALSE(ShouldStartWithEngine(facts));

    facts = MatchStarted();
    facts.IsMatchRunning = false;
    EXPECT_FALSE(ShouldStartWithEngine(facts));

    // The map name of the Viewer is still the one of the last match.
    facts = MatchStarted();
    facts.IsGameMapKnown = false;
    EXPECT_FALSE(ShouldStartWithEngine(facts));
}

TEST(TheaterPlanTests, AStoppedMatchDoesNotStartAgainButTheNextOneDoes)
{
    TheaterAutoStartFacts facts{ MatchStarted() };
    facts.HandledStart = facts.EngineStarts;
    EXPECT_FALSE(ShouldStartWithEngine(facts));

    ++facts.EngineStarts;
    EXPECT_TRUE(ShouldStartWithEngine(facts));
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
