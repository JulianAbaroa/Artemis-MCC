export module Blam.Layout.Pose.Type:Quantized;

import :Frame;

import Common.Engine.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
}

export namespace Blam::Layout::Pose::Type
{
    // Steps of the fixed point of a position in one world unit: 1 / 2048 wu keeps the error under 1 / 4096 wu and a coordinate of 1e6 wu inside an int32.
    inline constexpr double k_PositionStepsPerUnit{ 2048.0 };

    // Bits of each of the three components kept of a rotation. 15 bits and the 2 of the index of the largest component fill 47 of the 48 bits of 6 bytes.
    inline constexpr std::uint32_t k_RotationBits{ 15 };

    // Greatest code of a rotation component.
    inline constexpr std::uint16_t k_RotationCodeMax{ (1u << k_RotationBits) - 1 };

    // Greatest absolute value of a component that is not the largest of a unit quaternion: 1 / sqrt(2), so the range of the code is not wasted.
    inline constexpr double k_RotationComponentLimit{ 0.70710678118654752440 };

    // A scale this close to 1 is taken as 1 (a pose with every node like that keeps no scale at all).
    inline constexpr float k_ScaleTolerance{ 1e-6f };

    // A rotation as smallest-three: the index of the largest component of the quaternion (x y z w as 0 to 3, its sign forced positive) and the codes of the
    // other three, in order, as (c + limit) / (2 limit) of k_RotationCodeMax.
    struct QuantizedRotation
    {
        std::uint8_t Largest{ 3 };
        std::array<std::uint16_t, 3> Codes{};

        friend auto operator==(const QuantizedRotation&, const QuantizedRotation&) -> bool = default;
    };

    // PoseObject with every number as the format keeps it. Writing and reading it back gives the same values.
    struct QuantizedPoseObject
    {
        std::uint32_t Handle{};
        std::uint32_t OwnerPlayer{ k_NoHandle };
        std::uint32_t ParentHandle{ k_NoHandle };
        PoseRole Role{};
        PosePart Part{};
        bool IsHidden{};
        std::uint8_t Team{};
        std::uint32_t DefinitionIndex{};
        // World position of each node in steps of 1 / k_PositionStepsPerUnit. The root is node 0.
        std::vector<std::array<std::int32_t, 3>> Positions{};
        // Same size as Positions.
        std::vector<QuantizedRotation> Rotations{};
        // Empty when every node has scale 1, else one per node.
        std::vector<float> Scales{};
        std::optional<PoseAppearance> Appearance{};

        friend auto operator==(const QuantizedPoseObject&, const QuantizedPoseObject&) -> bool = default;
    };

    struct QuantizedPoseFrame
    {
        std::uint32_t MatchId{};
        std::uint32_t GameTick{};
        std::uint32_t MapId{};
        std::string MapVariantName{};
        std::uint64_t MapVariantHash{};
        std::vector<QuantizedPoseObject> Objects{};

        friend auto operator==(const QuantizedPoseFrame&, const QuantizedPoseFrame&) -> bool = default;
    };

    // An appearance of a PoseBlock, once for all the objects that have it, and a number made of its bytes: equal appearances have the same one in every block.
    struct PoseBlockAppearance
    {
        PoseAppearance Value{};
        std::uint32_t Key{};
    };

    // An object of a PoseBlock: the values of a QuantizedPoseObject, with its nodes and its appearance in the arrays of the block.
    // note: Its spans and its pointer point into the block and are good while the block lives.
    struct PoseBlockObject
    {
        std::uint32_t Handle{};
        std::uint32_t OwnerPlayer{ k_NoHandle };
        std::uint32_t ParentHandle{ k_NoHandle };
        PoseRole Role{};
        PosePart Part{};
        bool IsHidden{};
        std::uint8_t Team{};
        std::uint32_t DefinitionIndex{};
        // As in QuantizedPoseObject: the root is node 0, Rotations has the size of Positions, and Scales is empty when every node has scale 1.
        std::span<const std::array<std::int32_t, 3>> Positions{};
        std::span<const QuantizedRotation> Rotations{};
        std::span<const float> Scales{};
        // The last appearance the object had, null when the file has none of it. It is shared, so who draws the object can keep it after the block.
        const std::shared_ptr<const PoseBlockAppearance>* Appearance{ nullptr };
    };

    // A frame of a PoseBlock. Its map is the one of the PoseBlockInfo.
    struct PoseBlockFrame
    {
        std::uint32_t MatchId{};
        std::uint32_t GameTick{};
        std::span<const PoseBlockObject> Objects{};
    };

    // A whole block decoded into a few arrays (TL2 P3), to be shared by every run that plays from it: nothing of it is copied by run, and it is freed at once.
    // note: Immutable once ReadPoses gave it. It moves (the arrays stay where they are) and does not copy, because its spans point into itself.
    struct PoseBlock
    {
        PoseBlock() = default;
        ~PoseBlock() = default;
        PoseBlock(PoseBlock&&) noexcept = default;
        auto operator=(PoseBlock&&) noexcept -> PoseBlock& = default;
        PoseBlock(const PoseBlock&) = delete;
        auto operator=(const PoseBlock&) -> PoseBlock& = delete;

        // Why the block cannot be read, empty when it was. Then it has no frames.
        std::string Reason{};
        std::vector<PoseBlockFrame> Frames{};

        // What the spans point into: the objects of every frame in order, and the nodes of every object in order.
        std::vector<PoseBlockObject> Objects{};
        std::vector<std::array<std::int32_t, 3>> Positions{};
        std::vector<QuantizedRotation> Rotations{};
        std::vector<float> Scales{};
        std::vector<std::shared_ptr<const PoseBlockAppearance>> Appearances{};
    };
}