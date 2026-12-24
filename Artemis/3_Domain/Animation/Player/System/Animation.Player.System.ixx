export module Animation.Player.System;

import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import std;

export namespace Animation::Player::System
{
    // Finds the nodes of a clip in a rig. Once per clip and model.
    auto BindClip(const Animation::Clip::Type::AnimationClip& clip, const Animation::Skeleton::Type::Rig& rig) -> Animation::Player::Type::ClipBinding;

    // return: The time inside the clip after some seconds at a speed: around the loop, or held at the ends. A negative speed plays it backwards.
    auto ClipTime(const Animation::Clip::Type::AnimationClip& clip, double seconds, double speed) -> double;

    // return: The rest of the rig: no node turned.
    auto MakeRestPose(const Animation::Skeleton::Type::Rig& rig) -> Animation::Player::Type::NodePose;

    // return: The pose of a clip at a time given by ClipTime.
    // param binding: What BindClip gave for the same clip and rig.
    auto SampleClip(const Animation::Clip::Type::AnimationClip& clip, const Animation::Player::Type::ClipBinding& binding,
        const Animation::Skeleton::Type::Rig& rig, double time) -> Animation::Player::Type::NodePose;

    // return: How much of a blend each node of a part of the body takes, 0 or 1.
    auto MakeMask(const Animation::Skeleton::Type::Rig& rig, Animation::Player::Type::BodyPart part) -> std::vector<float>;

    // return: The pose from a (weight 0) to b (weight 1), node by node.
    // param mask: The share of the weight of each node (MakeMask). Empty takes every node whole.
    auto BlendPoses(const Animation::Skeleton::Type::Rig& rig, const Animation::Player::Type::NodePose& a, const Animation::Player::Type::NodePose& b,
        float weight, std::span<const float> mask) -> Animation::Player::Type::NodePose;

    // Writes the node matrices of a pose in world space, as GhostObject::Nodes carries them.
    // param root: Where the model stands: takes model space (the floor under the actor is its origin) to the world.
    // param nodes: One per node of the rig.
    // return: False, with nothing written, when the rig is not valid or the sizes do not match.
    // note: A node without a turn of its own goes rigid with its parent, and the twist nodes of a forearm take half of the twist of the hand (POSE.1b).
    // The rest pose at the identity is the rest of the rig bit by bit.
    auto ComposePose(const Animation::Skeleton::Type::Rig& rig, const Animation::Player::Type::NodePose& pose,
        const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& root, std::span<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes) -> bool;
}