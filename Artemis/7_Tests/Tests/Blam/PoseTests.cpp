#include <gtest/gtest.h>
// The zstd of Blam.Layout, to tamper with the content of a block.
#include "../../../External/zstd/lib/zstd.h"

import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Tests.Support.Pose;
import std;

// The .gpose format of Blam.Layout (GRAB.1 A, DA0429): the quantization of a pose and the file written and read back, in memory.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;

    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseAppearance;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockHeader;
    using Blam::Layout::Pose::Type::PoseFileInfo;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseStream;
    using Blam::Layout::Pose::Type::PoseWriterOptions;
    using Blam::Layout::Pose::Type::PoseWriterState;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Layout::Pose::Type::QuantizedRotation;
    using Blam::Layout::Object::Type::Constant::k_RegionBlockMaxSize;
    using Blam::Layout::Pose::Type::k_PoseMapVariantNameBytes;
    using Blam::Layout::Pose::Type::k_PoseStreamCount;
    using Blam::Layout::Pose::Type::k_PoseVersion;
    using Tests::Support::Pose::AngleBetween;
    using Tests::Support::Pose::MakeObject;
    using Tests::Support::Pose::NodeOf;
    using Tests::Support::Pose::RandomRotation;
    using Tests::Support::Pose::RotationOf;
    using Tests::Support::Pose::Step;
    using Tests::Support::Pose::ToVersion1;

    // Angle the round trip of a rotation may lose, and what the positions may lose (half a step, plus the float rounding of the number itself).
    constexpr double k_MaxAngle{ 2e-4 };
    constexpr double k_HalfStep{ 1.0 / 4096.0 };

    auto IdentityRotation() -> std::array<float, 9>
    {
        return { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    }

    auto RoundTripRotation(const std::array<float, 9>& rotation) -> std::array<float, 9>
    {
        return Codec::DequantizeRotation(Codec::QuantizeRotation(rotation));
    }

    // return: The objects of one frame, quantized.
    auto QuantizedOf(std::uint32_t matchId, std::uint32_t mapId, std::uint32_t tick, std::vector<PoseObject> objects) -> QuantizedPoseFrame
    {
        return Codec::Quantize(PoseFrame{ .MatchId = matchId, .GameTick = tick, .MapId = mapId, .Objects = std::move(objects) });
    }

    // return: Frames every 4 ticks of objects that move a little each time, quantized.
    auto MakeFrames(std::uint32_t matchId, std::uint32_t mapId, std::uint32_t firstTick, std::size_t count, std::size_t objectCount, std::size_t nodeCount,
        unsigned seed) -> std::vector<QuantizedPoseFrame>
    {
        std::mt19937 random{ seed };
        std::vector<PoseObject> objects{};
        for (std::size_t index{ 0 }; index < objectCount; ++index)
        {
            objects.push_back(MakeObject(0xE000'0000u + static_cast<std::uint32_t>(index), nodeCount, random, 100.0f + (10.0f * index), -50.0f, 20.0f));
        }

        std::vector<QuantizedPoseFrame> frames{};
        for (std::size_t frame{ 0 }; frame < count; ++frame)
        {
            for (PoseObject& object : objects) Step(object, 0.05f, 0.02f, 0.001f, 0.01);
            frames.push_back(QuantizedOf(matchId, mapId, firstTick + static_cast<std::uint32_t>(4 * frame), objects));
        }
        return frames;
    }

    constexpr PoseFileInfo k_Info{ .Version = 1, .Pid = 4321, .StartUnixSeconds = 1'700'000'000, .SampleEveryTicks = 4 };

    // Writes the frames of a file. Without a footer the last block is flushed and the file ends there, as after a crash.
    auto WriteAll(const std::vector<QuantizedPoseFrame>& frames, const PoseWriterOptions& options = {}, bool isFooter = true, PoseWriterState* kept = nullptr)
        -> std::string
    {
        std::ostringstream stream{};
        PoseWriterState state{};
        Codec::WriteFileHeader(stream, state, k_Info, options);
        for (const QuantizedPoseFrame& frame : frames) Codec::WriteFrame(stream, state, frame);

        if (isFooter) Codec::WriteFooter(stream, state);
        else Codec::Flush(stream, state);

        if (kept != nullptr) *kept = std::move(state);
        return stream.str();
    }

    struct ReadBack
    {
        PoseReaderState State{};
        std::string OpenReason{};
        std::vector<QuantizedPoseFrame> Frames{};
        // The reason of each block that could not be read.
        std::vector<std::string> Reasons{};
    };

    auto ReadAll(const std::string& bytes) -> ReadBack
    {
        ReadBack back{};
        std::istringstream stream{ bytes };
        back.OpenReason = Codec::OpenReader(stream, back.State);
        if (!back.OpenReason.empty()) return back;

        for (std::size_t block{ 0 }; block < back.State.Blocks.size(); ++block)
        {
            auto result{ Codec::ReadBlock(stream, back.State, block) };
            if (!result.Reason.empty()) back.Reasons.push_back(result.Reason);
            for (QuantizedPoseFrame& frame : result.Frames) back.Frames.push_back(std::move(frame));
        }
        return back;
    }

    // Compares every field a PoseBlock keeps with what ReadBlock gave.
    auto ExpectSameBlock(const PoseBlock& block, const Blam::Layout::Pose::Type::PoseBlockResult& result) -> void
    {
        EXPECT_EQ(block.Reason, result.Reason);
        ASSERT_EQ(block.Frames.size(), result.Frames.size());
        for (std::size_t frame{ 0 }; frame < block.Frames.size(); ++frame)
        {
            EXPECT_EQ(block.Frames[frame].MatchId, result.Frames[frame].MatchId);
            EXPECT_EQ(block.Frames[frame].GameTick, result.Frames[frame].GameTick);
            ASSERT_EQ(block.Frames[frame].Objects.size(), result.Frames[frame].Objects.size());
            for (std::size_t index{ 0 }; index < block.Frames[frame].Objects.size(); ++index)
            {
                const auto& got{ block.Frames[frame].Objects[index] };
                const auto& expected{ result.Frames[frame].Objects[index] };
                EXPECT_EQ(got.Handle, expected.Handle);
                EXPECT_EQ(got.OwnerPlayer, expected.OwnerPlayer);
                EXPECT_EQ(got.ParentHandle, expected.ParentHandle);
                EXPECT_EQ(got.Role, expected.Role);
                EXPECT_EQ(got.Part, expected.Part);
                EXPECT_EQ(got.IsHidden, expected.IsHidden);
                EXPECT_EQ(got.Team, expected.Team);
                EXPECT_EQ(got.DefinitionIndex, expected.DefinitionIndex);
                EXPECT_TRUE(std::ranges::equal(got.Positions, expected.Positions));
                EXPECT_TRUE(std::ranges::equal(got.Rotations, expected.Rotations));
                EXPECT_TRUE(std::ranges::equal(got.Scales, expected.Scales));
                ASSERT_EQ(got.Appearance != nullptr, expected.Appearance.has_value());
                if (got.Appearance != nullptr) EXPECT_EQ((*got.Appearance)->Value, *expected.Appearance);
            }
        }
    }

    // Compares both readers over every block of a file.
    auto ExpectSameReaders(const std::string& bytes) -> void
    {
        std::istringstream stream{ bytes };
        PoseReaderState state{};
        ASSERT_TRUE(Codec::OpenReader(stream, state).empty());
        for (std::size_t block{ 0 }; block <= state.Blocks.size(); ++block)
        {
            const auto result{ Codec::ReadBlock(stream, state, block) };
            ExpectSameBlock(Codec::ReadPoses(stream, state, block), result);
        }
    }

    // return: Frames where objects are new, lost, reordered, change their node count (also to zero) and have scales and appearances.
    auto MakeRichFrames() -> std::vector<QuantizedPoseFrame>
    {
        std::mt19937 random{ 31 };
        PoseObject a{ MakeObject(0xD000'0001, 8, random, 1, 2, 3) };
        PoseObject b{ MakeObject(0xD000'0002, 5, random, 4, 5, 6) };
        PoseObject c{ MakeObject(0xD000'0003, 0, random, 7, 8, 9) };
        std::vector<QuantizedPoseFrame> frames{};
        const auto add{ [&](std::vector<PoseObject> objects) { frames.push_back(QuantizedOf(1, 1, static_cast<std::uint32_t>(4 * frames.size()), std::move(objects))); } };

        add({ a, b });
        b.IsHidden = true;
        add({ b, c, a });
        Step(a, 0.05f, 0.02f, 0.001f, 0.01);
        add({ a, c });
        b = MakeObject(0xD000'0002, 11, random, 4, 5, 6);
        add({ a, b, c });
        frames.back().Objects[0].Scales.assign(frames.back().Objects[0].Positions.size(), 2.0f);
        frames.back().Objects[1].Appearance = PoseAppearance{ .Colors = { 1, 2, 3 }, .Regions = { 4 } };
        add({ a, b });
        frames.back().Objects[1].Positions.resize(3);
        frames.back().Objects[1].Rotations.resize(3);
        add({});
        add({ b, a });
        return frames;
    }

    // return: How much the position of a number may differ after the round trip.
    auto PositionTolerance(float value) -> double
    {
        return k_HalfStep + (std::abs(static_cast<double>(value)) * 1.2e-7);
    }
}

// Quantization ---------------------------------------------------------------------------------------------------------------------------------

TEST(PoseQuantizeTests, TenThousandRandomRotationsKeepTheirAngle)
{
    std::mt19937 random{ 20261210 };
    double worst{ 0.0 };
    for (int index{ 0 }; index < 10000; ++index)
    {
        const std::array<float, 9> rotation{ RandomRotation(random) };
        worst = (std::max)(worst, AngleBetween(rotation, RoundTripRotation(rotation)));
    }

    EXPECT_LE(worst, k_MaxAngle);
}

TEST(PoseQuantizeTests, AQuaternionAndItsNegativeGiveTheSameRotation)
{
    std::mt19937 random{ 7 };
    std::normal_distribution<double> gauss{ 0.0, 1.0 };
    for (int index{ 0 }; index < 200; ++index)
    {
        const double x{ gauss(random) };
        const double y{ gauss(random) };
        const double z{ gauss(random) };
        const double w{ gauss(random) };
        EXPECT_EQ(Codec::QuantizeRotation(RotationOf(x, y, z, w)), Codec::QuantizeRotation(RotationOf(-x, -y, -z, -w)));
    }
}

TEST(PoseQuantizeTests, TheIdentityComesBackAsTheIdentity)
{
    const QuantizedRotation quantized{ Codec::QuantizeRotation(IdentityRotation()) };
    EXPECT_EQ(quantized.Largest, 3);
    EXPECT_LE(AngleBetween(IdentityRotation(), Codec::DequantizeRotation(quantized)), k_MaxAngle);
}

TEST(PoseQuantizeTests, QuaternionsWithTwoEqualLargestComponentsKeepTheirAngle)
{
    const double h{ 0.5 };
    const double r{ std::sqrt(0.5) };
    const std::array<std::array<double, 4>, 6> cases{ { { h, h, h, h }, { h, h, h, -h }, { r, r, 0, 0 }, { 0, r, 0, r }, { 0, 0, r, -r }, { r, 0, 0, -r } } };

    for (const auto& q : cases)
    {
        const std::array<float, 9> rotation{ RotationOf(q[0], q[1], q[2], q[3]) };
        EXPECT_LE(AngleBetween(rotation, RoundTripRotation(rotation)), k_MaxAngle);
    }
}

TEST(PoseQuantizeTests, AScaleInTheRotationIsLeftOut)
{
    std::mt19937 random{ 99 };
    for (int index{ 0 }; index < 100; ++index)
    {
        const std::array<float, 9> rotation{ RandomRotation(random) };
        std::array<float, 9> scaled{ rotation };
        for (float& value : scaled) value *= 2.5f;

        EXPECT_LE(AngleBetween(rotation, RoundTripRotation(scaled)), k_MaxAngle);
    }
}

TEST(PoseQuantizeTests, ARotationThatIsNotFiniteIsTheIdentity)
{
    std::array<float, 9> rotation{ IdentityRotation() };
    rotation[4] = std::numeric_limits<float>::quiet_NaN();
    const std::array<float, 9> back{ RoundTripRotation(rotation) };

    EXPECT_LE(AngleBetween(IdentityRotation(), back), k_MaxAngle) << "a NaN basis vector is replaced by its axis";
}

TEST(PoseQuantizeTests, PositionsRoundTripWithinHalfAStep)
{
    std::mt19937 random{ 5 };
    std::uniform_real_distribution<float> any{ -3000.0f, 3000.0f };
    PoseObject object{ .Handle = 1 };
    for (int node{ 0 }; node < 40; ++node) object.Nodes.push_back(NodeOf(IdentityRotation(), any(random), any(random), any(random)));

    const PoseFrame back{ Codec::Dequantize(Codec::Quantize(PoseFrame{ .Objects = { object } })) };

    ASSERT_EQ(back.Objects.size(), 1u);
    ASSERT_EQ(back.Objects[0].Nodes.size(), object.Nodes.size());
    for (std::size_t node{ 0 }; node < object.Nodes.size(); ++node)
    {
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            EXPECT_NEAR(back.Objects[0].Nodes[node].Translation[axis], object.Nodes[node].Translation[axis], PositionTolerance(object.Nodes[node].Translation[axis]));
        }
    }
}

TEST(PoseQuantizeTests, ANodeFarFromTheRootAndARootFarFromTheOriginKeepTheirPositions)
{
    // 17 wu does not fit in 16 wu (an int16 at 1 / 2048), 100000 wu is where a float has fewer bits than the steps.
    PoseObject object{ .Handle = 2 };
    object.Nodes.push_back(NodeOf(IdentityRotation(), 100000.0f, -100000.0f, 500.0f));
    object.Nodes.push_back(NodeOf(IdentityRotation(), 100017.0f, -100000.0f, 500.0f));
    object.Nodes.push_back(NodeOf(IdentityRotation(), 99960.0f, -99900.5f, 531.25f));

    const PoseFrame back{ Codec::Dequantize(Codec::Quantize(PoseFrame{ .Objects = { object } })) };

    ASSERT_EQ(back.Objects.size(), 1u);
    for (std::size_t node{ 0 }; node < object.Nodes.size(); ++node)
    {
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            EXPECT_NEAR(back.Objects[0].Nodes[node].Translation[axis], object.Nodes[node].Translation[axis], PositionTolerance(object.Nodes[node].Translation[axis]));
        }
    }
}

TEST(PoseQuantizeTests, TheScaleIsKeptOnlyWhenItIsNotOne)
{
    PoseObject unit{ .Handle = 3 };
    unit.Nodes.push_back(NodeOf(IdentityRotation(), 1, 2, 3, 1.0000005f));
    unit.Nodes.push_back(NodeOf(IdentityRotation(), 1, 2, 3, 1.0f));

    PoseObject scaled{ .Handle = 4 };
    scaled.Nodes.push_back(NodeOf(IdentityRotation(), 1, 2, 3, 1.0f));
    scaled.Nodes.push_back(NodeOf(IdentityRotation(), 1, 2, 3, 1.25f));

    const QuantizedPoseFrame quantized{ Codec::Quantize(PoseFrame{ .Objects = { unit, scaled } }) };
    EXPECT_TRUE(quantized.Objects[0].Scales.empty());
    ASSERT_EQ(quantized.Objects[1].Scales.size(), 2u);

    const PoseFrame back{ Codec::Dequantize(quantized) };
    EXPECT_EQ(back.Objects[0].Nodes[0].Scale, 1.0f);
    EXPECT_EQ(back.Objects[1].Nodes[0].Scale, 1.0f);
    EXPECT_EQ(back.Objects[1].Nodes[1].Scale, 1.25f);
}

TEST(PoseQuantizeTests, ANumberThatIsNotFiniteOrTooLargeBecomesAPositionThatFits)
{
    PoseObject object{ .Handle = 5 };
    object.Nodes.push_back(NodeOf(IdentityRotation(), std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 3.0e9f));

    const PoseFrame back{ Codec::Dequantize(Codec::Quantize(PoseFrame{ .Objects = { object } })) };

    EXPECT_EQ(back.Objects[0].Nodes[0].Translation[0], 0.0f);
    EXPECT_EQ(back.Objects[0].Nodes[0].Translation[1], 0.0f);
    EXPECT_GT(back.Objects[0].Nodes[0].Translation[2], 1.0e6f);
}

// File -----------------------------------------------------------------------------------------------------------------------------------------

TEST(PoseFileTests, FramesComeBackExactlyAsQuantized)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(11, 3006, 1000, 60, 5, 30, 1) };
    const ReadBack back{ ReadAll(WriteAll(frames)) };

    EXPECT_TRUE(back.OpenReason.empty());
    EXPECT_FALSE(back.State.IsCut);
    EXPECT_TRUE(back.Reasons.empty());
    EXPECT_EQ(back.State.Info.Pid, k_Info.Pid);
    EXPECT_EQ(back.State.Info.StartUnixSeconds, k_Info.StartUnixSeconds);
    EXPECT_EQ(back.State.Info.SampleEveryTicks, k_Info.SampleEveryTicks);
    EXPECT_EQ(back.State.Info.Version, k_PoseVersion);
    EXPECT_EQ(back.Frames, frames);
}

TEST(PoseFileTests, ObjectsThatAppearDisappearAndChangeOrderComeBackExactly)
{
    std::mt19937 random{ 3 };
    const PoseObject a{ MakeObject(0xA0010001, 12, random, 10, 10, 10) };
    const PoseObject b{ MakeObject(0xA0010002, 5, random, 20, 10, 10) };
    PoseObject c{ MakeObject(0xA0010003, 7, random, 30, 10, 10) };
    PoseObject d{ MakeObject(0xA0010004, 3, random, 40, 10, 10) };
    c.Role = PoseRole::Child;
    d.Role = PoseRole::World;
    d.OwnerPlayer = 0xFFFFFFFF;

    const std::vector<QuantizedPoseFrame> frames{
        QuantizedOf(1, 1, 100, { a, b, c }),
        QuantizedOf(1, 1, 104, { a, c, d }),
        QuantizedOf(1, 1, 108, { d, a }),
        QuantizedOf(1, 1, 112, {}),
        QuantizedOf(1, 1, 116, { a }),
        QuantizedOf(1, 1, 120, { c, b, a, d }) };

    const ReadBack back{ ReadAll(WriteAll(frames)) };
    EXPECT_TRUE(back.Reasons.empty());
    EXPECT_EQ(back.Frames, frames);
}

TEST(PoseFileTests, AnObjectThatDiesAndAnotherInItsSlotWithAnotherSaltAreTwoObjects)
{
    std::mt19937 random{ 4 };
    PoseObject first{ MakeObject(0x00010005, 6, random, 5, 5, 5) };
    PoseObject second{ first };
    second.Handle = 0x00020005;
    second.Role = PoseRole::Child;
    second.OwnerPlayer = 0x00030001;
    second.Appearance = PoseAppearance{ .Colors = { 4, 4 }, .Regions = {} };

    const std::vector<QuantizedPoseFrame> frames{ QuantizedOf(1, 1, 0, { first }), QuantizedOf(1, 1, 4, { second }), QuantizedOf(1, 1, 8, { second }) };
    const ReadBack back{ ReadAll(WriteAll(frames)) };

    EXPECT_TRUE(back.Reasons.empty());
    ASSERT_EQ(back.Frames.size(), 3u);
    EXPECT_EQ(back.Frames[1].Objects[0].Handle, 0x00020005u);
    EXPECT_EQ(back.Frames[1].Objects[0].Role, PoseRole::Child);
    EXPECT_EQ(back.Frames, frames);
}

TEST(PoseFileTests, ThePartOfEveryChildComesBackAndAChangeOfPartIsKept)
{
    std::mt19937 random{ 21 };
    PoseObject biped{ MakeObject(0xB0010001, 4, random, 10, 10, 10) };
    PoseObject equipped{ MakeObject(0xB0010002, 3, random, 11, 10, 10) };
    PoseObject unequipped{ MakeObject(0xB0010003, 3, random, 12, 10, 10) };
    PoseObject ability{ MakeObject(0xB0010004, 3, random, 13, 10, 10) };
    PoseObject other{ MakeObject(0xB0010005, 3, random, 14, 10, 10) };
    PoseObject world{ MakeObject(0xB0010006, 3, random, 15, 10, 10) };
    for (PoseObject* child : { &equipped, &unequipped, &ability, &other }) child->Role = PoseRole::Child;
    world.Role = PoseRole::World;
    equipped.Part = PosePart::EquippedWeapon;
    unequipped.Part = PosePart::UnequippedWeapon;
    ability.Part = PosePart::ArmorAbility;
    other.Part = PosePart::OtherChild;

    // The weapon in the hand is put away and the other one is drawn.
    PoseObject swappedEquipped{ equipped };
    PoseObject swappedUnequipped{ unequipped };
    swappedEquipped.Part = PosePart::UnequippedWeapon;
    swappedUnequipped.Part = PosePart::EquippedWeapon;

    const std::vector<QuantizedPoseFrame> frames{
        QuantizedOf(1, 1, 100, { biped, equipped, unequipped, ability, other, world }),
        QuantizedOf(1, 1, 104, { biped, equipped, unequipped, ability, other, world }),
        QuantizedOf(1, 1, 108, { biped, swappedEquipped, swappedUnequipped, ability, other, world }) };

    const ReadBack back{ ReadAll(WriteAll(frames)) };
    EXPECT_TRUE(back.Reasons.empty());
    EXPECT_EQ(back.Frames, frames);
    ASSERT_EQ(back.Frames.size(), 3u);
    EXPECT_EQ(back.Frames[0].Objects[0].Part, PosePart::Unknown);
    EXPECT_EQ(back.Frames[1].Objects[1].Part, PosePart::EquippedWeapon);
    EXPECT_EQ(back.Frames[1].Objects[2].Part, PosePart::UnequippedWeapon);
    EXPECT_EQ(back.Frames[1].Objects[3].Part, PosePart::ArmorAbility);
    EXPECT_EQ(back.Frames[1].Objects[4].Part, PosePart::OtherChild);
    EXPECT_EQ(back.Frames[1].Objects[5].Part, PosePart::Unknown);
    EXPECT_EQ(back.Frames[2].Objects[1].Part, PosePart::UnequippedWeapon);
    EXPECT_EQ(back.Frames[2].Objects[2].Part, PosePart::EquippedWeapon);
}

TEST(PoseFileTests, AVersion2FileStillReadsAndGivesAnUnknownPart)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(7, 3006, 100, 30, 3, 10, 5) };
    std::string bytes{ WriteAll(frames) };

    // The blocks of version 2 and 3 are laid out the same: a version 2 writer left the bits above the role at zero, as an Unknown part does.
    bytes[4] = 2;
    const ReadBack back{ ReadAll(bytes) };
    EXPECT_TRUE(back.OpenReason.empty());
    EXPECT_EQ(back.State.Info.Version, 2u);
    EXPECT_TRUE(back.Reasons.empty());
    EXPECT_EQ(back.Frames, frames);
    for (const QuantizedPoseFrame& frame : back.Frames)
    {
        for (const auto& object : frame.Objects) EXPECT_EQ(object.Part, PosePart::Unknown);
    }
}

// The weapons of a biped that gets in a vehicle and out of it, with nothing else changing.
TEST(PoseFileTests, AnObjectIsHiddenOnlyInTheFramesThatSayIt)
{
    std::mt19937 random{ 22 };
    PoseObject weapon{ MakeObject(0xB0010002, 3, random, 11, 10, 10) };
    const PoseObject other{ MakeObject(0xB0010003, 3, random, 12, 10, 10) };
    PoseObject hidden{ weapon };
    hidden.IsHidden = true;

    const std::vector<QuantizedPoseFrame> frames{ QuantizedOf(1, 1, 100, { hidden, other }), QuantizedOf(1, 1, 102, { weapon, other }),
        QuantizedOf(1, 1, 104, { hidden, other }), QuantizedOf(1, 1, 106, { hidden, other }), QuantizedOf(1, 1, 108, { weapon, other }) };
    std::string bytes{ WriteAll(frames) };
    const ReadBack back{ ReadAll(bytes) };
    EXPECT_EQ(back.Frames, frames);
    ExpectSameReaders(bytes);

    // Before version 4 the bit said nothing.
    bytes[4] = 3;
    const ReadBack old{ ReadAll(bytes) };
    EXPECT_TRUE(old.OpenReason.empty());
    EXPECT_TRUE(old.Reasons.empty());
    ASSERT_EQ(old.Frames.size(), frames.size());
    for (const QuantizedPoseFrame& frame : old.Frames)
    {
        for (const auto& object : frame.Objects) EXPECT_FALSE(object.IsHidden);
    }
    ExpectSameReaders(bytes);
}

TEST(PoseFileTests, ARotationWhoseLargestComponentChangesStillComesBackExactly)
{
    // A turn about z of 5 degrees per frame: the quaternion (0, 0, sin, cos) swaps its largest component between w and z.
    std::vector<QuantizedPoseFrame> frames{};
    std::size_t changes{ 0 };
    for (int step{ 0 }; step < 120; ++step)
    {
        const double half{ step * 0.04363323129985824 };
        PoseObject object{ .Handle = 9 };
        object.Nodes.push_back(NodeOf(RotationOf(0, 0, std::sin(half), std::cos(half)), 1, 2, 3));
        object.Nodes.push_back(NodeOf(RotationOf(std::sin(half), 0, 0, std::cos(half)), 1, 2, 4));
        frames.push_back(QuantizedOf(1, 1, static_cast<std::uint32_t>(step * 4), { object }));
        if (step > 0 && frames[step].Objects[0].Rotations[0].Largest != frames[step - 1].Objects[0].Rotations[0].Largest) ++changes;
    }
    ASSERT_GE(changes, 2u);

    const ReadBack back{ ReadAll(WriteAll(frames)) };
    EXPECT_TRUE(back.Reasons.empty());
    EXPECT_EQ(back.Frames, frames);
}

TEST(PoseFileTests, ObjectsWithScaleComeBackExactly)
{
    std::mt19937 random{ 8 };
    PoseObject object{ MakeObject(0xB0000001, 4, random, 1, 2, 3) };
    object.Nodes[2].Scale = 0.75f;

    std::vector<QuantizedPoseFrame> frames{};
    for (std::uint32_t step{ 0 }; step < 6; ++step)
    {
        Step(object, 0.1f, 0, 0, 0.02);
        if (step == 3) for (BoneMatrix& node : object.Nodes) node.Scale = 1.0f;
        frames.push_back(QuantizedOf(1, 1, step * 4, { object }));
    }

    const ReadBack back{ ReadAll(WriteAll(frames)) };
    EXPECT_TRUE(back.Reasons.empty());
    EXPECT_EQ(back.Frames, frames);
}

TEST(PoseFileTests, TheAppearanceIsWrittenOnlyWhenItIsNewOrChanges)
{
    std::mt19937 random{ 6 };
    PoseObject object{ MakeObject(0xC0000001, 4, random, 1, 2, 3) };
    object.Appearance = PoseAppearance{ .Colors = std::vector<std::uint8_t>(24, 7), .Regions = std::vector<std::uint8_t>(18, 5) };
    const std::size_t record{ 2 + 24 + 2 + 18 };

    std::ostringstream stream{};
    PoseWriterState state{};
    Codec::WriteFileHeader(stream, state, k_Info);
    const auto appearanceBytes{ [&]() { return state.Streams[static_cast<std::size_t>(PoseStream::Appearance)].size(); } };

    Codec::WriteFrame(stream, state, QuantizedOf(1, 1, 0, { object }));
    EXPECT_EQ(appearanceBytes(), record) << "a key frame holds the appearance of its objects";

    Codec::WriteFrame(stream, state, QuantizedOf(1, 1, 4, { object }));
    EXPECT_EQ(appearanceBytes(), record) << "the same appearance is not repeated";

    object.Appearance->Colors[3] = 99;
    Codec::WriteFrame(stream, state, QuantizedOf(1, 1, 8, { object }));
    EXPECT_EQ(appearanceBytes(), 2 * record) << "a change is written";

    const PoseAppearance last{ *object.Appearance };
    object.Appearance.reset();
    Codec::WriteFrame(stream, state, QuantizedOf(1, 1, 12, { object }));
    EXPECT_EQ(appearanceBytes(), 2 * record) << "an object given without appearance keeps the last one";

    Codec::WriteFooter(stream, state);
    const ReadBack back{ ReadAll(stream.str()) };
    ASSERT_EQ(back.Frames.size(), 4u);
    ASSERT_TRUE(back.Frames[3].Objects[0].Appearance.has_value());
    EXPECT_EQ(*back.Frames[3].Objects[0].Appearance, last);
    EXPECT_EQ(back.Frames[0].Objects[0].Appearance->Colors.size(), 24u);
}

TEST(PoseFileTests, AnObjectWithoutAppearanceComesBackWithout)
{
    std::mt19937 random{ 10 };
    PoseObject object{ MakeObject(0xC1000001, 3, random, 1, 2, 3) };
    object.Appearance.reset();

    const ReadBack back{ ReadAll(WriteAll({ QuantizedOf(1, 1, 0, { object }), QuantizedOf(1, 1, 4, { object }) })) };
    ASSERT_EQ(back.Frames.size(), 2u);
    EXPECT_FALSE(back.Frames[0].Objects[0].Appearance.has_value());
    EXPECT_FALSE(back.Frames[1].Objects[0].Appearance.has_value());
}

TEST(PoseFileTests, AnAppearanceLargerThanTheLimitIsCut)
{
    std::mt19937 random{ 12 };
    PoseObject object{ MakeObject(0xC2000001, 3, random, 1, 2, 3) };
    object.Appearance = PoseAppearance{ .Colors = std::vector<std::uint8_t>(k_RegionBlockMaxSize + 100, 3), .Regions = {} };

    const ReadBack back{ ReadAll(WriteAll({ QuantizedOf(1, 1, 0, { object }) })) };
    ASSERT_EQ(back.Frames.size(), 1u);
    EXPECT_EQ(back.Frames[0].Objects[0].Appearance->Colors.size(), static_cast<std::size_t>(k_RegionBlockMaxSize));
}

TEST(PoseFileTests, AnotherMatchOrAnotherMapClosesTheBlock)
{
    std::vector<QuantizedPoseFrame> frames{};
    for (const auto& part : { MakeFrames(1, 10, 0, 3, 2, 8, 1), MakeFrames(1, 11, 12, 2, 2, 8, 2), MakeFrames(2, 11, 0, 4, 2, 8, 3) })
    {
        frames.insert(frames.end(), part.begin(), part.end());
    }

    const ReadBack back{ ReadAll(WriteAll(frames)) };
    ASSERT_EQ(back.State.Blocks.size(), 3u);
    EXPECT_EQ(back.State.Blocks[0].FrameCount, 3u);
    EXPECT_EQ(back.State.Blocks[1].FrameCount, 2u);
    EXPECT_EQ(back.State.Blocks[2].FrameCount, 4u);
    EXPECT_EQ(back.State.Blocks[1].MapId, 11u);
    EXPECT_EQ(back.State.Blocks[2].MatchId, 2u);
    EXPECT_EQ(back.Frames, frames);
}

namespace
{
    // return: The frames with the map variant given.
    auto WithVariant(std::vector<QuantizedPoseFrame> frames, std::string_view name, std::uint64_t hash) -> std::vector<QuantizedPoseFrame>
    {
        for (QuantizedPoseFrame& frame : frames)
        {
            frame.MapVariantName = name;
            frame.MapVariantHash = hash;
        }
        return frames;
    }
}

TEST(PoseFileTests, TheMapVariantOfEveryBlockComesBackAndAnotherOneClosesTheBlock)
{
    std::vector<QuantizedPoseFrame> frames{};
    for (const auto& part : { WithVariant(MakeFrames(1, 10, 0, 3, 2, 8, 1), "Forge Arena", 0xABCDEF0123456789ull), WithVariant(MakeFrames(1, 10, 12, 2, 2, 8, 2), "Forge Arena", 0x1ull),
        WithVariant(MakeFrames(1, 10, 20, 2, 2, 8, 3), "Other", 0x1ull), WithVariant(MakeFrames(2, 10, 0, 2, 2, 8, 4), "", 0) })
    {
        frames.insert(frames.end(), part.begin(), part.end());
    }

    const ReadBack back{ ReadAll(WriteAll(frames)) };
    ASSERT_EQ(back.State.Blocks.size(), 4u);
    EXPECT_EQ(back.State.Info.Version, k_PoseVersion);
    EXPECT_EQ(back.Frames, frames);
    EXPECT_EQ(back.Frames[0].MapVariantName, "Forge Arena");
    EXPECT_EQ(back.Frames[0].MapVariantHash, 0xABCDEF0123456789ull);
    EXPECT_EQ(back.Frames.back().MapVariantName, "");
    EXPECT_EQ(back.State.Blocks[2].MapVariantName[0], 'O');

    // The other end of the codec keeps them too.
    EXPECT_EQ(Codec::Dequantize(frames[0]).MapVariantName, "Forge Arena");
    EXPECT_EQ(Codec::Quantize(Codec::Dequantize(frames[0])), frames[0]);
}

TEST(PoseFileTests, AMapVariantNameIsKeptUpTo64BytesAndNeverCutInsideACharacter)
{
    // 63 ASCII bytes and a two byte character: it does not fit whole, so it goes out entirely.
    const std::string name{ std::string(63, 'a') + "\xC3\xA9" };
    ASSERT_EQ(name.size(), 65u);
    const ReadBack cut{ ReadAll(WriteAll(WithVariant(MakeFrames(1, 1, 0, 1, 1, 4, 1), name, 5))) };
    ASSERT_EQ(cut.Frames.size(), 1u);
    EXPECT_EQ(cut.Frames[0].MapVariantName, std::string(63, 'a'));

    // Exactly 64 bytes fill the field without an end zero.
    const ReadBack full{ ReadAll(WriteAll(WithVariant(MakeFrames(1, 1, 0, 1, 1, 4, 1), std::string(100, 'b'), 5))) };
    EXPECT_EQ(full.Frames[0].MapVariantName, std::string(k_PoseMapVariantNameBytes, 'b'));
}

TEST(PoseFileTests, AVersion1FileStillReadsWithAnEmptyMapVariantWithAndWithoutFooter)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(7, 3006, 100, 30, 3, 10, 5) };
    PoseWriterState written{};
    const std::string v2{ WriteAll(WithVariant(frames, "Name", 9), PoseWriterOptions{ .BlockBytes = 1500 }, true, &written) };
    ASSERT_GE(written.Blocks.size(), 2u);

    for (const bool isFooter : { true, false })
    {
        const ReadBack back{ ReadAll(ToVersion1(v2, written, isFooter)) };
        EXPECT_TRUE(back.OpenReason.empty());
        EXPECT_EQ(back.State.Info.Version, 1u);
        EXPECT_EQ(back.State.IsCut, !isFooter);
        EXPECT_TRUE(back.Reasons.empty());
        ASSERT_EQ(back.State.Blocks.size(), written.Blocks.size());
        ASSERT_EQ(back.Frames.size(), frames.size());
        for (std::size_t index{ 0 }; index < frames.size(); ++index)
        {
            EXPECT_EQ(back.Frames[index].MapVariantName, "");
            EXPECT_EQ(back.Frames[index].MapVariantHash, 0u);
            EXPECT_EQ(back.Frames[index].MatchId, 7u);
            EXPECT_EQ(back.Frames[index].GameTick, frames[index].GameTick);
            EXPECT_EQ(back.Frames[index].Objects, frames[index].Objects);
        }
    }
}

TEST(PoseFileTests, ABlockClosesWhenItsRawBytesPassTheLimitAndEachOneDecodesAlone)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(5, 5, 400, 80, 4, 10, 2) };
    const PoseWriterOptions options{ .Level = 3, .BlockBytes = 2000 };
    const std::string bytes{ WriteAll(frames, options) };
    const ReadBack back{ ReadAll(bytes) };

    ASSERT_GE(back.State.Blocks.size(), 3u);
    for (std::size_t index{ 0 }; index + 1 < back.State.Blocks.size(); ++index)
    {
        EXPECT_GE(back.State.Blocks[index].RawBytes, options.BlockBytes);
        EXPECT_LT(back.State.Blocks[index].RawBytes, options.BlockBytes + 1000);
    }
    EXPECT_EQ(back.Frames, frames);

    // The last block first: nothing of the others is needed.
    std::istringstream stream{ bytes };
    PoseReaderState state{};
    ASSERT_TRUE(Codec::OpenReader(stream, state).empty());
    const auto last{ Codec::ReadBlock(stream, state, state.Blocks.size() - 1) };
    EXPECT_TRUE(last.Reason.empty());
    ASSERT_FALSE(last.Frames.empty());
    EXPECT_EQ(last.Frames.back(), frames.back());
    EXPECT_EQ(last.Frames.front().GameTick, state.Blocks.back().FirstTick);
}

TEST(PoseFileTests, FlushClosesTheBlockAndTheNextFrameIsAKeyFrame)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(1, 1, 0, 6, 3, 9, 4) };
    std::ostringstream stream{};
    PoseWriterState state{};
    Codec::WriteFileHeader(stream, state, k_Info);

    EXPECT_EQ(Codec::Flush(stream, state), 0u) << "nothing to close";
    for (int index{ 0 }; index < 3; ++index) EXPECT_EQ(Codec::WriteFrame(stream, state, frames[index]), 0u);
    EXPECT_GT(Codec::Flush(stream, state), 0u);
    for (int index{ 3 }; index < 6; ++index) Codec::WriteFrame(stream, state, frames[index]);
    Codec::WriteFooter(stream, state);

    const ReadBack back{ ReadAll(stream.str()) };
    ASSERT_EQ(back.State.Blocks.size(), 2u);
    EXPECT_EQ(back.State.Blocks[0].FrameCount, 3u);
    EXPECT_EQ(back.State.Blocks[1].FrameCount, 3u);
    EXPECT_EQ(back.Frames, frames);
}

TEST(PoseFileTests, ABlockIsFoundByMatchAndTick)
{
    std::vector<QuantizedPoseFrame> frames{};
    for (const auto& part : { MakeFrames(1, 1, 0, 3, 1, 4, 1), MakeFrames(2, 1, 0, 3, 1, 4, 2), MakeFrames(2, 2, 100, 3, 1, 4, 3), MakeFrames(2, 3, 200, 3, 1, 4, 4) })
    {
        frames.insert(frames.end(), part.begin(), part.end());
    }

    const ReadBack back{ ReadAll(WriteAll(frames)) };
    ASSERT_EQ(back.State.Blocks.size(), 4u);

    EXPECT_EQ(Codec::FindBlock(back.State, 1, 4), std::optional<std::size_t>{ 0 });
    EXPECT_EQ(Codec::FindBlock(back.State, 2, 0), std::optional<std::size_t>{ 1 });
    EXPECT_EQ(Codec::FindBlock(back.State, 2, 107), std::optional<std::size_t>{ 2 });
    EXPECT_EQ(Codec::FindBlock(back.State, 2, 150), std::optional<std::size_t>{ 2 }) << "a tick after the last frame of a block is still its block";
    EXPECT_EQ(Codec::FindBlock(back.State, 2, 204), std::optional<std::size_t>{ 3 });
    EXPECT_FALSE(Codec::FindBlock(back.State, 3, 0).has_value());
}

TEST(PoseFileTests, AFileWithoutFramesIsReadAsEmptyOrAsCut)
{
    const ReadBack complete{ ReadAll(WriteAll({})) };
    EXPECT_TRUE(complete.OpenReason.empty());
    EXPECT_FALSE(complete.State.IsCut);
    EXPECT_TRUE(complete.State.Blocks.empty());

    const ReadBack headerOnly{ ReadAll(WriteAll({}, {}, false)) };
    EXPECT_TRUE(headerOnly.OpenReason.empty());
    EXPECT_TRUE(headerOnly.State.IsCut);
    EXPECT_TRUE(headerOnly.State.Blocks.empty());
}

TEST(PoseFileTests, AFileCutInsideABlockGivesTheCompleteBlocks)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(1, 1, 0, 60, 4, 10, 5) };
    PoseWriterState written{};
    const std::string bytes{ WriteAll(frames, PoseWriterOptions{ .BlockBytes = 2000 }, true, &written) };
    ASSERT_GE(written.Blocks.size(), 4u);

    const auto& third{ written.Blocks[2] };
    for (const std::uint64_t size : { third.Offset + (third.CompressedBytes / 2), third.Offset + 10, third.Offset })
    {
        const ReadBack back{ ReadAll(bytes.substr(0, size)) };
        EXPECT_TRUE(back.OpenReason.empty());
        EXPECT_TRUE(back.State.IsCut) << size;
        EXPECT_FALSE(back.State.CutReason.empty());
        ASSERT_EQ(back.State.Blocks.size(), 2u) << size;
        EXPECT_TRUE(back.Reasons.empty());

        const std::size_t count{ back.Frames.size() };
        EXPECT_EQ(count, written.Blocks[0].FrameCount + written.Blocks[1].FrameCount);
        EXPECT_EQ(back.Frames, std::vector<QuantizedPoseFrame>(frames.begin(), frames.begin() + static_cast<std::ptrdiff_t>(count)));
    }

    // Cut inside the footer: every block is complete and the file is still reported as cut.
    const ReadBack footerCut{ ReadAll(bytes.substr(0, bytes.size() - 5)) };
    EXPECT_TRUE(footerCut.State.IsCut);
    EXPECT_EQ(footerCut.State.Blocks.size(), written.Blocks.size());
    EXPECT_EQ(footerCut.Frames, frames);
}

TEST(PoseFileTests, ACorruptBlockGivesAReasonAndTheNextOneIsRead)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(1, 1, 0, 60, 4, 10, 6) };
    PoseWriterState written{};
    std::string bytes{ WriteAll(frames, PoseWriterOptions{ .BlockBytes = 2000 }, true, &written) };
    ASSERT_GE(written.Blocks.size(), 3u);

    const auto& second{ written.Blocks[1] };
    bytes[second.Offset + sizeof(PoseBlockHeader) + (second.CompressedBytes / 2)] ^= 0x5A;

    std::istringstream stream{ bytes };
    PoseReaderState state{};
    ASSERT_TRUE(Codec::OpenReader(stream, state).empty());
    EXPECT_FALSE(state.IsCut);

    EXPECT_TRUE(Codec::ReadBlock(stream, state, 0).Reason.empty());
    const auto corrupt{ Codec::ReadBlock(stream, state, 1) };
    EXPECT_FALSE(corrupt.Reason.empty());
    EXPECT_TRUE(corrupt.Frames.empty());
    const auto next{ Codec::ReadBlock(stream, state, 2) };
    EXPECT_TRUE(next.Reason.empty());
    ASSERT_FALSE(next.Frames.empty());
    EXPECT_EQ(next.Frames.front().GameTick, written.Blocks[2].FirstTick);
}

TEST(PoseFileTests, ABlockHeaderThatDoesNotMatchTheIndexIsRefused)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(1, 1, 0, 40, 3, 8, 7) };
    PoseWriterState written{};
    std::string bytes{ WriteAll(frames, PoseWriterOptions{ .BlockBytes = 1500 }, true, &written) };
    ASSERT_GE(written.Blocks.size(), 3u);

    // The raw size in the header of the second block: after the marker, the reserved word, the offset and the compressed size.
    const std::uint32_t huge{ 0x7FFFFFFF };
    std::memcpy(bytes.data() + written.Blocks[1].Offset + 20, &huge, sizeof(huge));

    std::istringstream stream{ bytes };
    PoseReaderState state{};
    ASSERT_TRUE(Codec::OpenReader(stream, state).empty());
    EXPECT_FALSE(Codec::ReadBlock(stream, state, 1).Reason.empty());
    EXPECT_TRUE(Codec::ReadBlock(stream, state, 0).Reason.empty());
    EXPECT_TRUE(Codec::ReadBlock(stream, state, 2).Reason.empty());
}

TEST(PoseFileTests, TheSameFramesGiveTheSameBytes)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(1, 1, 0, 50, 4, 12, 8) };
    EXPECT_EQ(WriteAll(frames), WriteAll(frames));
    EXPECT_EQ(WriteAll(frames, PoseWriterOptions{ .Level = 9, .BlockBytes = 4000 }), WriteAll(frames, PoseWriterOptions{ .Level = 9, .BlockBytes = 4000 }));
}

TEST(PoseFileTests, ANotPoseFileAndAnotherVersionAreRefused)
{
    std::string bytes{ WriteAll(MakeFrames(1, 1, 0, 3, 1, 4, 9)) };

    std::string wrongMagic{ bytes };
    wrongMagic[0] = 'X';
    EXPECT_NE(ReadAll(wrongMagic).OpenReason.find("not a .gpose"), std::string::npos);

    std::string wrongVersion{ bytes };
    wrongVersion[4] = static_cast<char>(k_PoseVersion + 1);
    EXPECT_NE(ReadAll(wrongVersion).OpenReason.find("version"), std::string::npos);

    EXPECT_FALSE(ReadAll(bytes.substr(0, 10)).OpenReason.empty());
    EXPECT_FALSE(ReadAll("").OpenReason.empty());
}

TEST(PoseFileTests, ADifferenceFrameIsMuchSmallerThanAKeyFrameAndAPoseFileCompresses)
{
    const std::vector<QuantizedPoseFrame> frames{ MakeFrames(1, 1, 0, 200, 8, 100, 10) };
    PoseWriterState written{};
    const std::string bytes{ WriteAll(frames, {}, true, &written) };

    std::size_t raw{ 0 };
    for (const auto& block : written.Blocks) raw += block.RawBytes;
    const std::size_t objectSamples{ frames.size() * 8 };

    EXPECT_LT(bytes.size(), raw);
    // A key sample of 100 nodes is over 1 KB (6 bytes of rotation and about 6 of position per node), the differences are far under that.
    EXPECT_LT(raw / objectSamples, 1000u);
    EXPECT_EQ(ReadAll(bytes).Frames, frames);
}

TEST(PoseFileTests, ReadPosesGivesTheSameAsReadBlock)
{
    PoseWriterState written{};
    const std::string rich{ WriteAll(MakeRichFrames(), {}, true, &written) };
    ExpectSameReaders(rich);
    ExpectSameReaders(ToVersion1(rich, written, true));
    ExpectSameReaders(WriteAll(MakeRichFrames(), PoseWriterOptions{ .BlockBytes = 300 }));
    ExpectSameReaders(WriteAll(MakeFrames(5, 5, 400, 80, 4, 10, 2), PoseWriterOptions{ .BlockBytes = 2000 }));
}

TEST(PoseFileTests, ReadPosesFailsWithTheSameReason)
{
    PoseWriterState written{};
    const std::string bytes{ WriteAll(MakeFrames(1, 1, 0, 60, 4, 10, 6), PoseWriterOptions{ .BlockBytes = 2000 }, true, &written) };
    ASSERT_GE(written.Blocks.size(), 3u);
    const auto& second{ written.Blocks[1] };

    // A byte of the header (its raw size), and bytes along the compressed block.
    for (const std::uint64_t offset : { std::uint64_t{ 0 }, std::uint64_t{ 20 }, std::uint64_t{ sizeof(PoseBlockHeader) },
             std::uint64_t{ sizeof(PoseBlockHeader) + (second.CompressedBytes / 2) }, std::uint64_t{ sizeof(PoseBlockHeader) + second.CompressedBytes - 1 } })
    {
        std::string corrupt{ bytes };
        corrupt[second.Offset + offset] ^= 0x5A;
        ExpectSameReaders(corrupt);
    }

    // The file cut after it was opened.
    std::istringstream stream{ bytes };
    PoseReaderState state{};
    ASSERT_TRUE(Codec::OpenReader(stream, state).empty());
    for (const std::uint64_t size : { second.Offset + 10, second.Offset + sizeof(PoseBlockHeader) + 5 })
    {
        std::istringstream cut{ bytes.substr(0, size) };
        const PoseBlock block{ Codec::ReadPoses(cut, state, 1) };
        EXPECT_FALSE(block.Reason.empty());
        ExpectSameBlock(block, Codec::ReadBlock(cut, state, 1));
    }
}

TEST(PoseFileTests, AMovedBlockKeepsItsFrames)
{
    const std::string bytes{ WriteAll(MakeRichFrames()) };
    std::istringstream stream{ bytes };
    PoseReaderState state{};
    ASSERT_TRUE(Codec::OpenReader(stream, state).empty());

    PoseBlock block{ Codec::ReadPoses(stream, state, 0) };
    const PoseBlock moved{ std::move(block) };
    ExpectSameBlock(moved, Codec::ReadBlock(stream, state, 0));
}

TEST(PoseFileTests, ReadPosesFailsAsReadBlockOnTamperedContent)
{
    PoseWriterState written{};
    const std::string bytes{ WriteAll(MakeRichFrames(), PoseWriterOptions{ .Level = 1 }, true, &written) };
    ASSERT_EQ(written.Blocks.size(), 1u);
    PoseReaderState state{};
    {
        std::istringstream stream{ bytes };
        ASSERT_TRUE(Codec::OpenReader(stream, state).empty());
    }

    const auto offset{ static_cast<std::size_t>(written.Blocks[0].Offset) };
    PoseBlockHeader header{};
    std::memcpy(&header, bytes.data() + offset, sizeof(header));
    std::vector<std::uint8_t> raw(header.Info.RawBytes);
    ASSERT_EQ(ZSTD_decompress(raw.data(), raw.size(), bytes.data() + offset + sizeof(header), header.Info.CompressedBytes), raw.size());

    const std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context{ ZSTD_createCCtx(), &ZSTD_freeCCtx };
    ZSTD_CCtx_setParameter(context.get(), ZSTD_c_compressionLevel, 1);
    ZSTD_CCtx_setParameter(context.get(), ZSTD_c_checksumFlag, 1);

    // Reads the block with the content given by both readers.
    const auto check{ [&](const std::vector<std::uint8_t>& content)
    {
        std::vector<char> compressed(ZSTD_compressBound(content.size()));
        const std::size_t size{ ZSTD_compress2(context.get(), compressed.data(), compressed.size(), content.data(), content.size()) };
        ASSERT_EQ(ZSTD_isError(size), 0u);

        PoseBlockHeader changed{ header };
        changed.Info.CompressedBytes = static_cast<std::uint32_t>(size);
        changed.Info.RawBytes = static_cast<std::uint32_t>(content.size());
        std::string file{ bytes.substr(0, offset) };
        file.append(reinterpret_cast<const char*>(&changed), sizeof(changed));
        file.append(compressed.data(), size);
        state.Blocks[0].CompressedBytes = changed.Info.CompressedBytes;
        state.Blocks[0].RawBytes = changed.Info.RawBytes;

        std::istringstream stream{ file };
        const auto result{ Codec::ReadBlock(stream, state, 0) };
        ExpectSameBlock(Codec::ReadPoses(stream, state, 0), result);
    } };

    std::mt19937 random{ 20261222 };
    for (int edit{ 0 }; edit < 3000 && !::testing::Test::HasFailure(); ++edit)
    {
        SCOPED_TRACE(edit);
        std::vector<std::uint8_t> content{ raw };
        const std::size_t count{ 1 + (random() % 3) };
        for (std::size_t change{ 0 }; change < count; ++change) content[random() % content.size()] = static_cast<std::uint8_t>(random());
        check(content);
    }

    // A stream one byte shorter in the table: with its last byte gone (the stream ends too soon), and with the byte left (the sizes do not add up).
    std::size_t end{ k_PoseStreamCount * sizeof(std::uint32_t) };
    for (std::size_t index{ 0 }; index < k_PoseStreamCount && !::testing::Test::HasFailure(); ++index)
    {
        SCOPED_TRACE(index);
        std::uint32_t size{};
        std::memcpy(&size, raw.data() + (index * sizeof(size)), sizeof(size));
        end += size;
        if (size == 0) continue;

        std::vector<std::uint8_t> content{ raw };
        const std::uint32_t shorter{ size - 1 };
        std::memcpy(content.data() + (index * sizeof(shorter)), &shorter, sizeof(shorter));
        check(content);
        content.erase(content.begin() + static_cast<std::ptrdiff_t>(end - 1));
        check(content);
    }
}