export module Animation.Correction.Type;

import Common.Math.Type;
import Animation.Skeleton.Type;
import Animation.Player.Type;
import Animation.Limb.Type;
import std;

namespace
{
    using Animation::Skeleton::Type::k_NoTurn;
    using Animation::Limb::Type::k_ElbowSide;
    using Animation::Limb::Type::k_KneeSide;
}

export namespace Animation::Correction::Type
{
    inline constexpr std::uint32_t k_CorrectionVersion{ 1 };

    // The most corrections of a clip and the most keys of one, and the longest time of any of them, in seconds.
    inline constexpr std::size_t k_MaxCorrections{ 256 };
    inline constexpr std::size_t k_MaxCorrectionKeys{ 64 };
    inline constexpr double k_MaxCorrectionSeconds{ 3600.0 };

    // Add turns each of its bones some more, over what the clip does. Replace puts its own pose in place of the one of the clip, the whole body.
    // Contact takes a hand or a foot to a place that does not move, bending the arm or the leg.
    enum class CorrectionKind : std::uint8_t
    {
        Add,
        Replace,
        Contact
    };

    // When a correction works, in seconds of the clip: it comes in before At, is all in from At on while it holds, and goes out after that.
    struct CorrectionSpan
    {
        double At{ 0.0 };
        double Enter{ 0.3 };
        double Hold{ 0.0 };
        double Exit{ 0.3 };
    };

    struct NodeTurn
    {
        std::string Node{};
        std::array<double, 4> Turn{ k_NoTurn };
    };

    // What a correction does at a moment, in seconds from its At. The turn of Add goes before the one of the clip, in the axes of the parent, and the one of Replace
    // is from the rest, as in a clip. A bone that is not here is not turned. Hips is added to the offset of the clip, or takes its place.
    struct CorrectionKey
    {
        double At{ 0.0 };
        Common::Math::Type::Vec3 Hips{};
        std::vector<NodeTurn> Turns{};
    };

    // A hand or a foot that a contact holds: its name, which is the slot of its joint, the slots of the limb and where a straight one bends to.
    struct ContactLimb
    {
        std::string_view Name{};
        std::array<std::string_view, 3> Slots{};
        Common::Math::Type::Vec3 Front{};
    };

    inline constexpr std::array<ContactLimb, 4> k_ContactLimbs{ {
        { "right_hand", { "right_upper_arm", "right_lower_arm", "right_hand" }, k_ElbowSide },
        { "left_hand", { "left_upper_arm", "left_lower_arm", "left_hand" }, k_ElbowSide },
        { "right_foot", { "right_upper_leg", "right_lower_leg", "right_foot" }, k_KneeSide },
        { "left_foot", { "left_upper_leg", "left_lower_leg", "left_foot" }, k_KneeSide } } };

    // Where a contact holds the wrist or the ankle: its place and, when it has one, its turn from the rest, both in the space of the model, so they go with the place and
    // the heading of the actor and not with its body.
    struct ContactPlace
    {
        std::string Limb{};
        Common::Math::Type::Vec3 Position{};
        std::optional<std::array<double, 4>> Turn{};
    };

    struct ClipCorrection
    {
        CorrectionKind Kind{ CorrectionKind::Add };
        std::string Name{};
        bool IsOn{ true };
        CorrectionSpan Span{};

        // In the order of their time, one or more. Of a contact, none.
        std::vector<CorrectionKey> Keys{};

        // Only of a contact.
        ContactPlace Contact{};
    };

    // The corrections of a clip, in the order they are put on inside their kind.
    struct CorrectionList
    {
        std::string Clip{};
        std::string Skeleton{};
        std::vector<ClipCorrection> Items{};
    };

    struct CorrectionReading
    {
        std::optional<CorrectionList> List{};
        std::string Problem{};
    };

    // A key with the turns of every node of a rig.
    struct BoundKey
    {
        double At{ 0.0 };
        Animation::Player::Type::NodePose Pose{};
    };

    // A correction joined to a model. Missing has the bones the model does not have, which are left out. Joints is the
    // limb of a contact, nothing when the model does not have it.
    struct BoundCorrection
    {
        CorrectionKind Kind{ CorrectionKind::Add };
        bool IsOn{ true };
        CorrectionSpan Span{};
        std::vector<BoundKey> Keys{};
        ContactPlace Contact{};
        std::optional<std::array<std::size_t, 3>> Joints{};
        Common::Math::Type::Vec3 Front{};
        std::vector<std::string> Missing{};
    };

    struct BoundCorrections
    {
        std::vector<BoundCorrection> Items{};
    };

    // Where a correction is at a second: the seconds since its At, and how much of it there is, from 0 to 1.
    struct CorrectionMoment
    {
        double Offset{ 0.0 };
        double Weight{ 0.0 };
    };

    // The second at which a contact is the farthest from its place, and how far it is, in world units.
    struct ContactMiss
    {
        double Seconds{ 0.0 };
        float Distance{ 0.0f };
    };
}