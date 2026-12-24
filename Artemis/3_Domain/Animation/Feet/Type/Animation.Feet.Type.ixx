export module Animation.Feet.Type;

import Animation.Clip.Type;
import std;

export namespace Animation::Feet::Type
{
    // When a foot is taken as standing, in the measures of the spartan (0.7 tall).
    struct PlantOptions
    {
        // The most a standing ankle is over its height at rest, in world units (6 cm).
        float MaxLift{ 0.02f };

        // The most a standing ankle moves along the floor, in world units per second (45 cm/s).
        float MaxSpeed{ 0.15f };

        // A foot that stands less than this is only passing, in seconds.
        double MinStand{ 0.1 };

        // How long a foot takes from where the clip has it to where it stands, and back, in seconds.
        double Ease{ 0.1 };
    };

    struct PlantResult
    {
        std::optional<Animation::Clip::Type::AnimationClip> Clip{};
        std::string Problem{};

        // How many times a foot was held in its place, and the frames where one was lifted out of the floor.
        std::size_t Stands{ 0 };
        std::size_t Lifted{ 0 };
    };
}