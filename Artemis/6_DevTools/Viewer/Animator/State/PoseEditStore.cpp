module DevTools.Viewer.Animator.State;
import :PoseEdit;

import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::NodePose;
    using DevTools::Viewer::Animator::Type::ClipMoment;
    using DevTools::Viewer::Animator::Type::EditedModel;
    using DevTools::Viewer::Animator::Type::PoseEdit;

    // note: The pose goes to the engine, and a field of the panel takes 'nan' as a number.
    auto IsFinitePose(const NodePose& pose) -> bool
    {
        const auto isFinite{ [](double number) { return std::isfinite(number); } };
        const std::array<double, 3> hips{ pose.HipsOffset.X, pose.HipsOffset.Y, pose.HipsOffset.Z };
        return std::ranges::all_of(hips, isFinite) && std::ranges::all_of(pose.Turns, [&](const auto& turn) { return std::ranges::all_of(turn, isFinite); });
    }
}

namespace DevTools::Viewer::Animator::State
{
    auto PoseEditStore::Begin(std::uint32_t actor) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Edit = std::make_shared<const PoseEdit>(PoseEdit{ .Actor = actor, .Serial = m_NextSerial++ });
        m_Model = EditedModel{};
        m_Note.clear();
    }

    auto PoseEditStore::End() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Edit.reset();
        m_Model = EditedModel{};
    }

    auto PoseEditStore::Share() const -> std::shared_ptr<const PoseEdit>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Edit;
    }

    auto PoseEditStore::GetActor() const -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Edit ? m_Edit->Actor : 0;
    }

    auto PoseEditStore::Freeze(std::uint32_t actor, NodePose pose, std::optional<ClipMoment> moment) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (!m_Edit || m_Edit->Actor != actor || m_Edit->Pose) return;

        m_Edit = std::make_shared<const PoseEdit>(PoseEdit{ .Actor = actor, .Serial = m_Edit->Serial, .Pose = std::move(pose), .Moment = std::move(moment) });
    }

    auto PoseEditStore::SetPose(NodePose pose) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (!m_Edit || !m_Edit->Pose || !IsFinitePose(pose)) return;

        m_Edit = std::make_shared<const PoseEdit>(PoseEdit{ .Actor = m_Edit->Actor, .Serial = m_Edit->Serial, .Pose = std::move(pose), .Moment = m_Edit->Moment });
    }

    auto PoseEditStore::PlaceModel(std::shared_ptr<const Rig> body, const BoneMatrix& root) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Model = EditedModel{ .Body = std::move(body), .Root = root };
    }

    auto PoseEditStore::GetModel() const -> EditedModel
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Model;
    }

    auto PoseEditStore::RequestSave(AnimationClip pose) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_SaveRequest = std::move(pose);
    }

    auto PoseEditStore::TakeSaveRequest() -> std::optional<AnimationClip>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_SaveRequest, std::nullopt);
    }

    auto PoseEditStore::SetNote(std::string note) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Note = std::move(note);
    }

    auto PoseEditStore::GetNote() const -> std::string
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Note;
    }
}