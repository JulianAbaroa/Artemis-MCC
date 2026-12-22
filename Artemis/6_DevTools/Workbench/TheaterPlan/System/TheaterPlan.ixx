export module DevTools.Workbench.TheaterPlan.System;

import Engine.Base.Puppet.Type;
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

    // return: Whether a Play starts by itself (DA0435): the option is on, a training is chosen, no Play runs, a match runs whose start was not handled yet, and
    // its map variant is the one of the runs (any map for runs recorded without the name, or a match whose map variant has no name).
    auto ShouldStartWithEngine(const Theater::Type::TheaterAutoStartFacts& facts) -> bool;

    // return: The hide the theater asks of the engine for the bot of its launch (DA0436), or nothing to leave it as it is. The bot is hidden once the ghosts
    // are drawn and no ghost biped lacks a template (it stays hidden while that holds, also with no ghost in the frame), and shown again when one lacks it or
    // the Play ends. A draw capture under way, or a hide another one asked, is left alone.
    auto DecideBotHide(const Theater::Type::TheaterBotFacts& facts) -> std::optional<Engine::Base::Puppet::Type::ObjectHide>;

    // return: The recorded configuration a training is launched with, empty for the match the user started: the map variant its runs were recorded on when a
    // configuration has that name, else the one saved for it (none when the saved one is k_RunningMatchConfig).
    // param runsMapVariant: The map of the runs to play (ChooseRunsMap), empty for runs recorded without the name.
    auto ChooseMapConfig(std::string_view saved, std::string_view runsMapVariant, std::span<const std::string> configs) -> std::string;

    // return: The words of a step for the panel.
    auto DescribeTheaterStep(Theater::Type::TheaterStep step) -> std::string_view;
}