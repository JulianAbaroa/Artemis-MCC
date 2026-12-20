export module Engine.Render.DrawCapture.System:GhostPose;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::k_PoseRoleCount;
}

export namespace Engine::Render::DrawCapture::System
{
    // POSE.1 (custom poses, first test): the pose of a ghost changed node by node before the engine path takes it. Everything here is pure. The node matrices of a
    // ghost are in world space and the engine draws them as they are (A24 sec. 12), so a pose is written straight into them.

    // return: The rest pose of each node in model space: the inverse matrices of the render model inverted (the skin matrix of the rest pose is the identity).
    auto RestPose(std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> inverses) -> std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix>;

    // Finds the joints of the arms, the neck and the head from the skeleton alone, in the axes of the engine (x forward, y left, z up): the tip of each arm is the
    // leaf farthest to its side in the rest pose, the chest is where the paths to both tips meet, the upper arm is the second node after the chest, the hand the
    // last node of the arm with two or more children before the tip (the fingers branch there, the tip when nothing branches) and the forearm the node between
    // them nearest to their middle. The head is the highest node under the chest outside the arms and the neck the first node on the way to it.
    // param forced: The node of each role to use instead (k_NoPoseNode leaves the role to the search).
    // return: The rig, not valid with its reason when a parent is out of range or loops, or an arm is not found.
    auto FindPoseRig(std::span<const std::int16_t> parents, std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest,
        const std::array<std::int16_t, k_PoseRoleCount>& forced) -> Engine::Render::DrawCapture::Type::PoseRig;

    // Puts the nodes of a biped in the pose of the options: the head turned up about the left axis of the chest (part at the neck, the rest at the head), then
    // each arm by two bone inverse kinematics to a wrist beside the head with the elbow out to its side. Each joint turns the whole branch under it, so the hands
    // and fingers follow. The targets are taken in the frame of the chest, so the pose follows where the chest faces in the recording.
    // note: Does nothing when the rig is not valid or the counts of nodes, parents and rest differ.
    auto ApplyGhostPose(const Engine::Render::DrawCapture::Type::PoseRig& rig, std::span<const std::int16_t> parents,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest, const Engine::Render::DrawCapture::Type::GhostPoseOptions& options,
        std::span<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes) -> void;

    // return: One line per node (index, parent, children, string id of the name, rest position, role in the rig), then one line with the rig, for the log.
    auto DescribeSkeleton(std::span<const std::int16_t> parents, std::span<const std::uint32_t> names,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest, const Engine::Render::DrawCapture::Type::PoseRig& rig) -> std::vector<std::string>;
}