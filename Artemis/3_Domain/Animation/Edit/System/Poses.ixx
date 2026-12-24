export module Animation.Edit.System:Poses;

import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import std;

export namespace Animation::Edit::System
{
    // return: A pose as a clip that holds it: a loop with one key per bone that is turned, and one for the hips when they moved.
    // param skeleton: The name of the skeleton file of the rig.
    auto MakePoseClip(const Animation::Skeleton::Type::Rig& rig, const Animation::Player::Type::NodePose& pose, std::string_view name, std::string_view skeleton)
        -> Animation::Clip::Type::AnimationClip;

    // The poses before and after the one being edited. The caller has the pose of now.
    class PoseHistory
    {
    private:
        using NodePose = Animation::Player::Type::NodePose;

    public:
        PoseHistory() = default;
        ~PoseHistory() = default;

        // Keeps the pose there is right before a change. What was undone is lost.
        auto Keep(const NodePose& now) -> void;

        // Goes a change back or forward. Without one the pose stays.
        auto Undo(NodePose& now) -> void;
        auto Redo(NodePose& now) -> void;

        auto CanUndo() const -> bool;
        auto CanRedo() const -> bool;

        auto Clear() -> void;

    private:
        // The most changes that are kept.
        static constexpr std::size_t k_MaxPoses{ 100 };

        std::vector<NodePose> m_Before{};
        std::vector<NodePose> m_After{};
    };
}