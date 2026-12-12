export module DevTools.Workbench.TheaterPlan.System;

import Perception.Players.Type;
import DevTools.Workbench.Theater.Type;
import std;

export namespace DevTools::Workbench::TheaterPlan::System
{
    // return: The trainings of a runs folder, sorted by name: each subfolder with a .gidx, the one named as the folder, else its first one by name. None
    // when the folder cannot be read. Never throws.
    // note: Reads the folder: a user action, never every frame.
    auto ListTrainings(const std::filesystem::path& runsFolder) -> std::vector<Theater::Type::TheaterTraining>;

    // return: What the Theater tab does in this frame and where it is: leave another match, launch the one of the training, load the runs, capture the
    // recipe from a bot, add the flag pole, then turn the emission on. The flag is captured before Hide target is on, because the capture and the hide
    // share the one hide request of the engine.
    auto DecideTheater(const Theater::Type::TheaterFacts& facts) -> Theater::Type::TheaterDecision;

    // return: The biped to capture the recipe from: the followed player when it is alive and is not the local player 0 (whose own body the camera does not
    // show), else the first such player alive. k_NoHandle when none is alive.
    // param observed: The player the Viewer follows, k_NoHandle for none.
    auto ChooseRecipeTarget(const Perception::Players::Type::Players& players, std::uint32_t observed) -> std::uint32_t;

    // return: The recorded configuration a training is launched with, empty for the match the user started: the one saved for it, none when the saved one is
    // k_RunningMatchConfig, and with nothing saved the map variant its runs were recorded on when a configuration has that name.
    // param runsMapVariant: ReadRunsMapVariant of the training, empty for runs recorded without the name.
    auto ChooseMapConfig(std::string_view saved, std::string_view runsMapVariant, std::span<const std::string> configs) -> std::string;

    // return: The words of a step for the panel.
    auto DescribeTheaterStep(Theater::Type::TheaterStep step) -> std::string_view;
}