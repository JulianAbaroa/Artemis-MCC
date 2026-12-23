export module Blam.Layout.Pose.System;

import Blam.Layout.Pose.Type;
import std;

export namespace Blam::Layout::Pose::System
{
    // return: The rotation of a 3x3 matrix as smallest-three. The rows of the matrix are the three basis vectors, as the Rotation of a BoneMatrix.
    // note: The rows are made unit first, so a scale in them does not matter. A matrix that is not finite gives the identity.
    auto QuantizeRotation(const std::array<float, 9>& rotation) -> Type::QuantizedRotation;

    // return: The matrix of a rotation, rows as in QuantizeRotation. The angle with the matrix that was quantized is at most 2e-4 rad.
    auto DequantizeRotation(const Type::QuantizedRotation& rotation) -> std::array<float, 9>;

    // return: The unit quaternion (x, y, z, w) of a rotation as smallest-three, with its largest component positive. What DequantizeRotation turns
    // into a matrix, for a player that blends rotations (Common::Math::System::Slerp).
    auto DequantizeQuaternion(const Type::QuantizedRotation& rotation) -> std::array<double, 4>;

    // return: A coordinate of a quantized position in world units (steps of 1 / k_PositionStepsPerUnit).
    auto DequantizePosition(std::int32_t steps) -> float;

    // return: The frame with every number as the format keeps it: rotations as smallest-three, positions in fixed point (a coordinate that is not
    // finite is 0, one beyond the int32 is cut), scales dropped when all are 1.
    // note: An object keeps at most k_MaxPoseNodes nodes and each block of its appearance k_RegionBlockMaxSize. Pure, so a recorder can call it on
    // the game thread and write on another.
    auto Quantize(const Type::PoseFrame& frame) -> Type::QuantizedPoseFrame;

    // return: The frame of the quantized one: the matrices rebuilt with scale, rotation and translation.
    auto Dequantize(const Type::QuantizedPoseFrame& frame) -> Type::PoseFrame;

    // Writes the header of a .gpose file and starts the state.
    // param info: Version is ignored (the writer writes k_PoseVersion).
    // return: Bytes written.
    auto WriteFileHeader(std::ostream& stream, Type::PoseWriterState& state, const Type::PoseFileInfo& info, const Type::PoseWriterOptions& options = {})
        -> std::uint64_t;

    // Adds one frame to the block being built. A new block is started first when the MatchId or the MapId differ from the block's, and the block is
    // closed (compressed and written) after the frame when its raw bytes pass the limit of the options.
    // return: Bytes written to the stream, 0 while the frame stays in the block.
    // note: The first frame of a block is a key frame, absolute with the appearance of all its objects. The next ones are differences with the
    // previous frame, matching objects by Handle: an object that is not in the previous frame is new and one that is not in this frame is gone, so
    // an object that dies and a new one in its slot (another salt, another Handle) are two objects. Ticks should not go back inside a block.
    auto WriteFrame(std::ostream& stream, Type::PoseWriterState& state, const Type::QuantizedPoseFrame& frame) -> std::uint64_t;

    // Closes the block being built, if it has frames.
    // return: Bytes written.
    auto Flush(std::ostream& stream, Type::PoseWriterState& state) -> std::uint64_t;

    // Flushes and writes the index of the blocks and the footer of a complete .gpose file. The state is closed.
    // return: Bytes written.
    auto WriteFooter(std::ostream& stream, Type::PoseWriterState& state) -> std::uint64_t;

    // Reads and checks the header of a .gpose file and finds its blocks: from the footer if the file has it, else walking the blocks from the
    // start (the file is then IsCut and the blocks are the complete ones).
    // return: Empty when the file can be read, else why not (not a .gpose, other version, too short).
    // note: The content of a block is not checked here, ReadBlock does.
    auto OpenReader(std::istream& stream, Type::PoseReaderState& state) -> std::string;

    // return: The block that has the tick of the match: the last one of that MatchId that starts at or before the tick, nothing when there is none.
    // The tick can be after its LastTick (a tick between two blocks).
    auto FindBlock(const Type::PoseReaderState& state, std::uint32_t matchId, std::uint32_t gameTick) -> std::optional<std::size_t>;

    // Reads, decompresses and decodes a whole block. Every block is independent, so a corrupt one does not stop the next from being read.
    // return: The frames as the writer was given them (with the last appearance each object had), or in Reason why not: the stream cannot be read,
    // the block does not match its index, zstd refuses it (also the checksum), or its content is out of range. Never throws on bad data.
    auto ReadBlock(std::istream& stream, const Type::PoseReaderState& state, std::size_t blockIndex) -> Type::PoseBlockResult;

    // Reads a block as ReadBlock into the arrays of a PoseBlock, without the appearances: the same frames, objects and values, and the same Reason when it cannot.
    auto ReadPoses(std::istream& stream, const Type::PoseReaderState& state, std::size_t blockIndex) -> Type::PoseBlock;
}