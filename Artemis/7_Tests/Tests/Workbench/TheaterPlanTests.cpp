#include <gtest/gtest.h>

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import Engine.Match.Type;
import Blam.Layout.Game.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import DevTools.Workbench.TheaterPlan.System;
import std;

// The Theater tab of the launcher (Teatro v2, Diseno/28): the step a Play takes from what the game shows and the trainings of a runs folder.

namespace
{
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Match::Type::ConfigMap;
    using Blam::Layout::Game::Type::VariantPreset::Apply;
    using Blam::Layout::Game::Type::VariantPreset::Plan;
    using Blam::Layout::Game::Type::VariantPreset::PresetPhase;
    using Blam::Layout::Game::Type::VariantPreset::SaveBase;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterAutoStartFacts;
    using DevTools::Workbench::Theater::Type::TheaterBotFacts;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterEliteFacts;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterLaunchState;
    using DevTools::Workbench::Theater::Type::TheaterLaunchWait;
    using DevTools::Workbench::Theater::Type::TheaterLocalFacts;
    using DevTools::Workbench::Theater::Type::TheaterMapCleanup;
    using DevTools::Workbench::Theater::Type::TheaterMapFacts;
    using DevTools::Workbench::Theater::Type::TheaterMapNoteFacts;
    using DevTools::Workbench::Theater::Type::TheaterMapRequest;
    using DevTools::Workbench::Theater::Type::TheaterRound;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;
    using DevTools::Workbench::TheaterPlan::System::CanEndRound;
    using DevTools::Workbench::TheaterPlan::System::ChooseFilmConfig;
    using DevTools::Workbench::TheaterPlan::System::ChooseMapConfig;
    using DevTools::Workbench::TheaterPlan::System::DecideBotHide;
    using DevTools::Workbench::TheaterPlan::System::DecideMapChange;
    using DevTools::Workbench::TheaterPlan::System::DecideMapCleanup;
    using DevTools::Workbench::TheaterPlan::System::DecideTheater;
    using DevTools::Workbench::TheaterPlan::System::DescribeMapFailure;
    using DevTools::Workbench::TheaterPlan::System::IsRoundOfMap;
    using DevTools::Workbench::TheaterPlan::System::ListTrainings;
    using DevTools::Workbench::TheaterPlan::System::MakeElitesPreset;
    using DevTools::Workbench::TheaterPlan::System::ShouldKeepLocalOut;
    using DevTools::Workbench::TheaterPlan::System::ShouldLaunchElites;
    using DevTools::Workbench::TheaterPlan::System::StepLaunchWait;
    using DevTools::Workbench::TheaterPlan::System::ShouldStartWithEngine;

    using Common::Engine::Type::k_NoHandle;
    using Blam::Layout::Game::Type::Offset::k_VariantEngineType;
    using Blam::Layout::Game::Type::Offset::k_VariantEngineTypeMegalo;
    using Blam::Layout::Game::Type::Offset::k_VariantSpecies;
    using DevTools::Workbench::Theater::Type::k_ElitesPreset;
    using DevTools::Workbench::Theater::Type::k_MapSettleSeconds;
    using DevTools::Workbench::Theater::Type::k_MapWaitSeconds;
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

    // return: A round in play of a match with no limit of rounds.
    auto InPlay(std::int16_t index) -> TheaterRound
    {
        return TheaterRound{ .Index = index, .IsInPlay = true, .IsMatchInGame = true };
    }

    // return: The facts of a change whose map was asked for in the round 3, which was not ended yet.
    auto MapPending() -> TheaterMapFacts
    {
        return TheaterMapFacts{ .IsReleaseAsked = true, .Request = TheaterMapRequest::Pending, .IsRequestOfMap = true, .Round = InPlay(3) };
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

TEST(TheaterPlanTests, AFilmIsPlayedOnTheConfigurationOfItsMapWithTheFewestObjects)
{
    const std::vector<ConfigMap> maps{ ConfigMap{ .Config = "Map B4", .MapVariant = "Map B4", .Placements = 10 },
        ConfigMap{ .Config = "Sky full", .MapVariant = "Desert Bus: Sky Roads", .Placements = 599 },
        ConfigMap{ .Config = "Sky", .MapVariant = "Desert Bus: Sky Roads", .Placements = 448 }, ConfigMap{ .Config = "Unnamed", .Placements = 1 } };

    EXPECT_EQ(ChooseFilmConfig("Desert Bus: Sky Roads", maps), "Sky");
    EXPECT_EQ(ChooseFilmConfig("Desert Bus: Neon Tower", maps), "");
    EXPECT_EQ(ChooseFilmConfig("", maps), "");
    EXPECT_EQ(ChooseFilmConfig("Desert Bus: Sky Roads", {}), "");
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

TEST(TheaterPlanTests, TheBotOfAFilmIsHiddenOnceItsOwnModelHasATemplate)
{
    // A film with a biped of a model the bot is not of: the bot is hidden all the same, once it gave its own.
    TheaterBotFacts facts{ BotReady() };
    facts.BipedsWithoutTemplate = 1;
    facts.IsBotTemplateReady = true;
    EXPECT_EQ(DecideBotHide(facts), (ObjectHide{ .Handle = 0xE2000040, .IsHidden = true }));

    // Until then it is seen, even when the film lacks nothing.
    facts.BipedsWithoutTemplate = 0;
    facts.IsBotTemplateReady = false;
    EXPECT_FALSE(DecideBotHide(facts).has_value());
}

TEST(TheaterPlanTests, TheMatchOfALaunchIsTheNextStartUnlessItTakesTooLong)
{
    const std::chrono::steady_clock::time_point pending{ std::chrono::seconds{ 100 } };
    const TheaterLaunchWait wait{ .EngineStarts = 3, .LastPending = pending };
    const auto after{ [pending](double seconds) { return pending + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>{ seconds }); } };

    EXPECT_EQ(StepLaunchWait(wait, 3, after(k_StartWaitSeconds - 1.0)), TheaterLaunchState::Waiting);
    EXPECT_EQ(StepLaunchWait(wait, 4, after(k_StartWaitSeconds - 1.0)), TheaterLaunchState::Started);

    // MCC refused it: a match the user starts later is not the one of the theater.
    EXPECT_EQ(StepLaunchWait(wait, 3, after(k_StartWaitSeconds)), TheaterLaunchState::Expired);
}

TEST(TheaterPlanTests, TheLocalPlayerIsKeptOutOfTheMatchThePlayLaunchedUntilItEnds)
{
    // From the launch, before the match runs, so he does not spawn even once.
    EXPECT_TRUE(ShouldKeepLocalOut(TheaterLocalFacts{ .IsOptionOn = true, .IsLaunchAwaited = true }));

    // While that match runs, with the Play or after Stop, and not in the next one.
    TheaterLocalFacts facts{ .IsOptionOn = true, .LaunchedStart = 4, .RunningStart = 4 };
    EXPECT_TRUE(ShouldKeepLocalOut(facts));
    facts.RunningStart = 5;
    EXPECT_FALSE(ShouldKeepLocalOut(facts));
    facts.RunningStart = 0;
    EXPECT_FALSE(ShouldKeepLocalOut(facts));

    // Never with the option off, nor in a match the user started.
    EXPECT_FALSE(ShouldKeepLocalOut(TheaterLocalFacts{ .IsLaunchAwaited = true, .LaunchedStart = 4, .RunningStart = 4 }));
    EXPECT_FALSE(ShouldKeepLocalOut(TheaterLocalFacts{ .IsOptionOn = true, .RunningStart = 4 }));
}

TEST(TheaterPlanTests, AFilmIsLaunchedWithElitesOnceWhenTheirModelIsMissing)
{
    const TheaterEliteFacts missing{ .IsFilm = true, .IsMegalo = true, .IsBipedMissing = true };
    EXPECT_TRUE(ShouldLaunchElites(missing));

    // With Spartans saved and no Elite yet, the first launch already has them.
    const TheaterEliteFacts unseen{ .IsFilm = true, .IsMegalo = true, .HasSpartan = true };
    EXPECT_TRUE(ShouldLaunchElites(unseen));

    // Not with an Elite saved, nor with nothing saved: the first model to take is the one of a Spartan.
    TheaterEliteFacts other{ unseen };
    other.HasElite = true;
    EXPECT_FALSE(ShouldLaunchElites(other));
    EXPECT_FALSE(ShouldLaunchElites(TheaterEliteFacts{ .IsFilm = true, .IsMegalo = true }));

    // Once for a configuration, never for a training, and only where the variant has a species: anything else would refuse the whole setup.
    other = missing;
    other.IsTried = true;
    EXPECT_FALSE(ShouldLaunchElites(other));
    other = missing;
    other.IsFilm = false;
    EXPECT_FALSE(ShouldLaunchElites(other));
    other = missing;
    other.IsMegalo = false;
    EXPECT_FALSE(ShouldLaunchElites(other));
}

TEST(TheaterPlanTests, ThePresetOfTheElitesWritesOnlyTheSpecies)
{
    const auto pick{ MakeElitesPreset() };
    EXPECT_EQ(pick.Name, k_ElitesPreset);
    ASSERT_NE(pick.Preset, nullptr);
    ASSERT_NE(pick.Catalog, nullptr);
    EXPECT_EQ(pick.Preset->Name, pick.Name);

    // The bits of the byte that are not of the species stay.
    std::vector<std::uint8_t> variant(0x10000, 0xF9);
    const std::uint32_t megalo{ k_VariantEngineTypeMegalo };
    std::memcpy(variant.data() + k_VariantEngineType, &megalo, sizeof(megalo));
    const std::vector<std::uint8_t> before{ variant };

    const auto base{ SaveBase(*pick.Catalog, variant) };
    ASSERT_TRUE(base.has_value());
    const auto writes{ Plan(*pick.Catalog, *base, pick.Preset.get(), variant, PresetPhase::Load) };
    ASSERT_TRUE(writes.has_value());
    ASSERT_TRUE(Apply(variant, *writes));
    EXPECT_EQ(variant[k_VariantSpecies], 0xFA);

    variant[k_VariantSpecies] = before[k_VariantSpecies];
    EXPECT_EQ(variant, before);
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

TEST(TheaterPlanTests, ARoundIsEndedOnlyWhenTheMatchGoesOn)
{
    // No limit of rounds, up to the ceiling of the engine.
    EXPECT_TRUE(CanEndRound(InPlay(0)));
    EXPECT_TRUE(CanEndRound(InPlay(1021)));
    EXPECT_FALSE(CanEndRound(InPlay(1022)));

    // The engine halves the limit (rounded up) when a team is empty: 6 and 5 leave 3 rounds, 2 and 1 leave one.
    const auto limited = [](std::int16_t index, std::uint8_t limit)
    {
        TheaterRound round{ InPlay(index) };
        round.RoundLimit = limit;
        return CanEndRound(round);
    };
    EXPECT_TRUE(limited(1, 6));
    EXPECT_FALSE(limited(2, 6));
    EXPECT_TRUE(limited(1, 5));
    EXPECT_FALSE(limited(2, 5));
    EXPECT_FALSE(limited(0, 2));
    EXPECT_FALSE(limited(0, 1));

    TheaterRound round{ InPlay(0) };
    round.RoundsToWin = 1;
    EXPECT_FALSE(CanEndRound(round));
    round = InPlay(0);
    round.IsInPlay = false;
    EXPECT_FALSE(CanEndRound(round));
    round = InPlay(0);
    round.IsMatchInGame = false;
    EXPECT_FALSE(CanEndRound(round));
}

TEST(TheaterPlanTests, TheRoundOfTheMapIsALaterOneInPlay)
{
    EXPECT_TRUE(IsRoundOfMap(std::nullopt, std::nullopt));
    EXPECT_FALSE(IsRoundOfMap(std::int16_t{ 3 }, std::nullopt));
    // The last tick may still show the old round in play.
    EXPECT_FALSE(IsRoundOfMap(std::int16_t{ 3 }, InPlay(3)));
    TheaterRound between{ InPlay(4) };
    between.IsInPlay = false;
    EXPECT_FALSE(IsRoundOfMap(std::int16_t{ 3 }, between));
    EXPECT_TRUE(IsRoundOfMap(std::int16_t{ 3 }, InPlay(4)));
}

TEST(TheaterPlanTests, AMapChangesStepByStep)
{
    TheaterMapFacts facts{ .Runs = TheaterLoadState::Loaded, .Round = InPlay(3) };
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Action = TheaterAction::ReleaseRuns, .Step = TheaterStep::ReleasingRuns }));

    // The map is not asked for before the runs are gone.
    facts.IsReleaseAsked = true;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::ReleasingRuns }));

    facts.Runs = TheaterLoadState::Empty;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Action = TheaterAction::RequestMap, .Step = TheaterStep::RequestingMap }));

    // The round is ended once.
    facts.Request = TheaterMapRequest::Pending;
    facts.IsRequestOfMap = true;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Action = TheaterAction::EndRound, .Step = TheaterStep::EndingRound }));
    facts.EndedRound = 3;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::EndingRound }));

    // Applied, but the old round still shows as in play, then the break: nothing is loaded.
    facts.Request = TheaterMapRequest::Applied;
    facts.IsMapActive = true;
    facts.MapRound = 3;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMap }));
    facts.Round = TheaterRound{ .Index = 4, .IsMatchInGame = true };
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMap }));

    facts.Round = InPlay(4);
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Action = TheaterAction::FinishMap, .Step = TheaterStep::LoadingRuns }));
}

TEST(TheaterPlanTests, ARoundThatEndedByItselfIsNotEndedAgain)
{
    TheaterMapFacts facts{ MapPending() };
    facts.Round->IsInPlay = false;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::EndingRound }));

    // In a break the map is not asked for: it could be too late for the next round.
    facts.Request = TheaterMapRequest::None;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::RequestingMap }));
    facts.Round.reset();
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::RequestingMap }));
}

TEST(TheaterPlanTests, TheLastRoundIsNotEnded)
{
    const TheaterDecision failed{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::MapRound };

    TheaterMapFacts facts{ MapPending() };
    facts.Round->RoundLimit = 8;
    EXPECT_EQ(DecideMapChange(facts), failed);
    facts.Request = TheaterMapRequest::None;
    EXPECT_EQ(DecideMapChange(facts), failed);
}

TEST(TheaterPlanTests, AMapThatDoesNotArriveFails)
{
    const TheaterDecision late{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::MapTimeout };

    // Every step that waits, just before and at the limit.
    TheaterMapFacts releasing{ .IsReleaseAsked = true, .Runs = TheaterLoadState::Loading, .Round = InPlay(3) };
    TheaterMapFacts ending{ MapPending() };
    ending.EndedRound = 3;
    TheaterMapFacts waiting{ MapPending() };
    waiting.Request = TheaterMapRequest::Applied;
    waiting.IsMapActive = true;
    waiting.MapRound = 3;
    TheaterMapFacts withdrawing{ MapPending() };
    withdrawing.IsRequestOfMap = false;

    for (TheaterMapFacts facts : { releasing, ending, waiting, withdrawing })
    {
        facts.WaitSeconds = k_MapWaitSeconds - 0.1;
        EXPECT_EQ(DecideMapChange(facts).Failure, TheaterFailure::None);
        facts.WaitSeconds = k_MapWaitSeconds;
        EXPECT_EQ(DecideMapChange(facts), late);
    }

    // A map that arrived is taken, however late, and a failure stays until it is asked again.
    waiting.WaitSeconds = k_MapWaitSeconds;
    waiting.Round = InPlay(4);
    EXPECT_EQ(DecideMapChange(waiting).Action, TheaterAction::FinishMap);
    waiting.Failure = TheaterFailure::MapTimeout;
    EXPECT_EQ(DecideMapChange(waiting), late);
}

TEST(TheaterPlanTests, AMapTheEngineRefusesOrAnotherSetupReplacesFails)
{
    TheaterMapFacts facts{ MapPending() };
    facts.Request = TheaterMapRequest::Rejected;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::MapRejected }));

    facts.Request = TheaterMapRequest::Replaced;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::MapReplaced }));
    // Applied, and another one changed the map right after.
    facts.Request = TheaterMapRequest::Applied;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::MapReplaced }));
}

TEST(TheaterPlanTests, TheLastMapChosenWins)
{
    // Still waiting: the request of the first map is taken back, then the new one is asked for.
    TheaterMapFacts facts{ MapPending() };
    facts.IsRequestOfMap = false;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Action = TheaterAction::WithdrawMap, .Step = TheaterStep::RequestingMap }));
    facts.Request = TheaterMapRequest::None;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::RequestMap);

    // Already applied: the new one waits for the round of the first map, and that round is ended too.
    facts.Request = TheaterMapRequest::Applied;
    facts.MapRound = 3;
    facts.EndedRound = 3;
    facts.Round->IsInPlay = false;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::RequestingMap }));
    facts.Round = InPlay(4);
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::RequestMap);
    facts.Request = TheaterMapRequest::Pending;
    facts.IsRequestOfMap = true;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::EndRound);

    // A refusal of the first map says nothing of the new one.
    facts.Request = TheaterMapRequest::Rejected;
    facts.IsRequestOfMap = false;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::RequestMap);
}

TEST(TheaterPlanTests, AMapAppliedInThisFrameWaitsForItsRound)
{
    // The engine applied it after the note was read: the round of an earlier change, or none, says nothing.
    TheaterMapFacts facts{ MapPending() };
    facts.Request = TheaterMapRequest::Applied;
    facts.IsMapActive = true;
    facts.IsMapNoted = false;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMap }));
    facts.MapRound = 1;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMap }));

    // Noted: the old round that still shows is not ended again, and another map is not asked for over it.
    facts.IsMapNoted = true;
    facts.MapRound = 3;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMap }));
    facts.IsMapActive = false;
    facts.IsRequestOfMap = false;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::RequestingMap }));
}

TEST(TheaterPlanTests, ARoundThatGoesOnAfterTheMapChangedIsEnded)
{
    // Try again with the map active and the round it was noted in still in play: it is ended once, when it cannot be a late tick any more.
    TheaterMapFacts facts{ .IsReleaseAsked = true, .IsMapActive = true, .MapRound = 3, .Round = InPlay(3), .WaitSeconds = k_MapSettleSeconds };
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Action = TheaterAction::EndRound, .Step = TheaterStep::WaitingForMap }));
    facts.EndedRound = 3;
    EXPECT_EQ(DecideMapChange(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMap }));

    // Never the last round, nor one another one rules.
    facts.EndedRound.reset();
    facts.IsRuled = true;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::None);
    facts.IsRuled = false;
    facts.Round->RoundLimit = 8;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::None);
}

TEST(TheaterPlanTests, GoingBackToTheMapOfTheMatchCancelsTheChange)
{
    // The request is taken back before the runs of the map load again, with no round ended.
    TheaterMapFacts facts{ MapPending() };
    facts.IsRequestOfMap = false;
    facts.IsMapActive = true;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::WithdrawMap);
    facts.Request = TheaterMapRequest::None;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::FinishMap);
}

TEST(TheaterPlanTests, AMatchAnotherOneRulesIsLeftAlone)
{
    const TheaterDecision ruled{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::MapRuled };

    TheaterMapFacts facts{ MapPending() };
    facts.IsRuled = true;
    EXPECT_EQ(DecideMapChange(facts), ruled);
    facts.Request = TheaterMapRequest::None;
    EXPECT_EQ(DecideMapChange(facts), ruled);

    // Once the map is in, nothing more is asked of the match and its runs load.
    facts.Request = TheaterMapRequest::Applied;
    facts.IsMapActive = true;
    facts.MapRound = 2;
    EXPECT_EQ(DecideMapChange(facts).Action, TheaterAction::FinishMap);

    // The setup of another one that waits is not replaced.
    TheaterMapFacts busy{ .IsReleaseAsked = true, .Round = InPlay(3), .IsOthersPending = true };
    EXPECT_EQ(DecideMapChange(busy), (TheaterDecision{ .Step = TheaterStep::Failed, .Failure = TheaterFailure::MapBusy }));
}

TEST(TheaterPlanTests, EveryFailureOfTheMapHasItsReason)
{
    for (const TheaterFailure failure : { TheaterFailure::MapRound, TheaterFailure::MapRuled, TheaterFailure::MapBusy, TheaterFailure::MapRejected,
        TheaterFailure::MapReplaced, TheaterFailure::MapTimeout })
    {
        EXPECT_FALSE(DescribeMapFailure(failure).empty());
    }

    EXPECT_TRUE(DescribeMapFailure(TheaterFailure::Runs).empty());
}

TEST(TheaterPlanTests, APlayThatStartsInTheBreakOfAChangeWaitsForTheMap)
{
    TheaterFacts facts{ OnMap() };
    facts.IsRunsAsked = false;
    facts.Runs = TheaterLoadState::Empty;
    facts.IsMapReady = false;
    EXPECT_EQ(DecideTheater(facts), (TheaterDecision{ .Step = TheaterStep::WaitingForMap }));
    facts.IsMapReady = true;
    EXPECT_EQ(DecideTheater(facts).Action, TheaterAction::LoadRuns);
}

TEST(TheaterPlanTests, TheMapOfTheTheaterIsLetGoWithItsMatch)
{
    EXPECT_EQ(DecideMapCleanup(TheaterMapNoteFacts{}), TheaterMapCleanup{});
    EXPECT_EQ(DecideMapCleanup(TheaterMapNoteFacts{ .IsMatchEnded = true, .IsOwnActive = true }), TheaterMapCleanup{});

    // The match runs, with the Play, after Stop or with a client that took the match: the map stays.
    TheaterMapNoteFacts facts{ .HasNote = true, .IsOwnActive = true };
    EXPECT_EQ(DecideMapCleanup(facts), TheaterMapCleanup{});
    facts.IsChanging = true;
    EXPECT_EQ(DecideMapCleanup(facts), TheaterMapCleanup{});

    // The match ended, whoever ended it and with a change under way or not.
    facts.IsMatchEnded = true;
    EXPECT_EQ(DecideMapCleanup(facts), (TheaterMapCleanup{ .IsRelease = true, .IsForget = true }));
    facts.IsChanging = false;
    EXPECT_EQ(DecideMapCleanup(facts), (TheaterMapCleanup{ .IsRelease = true, .IsForget = true }));

    // Another one put its own map.
    facts.IsOwnActive = false;
    EXPECT_EQ(DecideMapCleanup(facts), (TheaterMapCleanup{ .IsForget = true }));
}

TEST(TheaterPlanTests, AMapRequestNobodyWantsIsTakenBack)
{
    TheaterMapNoteFacts facts{ .HasNote = true, .IsOwnPending = true, .IsChanging = true };
    EXPECT_EQ(DecideMapCleanup(facts), TheaterMapCleanup{});

    // Stop, or a change that failed.
    facts.IsChanging = false;
    EXPECT_EQ(DecideMapCleanup(facts), (TheaterMapCleanup{ .IsWithdraw = true }));

    // The match ended with the request waiting: the next start would take it. The map of an earlier change goes too.
    facts.IsChanging = true;
    facts.IsMatchEnded = true;
    facts.IsOwnActive = true;
    EXPECT_EQ(DecideMapCleanup(facts), (TheaterMapCleanup{ .IsWithdraw = true, .IsRelease = true, .IsForget = true }));
}

TEST(TheaterPlanTests, TheBotStaysHiddenBetweenTwoRounds)
{
    const ObjectHide hidden{ .Handle = 0xE2000040, .IsHidden = true };
    TheaterBotFacts facts{ BotReady() };
    facts.Request = hidden;
    facts.Own = hidden;

    // The runs were let go and the bot has no biped: the hide stays, and the biped of the new round is hidden at once.
    facts.GhostObjects = 0;
    facts.BotBiped = k_NoHandle;
    EXPECT_FALSE(DecideBotHide(facts).has_value());
    facts.BotBiped = 0xE3000050;
    EXPECT_EQ(DecideBotHide(facts), (ObjectHide{ .Handle = 0xE3000050, .IsHidden = true }));

    // The Play ends in the break: it is shown.
    facts.BotBiped = k_NoHandle;
    facts.IsBotLaunched = false;
    EXPECT_EQ(DecideBotHide(facts), (ObjectHide{ .Handle = 0xE2000040, .IsHidden = false }));
}

TEST(TheaterPlanTests, TheHideOfAMatchThatEndedDoesNotHideTheNextBot)
{
    // The engine cleared the request with the match: the bot of the next launch waits for the templates of its own ghosts.
    TheaterBotFacts facts{ BotReady() };
    facts.Own = ObjectHide{ .Handle = 0xE2000040, .IsHidden = true };
    facts.BotBiped = 0xE3000050;
    facts.GhostObjects = 0;
    EXPECT_FALSE(DecideBotHide(facts).has_value());
    facts.GhostObjects = 6;
    EXPECT_EQ(DecideBotHide(facts), (ObjectHide{ .Handle = 0xE3000050, .IsHidden = true }));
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