export module Animation.Correction.Type;

import Common.Math.Type;
import Animation.Skeleton.Type;
import Animation.Player.Type;
import std;

namespace
{
    using Animation::Skeleton::Type::k_NoTurn;
}

export namespace Animation::Correction::Type
{
    inline constexpr std::uint32_t k_CorrectionVersion{ 1 };

    // The most corrections of a clip and the most keys of one, and the longest time of any of them, in seconds.
    inline constexpr std::size_t k_MaxCorrections{ 256 };
    inline constexpr std::size_t k_MaxCorrectionKeys{ 64 };
    inline constexpr double k_MaxCorrectionSeconds{ 3600.0 };

    // Add turns each of its bones some more, over what the clip does. Replace puts its own pose in place of the one of the clip, the whole body.
    enum class CorrectionKind : std::uint8_t
    {
        Add,
        Replace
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

    struct ClipCorrection
    {
        CorrectionKind Kind{ CorrectionKind::Add };
        std::string Name{};
        bool IsOn{ true };
        CorrectionSpan Span{};

        // In the order of their time, one or more.
        std::vector<CorrectionKey> Keys{};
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

    // A correction joined to a model. Missing has the bones the model does not have, which are left out.
    struct BoundCorrection
    {
        CorrectionKind Kind{ CorrectionKind::Add };
        bool IsOn{ true };
        CorrectionSpan Span{};
        std::vector<BoundKey> Keys{};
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
}