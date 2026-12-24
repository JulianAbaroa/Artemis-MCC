export module Animation.Contact.System;

import Common.Math.Type;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Contact.Type;
import std;

export namespace Animation::Contact::System
{
    // return: The name of a part for a person ("left forearm").
    auto PartName(Animation::Contact::Type::SolidPart part) -> std::string_view;

    // return: The part of the body a node belongs to, by the names of the nodes of the spartan. None for a node that is in none.
    auto PartOf(const Animation::Skeleton::Type::Rig& rig, std::int16_t node) -> Animation::Contact::Type::SolidPart;

    // return: The vertices of a mesh in a pose, as the game draws them.
    // param nodes: The node matrices of the pose, one per node of the rig (ComposePose).
    auto SkinMesh(const Animation::Skeleton::Type::Rig& rig, std::span<const Animation::Contact::Type::SkinVertex> vertices,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes) -> std::vector<Common::Math::Type::Vec3>;

    // Closes each part of the mesh of a model with the vertices its nodes carry at rest, and spreads points over the mesh. Once per model.
    auto MakeContactBody(const Animation::Skeleton::Type::Rig& rig, std::vector<Animation::Contact::Type::SkinVertex> vertices,
        std::vector<std::array<std::uint32_t, 3>> triangles) -> Animation::Contact::Type::ContactBody;

    // Measures how far each part of the body goes into another that is not next to it, taking away what was already inside at rest.
    // return: Every contact, however small: the caller chooses from what depth it matters. Empty when the sizes do not match.
    // note: The depth is the one to the nearest surface of the other part, so in a thin plate it says less than the way out. It warns and never moves a pose.
    auto FindContacts(const Animation::Skeleton::Type::Rig& rig, const Animation::Contact::Type::ContactBody& body,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes) -> Animation::Contact::Type::ContactReading;
}