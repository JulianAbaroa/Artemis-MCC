export module DevTools.Workbench.TheaterPlan.System;

import Engine.Base.Preset.Type;
import Engine.Base.Puppet.Type;
import Engine.Match.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import std;

export namespace DevTools::Workbench::TheaterPlan::System
{
    // return: The trainings of a runs folder, sorted by name: each subfolder with a .gidx, the one named as the folder, else its first one by name. None
    // when the folder cannot be read. Never throws.
    // note: Reads the folder: a user action, never every frame.
    auto ListTrainings(const std::filesystem::path& runsFolder) -> std::vector<Theater::Type::TheaterTraining>;

    // return: What the Theater tab does in this frame and where it is: leave another match, launch the one of the training, load the runs, then draw the
    // ghosts as objects of the engine, and stop once the match the runs were loaded on ended (DA0435).
    auto DecideTheater(const Theater::Type::TheaterFacts& facts) -> Theater::Type::TheaterDecision;

    // return: Whether the round can be ended with the match going on (DA0544): the match is in game and the round in play, no count of rounds won ends it, and
    // rounds are left. The engine halves the limit of rounds when a team has no players, as in a launch of the theater, so the half is always used.
    auto CanEndRound(const Theater::Type::TheaterRound& round) -> bool;

    // return: Whether the round that runs was built with the active map: the theater changed none in this match, or a later round than the one it changed it in
    // is in play. The name of the map changes at the break, before the engine builds it.
    auto IsRoundOfMap(std::optional<std::int16_t> mapRound, const std::optional<Theater::Type::TheaterRound>& round) -> bool;

    // return: The next step of a change of map in the match that runs (DA0544): let the runs go, ask for the map while a round is in play, end that round once,
    // and go on with the runs of the map once a later round is in play. The last map chosen wins. A failure takes back the request (the caller does it).
    auto DecideMapChange(const Theater::Type::TheaterMapFacts& facts) -> Theater::Type::TheaterDecision;

    // return: What to do with the map the theater put in the engine (DA0544): a request nobody wants is taken back, and the active map is let go once its match
    // is destroyed, so the next match has its own. A map another one put is left alone.
    auto DecideMapCleanup(const Theater::Type::TheaterMapNoteFacts& facts) -> Theater::Type::TheaterMapCleanup;

    // return: Whether a Play starts by itself (DA0435): the option is on, a training is chosen, no Play runs, a match runs whose start was not handled yet, and
    // its map variant is the one of the runs (any map for runs recorded without the name, or a match whose map variant has no name).
    auto ShouldStartWithEngine(const Theater::Type::TheaterAutoStartFacts& facts) -> bool;

    // return: The hide the theater asks of the engine for the bot of its launch (DA0436), or nothing to leave it as it is. The bot is hidden once the ghosts
    // are drawn and no ghost biped lacks a template, or on a film once its own model has one (it stays hidden while that holds, also with no ghost in the frame or no biped between two lives or
    // rounds), and shown again when one lacks it or the Play ends. A draw capture under way, or a hide another one asked, is left alone.
    auto DecideBotHide(const Theater::Type::TheaterBotFacts& facts) -> std::optional<Engine::Base::Puppet::Type::ObjectHide>;

    // return: What became of the match of a launch.
    // param now: The time now, not before the last time the Play waited for it.
    auto StepLaunchWait(const Theater::Type::TheaterLaunchWait& wait, std::uint64_t engineStarts, std::chrono::steady_clock::time_point now) -> Theater::Type::TheaterLaunchState;

    // return: Whether the local player is kept out: from the launch of a Play until its match ends, also after Stop, for a player that came back in the middle of it
    // could not be taken out again. Never in a match the user started.
    auto ShouldKeepLocalOut(const Theater::Type::TheaterLocalFacts& facts) -> bool;

    // return: Whether a film is launched with every player an Elite: once for a configuration, when a Play on it lacked the model of a biped, or when a Spartan is
    // saved and no Elite ever was.
    auto ShouldLaunchElites(const Theater::Type::TheaterEliteFacts& facts) -> bool;

    // return: The preset that makes every player an Elite (k_ElitesPreset), with a catalog of its only field.
    auto MakeElitesPreset() -> Engine::Base::Preset::Type::PresetPick;

    // return: The recorded configuration a training is launched with, empty for the match the user started: the map variant its runs were recorded on when a
    // configuration has that name, else the one saved for it (none when the saved one is k_RunningMatchConfig).
    // param runsMapVariant: The map of the runs to play (ChooseRunsMap), empty for runs recorded without the name.
    auto ChooseMapConfig(std::string_view saved, std::string_view runsMapVariant, std::span<const std::string> configs) -> std::string;

    // return: The recorded configuration a film is played on: of those with its map variant the one with the fewest objects, which was made without what the film
    // moves. Empty when none has it.
    auto ChooseFilmConfig(std::string_view mapVariant, std::span<const Engine::Match::Type::ConfigMap> maps) -> std::string;

    // return: The words of a step for the panel.
    auto DescribeTheaterStep(Theater::Type::TheaterStep step) -> std::string_view;

    // return: Why a change of map stopped, for the panel. Empty for a failure of something else.
    auto DescribeMapFailure(Theater::Type::TheaterFailure failure) -> std::string_view;
}