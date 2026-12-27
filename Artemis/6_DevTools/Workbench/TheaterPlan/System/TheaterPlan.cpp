module DevTools.Workbench.TheaterPlan.System;

import Common.Engine.Type;
import Engine.Base.Preset.Type;
import Engine.Base.Puppet.Type;
import Engine.Match.Type;
import Blam.Layout.Game.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import std;

namespace
{
    using Engine::Base::Preset::Type::PresetPick;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Match::Type::ConfigMap;
    using Blam::Layout::Game::Type::VariantPreset::CompiledPreset;
    using Blam::Layout::Game::Type::VariantPreset::PresetCatalog;
    using Blam::Layout::Game::Type::VariantPreset::PresetField;
    using Blam::Layout::Game::Type::VariantPreset::PresetWhen;
    using Blam::Layout::Game::Type::VariantPreset::PresetWrite;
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

    using Common::Engine::Type::k_NoHandle;
    using Blam::Layout::Game::Type::Offset::k_VariantSpecies;
    using Blam::Layout::Game::Type::Offset::k_VariantSpeciesElites;
    using Blam::Layout::Game::Type::Offset::k_VariantSpeciesMask;
    using DevTools::Workbench::Theater::Type::k_ElitesPreset;
    using DevTools::Workbench::Theater::Type::k_MapSettleSeconds;
    using DevTools::Workbench::Theater::Type::k_MapWaitSeconds;
    using DevTools::Workbench::Theater::Type::k_MaxLaunchTries;
    using DevTools::Workbench::Theater::Type::k_RunningMatchConfig;
    using DevTools::Workbench::Theater::Type::k_StartWaitSeconds;

    constexpr std::string_view k_IndexExtension{ ".gidx" };

    // The engine ends any match after this many rounds.
    constexpr int k_MaxRounds{ 1023 };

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

    auto ChooseFilmConfig(std::string_view mapVariant, std::span<const ConfigMap> maps) -> std::string
    {
        const ConfigMap* chosen{ nullptr };
        for (const ConfigMap& map : maps)
        {
            if (map.MapVariant == mapVariant && (chosen == nullptr || map.Placements < chosen->Placements)) chosen = &map;
        }

        return chosen != nullptr && !mapVariant.empty() ? chosen->Config : std::string{};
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

        // note: A Play that starts right after a change of map waits too: the engine still shows the old map.
        if (!facts.IsRunsAsked && !facts.IsMapReady) return { .Step = TheaterStep::WaitingForMap };

        // The runs are asked for once the match runs, so the map variant of the game is the right one.
        if (facts.Runs == TheaterLoadState::Empty && !facts.IsRunsAsked) return { .Action = TheaterAction::LoadRuns, .Step = TheaterStep::LoadingRuns };

        // The ghosts are drawn from the start: they appear once the runs are loaded and the theater shows them.
        const TheaterStep step{ facts.Runs == TheaterLoadState::Loaded ? TheaterStep::Playing : TheaterStep::LoadingRuns };
        return { .Action = facts.IsDrawingGhosts ? TheaterAction::None : TheaterAction::DrawGhosts, .Step = step };
    }

    auto CanEndRound(const TheaterRound& round) -> bool
    {
        if (!round.IsMatchInGame || !round.IsInPlay || round.RoundsToWin != 0) return false;

        const int next{ round.Index + 1 };
        if (next >= k_MaxRounds) return false;

        return round.RoundLimit == 0 || next < (round.RoundLimit + 1) / 2;
    }

    auto IsRoundOfMap(std::optional<std::int16_t> mapRound, const std::optional<TheaterRound>& round) -> bool
    {
        return !mapRound || (round && round->IsInPlay && round->Index > *mapRound);
    }

    auto DecideMapChange(const TheaterMapFacts& facts) -> TheaterDecision
    {
        const auto fail = [](TheaterFailure failure) -> TheaterDecision
        {
            return { .Step = TheaterStep::Failed, .Failure = failure };
        };

        if (facts.Failure != TheaterFailure::None) return fail(facts.Failure);

        const bool isLate{ facts.WaitSeconds >= k_MapWaitSeconds };

        if (!facts.IsReleaseAsked) return { .Action = TheaterAction::ReleaseRuns, .Step = TheaterStep::ReleasingRuns };
        if (facts.Runs != TheaterLoadState::Empty) return isLate ? fail(TheaterFailure::MapTimeout) : TheaterDecision{ .Step = TheaterStep::ReleasingRuns };

        // note: The engine applied a map in this very frame: what is known of its round is of before.
        if (!facts.IsMapNoted) return { .Step = TheaterStep::WaitingForMap };

        const bool isPending{ facts.Request == TheaterMapRequest::Pending };
        const bool isInPlay{ facts.Round && facts.Round->IsInPlay };

        // Right after a change the last tick may still show the round that ended. One that stays in play is a round of its own.
        const bool isSettled{ isInPlay && (IsRoundOfMap(facts.MapRound, facts.Round) || facts.WaitSeconds >= k_MapSettleSeconds) };

        // note: The request of the map chosen before is taken back first. The engine may be applying it: then it ends as Applied and is changed after.
        if (isPending && !facts.IsRequestOfMap)
        {
            return isLate ? fail(TheaterFailure::MapTimeout) : TheaterDecision{ .Action = TheaterAction::WithdrawMap, .Step = TheaterStep::RequestingMap };
        }

        if (!isPending && facts.IsMapActive)
        {
            if (IsRoundOfMap(facts.MapRound, facts.Round)) return { .Action = TheaterAction::FinishMap, .Step = TheaterStep::LoadingRuns };
            if (isLate) return fail(TheaterFailure::MapTimeout);

            // note: The round the map was put in goes on (its number was not known well, or its end was lost): it is ended so the next one has the map.
            const bool isEndDue{ isSettled && !facts.IsRuled && facts.EndedRound != facts.Round->Index && CanEndRound(*facts.Round) };
            return { .Action = isEndDue ? TheaterAction::EndRound : TheaterAction::None, .Step = TheaterStep::WaitingForMap };
        }

        if (facts.IsRuled) return fail(TheaterFailure::MapRuled);

        if (facts.IsRequestOfMap && facts.Request == TheaterMapRequest::Rejected) return fail(TheaterFailure::MapRejected);
        if (facts.IsRequestOfMap && (facts.Request == TheaterMapRequest::Applied || facts.Request == TheaterMapRequest::Replaced)) return fail(TheaterFailure::MapReplaced);

        if (isLate) return fail(TheaterFailure::MapTimeout);

        if (isPending)
        {
            // note: A round that ended by itself, or was asked to end, applies the request at its break.
            if (!isInPlay || facts.EndedRound == facts.Round->Index) return { .Step = TheaterStep::EndingRound };
            if (!CanEndRound(*facts.Round)) return fail(TheaterFailure::MapRound);

            return { .Action = TheaterAction::EndRound, .Step = TheaterStep::EndingRound };
        }

        if (facts.IsOthersPending) return fail(TheaterFailure::MapBusy);

        // note: The map is asked for only with a round in play. Late in a break the engine already counts the next round, or already built it with the old map.
        if (!isSettled) return { .Step = TheaterStep::RequestingMap };
        if (!CanEndRound(*facts.Round)) return fail(TheaterFailure::MapRound);

        return { .Action = TheaterAction::RequestMap, .Step = TheaterStep::RequestingMap };
    }

    auto DecideMapCleanup(const TheaterMapNoteFacts& facts) -> TheaterMapCleanup
    {
        if (!facts.HasNote) return {};

        const bool isWanted{ facts.IsChanging && !facts.IsMatchEnded };

        return { .IsWithdraw = facts.IsOwnPending && !isWanted, .IsRelease = facts.IsOwnActive && facts.IsMatchEnded, .IsForget = facts.IsMatchEnded };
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

        // note: No request means the engine let every hide go with its match, so the last one of the theater is of a match that ended.
        const bool isOwnHidden{ facts.Own.IsHidden && facts.Request.Handle != k_NoHandle };

        // note: Once hidden it stays hidden with no ghost in the frame, so a loop of the runs does not show it for a moment.
        const bool isTemplateTaken{ facts.IsBotTemplateReady.value_or(facts.BipedsWithoutTemplate == 0) };
        const bool isTemplateReady{ isTemplateTaken && (facts.GhostObjects > 0 || isOwnHidden) };
        const bool isHideWanted{ facts.IsBotLaunched && facts.IsDrawingGhosts && isTemplateReady && facts.BotBiped != k_NoHandle };

        // note: Between two lives or two rounds the bot has no biped: it stays hidden, so its next one is hidden as soon as it exists.
        const bool isWaitingForBiped{ facts.IsBotLaunched && facts.IsDrawingGhosts && isTemplateReady && facts.BotBiped == k_NoHandle };
        if (isWaitingForBiped) return std::nullopt;

        ObjectHide wanted{};
        if (isHideWanted) wanted = ObjectHide{ .Handle = facts.BotBiped, .IsHidden = true };
        else if (isOwnHidden) wanted = ObjectHide{ .Handle = facts.Own.Handle, .IsHidden = false };
        else return std::nullopt;

        if (wanted == facts.Request) return std::nullopt;

        // note: An object another one hid stays hidden: only a hide of the theater or none is replaced.
        const bool isOthersHide{ facts.Request.IsHidden && facts.Request != facts.Own };
        if (isOthersHide) return std::nullopt;

        return wanted;
    }

    auto StepLaunchWait(const TheaterLaunchWait& wait, std::uint64_t engineStarts, std::chrono::steady_clock::time_point now) -> TheaterLaunchState
    {
        if (engineStarts > wait.EngineStarts) return TheaterLaunchState::Started;

        const bool isExpired{ std::chrono::duration<double>(now - wait.LastPending).count() >= k_StartWaitSeconds };
        return isExpired ? TheaterLaunchState::Expired : TheaterLaunchState::Waiting;
    }

    auto ShouldKeepLocalOut(const TheaterLocalFacts& facts) -> bool
    {
        if (!facts.IsOptionOn) return false;

        return facts.IsLaunchAwaited || (facts.LaunchedStart != 0 && facts.LaunchedStart == facts.RunningStart);
    }

    auto ShouldLaunchElites(const TheaterEliteFacts& facts) -> bool
    {
        if (!facts.IsFilm || !facts.IsMegalo || facts.IsTried) return false;

        return facts.IsBipedMissing || (facts.HasSpartan && !facts.HasElite);
    }

    auto MakeElitesPreset() -> PresetPick
    {
        // note: Written at the start as a field of a preset. The species is read when each biped spawns.
        CompiledPreset preset{ .Name = std::string{ k_ElitesPreset } };
        preset.Writes.push_back(PresetWrite{ .Offset = k_VariantSpecies, .When = PresetWhen::Spawn, .Bytes = { k_VariantSpeciesElites }, .Mask = { k_VariantSpeciesMask } });

        PresetCatalog catalog{};
        catalog.Fields.push_back(PresetField{ .Offset = k_VariantSpecies, .Size = 1, .Mask = { k_VariantSpeciesMask }, .When = PresetWhen::Spawn });

        return PresetPick{ .Name = std::string{ k_ElitesPreset }, .Preset = std::make_shared<const CompiledPreset>(std::move(preset)),
            .Catalog = std::make_shared<const PresetCatalog>(std::move(catalog)) };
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
        case TheaterStep::ReleasingRuns: return "changing the map: letting the runs of the old map go";
        case TheaterStep::RequestingMap: return "changing the map: asking for the map";
        case TheaterStep::EndingRound: return "changing the map: ending the round";
        case TheaterStep::WaitingForMap: return "changing the map: waiting for the round on the new map";
        case TheaterStep::LoadingRuns: return "loading the runs";
        case TheaterStep::Playing: return "playing";
        case TheaterStep::Failed: return "stopped by a failure";
        default: return "unknown";
        }
    }

    auto DescribeMapFailure(TheaterFailure failure) -> std::string_view
    {
        switch (failure)
        {
        case TheaterFailure::MapRound: return "ending the round now could end the match (its limit of rounds is near)";
        case TheaterFailure::MapRuled: return "a Python client or a bench scenario rules the match";
        case TheaterFailure::MapBusy: return "another setup waits for the end of the round";
        case TheaterFailure::MapRejected: return "the game did not take the map";
        case TheaterFailure::MapReplaced: return "another setup took the place of this one";
        case TheaterFailure::MapTimeout: return "the map did not arrive in time";
        case TheaterFailure::None:
        case TheaterFailure::Launch:
        case TheaterFailure::Runs:
        default: return {};
        }
    }
}