module;

#include <zstd.h>

module Blam.Layout.Pose.System;

import Common.Hash.System;
import Common.Math.System;
import Common.Stream.System;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Hash::System::Fnv1a64;
    using Common::Stream::System::ReadRaw;
    using Common::Stream::System::ReadValue;
    using Common::Stream::System::WriteRaw;
    using Common::Stream::System::WriteRows;
    using Common::Stream::System::WriteValue;

    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Object::Type::Constant::k_RegionBlockMaxSize;
    using Blam::Layout::Pose::Type::PoseAppearance;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockAppearance;
    using Blam::Layout::Pose::Type::PoseBlockFrame;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Blam::Layout::Pose::Type::PoseBlockHeader;
    using Blam::Layout::Pose::Type::PoseBlockHeaderV1;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseBlockInfoV1;
    using Blam::Layout::Pose::Type::PoseBlockResult;
    using Blam::Layout::Pose::Type::PoseFileHeader;
    using Blam::Layout::Pose::Type::PoseFileInfo;
    using Blam::Layout::Pose::Type::PoseFooter;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseStream;
    using Blam::Layout::Pose::Type::PoseWriterState;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Layout::Pose::Type::QuantizedPoseObject;
    using Blam::Layout::Pose::Type::QuantizedRotation;

    using Blam::Layout::Pose::Type::k_MaxPoseNodes;
    using Blam::Layout::Pose::Type::k_PoseBlockMarker;
    using Blam::Layout::Pose::Type::k_PoseEndMarker;
    using Blam::Layout::Pose::Type::k_PoseFirstVersion;
    using Blam::Layout::Pose::Type::k_PoseMapVariantNameBytes;
    using Blam::Layout::Pose::Type::k_Utf8Continuation;
    using Blam::Layout::Pose::Type::k_Utf8ContinuationMask;
    using Blam::Layout::Pose::Type::k_PoseMagic;
    using Blam::Layout::Pose::Type::k_PoseMaxBlockBytes;
    using Blam::Layout::Pose::Type::k_PoseStreamCount;
    using Blam::Layout::Pose::Type::k_PoseVersion;
    using Blam::Layout::Pose::Type::k_PositionStepsPerUnit;
    using Blam::Layout::Pose::Type::k_RotationCodeMax;
    using Blam::Layout::Pose::Type::k_RotationComponentLimit;
    using Blam::Layout::Pose::Type::k_ScaleTolerance;
    namespace PoseFlag = Blam::Layout::Pose::Type::PoseFlag;

    // Bytes of a packed rotation: 2 bits for the largest component and 15 for each of the other three.
    constexpr std::size_t k_PackedRotationBytes{ 6 };
    constexpr std::uint32_t k_ComponentMask{ k_RotationCodeMax };
    constexpr std::uint32_t k_LargestMask{ 3 };
    constexpr std::uint32_t k_Component0Shift{ 2 };
    constexpr std::uint32_t k_Component1Shift{ 17 };
    constexpr std::uint32_t k_Component2Shift{ 32 };

    // Bit of a byte of a varint that says another byte follows, and the bits that carry the number.
    constexpr std::uint8_t k_VarintMore{ 0x80 };
    constexpr std::uint8_t k_VarintPayload{ 0x7F };

    // Highest value of the PoseRole enum and of the PosePart enum.
    constexpr std::uint8_t k_MaxRole{ static_cast<std::uint8_t>(PoseRole::World) };
    constexpr std::uint8_t k_MaxPart{ static_cast<std::uint8_t>(PosePart::OtherChild) };

    // Version 3 keeps the role in the low bits of its byte and the part above them, so the byte costs the same as before.
    constexpr std::uint8_t k_RoleBits{ 2 };
    constexpr std::uint8_t k_RoleMask{ (1 << k_RoleBits) - 1 };
    constexpr std::uint32_t k_PartFirstVersion{ 3 };

    // First version whose flags say whether the object is hidden.
    constexpr std::uint32_t k_HiddenFirstVersion{ 4 };

    // Axes of a position.
    constexpr std::size_t k_Axes{ 3 };

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Bytes

    auto PutVarint(std::vector<std::uint8_t>& out, std::uint64_t value) -> void
    {
        while (value >= k_VarintMore)
        {
            out.push_back(static_cast<std::uint8_t>(value | k_VarintMore));
            value >>= 7;
        }
        out.push_back(static_cast<std::uint8_t>(value));
    }

    auto ZigZag(std::int64_t value) -> std::uint64_t
    {
        return (static_cast<std::uint64_t>(value) << 1) ^ static_cast<std::uint64_t>(value >> 63);
    }

    auto UnZigZag(std::uint64_t value) -> std::int64_t
    {
        return static_cast<std::int64_t>(value >> 1) ^ -static_cast<std::int64_t>(value & 1);
    }

    auto PutZigZag(std::vector<std::uint8_t>& out, std::int64_t value) -> void
    {
        PutVarint(out, ZigZag(value));
    }

    template <typename T>
        requires std::is_trivially_copyable_v<T>
    auto PutValue(std::vector<std::uint8_t>& out, const T& value) -> void
    {
        const std::size_t at{ out.size() };
        out.resize(at + sizeof(T));
        std::memcpy(out.data() + at, &value, sizeof(T));
    }

    // Reads the values of a stream in order. A read past the end gives zeros and leaves the cursor failed, so a corrupt block is checked once per frame.
    class Cursor
    {
    public:
        Cursor() = default;
        explicit Cursor(std::span<const std::uint8_t> bytes) : m_Bytes(bytes) {}

        auto IsFailed() const -> bool { return m_IsFailed; }
        auto Remaining() const -> std::size_t { return m_Bytes.size() - m_Position; }

        auto Varint() -> std::uint64_t
        {
            // Most values take one byte.
            if (m_Position < m_Bytes.size() && (m_Bytes[m_Position] & k_VarintMore) == 0) return m_Bytes[m_Position++];

            std::uint64_t value{ 0 };
            for (std::uint32_t shift{ 0 }; shift < 64; shift += 7)
            {
                if (m_Position >= m_Bytes.size())
                {
                    m_IsFailed = true;
                    return 0;
                }

                const std::uint8_t byte{ m_Bytes[m_Position++] };
                value |= static_cast<std::uint64_t>(byte & k_VarintPayload) << shift;
                if ((byte & k_VarintMore) == 0) return value;
            }

            m_IsFailed = true;
            return 0;
        }

        auto ZigZagValue() -> std::int64_t { return UnZigZag(this->Varint()); }

        template <typename T>
            requires std::is_trivially_copyable_v<T>
        auto Value() -> T
        {
            T value{};
            const std::span<const std::uint8_t> bytes{ this->Take(sizeof(T)) };
            if (bytes.size() == sizeof(T)) std::memcpy(&value, bytes.data(), sizeof(T));
            return value;
        }

        // return: The next count bytes, or nothing (and the cursor failed) when there are fewer.
        auto Take(std::size_t count) -> std::span<const std::uint8_t>
        {
            if (count > this->Remaining())
            {
                m_IsFailed = true;
                return {};
            }

            const std::span<const std::uint8_t> bytes{ m_Bytes.subspan(m_Position, count) };
            m_Position += count;
            return bytes;
        }

    private:
        std::span<const std::uint8_t> m_Bytes{};
        std::size_t m_Position{};
        bool m_IsFailed{};
    };

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Quantization

    auto QuantizePosition(float value) -> std::int32_t
    {
        if (!std::isfinite(value)) return 0;

        const double steps{ std::round(static_cast<double>(value) * k_PositionStepsPerUnit) };
        return static_cast<std::int32_t>(std::clamp(steps, -2147483648.0, 2147483647.0));
    }

    auto QuantizeComponent(double value) -> std::uint16_t
    {
        const double code{ std::round((value + k_RotationComponentLimit) / (2.0 * k_RotationComponentLimit) * k_RotationCodeMax) };
        return static_cast<std::uint16_t>(std::clamp(code, 0.0, static_cast<double>(k_RotationCodeMax)));
    }

    auto DequantizeComponent(std::uint16_t code) -> double
    {
        return (static_cast<double>(code) / k_RotationCodeMax) * (2.0 * k_RotationComponentLimit) - k_RotationComponentLimit;
    }

    auto ClampAppearance(const PoseAppearance& appearance) -> PoseAppearance
    {
        PoseAppearance clamped{ appearance };
        if (clamped.Colors.size() > k_RegionBlockMaxSize) clamped.Colors.resize(k_RegionBlockMaxSize);
        if (clamped.Regions.size() > k_RegionBlockMaxSize) clamped.Regions.resize(k_RegionBlockMaxSize);
        return clamped;
    }

    auto QuantizeObject(const PoseObject& object) -> QuantizedPoseObject
    {
        QuantizedPoseObject quantized{
            .Handle = object.Handle,
            .OwnerPlayer = object.OwnerPlayer,
            .ParentHandle = object.ParentHandle,
            .Role = object.Role,
            .Part = object.Part,
            .IsHidden = object.IsHidden,
            .Team = object.Team,
            .DefinitionIndex = object.DefinitionIndex };

        const std::size_t nodeCount{ (std::min)(object.Nodes.size(), k_MaxPoseNodes) };
        quantized.Positions.resize(nodeCount);
        quantized.Rotations.resize(nodeCount);

        bool isScaleOne{ true };
        for (std::size_t node{ 0 }; node < nodeCount; ++node)
        {
            const BoneMatrix& matrix{ object.Nodes[node] };
            quantized.Positions[node] = { QuantizePosition(matrix.Translation[0]), QuantizePosition(matrix.Translation[1]),
                QuantizePosition(matrix.Translation[2]) };
            quantized.Rotations[node] = Blam::Layout::Pose::System::QuantizeRotation(matrix.Rotation);
            if (!(std::abs(matrix.Scale - 1.0f) <= k_ScaleTolerance)) isScaleOne = false;
        }

        if (!isScaleOne)
        {
            quantized.Scales.resize(nodeCount);
            for (std::size_t node{ 0 }; node < nodeCount; ++node) quantized.Scales[node] = object.Nodes[node].Scale;
        }

        if (object.Appearance) quantized.Appearance = ClampAppearance(*object.Appearance);
        return quantized;
    }

    auto DequantizeObject(const QuantizedPoseObject& quantized) -> PoseObject
    {
        PoseObject object{
            .Handle = quantized.Handle,
            .OwnerPlayer = quantized.OwnerPlayer,
            .ParentHandle = quantized.ParentHandle,
            .Role = quantized.Role,
            .Part = quantized.Part,
            .IsHidden = quantized.IsHidden,
            .Team = quantized.Team,
            .DefinitionIndex = quantized.DefinitionIndex,
            .Appearance = quantized.Appearance };

        object.Nodes.resize(quantized.Positions.size());
        for (std::size_t node{ 0 }; node < object.Nodes.size(); ++node)
        {
            BoneMatrix& matrix{ object.Nodes[node] };
            matrix.Scale = quantized.Scales.empty() ? 1.0f : quantized.Scales[node];
            matrix.Rotation = Blam::Layout::Pose::System::DequantizeRotation(quantized.Rotations[node]);
            for (std::size_t axis{ 0 }; axis < k_Axes; ++axis)
            {
                matrix.Translation[axis] = Blam::Layout::Pose::System::DequantizePosition(quantized.Positions[node][axis]);
            }
        }

        return object;
    }

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Writer

    auto StreamOf(PoseWriterState& state, PoseStream stream) -> std::vector<std::uint8_t>&
    {
        return state.Streams[static_cast<std::size_t>(stream)];
    }

    auto RawBytesOf(const PoseWriterState& state) -> std::size_t
    {
        std::size_t bytes{ k_PoseStreamCount * sizeof(std::uint32_t) };
        for (const std::vector<std::uint8_t>& stream : state.Streams) bytes += stream.size();
        return bytes;
    }

    auto PutRotation(std::vector<std::uint8_t>& out, const QuantizedRotation& rotation) -> void
    {
        const std::uint64_t packed{ (rotation.Largest & k_LargestMask) | (static_cast<std::uint64_t>(rotation.Codes[0]) << k_Component0Shift)
            | (static_cast<std::uint64_t>(rotation.Codes[1]) << k_Component1Shift) | (static_cast<std::uint64_t>(rotation.Codes[2]) << k_Component2Shift) };
        for (std::size_t byte{ 0 }; byte < k_PackedRotationBytes; ++byte) out.push_back(static_cast<std::uint8_t>(packed >> (8 * byte)));
    }

    auto TakeRotation(Cursor& cursor) -> QuantizedRotation
    {
        std::uint64_t packed{ 0 };
        const std::span<const std::uint8_t> bytes{ cursor.Take(k_PackedRotationBytes) };
        // The bytes are in little endian order, as the machine reads them.
        if (bytes.size() == k_PackedRotationBytes) std::memcpy(&packed, bytes.data(), k_PackedRotationBytes);

        return QuantizedRotation{
            .Largest = static_cast<std::uint8_t>(packed & k_LargestMask),
            .Codes = { static_cast<std::uint16_t>((packed >> k_Component0Shift) & k_ComponentMask),
                static_cast<std::uint16_t>((packed >> k_Component1Shift) & k_ComponentMask),
                static_cast<std::uint16_t>((packed >> k_Component2Shift) & k_ComponentMask) } };
    }

    auto IsSameMeta(const QuantizedPoseObject& a, const QuantizedPoseObject& b) -> bool
    {
        return a.OwnerPlayer == b.OwnerPlayer && a.ParentHandle == b.ParentHandle && a.Role == b.Role && a.Part == b.Part && a.Team == b.Team
            && a.DefinitionIndex == b.DefinitionIndex;
    }

    auto PutAppearanceBlock(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) -> void
    {
        const std::size_t size{ (std::min)(bytes.size(), static_cast<std::size_t>(k_RegionBlockMaxSize)) };
        PutValue(out, static_cast<std::uint16_t>(size));
        out.insert(out.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size));
    }

    // Writes one object of a frame to the streams. previous is the same object in the previous frame, null when it is new.
    auto EncodeObject(PoseWriterState& state, const QuantizedPoseObject& object, const QuantizedPoseObject* previous) -> void
    {
        const std::size_t nodeCount{ object.Positions.size() };
        const bool isFull{ previous == nullptr || previous->Positions.size() != nodeCount };
        const bool isMeta{ previous == nullptr || !IsSameMeta(*previous, object) };
        const bool isAppearance{ object.Appearance.has_value() && (previous == nullptr || previous->Appearance != object.Appearance) };
        const bool isScale{ !object.Scales.empty() };

        std::uint8_t flags{ 0 };
        if (isFull) flags |= PoseFlag::k_Full;
        if (isMeta) flags |= PoseFlag::k_Meta;
        if (isAppearance) flags |= PoseFlag::k_Appearance;
        if (isScale) flags |= PoseFlag::k_Scale;
        if (object.IsHidden) flags |= PoseFlag::k_Hidden;
        StreamOf(state, PoseStream::Flags).push_back(flags);

        if (isMeta)
        {
            std::vector<std::uint8_t>& meta{ StreamOf(state, PoseStream::Meta) };
            if (previous == nullptr) PutValue(meta, object.Handle);
            PutValue(meta, object.OwnerPlayer);
            PutValue(meta, object.ParentHandle);
            meta.push_back(static_cast<std::uint8_t>(static_cast<std::uint8_t>(object.Role) | (static_cast<std::uint8_t>(object.Part) << k_RoleBits)));
            meta.push_back(object.Team);
            PutValue(meta, object.DefinitionIndex);
        }

        if (isFull) PutVarint(StreamOf(state, PoseStream::NodeCount), nodeCount);

        if (nodeCount > 0)
        {
            std::vector<std::uint8_t>& root{ StreamOf(state, PoseStream::Root) };
            std::vector<std::uint8_t>& relative{ StreamOf(state, PoseStream::Relative) };
            const std::array<std::int32_t, 3>& rootNow{ object.Positions[0] };

            for (std::size_t axis{ 0 }; axis < k_Axes; ++axis)
            {
                PutZigZag(root, isFull ? std::int64_t{ rootNow[axis] } : std::int64_t{ rootNow[axis] } - previous->Positions[0][axis]);
            }

            for (std::size_t node{ 1 }; node < nodeCount; ++node)
            {
                for (std::size_t axis{ 0 }; axis < k_Axes; ++axis)
                {
                    const std::int64_t offsetNow{ std::int64_t{ object.Positions[node][axis] } - rootNow[axis] };
                    const std::int64_t offsetBefore{ isFull ? 0 : std::int64_t{ previous->Positions[node][axis] } - previous->Positions[0][axis] };
                    PutZigZag(relative, offsetNow - offsetBefore);
                }
            }
        }

        std::vector<std::uint8_t>& absolute{ StreamOf(state, PoseStream::RotationAbsolute) };
        for (std::size_t node{ 0 }; node < nodeCount; ++node)
        {
            const QuantizedRotation& rotation{ object.Rotations[node] };
            if (isFull)
            {
                PutRotation(absolute, rotation);
                continue;
            }

            const QuantizedRotation& before{ previous->Rotations[node] };
            if (before.Largest == rotation.Largest)
            {
                StreamOf(state, PoseStream::RotationMode).push_back(0);
                for (std::size_t code{ 0 }; code < rotation.Codes.size(); ++code)
                {
                    PutZigZag(StreamOf(state, PoseStream::RotationDelta), std::int64_t{ rotation.Codes[code] } - before.Codes[code]);
                }
            }
            else
            {
                StreamOf(state, PoseStream::RotationMode).push_back(1);
                PutRotation(absolute, rotation);
            }
        }

        if (isScale)
        {
            for (const float scale : object.Scales) PutValue(StreamOf(state, PoseStream::Scale), scale);
        }

        if (isAppearance)
        {
            PutAppearanceBlock(StreamOf(state, PoseStream::Appearance), object.Appearance->Colors);
            PutAppearanceBlock(StreamOf(state, PoseStream::Appearance), object.Appearance->Regions);
        }
    }

    auto EncodeFrame(PoseWriterState& state, const QuantizedPoseFrame& frame) -> void
    {
        std::vector<std::uint8_t>& frameStream{ StreamOf(state, PoseStream::Frame) };
        PutZigZag(frameStream, std::int64_t{ frame.GameTick } - state.LastTick);
        PutVarint(frameStream, frame.Objects.size());

        std::vector<bool> isUsed(state.Previous.size(), false);
        std::vector<const QuantizedPoseObject*> matches(frame.Objects.size(), nullptr);
        std::int64_t expected{ 0 };

        for (std::size_t index{ 0 }; index < frame.Objects.size(); ++index)
        {
            const QuantizedPoseObject& object{ frame.Objects[index] };
            const auto found{ state.PreviousIndex.find(object.Handle) };
            const QuantizedPoseObject* previous{ nullptr };

            if (found != state.PreviousIndex.end() && !isUsed[found->second])
            {
                isUsed[found->second] = true;
                previous = &state.Previous[found->second];
                matches[index] = previous;

                const std::int64_t position{ static_cast<std::int64_t>(found->second) };
                PutVarint(StreamOf(state, PoseStream::Link), 1 + ZigZag(position - expected));
                expected = position + 1;
            }
            else
            {
                PutVarint(StreamOf(state, PoseStream::Link), 0);
            }

            EncodeObject(state, object, previous);
        }

        // The next frame is a difference with this one, carrying the last appearance each object had.
        std::vector<QuantizedPoseObject> next{ frame.Objects };
        for (std::size_t index{ 0 }; index < next.size(); ++index)
        {
            if (!next[index].Appearance && matches[index] != nullptr) next[index].Appearance = matches[index]->Appearance;
        }

        state.Previous = std::move(next);
        state.PreviousIndex.clear();
        for (std::size_t index{ 0 }; index < state.Previous.size(); ++index) state.PreviousIndex.emplace(state.Previous[index].Handle, index);
    }

    // return: The zstd frame of the bytes, empty if zstd fails.
    auto Compress(std::span<const std::uint8_t> raw, int level) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> compressed(ZSTD_compressBound(raw.size()));

        ZSTD_CCtx* context{ ZSTD_createCCtx() };
        if (context == nullptr) return {};

        ZSTD_CCtx_setParameter(context, ZSTD_c_compressionLevel, level);
        ZSTD_CCtx_setParameter(context, ZSTD_c_checksumFlag, 1);
        const std::size_t size{ ZSTD_compress2(context, compressed.data(), compressed.size(), raw.data(), raw.size()) };
        ZSTD_freeCCtx(context);

        if (ZSTD_isError(size) != 0) return {};

        compressed.resize(size);
        return compressed;
    }

    // return: The name as the block keeps it: its first k_PoseMapVariantNameBytes bytes, cut before a character that would not fit, zero padded.
    auto ClampName(std::string_view name) -> std::array<char, k_PoseMapVariantNameBytes>
    {
        std::size_t length{ (std::min)(name.size(), k_PoseMapVariantNameBytes) };
        // A byte 10xxxxxx continues a character: if the cut falls on one, the character goes whole.
        while (length > 0 && length < name.size() && (static_cast<std::uint8_t>(name[length]) & k_Utf8ContinuationMask) == k_Utf8Continuation) --length;

        std::array<char, k_PoseMapVariantNameBytes> clamped{};
        std::copy_n(name.begin(), length, clamped.begin());
        return clamped;
    }

    // return: The name a block says, up to its first zero.
    auto NameOf(const PoseBlockInfo& info) -> std::string
    {
        const auto end{ std::ranges::find(info.MapVariantName, '\0') };
        return std::string(info.MapVariantName.begin(), end);
    }

    // return: The block of a version 1 file as the reader keeps it, without a map variant.
    auto FromV1(const PoseBlockInfoV1& old) -> PoseBlockInfo
    {
        return PoseBlockInfo{ .Offset = old.Offset, .CompressedBytes = old.CompressedBytes, .RawBytes = old.RawBytes, .FrameCount = old.FrameCount,
            .MatchId = old.MatchId, .MapId = old.MapId, .FirstTick = old.FirstTick, .LastTick = old.LastTick, .Reserved = old.Reserved };
    }

    // return: Bytes of the header of a block, and of an entry of the index, in a file of the version.
    auto BlockHeaderBytes(std::uint32_t version) -> std::size_t
    {
        return version == k_PoseFirstVersion ? sizeof(PoseBlockHeaderV1) : sizeof(PoseBlockHeader);
    }

    auto IndexEntryBytes(std::uint32_t version) -> std::size_t
    {
        return version == k_PoseFirstVersion ? sizeof(PoseBlockInfoV1) : sizeof(PoseBlockInfo);
    }

    // Reads the header of a block of a file of the version.
    // return: Whether all of it was read.
    auto ReadBlockHeader(std::istream& stream, std::uint32_t version, PoseBlockHeader& header) -> bool
    {
        if (version != k_PoseFirstVersion) return ReadValue(stream, header);

        PoseBlockHeaderV1 old{};
        if (!ReadValue(stream, old)) return false;

        header = PoseBlockHeader{ .Marker = old.Marker, .Reserved = old.Reserved, .Info = FromV1(old.Info) };
        return true;
    }

    auto CloseBlock(std::ostream& stream, PoseWriterState& state) -> std::uint64_t
    {
        if (state.Block.FrameCount == 0) return 0;

        std::vector<std::uint8_t> raw{};
        raw.reserve(RawBytesOf(state));
        for (const std::vector<std::uint8_t>& part : state.Streams) PutValue(raw, static_cast<std::uint32_t>(part.size()));
        for (const std::vector<std::uint8_t>& part : state.Streams) raw.insert(raw.end(), part.begin(), part.end());

        const std::vector<std::uint8_t> compressed{ Compress(raw, state.Options.Level) };

        std::uint64_t written{ 0 };
        if (!compressed.empty())
        {
            PoseBlockHeader header{ .Marker = k_PoseBlockMarker, .Info = state.Block };
            header.Info.Offset = state.Offset;
            header.Info.CompressedBytes = static_cast<std::uint32_t>(compressed.size());
            header.Info.RawBytes = static_cast<std::uint32_t>(raw.size());

            written = WriteValue(stream, header);
            WriteRaw(stream, std::as_bytes(std::span<const std::uint8_t>{ compressed }));
            written += compressed.size();

            if (stream.good())
            {
                state.Blocks.push_back(header.Info);
                state.Offset += written;
                state.FrameCount += header.Info.FrameCount;
            }
        }

        for (std::vector<std::uint8_t>& part : state.Streams) part.clear();
        state.Previous.clear();
        state.PreviousIndex.clear();
        state.Block = PoseBlockInfo{};
        return written;
    }

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Reader

    // The streams of a block, one cursor each.
    struct BlockCursors
    {
        std::array<Cursor, k_PoseStreamCount> Streams{};

        auto Of(PoseStream stream) -> Cursor& { return Streams[static_cast<std::size_t>(stream)]; }

        auto IsFailed() const -> bool
        {
            return std::ranges::any_of(Streams, [](const Cursor& cursor) { return cursor.IsFailed(); });
        }
    };

    auto CorruptFrame(std::size_t frame, std::string_view what) -> std::string
    {
        return std::format("frame {} is corrupt: {}.", frame, what);
    }

    auto Fail(std::size_t frame, std::string_view what) -> PoseBlockResult
    {
        return PoseBlockResult{ .Reason = CorruptFrame(frame, what) };
    }

    auto FailPoses(std::string reason) -> PoseBlock
    {
        PoseBlock block{};
        block.Reason = std::move(reason);
        return block;
    }

    // return: Whether the value is a position that fits.
    auto ToPosition(std::int64_t value, std::int32_t& position) -> bool
    {
        if (value < (std::numeric_limits<std::int32_t>::min)() || value > (std::numeric_limits<std::int32_t>::max)()) return false;

        position = static_cast<std::int32_t>(value);
        return true;
    }

    auto TakeAppearanceBlock(Cursor& cursor, std::vector<std::uint8_t>& bytes) -> bool
    {
        const std::uint16_t size{ cursor.Value<std::uint16_t>() };
        if (size > k_RegionBlockMaxSize) return false;

        const std::span<const std::uint8_t> taken{ cursor.Take(size) };
        bytes.assign(taken.begin(), taken.end());
        return true;
    }

    // return: Whether the flags of an object say that it is hidden. Not kept from the frame before.
    auto IsHiddenIn(std::uint32_t version, std::uint8_t flags) -> bool
    {
        return version >= k_HiddenFirstVersion && (flags & PoseFlag::k_Hidden) != 0;
    }

    // Reads the meta data of an object, its handle only when it is new.
    // return: Empty, or what is wrong.
    template <typename TObject>
    auto TakeMeta(Cursor& meta, std::uint32_t version, bool isNew, TObject& object) -> std::string_view
    {
        if (isNew) object.Handle = meta.Value<std::uint32_t>();
        object.OwnerPlayer = meta.Value<std::uint32_t>();
        object.ParentHandle = meta.Value<std::uint32_t>();
        const std::uint8_t packed{ meta.Value<std::uint8_t>() };
        const std::uint8_t role{ version >= k_PartFirstVersion ? static_cast<std::uint8_t>(packed & k_RoleMask) : packed };
        const std::uint8_t part{ version >= k_PartFirstVersion ? static_cast<std::uint8_t>(packed >> k_RoleBits) : std::uint8_t{ 0 } };
        if (role > k_MaxRole) return "a role that does not exist";
        if (part > k_MaxPart) return "a part that does not exist";
        object.Role = static_cast<PoseRole>(role);
        object.Part = static_cast<PosePart>(part);
        object.Team = meta.Value<std::uint8_t>();
        object.DefinitionIndex = meta.Value<std::uint32_t>();
        return {};
    }

    // Reads one object. previous is the same object in the previous frame, null when it is new.
    // return: Empty, or what is wrong.
    auto DecodeObject(BlockCursors& cursors, std::uint32_t version, std::uint8_t flags, const QuantizedPoseObject* previous, QuantizedPoseObject& object) -> std::string_view
    {
        const bool isFull{ (flags & PoseFlag::k_Full) != 0 };
        if (previous == nullptr && (!isFull || (flags & PoseFlag::k_Meta) == 0)) return "a new object without its full data";

        if (previous != nullptr) object = *previous;
        object.IsHidden = IsHiddenIn(version, flags);

        if ((flags & PoseFlag::k_Meta) != 0)
        {
            const std::string_view problem{ TakeMeta(cursors.Of(PoseStream::Meta), version, previous == nullptr, object) };
            if (!problem.empty()) return problem;
        }

        std::size_t nodeCount{ previous != nullptr ? previous->Positions.size() : 0 };
        if (isFull)
        {
            const std::uint64_t count{ cursors.Of(PoseStream::NodeCount).Varint() };
            if (count > k_MaxPoseNodes) return "too many nodes";
            nodeCount = static_cast<std::size_t>(count);
            object.Positions.assign(nodeCount, std::array<std::int32_t, 3>{});
            object.Rotations.assign(nodeCount, QuantizedRotation{});
        }

        if (nodeCount > 0)
        {
            Cursor& root{ cursors.Of(PoseStream::Root) };
            Cursor& relative{ cursors.Of(PoseStream::Relative) };
            std::array<std::int32_t, 3> rootNow{};

            for (std::size_t axis{ 0 }; axis < k_Axes; ++axis)
            {
                const std::int64_t base{ isFull ? 0 : std::int64_t{ previous->Positions[0][axis] } };
                if (!ToPosition(base + root.ZigZagValue(), rootNow[axis])) return "a position out of range";
                object.Positions[0][axis] = rootNow[axis];
            }

            for (std::size_t node{ 1 }; node < nodeCount; ++node)
            {
                for (std::size_t axis{ 0 }; axis < k_Axes; ++axis)
                {
                    const std::int64_t offsetBefore{ isFull ? 0 : std::int64_t{ previous->Positions[node][axis] } - previous->Positions[0][axis] };
                    if (!ToPosition(rootNow[axis] + offsetBefore + relative.ZigZagValue(), object.Positions[node][axis]))
                    {
                        return "a position out of range";
                    }
                }
            }
        }

        for (std::size_t node{ 0 }; node < nodeCount; ++node)
        {
            if (isFull)
            {
                object.Rotations[node] = TakeRotation(cursors.Of(PoseStream::RotationAbsolute));
                continue;
            }

            const std::uint8_t mode{ cursors.Of(PoseStream::RotationMode).Value<std::uint8_t>() };
            if (mode == 0)
            {
                const QuantizedRotation& before{ previous->Rotations[node] };
                QuantizedRotation& rotation{ object.Rotations[node] };
                rotation.Largest = before.Largest;
                for (std::size_t code{ 0 }; code < rotation.Codes.size(); ++code)
                {
                    const std::int64_t value{ std::int64_t{ before.Codes[code] } + cursors.Of(PoseStream::RotationDelta).ZigZagValue() };
                    if (value < 0 || value > k_RotationCodeMax) return "a rotation code out of range";
                    rotation.Codes[code] = static_cast<std::uint16_t>(value);
                }
            }
            else
            {
                object.Rotations[node] = TakeRotation(cursors.Of(PoseStream::RotationAbsolute));
            }
        }

        object.Scales.clear();
        if ((flags & PoseFlag::k_Scale) != 0)
        {
            object.Scales.resize(nodeCount);
            for (float& scale : object.Scales) scale = cursors.Of(PoseStream::Scale).Value<float>();
        }

        if ((flags & PoseFlag::k_Appearance) != 0)
        {
            PoseAppearance appearance{};
            Cursor& cursor{ cursors.Of(PoseStream::Appearance) };
            if (!TakeAppearanceBlock(cursor, appearance.Colors) || !TakeAppearanceBlock(cursor, appearance.Regions)) return "an appearance too large";
            object.Appearance = std::move(appearance);
        }

        return {};
    }

    // Gives each cursor its stream of a decompressed block and checks the sizes and the frame count.
    // return: Empty, or why the block cannot be read.
    auto SplitStreams(std::span<const std::uint8_t> raw, const PoseBlockInfo& info, BlockCursors& cursors) -> std::string_view
    {
        constexpr std::size_t tableBytes{ k_PoseStreamCount * sizeof(std::uint32_t) };
        if (raw.size() < tableBytes) return "the block is shorter than its table of streams.";

        std::size_t position{ tableBytes };
        for (std::size_t stream{ 0 }; stream < k_PoseStreamCount; ++stream)
        {
            std::uint32_t size{};
            std::memcpy(&size, raw.data() + (stream * sizeof(size)), sizeof(size));
            if (size > raw.size() - position) return "the sizes of the streams do not fit in the block.";

            cursors.Streams[stream] = Cursor{ raw.subspan(position, size) };
            position += size;
        }
        if (position != raw.size()) return "the sizes of the streams do not add up to the block.";
        if (info.FrameCount > raw.size()) return "more frames than bytes in the block.";

        return {};
    }

    auto DecodeBlock(std::span<const std::uint8_t> raw, std::uint32_t version, const PoseBlockInfo& info) -> PoseBlockResult
    {
        BlockCursors cursors{};
        const std::string_view refused{ SplitStreams(raw, info, cursors) };
        if (!refused.empty()) return PoseBlockResult{ .Reason = std::string{ refused } };

        PoseBlockResult result{};
        result.Frames.reserve(info.FrameCount);
        std::vector<QuantizedPoseObject> previous{};
        std::int64_t tick{ info.FirstTick };

        for (std::size_t frameIndex{ 0 }; frameIndex < info.FrameCount; ++frameIndex)
        {
            tick += cursors.Of(PoseStream::Frame).ZigZagValue();
            const std::uint64_t count{ cursors.Of(PoseStream::Frame).Varint() };
            if (tick < 0 || tick > (std::numeric_limits<std::uint32_t>::max)()) return Fail(frameIndex, "a tick out of range");
            if (count > cursors.Of(PoseStream::Link).Remaining()) return Fail(frameIndex, "more objects than links");

            QuantizedPoseFrame frame{ .MatchId = info.MatchId, .GameTick = static_cast<std::uint32_t>(tick), .MapId = info.MapId,
                .MapVariantName = NameOf(info), .MapVariantHash = info.MapVariantHash };
            frame.Objects.resize(static_cast<std::size_t>(count));
            std::int64_t expected{ 0 };

            for (QuantizedPoseObject& object : frame.Objects)
            {
                const std::uint64_t link{ cursors.Of(PoseStream::Link).Varint() };
                const std::uint8_t flags{ cursors.Of(PoseStream::Flags).Value<std::uint8_t>() };

                const QuantizedPoseObject* before{ nullptr };
                if (link != 0)
                {
                    const std::int64_t index{ expected + UnZigZag(link - 1) };
                    if (index < 0 || index >= static_cast<std::int64_t>(previous.size())) return Fail(frameIndex, "a link out of range");

                    before = &previous[static_cast<std::size_t>(index)];
                    expected = index + 1;
                }

                const std::string_view problem{ DecodeObject(cursors, version, flags, before, object) };
                if (!problem.empty()) return Fail(frameIndex, problem);
            }

            if (cursors.IsFailed()) return Fail(frameIndex, "a stream ends too soon");

            previous = frame.Objects;
            result.Frames.push_back(std::move(frame));
        }

        return result;
    }

    // Where the nodes and the appearance of an object of a PoseBlock are in its arrays. Its spans are set once the arrays stop growing.
    struct ObjectExtent
    {
        std::size_t FirstNode{};
        std::size_t NodeCount{};
        std::size_t FirstScale{};
        std::size_t ScaleCount{};
        std::optional<std::uint32_t> Appearance{};
    };

    // Finds an appearance among the ones of a block, or adds it.
    // param known: The place of each one by the hash of its bytes.
    // return: Its place.
    auto PlaceAppearance(PoseAppearance&& appearance, PoseBlock& block, std::unordered_map<std::uint64_t, std::uint32_t>& known) -> std::uint32_t
    {
        const std::uint64_t hash{ Fnv1a64(appearance.Regions, Fnv1a64(appearance.Colors)) };
        const auto found{ known.find(hash) };
        if (found != known.end() && block.Appearances[found->second]->Value == appearance) return found->second;

        const auto place{ static_cast<std::uint32_t>(block.Appearances.size()) };
        const auto key{ static_cast<std::uint32_t>(hash ^ (hash >> 32)) };
        block.Appearances.push_back(std::make_shared<const PoseBlockAppearance>(PoseBlockAppearance{ .Value = std::move(appearance), .Key = key }));
        known.insert_or_assign(hash, place);
        return place;
    }

    // As DecodeBlock and DecodeObject, with the same order of reads and checks, straight into the arrays of the block. The difference with the
    // previous frame reads the previous object from those same arrays.
    auto DecodePoses(std::span<const std::uint8_t> raw, std::uint32_t version, const PoseBlockInfo& info) -> PoseBlock
    {
        BlockCursors cursors{};
        const std::string_view refused{ SplitStreams(raw, info, cursors) };
        if (!refused.empty()) return FailPoses(std::string{ refused });

        Cursor& frames{ cursors.Of(PoseStream::Frame) };
        Cursor& links{ cursors.Of(PoseStream::Link) };
        Cursor& flagBytes{ cursors.Of(PoseStream::Flags) };
        Cursor& meta{ cursors.Of(PoseStream::Meta) };
        Cursor& nodeCounts{ cursors.Of(PoseStream::NodeCount) };
        Cursor& root{ cursors.Of(PoseStream::Root) };
        Cursor& relative{ cursors.Of(PoseStream::Relative) };
        Cursor& modes{ cursors.Of(PoseStream::RotationMode) };
        Cursor& deltas{ cursors.Of(PoseStream::RotationDelta) };
        Cursor& absolutes{ cursors.Of(PoseStream::RotationAbsolute) };
        Cursor& scales{ cursors.Of(PoseStream::Scale) };
        Cursor& appearances{ cursors.Of(PoseStream::Appearance) };

        // One byte of flags per object, and at least one byte per axis of each node that is not a root.
        const std::size_t objectEstimate{ flagBytes.Remaining() };
        const std::size_t nodeEstimate{ (relative.Remaining() / k_Axes) + objectEstimate };

        PoseBlock block{};
        block.Frames.reserve(info.FrameCount);
        block.Objects.reserve(objectEstimate);
        block.Positions.reserve(nodeEstimate);
        block.Rotations.reserve(nodeEstimate);
        block.Scales.reserve(scales.Remaining() / sizeof(float));
        std::vector<ObjectExtent> extents{};
        extents.reserve(objectEstimate);
        std::vector<std::size_t> objectCounts{};
        objectCounts.reserve(info.FrameCount);
        std::unordered_map<std::uint64_t, std::uint32_t> known{};

        std::size_t previousFirst{ 0 };
        std::size_t previousCount{ 0 };
        std::int64_t tick{ info.FirstTick };

        for (std::size_t frameIndex{ 0 }; frameIndex < info.FrameCount; ++frameIndex)
        {
            tick += frames.ZigZagValue();
            const std::uint64_t count{ frames.Varint() };
            if (tick < 0 || tick > (std::numeric_limits<std::uint32_t>::max)()) return FailPoses(CorruptFrame(frameIndex, "a tick out of range"));
            if (count > links.Remaining()) return FailPoses(CorruptFrame(frameIndex, "more objects than links"));

            const std::size_t first{ block.Objects.size() };
            const std::size_t frameFirstNode{ block.Positions.size() };
            const std::size_t frameFirstScale{ block.Scales.size() };
            std::int64_t expected{ 0 };

            for (std::uint64_t objectIndex{ 0 }; objectIndex < count; ++objectIndex)
            {
                const std::uint64_t link{ links.Varint() };
                const std::uint8_t flags{ flagBytes.Value<std::uint8_t>() };

                PoseBlockObject object{};
                ObjectExtent before{};
                bool isNew{ true };
                if (link != 0)
                {
                    const std::int64_t index{ expected + UnZigZag(link - 1) };
                    if (index < 0 || index >= static_cast<std::int64_t>(previousCount)) return FailPoses(CorruptFrame(frameIndex, "a link out of range"));

                    const std::size_t at{ previousFirst + static_cast<std::size_t>(index) };
                    object = block.Objects[at];
                    before = extents[at];
                    isNew = false;
                    expected = index + 1;
                }
                object.IsHidden = IsHiddenIn(version, flags);

                const bool isFull{ (flags & PoseFlag::k_Full) != 0 };
                if (isNew && (!isFull || (flags & PoseFlag::k_Meta) == 0)) return FailPoses(CorruptFrame(frameIndex, "a new object without its full data"));

                if ((flags & PoseFlag::k_Meta) != 0)
                {
                    const std::string_view problem{ TakeMeta(meta, version, isNew, object) };
                    if (!problem.empty()) return FailPoses(CorruptFrame(frameIndex, problem));
                }

                std::size_t nodeCount{ before.NodeCount };
                if (isFull)
                {
                    const std::uint64_t nodes{ nodeCounts.Varint() };
                    if (nodes > k_MaxPoseNodes) return FailPoses(CorruptFrame(frameIndex, "too many nodes"));
                    nodeCount = static_cast<std::size_t>(nodes);
                }

                // Once a stream ended the block is refused after this frame, but its other objects are still checked for the same reason as ReadBlock.
                // They share the room of one, so a hostile count of objects cannot grow the arrays without bytes behind them.
                if (cursors.IsFailed())
                {
                    block.Positions.resize(frameFirstNode);
                    block.Rotations.resize(frameFirstNode);
                    block.Scales.resize(frameFirstScale);
                }

                ObjectExtent extent{ .FirstNode = block.Positions.size(), .NodeCount = nodeCount, .FirstScale = block.Scales.size(),
                    .ScaleCount = (flags & PoseFlag::k_Scale) != 0 ? nodeCount : 0, .Appearance = before.Appearance };
                block.Positions.resize(extent.FirstNode + nodeCount);
                block.Rotations.resize(extent.FirstNode + nodeCount);

                // Taken after the arrays grew. The previous ones are only read when the object is not full.
                std::array<std::int32_t, 3>* const positions{ block.Positions.data() + extent.FirstNode };
                QuantizedRotation* const rotations{ block.Rotations.data() + extent.FirstNode };
                const std::array<std::int32_t, 3>* const positionsBefore{ block.Positions.data() + before.FirstNode };
                const QuantizedRotation* const rotationsBefore{ block.Rotations.data() + before.FirstNode };

                if (nodeCount > 0)
                {
                    std::array<std::int32_t, 3> rootNow{};
                    for (std::size_t axis{ 0 }; axis < k_Axes; ++axis)
                    {
                        const std::int64_t base{ isFull ? 0 : std::int64_t{ positionsBefore[0][axis] } };
                        if (!ToPosition(base + root.ZigZagValue(), rootNow[axis])) return FailPoses(CorruptFrame(frameIndex, "a position out of range"));
                        positions[0][axis] = rootNow[axis];
                    }

                    for (std::size_t node{ 1 }; node < nodeCount; ++node)
                    {
                        for (std::size_t axis{ 0 }; axis < k_Axes; ++axis)
                        {
                            const std::int64_t offsetBefore{ isFull ? 0 : std::int64_t{ positionsBefore[node][axis] } - positionsBefore[0][axis] };
                            if (!ToPosition(rootNow[axis] + offsetBefore + relative.ZigZagValue(), positions[node][axis]))
                            {
                                return FailPoses(CorruptFrame(frameIndex, "a position out of range"));
                            }
                        }
                    }
                }

                for (std::size_t node{ 0 }; node < nodeCount; ++node)
                {
                    if (isFull || modes.Value<std::uint8_t>() != 0)
                    {
                        rotations[node] = TakeRotation(absolutes);
                        continue;
                    }

                    const QuantizedRotation& old{ rotationsBefore[node] };
                    QuantizedRotation& rotation{ rotations[node] };
                    rotation.Largest = old.Largest;
                    for (std::size_t code{ 0 }; code < rotation.Codes.size(); ++code)
                    {
                        const std::int64_t value{ std::int64_t{ old.Codes[code] } + deltas.ZigZagValue() };
                        if (value < 0 || value > k_RotationCodeMax) return FailPoses(CorruptFrame(frameIndex, "a rotation code out of range"));
                        rotation.Codes[code] = static_cast<std::uint16_t>(value);
                    }
                }

                for (std::size_t scale{ 0 }; scale < extent.ScaleCount; ++scale) block.Scales.push_back(scales.Value<float>());

                if ((flags & PoseFlag::k_Appearance) != 0)
                {
                    PoseAppearance appearance{};
                    if (!TakeAppearanceBlock(appearances, appearance.Colors) || !TakeAppearanceBlock(appearances, appearance.Regions))
                    {
                        return FailPoses(CorruptFrame(frameIndex, "an appearance too large"));
                    }
                    extent.Appearance = PlaceAppearance(std::move(appearance), block, known);
                }

                block.Objects.push_back(object);
                extents.push_back(extent);
            }

            if (cursors.IsFailed()) return FailPoses(CorruptFrame(frameIndex, "a stream ends too soon"));

            previousFirst = first;
            previousCount = static_cast<std::size_t>(count);
            objectCounts.push_back(previousCount);
            block.Frames.push_back(PoseBlockFrame{ .MatchId = info.MatchId, .GameTick = static_cast<std::uint32_t>(tick) });
        }

        for (std::size_t index{ 0 }; index < block.Objects.size(); ++index)
        {
            const ObjectExtent& extent{ extents[index] };
            PoseBlockObject& object{ block.Objects[index] };
            object.Positions = std::span{ block.Positions }.subspan(extent.FirstNode, extent.NodeCount);
            object.Rotations = std::span{ block.Rotations }.subspan(extent.FirstNode, extent.NodeCount);
            object.Scales = std::span{ block.Scales }.subspan(extent.FirstScale, extent.ScaleCount);
            if (extent.Appearance) object.Appearance = &block.Appearances[*extent.Appearance];
        }

        std::size_t firstObject{ 0 };
        for (std::size_t index{ 0 }; index < block.Frames.size(); ++index)
        {
            block.Frames[index].Objects = std::span{ block.Objects }.subspan(firstObject, objectCounts[index]);
            firstObject += objectCounts[index];
        }

        return block;
    }

    // Reads and decompresses a block, after checking its header against the index.
    // return: Its raw bytes, or why they cannot be had.
    auto LoadBlock(std::istream& stream, const PoseReaderState& state, std::size_t blockIndex) -> std::expected<std::vector<std::uint8_t>, std::string>
    {
        if (!state.IsOpen || blockIndex >= state.Blocks.size()) return std::unexpected{ "the block is not in the file." };

        const PoseBlockInfo& info{ state.Blocks[blockIndex] };
        PoseBlockHeader header{};
        stream.clear();
        stream.seekg(static_cast<std::streamoff>(info.Offset));
        if (!ReadBlockHeader(stream, state.Info.Version, header)) return std::unexpected{ "the file is cut inside the block header." };
        if (header.Marker != k_PoseBlockMarker || header.Info.CompressedBytes != info.CompressedBytes || header.Info.RawBytes != info.RawBytes)
        {
            return std::unexpected{ "the block header does not match the index." };
        }

        std::vector<std::uint8_t> compressed(info.CompressedBytes);
        if (ReadRaw(stream, std::as_writable_bytes(std::span<std::uint8_t>{ compressed })) != compressed.size())
        {
            return std::unexpected{ "the file is cut inside the block." };
        }

        std::vector<std::uint8_t> raw(info.RawBytes);
        const std::size_t size{ ZSTD_decompress(raw.data(), raw.size(), compressed.data(), compressed.size()) };
        if (ZSTD_isError(size) != 0) return std::unexpected{ std::format("zstd refuses the block: {}.", ZSTD_getErrorName(size)) };
        if (size != raw.size()) return std::unexpected{ "the block does not decompress to the size of its header." };

        return raw;
    }

    // return: Whether the index of the footer was read and every block in it is inside the file.
    auto ReadIndex(std::istream& stream, PoseReaderState& state, std::uint64_t fileBytes, std::uint64_t headerBytes) -> bool
    {
        if (fileBytes < headerBytes + sizeof(PoseFooter)) return false;

        PoseFooter footer{};
        stream.clear();
        stream.seekg(static_cast<std::streamoff>(fileBytes - sizeof(PoseFooter)));
        if (!ReadValue(stream, footer) || footer.Marker != k_PoseEndMarker || footer.IndexOffset > fileBytes) return false;

        const std::uint32_t version{ state.Info.Version };
        const std::uint64_t indexBytes{ std::uint64_t{ footer.BlockCount } * IndexEntryBytes(version) };
        if (footer.IndexOffset < headerBytes || footer.IndexOffset + indexBytes + sizeof(PoseFooter) != fileBytes) return false;

        std::vector<PoseBlockInfo> blocks(footer.BlockCount);
        stream.seekg(static_cast<std::streamoff>(footer.IndexOffset));
        if (version == k_PoseFirstVersion)
        {
            std::vector<PoseBlockInfoV1> old(footer.BlockCount);
            if (ReadRaw(stream, std::as_writable_bytes(std::span<PoseBlockInfoV1>{ old })) != indexBytes) return false;

            std::ranges::transform(old, blocks.begin(), FromV1);
        }
        else if (ReadRaw(stream, std::as_writable_bytes(std::span<PoseBlockInfo>{ blocks })) != indexBytes)
        {
            return false;
        }

        for (const PoseBlockInfo& block : blocks)
        {
            if (block.CompressedBytes > k_PoseMaxBlockBytes || block.RawBytes > k_PoseMaxBlockBytes) return false;
            if (block.Offset < headerBytes || block.Offset + BlockHeaderBytes(version) + block.CompressedBytes > footer.IndexOffset) return false;
        }

        state.Blocks = std::move(blocks);
        return true;
    }

    // Walks the blocks from the start of a file without footer and keeps the complete ones.
    auto WalkBlocks(std::istream& stream, PoseReaderState& state, std::uint64_t fileBytes, std::uint64_t headerBytes) -> void
    {
        state.IsCut = true;
        state.CutReason = "the file has no footer.";

        const std::uint32_t version{ state.Info.Version };
        const std::size_t blockHeaderBytes{ BlockHeaderBytes(version) };
        std::uint64_t position{ headerBytes };
        while (position < fileBytes)
        {
            PoseBlockHeader header{};
            stream.clear();
            stream.seekg(static_cast<std::streamoff>(position));
            if (fileBytes - position < blockHeaderBytes || !ReadBlockHeader(stream, version, header))
            {
                state.CutReason = std::format("the file is cut inside the block header at offset {}.", position);
                return;
            }
            if (header.Marker != k_PoseBlockMarker)
            {
                state.CutReason = std::format("no block starts at offset {}.", position);
                return;
            }
            if (header.Info.CompressedBytes > k_PoseMaxBlockBytes || header.Info.RawBytes > k_PoseMaxBlockBytes)
            {
                state.CutReason = std::format("the block at offset {} has sizes out of range.", position);
                return;
            }
            if (position + blockHeaderBytes + header.Info.CompressedBytes > fileBytes)
            {
                state.CutReason = std::format("the file is cut inside the block at offset {}.", position);
                return;
            }

            PoseBlockInfo info{ header.Info };
            info.Offset = position;
            state.Blocks.push_back(info);
            position += blockHeaderBytes + header.Info.CompressedBytes;
        }
    }
}

namespace Blam::Layout::Pose::System
{
    auto QuantizeRotation(const std::array<float, 9>& rotation) -> Type::QuantizedRotation
    {
        const std::array<double, 4> quaternion{ Common::Math::System::QuaternionOfRotation(rotation) };

        std::size_t largest{ 0 };
        for (std::size_t index{ 1 }; index < 4; ++index)
        {
            if (std::abs(quaternion[index]) > std::abs(quaternion[largest])) largest = index;
        }

        // q and -q are the same rotation: the largest component is kept positive.
        const double sign{ quaternion[largest] < 0.0 ? -1.0 : 1.0 };
        Type::QuantizedRotation quantized{ .Largest = static_cast<std::uint8_t>(largest) };
        std::size_t slot{ 0 };
        for (std::size_t index{ 0 }; index < 4; ++index)
        {
            if (index != largest) quantized.Codes[slot++] = QuantizeComponent(quaternion[index] * sign);
        }

        return quantized;
    }

    auto DequantizeQuaternion(const Type::QuantizedRotation& rotation) -> std::array<double, 4>
    {
        const std::size_t largest{ static_cast<std::size_t>(rotation.Largest & k_LargestMask) };
        std::array<double, 4> quaternion{};
        double sum{ 0.0 };
        std::size_t slot{ 0 };
        for (std::size_t index{ 0 }; index < 4; ++index)
        {
            if (index == largest) continue;

            quaternion[index] = DequantizeComponent(rotation.Codes[slot++]);
            sum += quaternion[index] * quaternion[index];
        }
        quaternion[largest] = std::sqrt((std::max)(0.0, 1.0 - sum));

        return quaternion;
    }

    auto DequantizeRotation(const Type::QuantizedRotation& rotation) -> std::array<float, 9>
    {
        return Common::Math::System::RotationOfQuaternion(Blam::Layout::Pose::System::DequantizeQuaternion(rotation));
    }

    auto DequantizePosition(std::int32_t steps) -> float
    {
        return static_cast<float>(static_cast<double>(steps) / k_PositionStepsPerUnit);
    }

    auto Quantize(const Type::PoseFrame& frame) -> Type::QuantizedPoseFrame
    {
        Type::QuantizedPoseFrame quantized{ .MatchId = frame.MatchId, .GameTick = frame.GameTick, .MapId = frame.MapId, .MapVariantName = frame.MapVariantName,
            .MapVariantHash = frame.MapVariantHash };
        quantized.Objects.reserve(frame.Objects.size());
        for (const PoseObject& object : frame.Objects) quantized.Objects.push_back(QuantizeObject(object));
        return quantized;
    }

    auto Dequantize(const Type::QuantizedPoseFrame& frame) -> Type::PoseFrame
    {
        Type::PoseFrame pose{ .MatchId = frame.MatchId, .GameTick = frame.GameTick, .MapId = frame.MapId, .MapVariantName = frame.MapVariantName,
            .MapVariantHash = frame.MapVariantHash };
        pose.Objects.reserve(frame.Objects.size());
        for (const QuantizedPoseObject& object : frame.Objects) pose.Objects.push_back(DequantizeObject(object));
        return pose;
    }

    auto WriteFileHeader(std::ostream& stream, Type::PoseWriterState& state, const Type::PoseFileInfo& info, const Type::PoseWriterOptions& options)
        -> std::uint64_t
    {
        state = PoseWriterState{};
        state.Info = info;
        state.Info.Version = k_PoseVersion;
        state.Options = options;

        const PoseFileHeader header{
            .Magic = k_PoseMagic,
            .Version = k_PoseVersion,
            .HeaderSize = sizeof(PoseFileHeader),
            .Pid = info.Pid,
            .StartUnixSeconds = info.StartUnixSeconds,
            .SampleEveryTicks = info.SampleEveryTicks };

        const std::uint64_t written{ WriteValue(stream, header) };
        state.Offset = written;
        state.IsOpen = true;
        return written;
    }

    auto WriteFrame(std::ostream& stream, Type::PoseWriterState& state, const Type::QuantizedPoseFrame& frame) -> std::uint64_t
    {
        if (!state.IsOpen) return 0;

        std::uint64_t written{ 0 };
        const std::array<char, k_PoseMapVariantNameBytes> variantName{ ClampName(frame.MapVariantName) };
        if (state.Block.FrameCount > 0 && (frame.MatchId != state.Block.MatchId || frame.MapId != state.Block.MapId
            || frame.MapVariantHash != state.Block.MapVariantHash || variantName != state.Block.MapVariantName)) written += CloseBlock(stream, state);

        if (state.Block.FrameCount == 0)
        {
            state.Block.MatchId = frame.MatchId;
            state.Block.MapId = frame.MapId;
            state.Block.MapVariantHash = frame.MapVariantHash;
            state.Block.MapVariantName = variantName;
            state.Block.FirstTick = frame.GameTick;
            state.LastTick = frame.GameTick;
        }

        EncodeFrame(state, frame);
        state.LastTick = frame.GameTick;
        state.Block.LastTick = frame.GameTick;
        ++state.Block.FrameCount;

        if (RawBytesOf(state) >= state.Options.BlockBytes) written += CloseBlock(stream, state);
        return written;
    }

    auto Flush(std::ostream& stream, Type::PoseWriterState& state) -> std::uint64_t
    {
        return CloseBlock(stream, state);
    }

    auto WriteFooter(std::ostream& stream, Type::PoseWriterState& state) -> std::uint64_t
    {
        if (!state.IsOpen) return 0;

        std::uint64_t written{ CloseBlock(stream, state) };
        const PoseFooter footer{
            .Marker = k_PoseEndMarker,
            .BlockCount = static_cast<std::uint32_t>(state.Blocks.size()),
            .IndexOffset = state.Offset,
            .FrameCount = state.FrameCount };

        written += WriteRows(stream, std::span<const PoseBlockInfo>{ state.Blocks });
        written += WriteValue(stream, footer);
        state.IsOpen = false;
        return written;
    }

    auto OpenReader(std::istream& stream, Type::PoseReaderState& state) -> std::string
    {
        state = PoseReaderState{};
        stream.clear();
        stream.seekg(0, std::ios::end);
        const std::streamoff end{ stream.tellg() };
        if (end < 0) return "the stream cannot be measured.";

        const std::uint64_t fileBytes{ static_cast<std::uint64_t>(end) };
        stream.seekg(0);

        PoseFileHeader header{};
        if (!ReadValue(stream, header)) return "not a .gpose file: it is shorter than its header.";
        if (header.Magic != k_PoseMagic) return "not a .gpose file.";
        if (header.Version < k_PoseFirstVersion || header.Version > k_PoseVersion)
        {
            return std::format("the .gpose version {} is not supported, this reader reads {} to {}.", header.Version, k_PoseFirstVersion, k_PoseVersion);
        }
        if (header.HeaderSize < sizeof(PoseFileHeader) || header.HeaderSize > fileBytes) return "the .gpose header has an invalid size.";

        state.Info = PoseFileInfo{
            .Version = header.Version,
            .Pid = header.Pid,
            .StartUnixSeconds = header.StartUnixSeconds,
            .SampleEveryTicks = header.SampleEveryTicks };
        state.IsOpen = true;

        if (!ReadIndex(stream, state, fileBytes, header.HeaderSize)) WalkBlocks(stream, state, fileBytes, header.HeaderSize);
        return {};
    }

    auto FindBlock(const Type::PoseReaderState& state, std::uint32_t matchId, std::uint32_t gameTick) -> std::optional<std::size_t>
    {
        std::optional<std::size_t> found{};
        for (std::size_t index{ 0 }; index < state.Blocks.size(); ++index)
        {
            const PoseBlockInfo& block{ state.Blocks[index] };
            if (block.MatchId != matchId || block.FirstTick > gameTick) continue;

            if (!found || block.FirstTick >= state.Blocks[*found].FirstTick) found = index;
        }

        return found;
    }

    auto ReadBlock(std::istream& stream, const Type::PoseReaderState& state, std::size_t blockIndex) -> Type::PoseBlockResult
    {
        const std::expected<std::vector<std::uint8_t>, std::string> raw{ LoadBlock(stream, state, blockIndex) };
        if (!raw) return PoseBlockResult{ .Reason = raw.error() };

        return DecodeBlock(*raw, state.Info.Version, state.Blocks[blockIndex]);
    }

    auto ReadPoses(std::istream& stream, const Type::PoseReaderState& state, std::size_t blockIndex) -> Type::PoseBlock
    {
        const std::expected<std::vector<std::uint8_t>, std::string> raw{ LoadBlock(stream, state, blockIndex) };
        if (!raw) return FailPoses(raw.error());

        return DecodePoses(*raw, state.Info.Version, state.Blocks[blockIndex]);
    }
}