export module DevTools.Viewer.Animator.State:PoseEdit;

import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::State
{
    // The actor whose pose is edited (AN.5a), one at a time: the panel starts it and changes the pose, and ClipPlayerService freezes the actor and draws the pose
    // in place of its clip. Also the poses to save, which ClipReaderService writes on its own thread.
    // note: Behind a mutex that is held only to change or copy a few values. An edit never changes once it is here.
    class PoseEditStore
    {
    private:
        using BoneMatrix = Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
        using Rig = Animation::Skeleton::Type::Rig;
        using AnimationClip = Animation::Clip::Type::AnimationClip;
        using NodePose = Animation::Player::Type::NodePose;
        using ClipMoment = DevTools::Viewer::Animator::Type::ClipMoment;
        using EditedModel = DevTools::Viewer::Animator::Type::EditedModel;
        using PoseEdit = DevTools::Viewer::Animator::Type::PoseEdit;

    public:
        PoseEditStore() = default;
        ~PoseEditStore() = default;

        PoseEditStore(const PoseEditStore&) = delete;
        auto operator=(const PoseEditStore&) -> PoseEditStore& = delete;

        // Starts to edit an actor, in place of the one that was. Its pose is the one it has when it is drawn next (Freeze).
        auto Begin(std::uint32_t actor) -> void;
        auto End() -> void;

        // return: The edit of now, null without one.
        auto Share() const -> std::shared_ptr<const PoseEdit>;

        // return: The actor that is edited, 0 without one.
        auto GetActor() const -> std::uint32_t;

        // Gives the edit its first pose. Nothing when it already has one or is of another actor.
        // param moment: Where that pose is in its clip, or nothing when it is not only the one of a clip.
        auto Freeze(std::uint32_t actor, NodePose pose, std::optional<ClipMoment> moment = {}) -> void;

        // Changes the pose of the edit. Nothing before it is frozen, or when a number of the pose is not finite.
        auto SetPose(NodePose pose) -> void;

        // The model of the actor that is edited and where it stood the last time it was drawn. Body is null before that.
        auto PlaceModel(std::shared_ptr<const Rig> body, const BoneMatrix& root) -> void;
        auto GetModel() const -> EditedModel;

        // Asks to write a pose to its file, by the name of the clip.
        auto RequestSave(AnimationClip pose) -> void;
        auto TakeSaveRequest() -> std::optional<AnimationClip>;

        // What became of the last request, for the panel.
        auto SetNote(std::string note) -> void;
        auto GetNote() const -> std::string;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const PoseEdit> m_Edit{};
        std::uint64_t m_NextSerial{ 1 };
        EditedModel m_Model{};
        std::optional<AnimationClip> m_SaveRequest{};
        std::string m_Note{};
    };
}