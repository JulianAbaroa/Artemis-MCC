export module Blam.Layout.Pose.Type:File;

import :Frame;
import :Quantized;

import std;

export namespace Blam::Layout::Pose::Type
{
    // First bytes of a .gpose file.
    inline constexpr std::array<char, 4> k_PoseMagic{ 'G', 'P', 'O', 'S' };

    // Marker of each block.
    inline constexpr std::array<char, 4> k_PoseBlockMarker{ 'G', 'B', 'L', 'K' };

    // Marker of the footer, written when the recording stops.
    inline constexpr std::array<char, 4> k_PoseEndMarker{ 'G', 'E', 'N', 'D' };

    // Level of zstd a writer uses when the caller does not choose.
    inline constexpr int k_PoseDefaultLevel{ 3 };

    // Raw bytes after which a writer closes a block when the caller does not choose: the bigger the block the better zstd packs it, the
    // smaller the less a reader decodes to find a tick.
    inline constexpr std::uint32_t k_PoseDefaultBlockBytes{ 1u << 20 };

    // Largest block (raw or compressed) a reader accepts, so a corrupt size cannot ask for gigabytes.
    inline constexpr std::uint32_t k_PoseMaxBlockBytes{ 64u << 20 };

    // Streams of a block. Each field of the frames goes to its own stream and the streams go one after the other, which zstd packs better than the
    // objects one after the other.
    enum class PoseStream : std::uint8_t
    {
        // Per frame: the tick as a difference with the previous frame and the object count.
        Frame,
        // Per object: 0 when it is new, else where it was in the previous frame.
        Link,
        // Per object: the PoseFlag bits.
        Flags,
        // Per new object or object that changed: handle (new only), owner, parent, role, team, definition.
        Meta,
        // Per object that is new or changed its number of nodes: the count.
        NodeCount,
        // Per object: the root, absolute or as the difference with the previous frame.
        Root,
        // Per node but the root: the position relative to the root, absolute or as a difference.
        Relative,
        // Per node of an object that has a previous frame: whether its rotation is a difference or absolute.
        RotationMode,
        // Absolute rotations of 6 bytes.
        RotationAbsolute,
        // Differences of the three codes of a rotation.
        RotationDelta,
        // Per node of an object with scale: the float.
        Scale,
        // Per appearance written: the sizes and the bytes of its two blocks.
        Appearance,
        Count
    };

    inline constexpr std::size_t k_PoseStreamCount{ static_cast<std::size_t>(PoseStream::Count) };

    // Bits of the flags byte of an object of a block.
    namespace PoseFlag
    {
        // Nodes, positions and rotations are absolute (new object or a different node count).
        inline constexpr std::uint8_t k_Full{ 1 };
        // A meta record follows.
        inline constexpr std::uint8_t k_Meta{ 2 };
        // An appearance record follows.
        inline constexpr std::uint8_t k_Appearance{ 4 };
        // Every node has a float scale.
        inline constexpr std::uint8_t k_Scale{ 8 };
        // The object is hidden in this frame. Of version 4: before, the bit says nothing.
        inline constexpr std::uint8_t k_Hidden{ 16 };
    }

    // What a file says about itself.
    struct PoseFileInfo
    {
        // Version of the format. The writer always writes k_PoseVersion and ignores this.
        std::uint32_t Version{ k_PoseVersion };
        // Process id of the game that recorded it.
        std::uint32_t Pid{};
        // Time of the start of the recording, given by the caller.
        std::uint64_t StartUnixSeconds{};
        // Game ticks between two frames (k_SampleEveryTicks for the recorder).
        std::uint32_t SampleEveryTicks{ k_SampleEveryTicks };
    };

    // Start of a .gpose file.
    struct PoseFileHeader
    {
        std::array<char, 4> Magic{};
        std::uint32_t Version{};
        // Size of this header, so a reader can skip fields it does not know.
        std::uint32_t HeaderSize{};
        std::uint32_t Pid{};
        std::uint64_t StartUnixSeconds{};
        std::uint32_t SampleEveryTicks{};
        // Zero: the padding that aligns the header to 8 bytes, written explicitly so the files are byte for byte deterministic.
        std::array<std::uint8_t, 4> Reserved{};
    };

    static_assert(sizeof(PoseFileHeader) == 32);

    // Where a block is and what it holds in a version 1 file, 40 bytes: the index of the footer is an array of these there.
    struct PoseBlockInfoV1
    {
        std::uint64_t Offset{};
        std::uint32_t CompressedBytes{};
        std::uint32_t RawBytes{};
        std::uint32_t FrameCount{};
        std::uint32_t MatchId{};
        std::uint32_t MapId{};
        std::uint32_t FirstTick{};
        std::uint32_t LastTick{};
        std::uint32_t Reserved{};
    };

    static_assert(sizeof(PoseBlockInfoV1) == 40);

    // Start of a block of a version 1 file, followed by CompressedBytes of zstd.
    struct PoseBlockHeaderV1
    {
        std::array<char, 4> Marker{};
        std::uint32_t Reserved{};
        PoseBlockInfoV1 Info{};
    };

    static_assert(sizeof(PoseBlockHeaderV1) == 48);

    // Where a block is and what it holds. The index of the footer is an array of these.
    struct PoseBlockInfo
    {
        // Offset in the file of the PoseBlockHeader.
        std::uint64_t Offset{};
        // Bytes of the zstd frame after the header.
        std::uint32_t CompressedBytes{};
        // Bytes of the block before zstd.
        std::uint32_t RawBytes{};
        std::uint32_t FrameCount{};
        std::uint32_t MatchId{};
        std::uint32_t MapId{};
        // Tick of the first and of the last frame.
        std::uint32_t FirstTick{};
        std::uint32_t LastTick{};
        std::uint32_t Reserved{};
        // Hash of the block of the map variant the match ran (0 = unknown) and its name, zero padded (empty = unknown or the one the map loaded with).
        std::uint64_t MapVariantHash{};
        std::array<char, k_PoseMapVariantNameBytes> MapVariantName{};
    };

    static_assert(sizeof(PoseBlockInfo) == 112);

    // Start of a block, followed by CompressedBytes of zstd.
    struct PoseBlockHeader
    {
        std::array<char, 4> Marker{};
        std::uint32_t Reserved{};
        PoseBlockInfo Info{};
    };

    static_assert(sizeof(PoseBlockHeader) == 120);

    // End of a complete .gpose file, after the array of PoseBlockInfo that starts at IndexOffset. A file without it was cut.
    struct PoseFooter
    {
        std::array<char, 4> Marker{};
        std::uint32_t BlockCount{};
        std::uint64_t IndexOffset{};
        std::uint64_t FrameCount{};
    };

    static_assert(sizeof(PoseFooter) == 24);

    // What a writer is told when the file starts.
    struct PoseWriterOptions
    {
        // Level of zstd.
        int Level{ k_PoseDefaultLevel };
        // The block is closed once its raw bytes pass this.
        std::uint32_t BlockBytes{ k_PoseDefaultBlockBytes };
    };

    // What the writer keeps between frames. The caller owns it, one per file.
    struct PoseWriterState
    {
        PoseFileInfo Info{};
        PoseWriterOptions Options{};
        // Set once the file header was written.
        bool IsOpen{};
        // Bytes written to the file.
        std::uint64_t Offset{};
        // The blocks closed.
        std::vector<PoseBlockInfo> Blocks{};
        std::uint64_t FrameCount{};

        // The block being built: what it will say, its streams and the frame the next one is a difference with.
        PoseBlockInfo Block{};
        std::array<std::vector<std::uint8_t>, k_PoseStreamCount> Streams{};
        std::vector<QuantizedPoseObject> Previous{};
        std::unordered_map<std::uint32_t, std::size_t> PreviousIndex{};
        std::uint32_t LastTick{};
    };

    // What the reader knows of a file after OpenReader.
    struct PoseReaderState
    {
        PoseFileInfo Info{};
        // The blocks in file order. For a file without footer, the complete ones.
        std::vector<PoseBlockInfo> Blocks{};
        // The file has no footer (crash or closed game): Blocks are the complete blocks and CutReason says where it stops.
        bool IsCut{};
        std::string CutReason{};
        // Set once the file header was read and accepted.
        bool IsOpen{};
    };

    // One block read back.
    struct PoseBlockResult
    {
        // Why the block cannot be read, empty when it was.
        std::string Reason{};
        std::vector<QuantizedPoseFrame> Frames{};
    };
}