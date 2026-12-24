module Animation.Contact.System;

import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Contact.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Contact::Type::ContactBody;
    using Animation::Contact::Type::ContactReading;
    using Animation::Contact::Type::PartContact;
    using Animation::Contact::Type::SkinVertex;
    using Animation::Contact::Type::Solid;
    using Animation::Contact::Type::SolidPart;
    using Animation::Contact::Type::SurfacePoint;

    using Common::Math::System::Add;
    using Common::Math::System::Cross;
    using Common::Math::System::Distance;
    using Common::Math::System::Dot;
    using Common::Math::System::Length;
    using Common::Math::System::Scale;
    using Common::Math::System::Subtract;
    using Animation::Contact::Type::k_PartCount;
    using Animation::Contact::Type::k_SolidFaces;
    using Animation::Skeleton::Type::k_NoNode;

    // How far apart the points of the mesh are, in world units (1.8 cm): finer than any plate of the armor is thick.
    constexpr float k_PointSpacing{ 0.006f };

    // Half of what is seen from a place, as a solid angle.
    constexpr float k_HalfSphere{ 2.0f * std::numbers::pi_v<float> };

    // Less than this over the depth at rest is the rounding of the numbers, in world units.
    constexpr float k_Rounding{ 1e-5f };

    // A node that carries fewer vertices than this makes no solid.
    constexpr std::size_t k_MinVertices{ 8 };

    // The start of the name of a node and its part. The first one that fits counts, and a node that fits none goes with its parent.
    constexpr std::array<std::pair<std::string_view, SolidPart>, 33> k_PartNodes{ { { "b_head", SolidPart::Head }, { "b_neck", SolidPart::Neck },
        { "b_collar", SolidPart::Neck }, { "b_spine3", SolidPart::Chest }, { "b_l_clav", SolidPart::Chest }, { "b_r_clav", SolidPart::Chest },
        { "b_spine1", SolidPart::Belly }, { "b_spine2", SolidPart::Belly }, { "b_pelvis", SolidPart::Hips }, { "b_l_upperarm", SolidPart::LeftUpperArm },
        { "b_l_forearm", SolidPart::LeftForearm }, { "b_l_hand", SolidPart::LeftHand }, { "b_r_upperarm", SolidPart::RightUpperArm },
        { "b_r_forearm", SolidPart::RightForearm }, { "b_r_hand", SolidPart::RightHand }, { "b_l_thigh", SolidPart::LeftThigh },
        { "b_l_calf", SolidPart::LeftCalf }, { "b_l_foot", SolidPart::LeftFoot }, { "b_l_toe", SolidPart::LeftFoot }, { "b_r_thigh", SolidPart::RightThigh },
        { "b_r_calf", SolidPart::RightCalf }, { "b_r_foot", SolidPart::RightFoot }, { "b_r_toe", SolidPart::RightFoot },
        { "b_l_thumb", SolidPart::LeftHand }, { "b_l_index", SolidPart::LeftHand }, { "b_l_middle", SolidPart::LeftHand }, { "b_l_ring", SolidPart::LeftHand }, { "b_l_pinky", SolidPart::LeftHand },
        { "b_r_thumb", SolidPart::RightHand }, { "b_r_index", SolidPart::RightHand }, { "b_r_middle", SolidPart::RightHand }, { "b_r_ring", SolidPart::RightHand }, { "b_r_pinky", SolidPart::RightHand } } };

    // The parts a joint joins. They always touch, and how much says nothing.
    constexpr std::array<std::pair<SolidPart, SolidPart>, 16> k_Neighbors{ { { SolidPart::Head, SolidPart::Neck }, { SolidPart::Neck, SolidPart::Chest },
        { SolidPart::Chest, SolidPart::Belly }, { SolidPart::Belly, SolidPart::Hips }, { SolidPart::Chest, SolidPart::LeftUpperArm },
        { SolidPart::Chest, SolidPart::RightUpperArm }, { SolidPart::LeftUpperArm, SolidPart::LeftForearm }, { SolidPart::RightUpperArm, SolidPart::RightForearm },
        { SolidPart::LeftForearm, SolidPart::LeftHand }, { SolidPart::RightForearm, SolidPart::RightHand }, { SolidPart::Hips, SolidPart::LeftThigh },
        { SolidPart::Hips, SolidPart::RightThigh }, { SolidPart::LeftThigh, SolidPart::LeftCalf }, { SolidPart::RightThigh, SolidPart::RightCalf },
        { SolidPart::LeftCalf, SolidPart::LeftFoot }, { SolidPart::RightCalf, SolidPart::RightFoot } } };

    constexpr std::array<std::string_view, k_PartCount> k_PartNames{ "none", "head", "neck", "chest", "belly", "hips", "left upper arm", "left forearm", "left hand",
        "right upper arm", "right forearm", "right hand", "left thigh", "left calf", "left foot", "right thigh", "right calf", "right foot" };

    auto AreApart(SolidPart a, SolidPart b) -> bool
    {
        if (a == b || a == SolidPart::None || b == SolidPart::None) return false;
        return std::ranges::none_of(k_Neighbors, [&](const auto& pair) { return (pair.first == a && pair.second == b) || (pair.first == b && pair.second == a); });
    }

    // return: The part whose name starts the one of the node, None if there is not one.
    auto NamedPart(std::string_view name) -> SolidPart
    {
        const auto found{ std::ranges::find_if(k_PartNodes, [&](const auto& entry) { return name.starts_with(entry.first); }) };
        return found == k_PartNodes.end() ? SolidPart::None : found->second;
    }

    // return: The node that carries the solid of a node: itself, or the first one above it with a part.
    auto CarrierOf(const Rig& rig, std::int16_t node) -> std::int16_t
    {
        while (node != k_NoNode && NamedPart(rig.Names[static_cast<std::size_t>(node)]) == SolidPart::None) node = rig.Parents[static_cast<std::size_t>(node)];
        return node;
    }

    // Directions spread evenly over a sphere, along a spiral.
    auto SpreadDirections() -> std::array<Vec3, k_SolidFaces>
    {
        std::array<Vec3, k_SolidFaces> directions{};
        for (std::size_t face{ 0 }; face < directions.size(); ++face)
        {
            const double height{ 1.0 - ((2.0 * static_cast<double>(face) + 1.0) / static_cast<double>(k_SolidFaces)) };
            const double around{ static_cast<double>(face) * 2.0 * std::numbers::pi / std::numbers::phi };
            const double width{ std::sqrt(1.0 - (height * height)) };
            directions[face] = { static_cast<float>(width * std::cos(around)), static_cast<float>(width * std::sin(around)), static_cast<float>(height) };
        }
        return directions;
    }

    auto FaceDirections() -> const std::array<Vec3, k_SolidFaces>&
    {
        static const std::array<Vec3, k_SolidFaces> s_Directions{ SpreadDirections() };
        return s_Directions;
    }

    // Moves a point that a node carries from where the node was to where it is.
    auto Carry(const BoneMatrix& from, const BoneMatrix& to, const Vec3& point) -> Vec3
    {
        const Vec3 away{ Subtract(point, Vec3{ from.Translation[0], from.Translation[1], from.Translation[2] }) };
        Vec3 moved{ to.Translation[0], to.Translation[1], to.Translation[2] };
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            const Vec3 before{ from.Rotation[axis * 3], from.Rotation[axis * 3 + 1], from.Rotation[axis * 3 + 2] };
            const Vec3 after{ to.Rotation[axis * 3], to.Rotation[axis * 3 + 1], to.Rotation[axis * 3 + 2] };
            moved = Add(moved, Scale(after, Dot(away, before) * to.Scale / from.Scale));
        }
        return moved;
    }

    // return: The distance from a place to a triangle whose corners are given from that place.
    auto DistanceTo(const Vec3& a, const Vec3& b, const Vec3& c) -> float
    {
        const Vec3 normal{ Cross(Subtract(b, a), Subtract(c, a)) };
        const float size{ Length(normal) };
        if (size > 0.0f && Dot(Cross(a, b), normal) >= 0.0f && Dot(Cross(b, c), normal) >= 0.0f && Dot(Cross(c, a), normal) >= 0.0f) return std::abs(Dot(a, normal)) / size;

        const auto toEdge = [](const Vec3& from, const Vec3& to) -> float
        {
            const Vec3 edge{ Subtract(to, from) };
            const float square{ Dot(edge, edge) };
            const float along{ square > 0.0f ? std::clamp(-Dot(from, edge) / square, 0.0f, 1.0f) : 0.0f };
            return Length(Add(from, Scale(edge, along)));
        };
        return (std::min)({ toEdge(a, b), toEdge(b, c), toEdge(c, a) });
    }

    // return: How far under the surface of a solid a place in the axes of the rest is, 0 outside. A place is inside when the surface goes around more than half
    // of what is seen from it, so the openings where the limbs go do not matter.
    // param least: A depth up to this one is given as 0, which is quicker.
    auto DepthIn(const Solid& solid, const Vec3& place, float least) -> float
    {
        if (Distance(place, solid.Middle) >= solid.Radius) return 0.0f;

        const std::array<Vec3, k_SolidFaces>& directions{ FaceDirections() };
        float depth{ std::numeric_limits<float>::infinity() };
        for (std::size_t face{ 0 }; face < directions.size(); ++face)
        {
            depth = (std::min)(depth, solid.Reach[face] - Dot(directions[face], place));
            if (depth <= least) return 0.0f;
        }

        float seen{};
        for (const auto& [first, second, third] : solid.Surface)
        {
            const Vec3 a{ Subtract(first, place) };
            const Vec3 b{ Subtract(second, place) };
            const Vec3 c{ Subtract(third, place) };
            const float lengthA{ Length(a) };
            const float lengthB{ Length(b) };
            const float lengthC{ Length(c) };
            seen += 2.0f * std::atan2(Dot(a, Cross(b, c)), (lengthA * lengthB * lengthC) + (Dot(a, b) * lengthC) + (Dot(b, c) * lengthA) + (Dot(c, a) * lengthB));
            depth = (std::min)(depth, DistanceTo(a, b, c));
        }
        return std::abs(seen) > k_HalfSphere ? depth : 0.0f;
    }

    auto PlaceOf(const ContactBody& body, const SurfacePoint& point, std::span<const Vec3> places) -> Vec3
    {
        const std::array<std::uint32_t, 3>& corners{ body.Triangles[point.Triangle] };
        Vec3 place{};
        for (std::size_t corner{ 0 }; corner < corners.size(); ++corner) place = Add(place, Scale(places[corners[corner]], point.Shares[corner]));
        return place;
    }

    auto HeaviestNode(const SkinVertex& vertex) -> std::int16_t
    {
        const auto heaviest{ std::ranges::max_element(vertex.Weights) - vertex.Weights.begin() };
        return static_cast<std::int16_t>(vertex.Nodes[static_cast<std::size_t>(heaviest)]);
    }
}

namespace Animation::Contact::System
{
    auto PartName(SolidPart part) -> std::string_view
    {
        return part < SolidPart::Count ? k_PartNames[static_cast<std::size_t>(part)] : k_PartNames.front();
    }

    auto PartOf(const Rig& rig, std::int16_t node) -> SolidPart
    {
        const std::int16_t carrier{ CarrierOf(rig, node) };
        return carrier == k_NoNode ? SolidPart::None : NamedPart(rig.Names[static_cast<std::size_t>(carrier)]);
    }

    auto SkinMesh(const Rig& rig, std::span<const SkinVertex> vertices, std::span<const BoneMatrix> nodes) -> std::vector<Vec3>
    {
        std::vector<Vec3> places{};
        places.reserve(vertices.size());
        for (const SkinVertex& vertex : vertices)
        {
            Vec3 place{};
            for (std::size_t k{ 0 }; k < vertex.Nodes.size(); ++k)
            {
                const std::size_t node{ vertex.Nodes[k] };
                if (vertex.Weights[k] > 0.0f && node < nodes.size()) place = Add(place, Scale(Carry(rig.Rest[node], nodes[node], vertex.Position), vertex.Weights[k]));
            }
            places.push_back(place);
        }
        return places;
    }

    auto MakeContactBody(const Rig& rig, std::vector<SkinVertex> vertices, std::vector<std::array<std::uint32_t, 3>> triangles) -> ContactBody
    {
        ContactBody body{ .Vertices = std::move(vertices), .Triangles = std::move(triangles) };

        std::map<std::int16_t, std::vector<Vec3>> carried{};
        for (const SkinVertex& vertex : body.Vertices)
        {
            const std::int16_t carrier{ CarrierOf(rig, HeaviestNode(vertex)) };
            if (carrier != k_NoNode) carried[carrier].push_back(vertex.Position);
        }
        for (const auto& [node, places] : carried)
        {
            if (places.size() < k_MinVertices) continue;

            Solid& solid{ body.Solids.emplace_back(Solid{ .Node = node, .Part = PartOf(rig, node) }) };
            for (const Vec3& place : places) solid.Middle = Add(solid.Middle, Scale(place, 1.0f / static_cast<float>(places.size())));
            for (const Vec3& place : places) solid.Radius = (std::max)(solid.Radius, Distance(place, solid.Middle));
            for (std::size_t face{ 0 }; face < k_SolidFaces; ++face)
            {
                solid.Reach[face] = -std::numeric_limits<float>::infinity();
                for (const Vec3& place : places) solid.Reach[face] = (std::max)(solid.Reach[face], Dot(FaceDirections()[face], place));
            }
        }

        for (const auto& [a, b, c] : body.Triangles)
        {
            const std::int16_t carrier{ CarrierOf(rig, HeaviestNode(body.Vertices[a])) };
            const auto solid{ std::ranges::find(body.Solids, carrier, &Solid::Node) };
            if (solid != body.Solids.end()) solid->Surface.push_back({ body.Vertices[a].Position, body.Vertices[b].Position, body.Vertices[c].Position });
        }

        std::vector<Vec3> rest{};
        rest.reserve(body.Vertices.size());
        for (const SkinVertex& vertex : body.Vertices) rest.push_back(vertex.Position);
        for (std::uint32_t index{ 0 }; index < body.Triangles.size(); ++index)
        {
            const auto& [a, b, c]{ body.Triangles[index] };
            const float longest{ (std::max)({ Distance(rest[a], rest[b]), Distance(rest[b], rest[c]), Distance(rest[c], rest[a]) }) };
            const int steps{ static_cast<int>(std::ceil(longest / k_PointSpacing)) };
            const SolidPart part{ PartOf(rig, HeaviestNode(body.Vertices[a])) };
            if (part == SolidPart::None || steps <= 0) continue;

            // The middle of each of the small triangles that stand on the side of the first corner.
            for (int row{ 0 }; row < steps; ++row)
            {
                for (int column{ 0 }; row + column < steps; ++column)
                {
                    const float second{ (static_cast<float>(row) + (1.0f / 3.0f)) / static_cast<float>(steps) };
                    const float third{ (static_cast<float>(column) + (1.0f / 3.0f)) / static_cast<float>(steps) };
                    SurfacePoint point{ .Triangle = index, .Shares = { 1.0f - second - third, second, third }, .Part = part };
                    const Vec3 place{ PlaceOf(body, point, rest) };
                    for (const Solid& solid : body.Solids)
                    {
                        float& depth{ point.RestDepth[static_cast<std::size_t>(solid.Part)] };
                        if (AreApart(part, solid.Part)) depth = (std::max)(depth, DepthIn(solid, place, 0.0f));
                    }
                    body.Points.push_back(point);
                }
            }
        }
        return body;
    }

    auto FindContacts(const Rig& rig, const ContactBody& body, std::span<const BoneMatrix> nodes) -> ContactReading
    {
        if (!rig.IsValid || nodes.size() != rig.Rest.size()) return {};

        const std::vector<Vec3> places{ SkinMesh(rig, body.Vertices, nodes) };
        std::vector<Vec3> middles{};
        for (const Solid& solid : body.Solids)
        {
            const auto node{ static_cast<std::size_t>(solid.Node) };
            middles.push_back(Carry(rig.Rest[node], nodes[node], solid.Middle));
        }

        ContactReading reading{ .TriangleDepths = std::vector<float>(body.Triangles.size()) };
        std::map<std::pair<SolidPart, SolidPart>, PartContact> pairs{};
        for (const SurfacePoint& point : body.Points)
        {
            const Vec3 place{ PlaceOf(body, point, places) };
            for (const Solid& solid : body.Solids)
            {
                if (!AreApart(point.Part, solid.Part)) continue;

                const auto node{ static_cast<std::size_t>(solid.Node) };
                if (Distance(place, middles[static_cast<std::size_t>(&solid - body.Solids.data())]) >= solid.Radius) continue;

                const float atRest{ point.RestDepth[static_cast<std::size_t>(solid.Part)] };
                const float depth{ DepthIn(solid, Carry(nodes[node], rig.Rest[node], place), atRest + k_Rounding) - atRest };
                if (depth <= k_Rounding) continue;

                float& triangle{ reading.TriangleDepths[point.Triangle] };
                triangle = (std::max)(triangle, depth);
                const auto [first, second]{ std::minmax(point.Part, solid.Part) };
                PartContact& contact{ pairs[std::pair{ first, second }] };
                if (depth > contact.Depth) contact = PartContact{ .First = first, .Second = second, .Depth = depth, .Place = place };
            }
        }

        for (const auto& [parts, contact] : pairs) reading.Contacts.push_back(contact);
        std::ranges::sort(reading.Contacts, std::ranges::greater{}, &PartContact::Depth);
        return reading;
    }
}