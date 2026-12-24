export module Engine.Render.DrawCapture.System:GhostPose;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // POSE.1 (the poses of the actors): the pose of a ghost changed node by node before the engine path takes it. Everything here is pure. The node matrices of a
    // ghost are in world space and the engine draws them as they are (A24 sec. 12), so a pose is written straight into them.

    // return: The rest pose of each node in model space: the inverse matrices of the render model inverted (the skin matrix of the rest pose is the identity).
    auto RestPose(std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> inverses) -> std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix>;

    // return: The point, of something that goes with a node, once the node went from a place to another.
    auto MoveWithNode(const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& from, const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& to,
        const Common::Math::Type::Vec3& point) -> Common::Math::Type::Vec3;

    // return: The rest pose of a model with its origin at a place.
    auto PlaceNodes(std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest, const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& place)
        -> std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix>;

    // return: Where a model stands with its feet at a position, turned some degrees about the up axis: takes model space to the world.
    auto PlaceOf(const Common::Math::Type::Vec3& position, float yawDegrees) -> Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    // Stands a rest pose in the world: the origin of the model (the floor between its feet) at a position, its forward turned about the up axis.
    // param yawDegrees: 0 looks toward +x and 90 toward +y.
    auto PlaceRest(std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest, const Common::Math::Type::Vec3& position, float yawDegrees)
        -> std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix>;

    // Finds the joints of the arms, the neck and the head from the skeleton alone, in the axes of the engine (x forward, y left, z up): the tip of each arm is the
    // leaf farthest to its side in the rest pose, the chest is where the paths to both tips meet, the upper arm is the second node after the chest, the hand the
    // last node of the arm with two or more children before the tip (the fingers branch there, the tip when nothing branches) and the forearm the node between
    // them nearest to their middle. The head is the highest node under the chest outside the arms and the neck the first node on the way to it.
    // return: The rig, not valid with its reason when a parent is out of range or loops, or an arm is not found.
    auto FindPoseRig(std::span<const std::int16_t> parents, std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest)
        -> Engine::Render::DrawCapture::Type::PoseRig;

    // return: Whether the pose moves with time, so the posed frame is made again at every frame of the game.
    auto IsAnimatedPose(Engine::Render::DrawCapture::Type::PoseKind kind) -> bool;

    // return: Whether the frame of the actors goes through the poses: one of them has a pose or a clip, or the skeleton is asked (also with every actor at rest).
    auto NeedsPosing(std::span<const Engine::Render::DrawCapture::Type::ActorPlacement> actors, bool isLoggingSkeleton) -> bool;

    // Puts the nodes of a biped in the pose of the options at a time. Every joint the pose sets gets its whole orientation from the rest pose (not from the
    // recording), measured in the frame of the chest: the neck and the head turned up about the left axis of the chest, the clavicles a share of the turn of their
    // arm, each arm by two bone inverse kinematics to a wrist with the elbow toward a pole, the upper arm and the forearm turned so the elbow bends about its own
    // hinge (the bend of the rest pose), the hand to the direction of its fingers and its palm, and the leaf children of the forearm (twist bones) half of the
    // twist of the hand before it bends at the wrist. Each joint turns the whole branch under it.
    // param seconds: The time of an animated pose.
    // note: Does nothing when the rig is not valid or the counts of nodes, parents and rest differ.
    auto ApplyGhostPose(const Engine::Render::DrawCapture::Type::PoseRig& rig, std::span<const std::int16_t> parents,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest, const Engine::Render::DrawCapture::Type::GhostPoseOptions& options,
        double seconds, std::span<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes) -> void;

    // return: One line per node (index, parent, children, name, rest position, role in the rig), then one line with the rig, for the log.
    // param resolveName: Gives the text of the string id of a name. Without it, or when it gives an empty text, the line has the string id in hex.
    auto DescribeSkeleton(std::span<const std::int16_t> parents, std::span<const std::uint32_t> names,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest, const Engine::Render::DrawCapture::Type::PoseRig& rig,
        const Engine::Render::DrawCapture::Type::ResolveNameFunction& resolveName = {}) -> std::vector<std::string>;
}