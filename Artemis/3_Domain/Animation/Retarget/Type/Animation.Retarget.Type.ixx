export module Animation.Retarget.Type;

import Animation.Clip.Type;
import std;

export namespace Animation::Retarget::Type
{
    // The humanoid slot of each joint name, the names already in the form they are compared in.
    struct JointSlots : std::unordered_map<std::string, std::string>
    {
        using unordered_map::unordered_map;
    };

    // How one family of tools names the joints of a body.
    struct NameConvention
    {
        std::string Name{};
        std::vector<std::string> Prefixes{};
        JointSlots Joints{};
    };

    struct NamesReading
    {
        // Empty when the text is broken.
        std::vector<NameConvention> Conventions{};
        std::string Problem{};
    };

    enum class UpAxis : std::uint8_t
    {
        // From the feet to the hips in the rest pose of the file.
        Auto,
        Y,
        Z
    };

    struct RetargetOptions
    {
        std::string Name{};
        std::string Skeleton{};
        bool IsLooping{ false };

        // A faster file keeps one frame out of some.
        double MaxFps{ 30.0 };
        UpAxis Up{ UpAxis::Auto };

        // The frame where the performer stands in a T pose or an A pose, for a file whose offsets are not one. Without it, the pose of the offsets.
        std::optional<std::size_t> RestFrame{};

        // The part of the file to take, both included.
        std::size_t FirstFrame{ 0 };
        std::optional<std::size_t> LastFrame{};
    };

    struct RetargetResult
    {
        std::optional<Animation::Clip::Type::AnimationClip> Clip{};
        std::string Problem{};

        // The convention of the names of the file.
        std::string Convention{};

        // The joints of the file that move nothing, and the humanoid slots of the model that no joint moves (they follow their parent).
        std::vector<std::string> IgnoredJoints{};
        std::vector<std::string> EmptySlots{};

        // World units per unit of the file, from the length of the legs.
        double Scale{ 0.0 };
    };
}