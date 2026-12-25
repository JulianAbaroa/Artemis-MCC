export module DevTools.Workbench.Animator.System:Correction;

import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Correction.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Workbench::Animator::System
{
    // Draws the corrections of the clip of an actor (AN.5b): the list with their times, and the buttons that make one of the pose that is edited.
    // note: Render thread, and no disk: CorrectionStore keeps them and ClipReaderService writes them.
    class CorrectionUIService
    {
    private:
        using AnimationClip = Animation::Clip::Type::AnimationClip;
        using Rig = Animation::Skeleton::Type::Rig;
        using NodePose = Animation::Player::Type::NodePose;
        using ClipCorrection = Animation::Correction::Type::ClipCorrection;
        using ContactMiss = Animation::Correction::Type::ContactMiss;
        using CorrectionKind = Animation::Correction::Type::CorrectionKind;
        using CorrectionList = Animation::Correction::Type::CorrectionList;
        using CorrectionSpan = Animation::Correction::Type::CorrectionSpan;
        using ActorModelStore = DevTools::Viewer::Animator::State::ActorModelStore;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using CorrectionStore = DevTools::Viewer::Animator::State::CorrectionStore;
        using PoseEditStore = DevTools::Viewer::Animator::State::PoseEditStore;
        using ActorModel = DevTools::Viewer::Animator::Type::ActorModel;
        using PoseEdit = DevTools::Viewer::Animator::Type::PoseEdit;

    public:
        CorrectionUIService(CorrectionStore& store, PoseEditStore& editStore, ClockStore& clockStore, const ClipStore& clipStore, const ActorModelStore& modelStore) :
            m_Store(store), m_EditStore(editStore), m_ClockStore(clockStore), m_ClipStore(clipStore), m_ModelStore(modelStore) {}
        ~CorrectionUIService() = default;

        CorrectionUIService(const CorrectionUIService&) = delete;
        auto operator=(const CorrectionUIService&) -> CorrectionUIService& = delete;

        // Draws the corrections of a clip, for the actor that plays it.
        // param now: The second it is at.
        auto DrawList(std::uint32_t actor, const std::string& name, const AnimationClip& clip, double now) -> void;

        // Draws, for the actor that is edited, what makes a correction of its pose. It ends the edit and stops the time at that second, so what is seen is the same.
        auto DrawCapture(std::uint32_t actor) -> void;

    private:
        CorrectionStore& m_Store;
        PoseEditStore& m_EditStore;
        ClockStore& m_ClockStore;
        const ClipStore& m_ClipStore;
        const ActorModelStore& m_ModelStore;

        // The clip whose corrections were drawn last, its list as it is in the store, and the one picked in it.
        std::string m_Clip{};
        std::shared_ptr<const CorrectionList> m_Base{};
        std::size_t m_Selected{ 0 };

        // The last correction that was deleted, with the place it had.
        std::optional<std::pair<std::size_t, ClipCorrection>> m_Deleted{};

        // The times and the name of the next one, and why the last one was not made.
        CorrectionSpan m_Span{};
        std::string m_Name{};
        std::string m_Note{};

        // The hand or the foot of the next contact, by its place in k_ContactLimbs, and whether its turn is held too.
        std::size_t m_Limb{ 0 };
        bool m_IsTurnHeld{ true };

        // How far the contact picked is from its place, worked out once for the model with this stamp.
        std::uint64_t m_MissStamp{ 0 };
        std::size_t m_MissIndex{ 0 };
        std::optional<ContactMiss> m_Miss{};

        // return: The corrections of a clip, an empty list when there are none, or nothing when they cannot be edited, which it says.
        auto TakeList(const std::string& name) -> std::optional<CorrectionList>;

        // Draws the times, the keys and the rest of one correction.
        // return: Whether it changed.
        auto DrawItem(std::uint32_t actor, ClipCorrection& item, const AnimationClip& clip) -> bool;

        // Draws the place of a contact, and how far its limb stays from it.
        // return: Whether it changed.
        auto DrawContact(ClipCorrection& item, const ActorModel* model) -> bool;

        // Draws the hand or the foot of the next contact and the button that holds it where a pose has it.
        // param contact: The name and the times it takes. Its At is the second of the pose.
        // param isStill: Whether the pose is all that is seen: the time is stopped, with no gesture.
        // return: The list with the contact, or nothing while it is not asked for.
        auto DrawNewContact(const CorrectionList& list, const Rig& rig, const NodePose& pose, ClipCorrection contact, bool isStill) -> std::optional<CorrectionList>;

        // Draws a time of a correction. return: Whether it changed.
        auto DrawSeconds(const char* label, double& seconds, double last, const char* tooltip) -> bool;

        // Keeps a list that has the pose of the edit in it, and goes back to the clip. Without one the edit goes on.
        auto Finish(const PoseEdit& edit, std::optional<CorrectionList> list) -> void;
    };
}