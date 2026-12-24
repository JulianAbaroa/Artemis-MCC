export module Animation.Edit.Type;

import Common.Math.Type;
import std;

export namespace Animation::Edit::Type
{
    inline constexpr double k_DegreesPerRadian{ 180.0 / std::numbers::pi };

    enum class BodySide : std::uint8_t
    {
        Left,
        Right
    };

    enum class LimbKind : std::uint8_t
    {
        Arm,
        Leg
    };

    // A bone the editor of poses offers, by its humanoid slot. Next is the slot the bone goes to, empty for one that goes up.
    // note: The other nodes (twist, armor) follow these. The fingers have their own controls.
    struct EditBone
    {
        std::string_view Group{};
        std::string_view Label{};
        std::string_view Slot{};
        std::string_view Next{};
    };

    inline constexpr std::array<EditBone, 22> k_EditBones{ {
        { "Head and neck", "Head", "head", "" },
        { "Head and neck", "Neck", "neck", "head" },
        { "Spine", "Upper back", "upper_chest", "neck" },
        { "Spine", "Middle back", "chest", "upper_chest" },
        { "Spine", "Lower back", "spine", "chest" },
        { "Hips", "Hips", "hips", "" },
        { "Left arm", "Left shoulder", "left_shoulder", "left_upper_arm" },
        { "Left arm", "Left upper arm", "left_upper_arm", "left_lower_arm" },
        { "Left arm", "Left forearm", "left_lower_arm", "left_hand" },
        { "Right arm", "Right shoulder", "right_shoulder", "right_upper_arm" },
        { "Right arm", "Right upper arm", "right_upper_arm", "right_lower_arm" },
        { "Right arm", "Right forearm", "right_lower_arm", "right_hand" },
        { "Hands", "Left hand", "left_hand", "left_middle_proximal" },
        { "Hands", "Right hand", "right_hand", "right_middle_proximal" },
        { "Left leg", "Left thigh", "left_upper_leg", "left_lower_leg" },
        { "Left leg", "Left shin", "left_lower_leg", "left_foot" },
        { "Left leg", "Left foot", "left_foot", "left_toes" },
        { "Left leg", "Left toes", "left_toes", "" },
        { "Right leg", "Right thigh", "right_upper_leg", "right_lower_leg" },
        { "Right leg", "Right shin", "right_lower_leg", "right_foot" },
        { "Right leg", "Right foot", "right_foot", "right_toes" },
        { "Right leg", "Right toes", "right_toes", "" } } };

    // What the three angles of a bone turn about, in the axes of the model at rest, all of length 1 and at right angles.
    struct BoneAxes
    {
        // Takes the end of the bone forward, or up when the bone already points forward (IsLevel, a foot).
        Common::Math::Type::Vec3 Forward{};

        // Takes the end of the bone away from the body, or to the right for a bone in the middle, or up when it already points to a side (IsAcross, a shoulder).
        Common::Math::Type::Vec3 Sideways{};

        // Along the bone. Turns its front away from the body, or to the right for a bone in the middle.
        Common::Math::Type::Vec3 Twist{};
        bool IsLevel{ false };
        bool IsAcross{ false };
    };

    // The turn of a bone from its rest in degrees: where its end goes, and the twist about itself before that.
    struct BoneAngles
    {
        float Forward{ 0.0f };
        float Sideways{ 0.0f };
        float Twist{ 0.0f };
    };

    enum class Finger : std::uint8_t
    {
        Thumb,
        Index,
        Middle,
        Ring,
        Little
    };

    inline constexpr std::size_t k_FingerCount{ 5 };
    inline constexpr std::size_t k_FingerJoints{ 3 };

    // How a finger is bent.
    struct FingerBend
    {
        // 0 straight as in the rest, 1 as in a fist. Of a thumb, its two last joints.
        float Curl{ 0.0f };

        // Degrees from the rest, away from the middle finger, and of the middle one toward the index. Of a thumb, away from the index.
        float Spread{ 0.0f };

        // Degrees a thumb goes over the palm. The others do not have it.
        float Cross{ 0.0f };
    };

    enum class HandShape : std::uint8_t
    {
        Relaxed,
        Fist,
        Point,
        ThumbUp
    };

    inline constexpr std::size_t k_HandShapeCount{ 4 };

    // The degrees about x, y and z of each joint of each finger of the right hand in each shape, as in the table of Data/README.md. The left hand is their mirror.
    inline constexpr double k_HandShapes[k_HandShapeCount][k_FingerCount][k_FingerJoints][3]{
        { { { -1, 5, 2 }, { 0, 6, 2 }, { 0, 10, 3 } }, { { 7, 1, 8 }, { 12, 0, 13 }, { 7, 0, 7 } },
            { { 10, 1, 9 }, { 17, 0, 14 }, { 10, 1, 8 } }, { { 14, 1, 9 }, { 21, 0, 14 }, { 13, 1, 8 } },
            { { 17, 1, 7 }, { 20, 1, 9 }, { 13, 1, 6 } } },
        { { { 18, 26, 46 }, { -18, -22, -36 }, { -14, -15, -26 } }, { { 39, -7, 47 }, { 54, -22, 59 }, { 36, -8, 39 } },
            { { 48, -9, 42 }, { 65, -24, 52 }, { 43, -8, 36 } }, { { 56, -10, 34 }, { 75, -22, 43 }, { 50, -7, 31 } },
            { { 65, -7, 23 }, { 85, -15, 31 }, { 55, -4, 23 } } },
        { { { 27, 41, 58 }, { -18, -23, -36 }, { -15, -16, -27 } }, { { -4, -1, -4 }, { -9, -2, -10 }, { -7, -1, -7 } },
            { { 48, -9, 42 }, { 65, -24, 52 }, { 43, -8, 36 } }, { { 56, -10, 34 }, { 75, -22, 43 }, { 50, -7, 31 } },
            { { 65, -7, 23 }, { 85, -15, 31 }, { 55, -4, 23 } } },
        { { { 27, -55, -16 }, { 5, -13, 3 }, { 0, 0, 0 } }, { { 39, -7, 47 }, { 54, -22, 59 }, { 36, -8, 39 } },
            { { 48, -9, 42 }, { 65, -24, 52 }, { 43, -8, 36 } }, { { 56, -10, 34 }, { 75, -22, 43 }, { 50, -7, 31 } },
            { { 65, -7, 23 }, { 85, -15, 31 }, { 55, -4, 23 } } } };
}