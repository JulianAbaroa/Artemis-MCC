export module DevTools.Workbench.TheaterPlan.System;

import Common.Math.Type;
import Perception.Players.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import std;

export namespace DevTools::Workbench::TheaterPlan::System
{
    // return: The trainings of a runs folder, sorted by name: each subfolder with a .gidx, the one named as the folder, else its first one by name. None
    // when the folder cannot be read. Never throws.
    // note: Reads the folder: a user action, never every frame.
    auto ListTrainings(const std::filesystem::path& runsFolder) -> std::vector<Theater::Type::TheaterTraining>;

    // return: What the Theater tab does in this frame and where it is: leave another match, launch the one of the training, load the runs, capture the
    // recipe from a bot, add the flag pole, then turn the emission on, and while the ghosts play add the classes of object the recipe lacks. The flag is
    // captured before Hide target is on, because the capture and the hide share the one hide request of the engine (a class capture while playing lets the
    // hide go for its few frames: the recipe service asks for it again).
    auto DecideTheater(const Theater::Type::TheaterFacts& facts) -> Theater::Type::TheaterDecision;

    // return: The biped to capture the recipe from: the followed player when it is alive and is not the local player 0 (whose own body the camera does not
    // show), else the first such player alive. k_NoHandle when none is alive.
    // param observed: The player the Viewer follows, k_NoHandle for none.
    auto ChooseRecipeTarget(const Perception::Players::Type::Players& players, std::uint32_t observed) -> std::uint32_t;

    // return: The recorded configuration a training is launched with, empty for the match the user started: the map variant its runs were recorded on when a
    // configuration has that name, else the one saved for it (none when the saved one is k_RunningMatchConfig).
    // param runsMapVariant: ReadRunsMapVariant of the training, empty for runs recorded without the name.
    auto ChooseMapConfig(std::string_view saved, std::string_view runsMapVariant, std::span<const std::string> configs) -> std::string;

    // Recipes per class of object (Diseno/28 sec. 2): the classes the runs draw that the recipe lacks are captured from live objects in view while the ghosts play.

    // return: The classes of the runs, in their order (the most used first), that are not in the recipe and whose captures added nothing fewer than k_MaxClassTries
    // times.
    // param recipe: DrawRecipeStatus::OwnerTags.
    auto FindMissingClasses(std::span<const DevTools::Viewer::Theater::Type::TheaterClass> runs, std::span<const std::uint32_t> recipe,
        std::span<const Theater::Type::TheaterClassTry> tries) -> std::vector<std::uint32_t>;

    // return: Whether a point is near enough to the camera and in front of it to be drawn (k_ClassViewDistance, k_ClassViewCos), and not at the eye
    // (k_ClassMinDistance: the object the camera follows). Walls are not looked at.
    auto IsInView(const Common::Math::Type::Vec3& eye, const Common::Math::Type::Vec3& forward, const Common::Math::Type::Vec3& point) -> bool;

    // return: The live object to capture: of the first missing class that has an object in view, the nearest such object. None when no missing class has one.
    auto ChooseClassObject(std::span<const std::uint32_t> missing, std::span<const Theater::Type::TheaterClassObject> objects, const Common::Math::Type::Vec3& eye,
        const Common::Math::Type::Vec3& forward) -> std::optional<Theater::Type::TheaterClassObject>;

    // Counts a capture of the class that added nothing.
    auto CountClassFailure(std::vector<Theater::Type::TheaterClassTry>& tries, std::uint32_t definitionTag) -> void;

    // return: The tag name of a class for the panel, or its handle in hex when it has no name.
    auto DescribeClass(std::span<const Theater::Type::TheaterClassName> names, std::uint32_t definitionTag) -> std::string;

    // return: The words of a step for the panel.
    auto DescribeTheaterStep(Theater::Type::TheaterStep step) -> std::string_view;
}