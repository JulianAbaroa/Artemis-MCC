module DevTools.Workbench.TheaterPlan.System;

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import std;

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

    using Common::Engine::Type::k_NoHandle;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;
    using DevTools::Workbench::Theater::Type::k_StartWaitSeconds;

    constexpr std::string_view k_IndexExtension{ ".gidx" };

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
        if (!runsMapVariant.empty() && std::ranges::find(configs, runsMapVariant) != configs.end()) return std::string{ runsMapVariant };
        if (saved == k_RunningMatchConfig) return {};
        return std::string{ saved };
    }

    auto DecideTheater(const TheaterFacts& facts) -> TheaterDecision
    {
        if (!facts.IsPlayRequested) return { .Step = TheaterStep::Idle };

        // The runs belong to the match they were loaded on: the Play never goes on in the menus of MCC or relaunches the match by itself.
        if (facts.IsMatchEnded) return { .Action = TheaterAction::Stop, .Step = TheaterStep::Idle };

        if (!facts.IsMatchOnMap)
        {
            if (!facts.HasMapConfig) return { .Step = TheaterStep::WaitingForMatch };

            if (facts.IsMatchRunning) return { .Action = facts.IsLeaveAsked ? TheaterAction::None : TheaterAction::Leave, .Step = TheaterStep::Leaving };
            if (facts.IsLaunchPending) return { .Step = TheaterStep::Launching };

            // The lobby stays open while it counts down: another launch now would wait there and start a match by itself when this one ends.
            if (facts.SecondsSinceStart && *facts.SecondsSinceStart < k_StartWaitSeconds) return { .Step = TheaterStep::Launching };
            if (!facts.IsLobbyOpen) return { .Step = TheaterStep::WaitingForLobby };
            if (facts.LaunchTries >= k_MaxLaunchTries) return { .Step = TheaterStep::Failed, .Failure = TheaterFailure::Launch };

            return { .Action = TheaterAction::Launch, .Step = TheaterStep::Launching };
        }

        if (facts.IsRunsAsked && facts.Runs == TheaterLoadState::Failed) return { .Step = TheaterStep::Failed, .Failure = TheaterFailure::Runs };

        // The runs are asked for once the match runs, so the map variant of the game is the right one.
        if (facts.Runs == TheaterLoadState::Empty && !facts.IsRunsAsked) return { .Action = TheaterAction::LoadRuns, .Step = TheaterStep::LoadingRuns };

        // The ghosts are drawn from the start: they appear once the runs are loaded and the theater shows them.
        const TheaterStep step{ facts.Runs == TheaterLoadState::Loaded ? TheaterStep::Playing : TheaterStep::LoadingRuns };
        return { .Action = facts.IsDrawingGhosts ? TheaterAction::None : TheaterAction::DrawGhosts, .Step = step };
    }

    auto ShouldStartWithEngine(const TheaterAutoStartFacts& facts) -> bool
    {
        if (!facts.IsOptionOn || !facts.HasTraining || facts.IsPlayRequested || !facts.IsMatchRunning) return false;
        if (facts.EngineStarts == facts.HandledStart || !facts.IsGameMapKnown) return false;

        return facts.RunsMapVariant.empty() || facts.GameMapVariant.empty() || facts.RunsMapVariant == facts.GameMapVariant;
    }

    auto DecideBotHide(const TheaterBotFacts& facts) -> std::optional<ObjectHide>
    {
        if (facts.IsCaptureBusy) return std::nullopt;

        // note: Once hidden it stays hidden with no ghost in the frame, so a loop of the runs does not show it for a moment.
        const bool isTemplateReady{ facts.BipedsWithoutTemplate == 0 && (facts.GhostObjects > 0 || facts.Own.IsHidden) };
        const bool isHideWanted{ facts.IsBotLaunched && facts.IsDrawingGhosts && isTemplateReady && facts.BotBiped != k_NoHandle };

        ObjectHide wanted{};
        if (isHideWanted) wanted = ObjectHide{ .Handle = facts.BotBiped, .IsHidden = true };
        else if (facts.Own.IsHidden) wanted = ObjectHide{ .Handle = facts.Own.Handle, .IsHidden = false };
        else return std::nullopt;

        if (wanted == facts.Request) return std::nullopt;

        // note: An object another one hid stays hidden: only a hide of the theater or none is replaced.
        const bool isOthersHide{ facts.Request.IsHidden && facts.Request != facts.Own };
        if (isOthersHide) return std::nullopt;

        return wanted;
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
        case TheaterStep::LoadingRuns: return "loading the runs";
        case TheaterStep::Playing: return "playing";
        case TheaterStep::Failed: return "stopped by a failure";
        default: return "unknown";
        }
    }
}