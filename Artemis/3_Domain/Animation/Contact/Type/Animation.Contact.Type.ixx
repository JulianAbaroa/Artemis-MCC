export module Animation.Contact.Type;

import Common.Math.Type;
import Animation.Skeleton.Type;
import std;

namespace
{
    using Animation::Skeleton::Type::k_NoNode;
}

export namespace Animation::Contact::Type
{
    // The parts of a body that can go into one another.
    enum class SolidPart : std::uint8_t
    {
        None,
        Head,
        Neck,
        Chest,
        Belly,
        Hips,
        LeftUpperArm,
        LeftForearm,
        LeftHand,
        RightUpperArm,
        RightForearm,
        RightHand,
        LeftThigh,
        LeftCalf,
        LeftFoot,
        RightThigh,
        RightCalf,
        RightFoot,
        Count
    };

    inline constexpr std::size_t k_PartCount{ static_cast<std::size_t>(SolidPart::Count) };

    // The directions a solid is closed in. This many leave a rounding of 1% of its size.
    inline constexpr std::size_t k_SolidFaces{ 128 };

    // A vertex of the mesh of a model at rest and the nodes that carry it, with weights that add up to 1.
    struct SkinVertex
    {
        Common::Math::Type::Vec3 Position{};
        std::array<std::uint8_t, 4> Nodes{};
        std::array<float, 4> Weights{};
    };

    // What one node carries, in the axes of the model at rest: the closed shape around its vertices (how far it goes in each direction), and its own surface,
    // which says what is really inside. The closed shape alone fills hollows, as the one of the armor around the neck.
    struct Solid
    {
        std::int16_t Node{ k_NoNode };
        SolidPart Part{ SolidPart::None };
        std::array<float, k_SolidFaces> Reach{};
        std::vector<std::array<Common::Math::Type::Vec3, 3>> Surface{};

        // A ball it is all inside of, to leave out quickly what is far.
        Common::Math::Type::Vec3 Middle{};
        float Radius{};
    };

    // A place on a triangle of the mesh and how deep it already is in each part at rest: armor is worn one piece inside another.
    struct SurfacePoint
    {
        std::uint32_t Triangle{};
        std::array<float, 3> Shares{};
        SolidPart Part{ SolidPart::None };
        std::array<float, k_PartCount> RestDepth{};
    };

    // The mesh of a model made ready to look for contacts.
    struct ContactBody
    {
        std::vector<SkinVertex> Vertices{};
        std::vector<std::array<std::uint32_t, 3>> Triangles{};
        std::vector<Solid> Solids{};
        std::vector<SurfacePoint> Points{};
    };

    // A part that is inside another one, deeper than at rest.
    struct PartContact
    {
        SolidPart First{ SolidPart::None };
        SolidPart Second{ SolidPart::None };

        // In world units, and the deepest place in the space of the pose.
        float Depth{};
        Common::Math::Type::Vec3 Place{};
    };

    struct ContactReading
    {
        // One per pair of parts, the deepest first.
        std::vector<PartContact> Contacts{};

        // How deep each triangle of the mesh is in a part that is not its own, to paint it.
        std::vector<float> TriangleDepths{};
    };
}