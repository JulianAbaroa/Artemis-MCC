export module DevTools.Workbench.Animator.System:PoseEditor;

import Common.Math.Type;
import Engine.Base.Memory.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Player.Type;
import Animation.Edit.Type;
import Animation.Edit.System;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

namespace
{
    using DevTools::Viewer::Animator::Type::k_MaxPoseName;
}

export namespace DevTools::Workbench::Animator::System
{
    // Draws the editor of the pose of an actor (AN.5a): what the pose starts from, its bones, the hands and the feet by their place, the fingers and the file it is saved to. The actor holds the pose while it is edited
    // and the bone picked is marked on it.
    // note: Render thread. The pose lives in PoseEditStore, and only what the panel needs from one frame to the next is here.
    class PoseEditorUIService
    {
    private:
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using Vec3 = Common::Math::Type::Vec3;
        using BoneMatrix = Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
        using Rig = Animation::Skeleton::Type::Rig;
        using NodePose = Animation::Player::Type::NodePose;
        using BoneAngles = Animation::Edit::Type::BoneAngles;
        using BodySide = Animation::Edit::Type::BodySide;
        using EditBone = Animation::Edit::Type::EditBone;
        using PoseHistory = Animation::Edit::System::PoseHistory;
        using Actor = DevTools::Viewer::Animator::Type::Actor;
        using ClipLibrary = DevTools::Viewer::Animator::Type::ClipLibrary;
        using EditedModel = DevTools::Viewer::Animator::Type::EditedModel;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using PoseEditStore = DevTools::Viewer::Animator::State::PoseEditStore;

    public:
        PoseEditorUIService(PoseEditStore& store, const ClipStore& clipStore, GameCameraService& gameCameraService) :
            m_Store(store), m_ClipStore(clipStore), m_GameCameraService(gameCameraService) {}
        ~PoseEditorUIService() = default;

        PoseEditorUIService(const PoseEditorUIService&) = delete;
        auto operator=(const PoseEditorUIService&) -> PoseEditorUIService& = delete;

        // Draws the button that starts to edit an actor or, while it is the one that is edited, the editor.
        // param isDrawn: Whether the actor is on the screen now.
        // return: Whether the actor is being edited, so its own motion has nothing to say.
        auto Draw(const Actor& actor, bool isDrawn) -> bool;

    private:
        PoseEditStore& m_Store;
        const ClipStore& m_ClipStore;
        GameCameraService& m_GameCameraService;

        // Of the edit with this serial.
        std::uint64_t m_Serial{ 0 };
        PoseHistory m_History{};
        NodePose m_Start{};
        std::size_t m_Bone{ 0 };

        // The control that was held in the last frame, 0 without one.
        std::uint32_t m_ActiveItem{ 0 };

        // The control whose change is already in the history, 0 when none is held.
        std::uint32_t m_KeptItem{ 0 };

        // The limb that is moved by its end, how far its elbow was turned since the slider was taken, the hand whose fingers show and what is copied to the other side.
        std::size_t m_Limb{ 1 };
        float m_Swing{ 0.0f };
        BodySide m_Hand{ BodySide::Right };
        std::size_t m_Part{ 0 };

        // The angles of the bone while a slider is held: read back from the turn they would drift near half a turn.
        std::optional<BoneAngles> m_HeldAngles{};

        // Where a hand or a foot was asked to go while it is dragged, also when the limb does not reach.
        std::optional<Vec3> m_HeldPlace{};

        // The moment the pose is taken from.
        std::string m_Clip{};
        float m_ClipSeconds{ 0.0f };
        std::string m_Gesture{};
        float m_GestureSeconds{ 0.0f };
        bool m_IsWaistUp{ true };

        std::array<char, k_MaxPoseName + 1> m_Name{};

        // Each one changes the pose it is given. return: Whether it did.
        auto DrawSource(const Rig& rig, const ClipLibrary& library, NodePose& pose) -> bool;
        auto DrawBones(const Rig& rig, NodePose& pose) -> bool;
        auto DrawLimbs(const Rig& rig, NodePose& pose) -> bool;
        auto DrawFingers(const Rig& rig, NodePose& pose) -> bool;
        auto DrawSides(const Rig& rig, NodePose& pose) -> bool;
        auto DrawHistory(NodePose& pose) -> bool;

        auto DrawSave(const Rig& rig, const ClipLibrary& library, const NodePose& pose) -> void;

        // Picks the bone of a slot, so it is the one marked.
        auto PickBone(std::string_view slot) -> void;

        // Marks a bone on the actor, over the frame of the game.
        auto MarkBone(const EditedModel& model, const NodePose& pose, const EditBone& bone) -> void;
    };
}