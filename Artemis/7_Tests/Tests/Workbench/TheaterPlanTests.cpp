#include <gtest/gtest.h>

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import DevTools.Workbench.TheaterPlan.System;
import std;

// The Theater tab of the launcher (Teatro v2, Diseno/28): the step a Play takes from what the game shows and the trainings of a runs folder.

namespace
{
    using Engine::Base::Puppet::Type::ObjectHide;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterAutoStartFacts;
    using DevTools::Workbench::Theater::Type::TheaterBotFacts;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::DecideBotHide;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;
    using DevTools::Workbench::TheaterPlan::System::ShouldStartWithEngine;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;
    using DevTools::Workbench::Theater::Type::k_StartWaitSeconds;

    // return: The facts of a Play on the map of the training, with the runs asked for and nothing else done yet.
    auto OnMap() -> TheaterFacts
    {
        return TheaterFacts{ .IsPlayRequested = true, .HasMapConfig = true, .IsMatchRunning = true, .IsMatchOnMap = true, .Runs = TheaterLoadState::Loading,
            .IsRunsAsked = true };
    }

    // return: The facts of a Play that launched its match with the bot, whose ghosts are drawn and whose bipeds have their template, with no hide asked.
    auto BotReady() -> TheaterBotFacts
    {
        return TheaterBotFacts{ .IsBotLaunched = true, .IsDrawingGhosts = true, .GhostObjects = 6, .BipedsWithoutTemplate = 0, .BotBiped = 0xE2000040 };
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

TEST(TheaterPlanTests, TheLobbyThatCountsDownIsNotLaunchedAgain)
{
    // START was pressed: MCC took the launch, and the lobby is still open until the match loads.
    TheaterFacts facts{ OffMap() };
    facts.IsMatchRunning = false;
    facts.IsLobbyOpen = true;
    facts.LaunchTries = 1;
    facts.SecondsSinceStart = 0.0;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Launching }));

    facts.SecondsSinceStart = k_StartWaitSeconds - 0.1;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Launching }));

    // The last try has the same time before it fails.
    facts.LaunchTries = k_MaxLaunchTries;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Launching }));
}

TEST(TheaterPlanTests, AStartMccRefusedIsTriedAgainAndThenFails)
{
    TheaterFacts facts{ OffMap() };
    facts.IsMatchRunning = false;
    facts.IsLobbyOpen = true;
    facts.LaunchTries = 1;
    facts.SecondsSinceStart = k_StartWaitSeconds;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Action = TheaterAction::Launch, .Step = TheaterStep::Launching }));

    facts.LaunchTries = k_MaxLaunchTries;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::Launch }));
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


TEST(TheaterPlanTests, TheBotOfTheLaunchIsHiddenOnceTheGhostBipedsHaveTheirTemplate)
{
    // Ready: its biped is hidden, and once asked nothing more is asked.
    const ObjectHide hidden{ .Handle = 0xE2000040, .IsHidden = true };
    EXPECT_EQ(DecideBotHide(BotReady()), hidden);
    TheaterBotFacts asked{ BotReady() };
    asked.Request = hidden;
    asked.Own = hidden;
    EXPECT_FALSE(DecideBotHide(asked).has_value());

    // It waits while a ghost biped has no template, while no ghost was drawn yet, and without a bot, a launch of its own or ghosts.
    TheaterBotFacts waiting{ BotReady() };
    waiting.BipedsWithoutTemplate = 2;
    EXPECT_FALSE(DecideBotHide(waiting).has_value());
    waiting = BotReady();
    waiting.GhostObjects = 0;
    EXPECT_FALSE(DecideBotHide(waiting).has_value());
    waiting = BotReady();
    waiting.BotBiped = k_NoHandle;
    EXPECT_FALSE(DecideBotHide(waiting).has_value());
    waiting = BotReady();
    waiting.IsBotLaunched = false;
    EXPECT_FALSE(DecideBotHide(waiting).has_value());
    waiting = BotReady();
    waiting.IsDrawingGhosts = false;
    EXPECT_FALSE(DecideBotHide(waiting).has_value());

    // Hidden, it stays hidden with no ghost in the frame, and a new biped after a respawn is hidden in its place.
    asked.GhostObjects = 0;
    EXPECT_FALSE(DecideBotHide(asked).has_value());
    asked.BotBiped = 0xE3000050;
    EXPECT_EQ(DecideBotHide(asked), (ObjectHide{ .Handle = 0xE3000050, .IsHidden = true }));
}

TEST(TheaterPlanTests, TheBotIsShownAgainWhenAGhostBipedLacksItsTemplateOrThePlayEnds)
{
    const ObjectHide hidden{ .Handle = 0xE2000040, .IsHidden = true };
    const ObjectHide shown{ .Handle = 0xE2000040, .IsHidden = false };

    TheaterBotFacts retaken{ BotReady() };
    retaken.Request = hidden;
    retaken.Own = hidden;
    retaken.BipedsWithoutTemplate = 1;
    EXPECT_EQ(DecideBotHide(retaken), shown);

    TheaterBotFacts ended{ retaken };
    ended.BipedsWithoutTemplate = 0;
    ended.IsBotLaunched = false;
    EXPECT_EQ(DecideBotHide(ended), shown);

    // Shown, nothing more is asked.
    ended.Request = shown;
    ended.Own = shown;
    EXPECT_FALSE(DecideBotHide(ended).has_value());
}

TEST(TheaterPlanTests, TheHideOfADrawCaptureIsLeftAlone)
{
    // While a capture works nothing is asked, and an object another one hid stays hidden.
    TheaterBotFacts capture{ BotReady() };
    capture.IsCaptureBusy = true;
    EXPECT_FALSE(DecideBotHide(capture).has_value());

    TheaterBotFacts others{ BotReady() };
    others.Request = ObjectHide{ .Handle = 0xE4000060, .IsHidden = true };
    EXPECT_FALSE(DecideBotHide(others).has_value());

    // Once the capture showed its object again the bot is hidden.
    others.Request.IsHidden = false;
    EXPECT_EQ(DecideBotHide(others), (ObjectHide{ .Handle = 0xE2000040, .IsHidden = true }));
}