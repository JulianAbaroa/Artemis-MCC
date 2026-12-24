export module Animation.Skeleton.System;

import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import std;

export namespace Animation::Skeleton::System
{
    // Reads the text of a skeleton file.
    // return: The skeleton, or only the problem when the text is broken, a parent does not come before its node or a slot names no node.
    auto ParseSkeleton(std::string_view text) -> Animation::Skeleton::Type::SkeletonReading;

    // Joins a model to a skeleton by the names of its nodes.
    // param names: The name of each node of the model, already resolved with the string id table of its map.
    // param rest: The rest pose of each node in model space.
    // return: The rig, not valid with its reason when the lists do not match, a parent loops or the hips are not in the model.
    auto BindSkeleton(const Animation::Skeleton::Type::SkeletonDefinition& definition, std::span<const std::string> names,
        std::span<const std::int16_t> parents, std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> rest) -> Animation::Skeleton::Type::Rig;

    // return: The node with a name, or k_NoNode.
    auto FindNode(const Animation::Skeleton::Type::Rig& rig, std::string_view name) -> std::int16_t;

    // return: The node of a humanoid slot, or k_NoNode.
    auto FindSlot(const Animation::Skeleton::Type::Rig& rig, std::string_view slot) -> std::int16_t;
}