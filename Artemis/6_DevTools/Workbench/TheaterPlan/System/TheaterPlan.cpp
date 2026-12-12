module DevTools.Workbench.TheaterPlan.System;

import Common.Engine.Type;
import Perception.Players.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import std;

namespace
{
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Workbench::Theater::Type::TheaterAction;
    using DevTools::Workbench::Theater::Type::TheaterDecision;
    using DevTools::Workbench::Theater::Type::TheaterFacts;
    using DevTools::Workbench::Theater::Type::TheaterFailure;
    using DevTools::Workbench::Theater::Type::TheaterStep;
    using DevTools::Workbench::Theater::Type::TheaterTraining;

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Workbench::Theater::Type::k_MaxCaptureTries;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;

    constexpr std::string_view k_IndexExtension{ ".gidx" };

    // return: Whether a player can give the recipe: alive and not the local player 0.
    auto IsRecipeSource(const Player& player) -> bool
    {
        const bool isLocalZero{ player.LocalIndex.has_value() && *player.LocalIndex == 0 };
        return player.IsAlive() && !isLocalZero && player.BipedHandle != k_NoHandle;
    }

    // return: The index of a training folder: <folder>/<name>.gidx, else the first .gidx by name, else empty.
    auto FindIndex(const std::filesystem::path& folder) -> std::filesystem::path
    {
        const std::filesystem::path named{ folder / (folder.filename().string() + std::string{ k_IndexExtension }) };
        std::error_code error{};
        if (std::filesystem::is_regular_file(named, error)) return named;

        std::vector<std::filesystem::path> found{};
        for (std::filesystem::directory_iterator it{ folder, error }, end{}; !error && it != end; it.increment(error))
        {
            if (it->is_regular_file(error) && it->path().extension() == k_IndexExtension) found.push_back(it->path());
        }

        if (found.empty()) return {};

        std::ranges::sort(found);
        return found.front();
    }
}

namespace DevTools::Workbench::TheaterPlan::System
{
    auto ListTrainings(const std::filesystem::path& runsFolder) -> std::vector<TheaterTraining>
    {
        std::vector<TheaterTraining> trainings{};
        if (runsFolder.empty()) return trainings;

        try
        {
            std::error_code error{};
            for (std::filesystem::directory_iterator it{ runsFolder, error }, end{}; !error && it != end; it.increment(error))
            {
                if (!it->is_directory(error)) continue;

                std::filesystem::path index{ FindIndex(it->path()) };
                if (!index.empty()) trainings.push_back(TheaterTraining{ .Name = it->path().filename().string(), .IndexPath = std::move(index) });
            }
        }
        catch (...)
        {
            // note: A name that cannot be converted to the narrow string ends the listing with what was read.
        }

        std::ranges::sort(trainings, {}, &TheaterTraining::Name);
        return trainings;
    }

    auto ChooseMapConfig(std::string_view saved, std::string_view runsMapVariant, std::span<const std::string> configs) -> std::string
    {
        if (saved == k_RunningMatchConfig) return {};
        if (!saved.empty()) return std::string{ saved };
        if (!runsMapVariant.empty() && std::ranges::find(configs, runsMapVariant) != configs.end()) return std::string{ runsMapVariant };
        return {};
    }

    auto DecideTheater(const TheaterFacts& facts) -> TheaterDecision
    {
        if (!facts.IsPlayRequested) return { .Step = TheaterStep::Idle };

        if (!facts.IsMatchOnMap)
        {
            if (!facts.HasMapConfig) return { .Step = TheaterStep::WaitingForMatch };

            if (facts.IsMatchRunning) return { .Action = facts.IsLeaveAsked ? TheaterAction::None : TheaterAction::Leave, .Step = TheaterStep::Leaving };
            if (facts.IsLaunchPending) return { .Step = TheaterStep::Launching };
            if (!facts.IsLobbyOpen) return { .Step = TheaterStep::WaitingForLobby };
            if (facts.LaunchTries >= k_MaxLaunchTries) return { .Step = TheaterStep::Failed, .Failure = TheaterFailure::Launch };

            return { .Action = TheaterAction::Launch, .Step = TheaterStep::Launching };
        }

        if (facts.IsRunsAsked && facts.Runs == TheaterLoadState::Failed) return { .Step = TheaterStep::Failed, .Failure = TheaterFailure::Runs };

        // The runs load on their own thread while the recipe is captured. They are asked for once the match runs, so the map variant of the game is the right one.
        if (facts.Runs == TheaterLoadState::Empty && !facts.IsRunsAsked) return { .Action = TheaterAction::LoadRuns, .Step = TheaterStep::CapturingRecipe };

        if (!facts.HasRecipe)
        {
            if (facts.IsCaptureRunning || !facts.IsCaptureDue) return { .Step = TheaterStep::CapturingRecipe };
            if (facts.CaptureFailures >= k_MaxCaptureTries) return { .Step = TheaterStep::Failed, .Failure = TheaterFailure::Recipe };
            if (!facts.HasTarget) return { .Step = TheaterStep::WaitingForBot };

            return { .Action = TheaterAction::CaptureRecipe, .Step = TheaterStep::CapturingRecipe };
        }

        if (facts.IsCaptureRunning) return { .Step = TheaterStep::AddingFlag };

        if (!facts.IsFlagTried) return { .Action = facts.HasFlag ? TheaterAction::AddFlag : TheaterAction::SkipFlag, .Step = TheaterStep::AddingFlag };

        if (!facts.IsEmitting) return { .Action = TheaterAction::StartEmission, .Step = TheaterStep::Playing };

        return { .Step = TheaterStep::Playing };
    }

    auto ChooseRecipeTarget(const Players& players, std::uint32_t observed) -> std::uint32_t
    {
        if (observed != k_NoHandle)
        {
            for (const Player& player : players.Rows)
            {
                if (player.Handle == observed && IsRecipeSource(player)) return player.BipedHandle;
            }
        }

        for (const Player& player : players.Rows)
        {
            if (IsRecipeSource(player)) return player.BipedHandle;
        }

        return k_NoHandle;
    }

    auto DescribeTheaterStep(TheaterStep step) -> std::string_view
    {
        switch (step)
        {
        case TheaterStep::Idle: return "stopped";
        case TheaterStep::Leaving: return "leaving the match that runs";
        case TheaterStep::WaitingForLobby: return "waiting for the custom games lobby";
        case TheaterStep::Launching: return "launching the match of the training";
        case TheaterStep::WaitingForMatch: return "start a match (no configuration is chosen)";
        case TheaterStep::WaitingForBot: return "waiting for a bot alive";
        case TheaterStep::CapturingRecipe: return "capturing the recipe from a bot";
        case TheaterStep::AddingFlag: return "adding the flag pole to the recipe";
        case TheaterStep::Playing: return "playing";
        case TheaterStep::Failed: return "stopped by a failure";
        default: return "unknown";
        }
    }
}