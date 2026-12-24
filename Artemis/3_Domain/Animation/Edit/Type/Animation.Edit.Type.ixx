export module Animation.Edit.Type;

import Common.Math.Type;
import std;

export namespace Animation::Edit::Type
{
    enum class BodySide : std::uint8_t
    {
        Left,
        Right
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
}