export module Animation.Skeleton.Type;

import Blam.Layout.Object.Type;
import std;

export namespace Animation::Skeleton::Type
{
    // The index of a node that is not there, as the parent of a root.
    inline constexpr std::int16_t k_NoNode{ -1 };

    // The turn that moves nothing, as a quaternion (x, y, z, w).
    inline constexpr std::array<double, 4> k_NoTurn{ 0.0, 0.0, 0.0, 1.0 };

    // A quaternion of a file shorter than this is a mistake, not a turn.
    inline constexpr double k_MinNorm{ 1e-3 };

    // What a node of the skeleton is for. Only the Deform nodes are posed by a clip, the others follow their parent.
    enum class NodeRole : std::uint8_t
    {
        Unknown,
        Deform,
        Twist,
        Jiggle,
        Armor,
        Attachment,
        EngineControl
    };

    struct SkeletonNode
    {
        std::string Name{};
        std::int16_t Parent{ k_NoNode };
        NodeRole Role{ NodeRole::Unknown };
    };

    // The node of each humanoid slot ("left_upper_arm"), by name.
    struct HumanoidNames : std::map<std::string, std::string, std::less<>>
    {
        using map::map;
    };

    // A skeleton file (Data/Skeletons): the nodes by name, never by string id (DA0551).
    struct SkeletonDefinition
    {
        std::vector<SkeletonNode> Nodes{};
        HumanoidNames Humanoid{};
    };

    struct SkeletonReading
    {
        std::optional<SkeletonDefinition> Definition{};
        std::string Problem{};
    };

    // The node of each humanoid slot in a model, by index.
    struct HumanoidNodes : std::map<std::string, std::int16_t, std::less<>>
    {
        using map::map;
    };

    // A twist node and the joint whose twist it shares.
    struct TwistLink
    {
        std::int16_t Node{ k_NoNode };
        std::int16_t Source{ k_NoNode };
    };

    // A model joined to a skeleton by the names of its nodes: all a clip needs to be played on it.
    struct Rig
    {
        // False when the model cannot be posed. Reason says why.
        bool IsValid{ false };
        std::string Reason{};

        std::vector<std::string> Names{};
        std::vector<std::int16_t> Parents{};

        // The rest pose in model space (x forward, y left, z up).
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Rest{};

        // Unknown for a node of the model the skeleton does not have.
        std::vector<NodeRole> Roles{};

        // Every node, each one after its parent.
        std::vector<std::int16_t> Order{};
        HumanoidNodes Humanoid{};
        std::vector<TwistLink> Twists{};

        // The nodes of the skeleton the model does not have.
        std::vector<std::string> Missing{};
    };
}