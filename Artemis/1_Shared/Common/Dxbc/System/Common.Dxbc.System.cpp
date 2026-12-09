module Common.Dxbc.System;

import Common.Dxbc.Type;
import std;

namespace
{
    using Common::Dxbc::Type::DxbcChecksum;
    using Common::Dxbc::Type::DxbcChunk;
    using Common::Dxbc::Type::DxbcError;
    using Common::Dxbc::Type::DxbcRead;

    using Common::Dxbc::Type::k_DxbcChecksumEnd;
    using Common::Dxbc::Type::k_DxbcChunkHeaderBytes;
    using Common::Dxbc::Type::k_DxbcHeaderBytes;

    constexpr std::uint8_t k_PaddingMarker{ 0x80 };
    constexpr char k_FirstPrintable{ 0x20 };
    constexpr char k_LastPrintable{ 0x7E };
    constexpr std::size_t k_BlockBytes{ 64 };
    constexpr std::size_t k_BlockWords{ 16 };
    constexpr std::size_t k_LengthTailBytes{ 56 };
    constexpr std::size_t k_RoundCount{ 64 };

    // Offsets inside the header.
    constexpr std::size_t k_ChecksumOffset{ 4 };
    constexpr std::size_t k_VersionOffset{ 20 };
    constexpr std::size_t k_TotalSizeOffset{ 24 };
    constexpr std::size_t k_ChunkCountOffset{ 28 };

    constexpr std::array<std::uint8_t, 4> k_Magic{ 'D', 'X', 'B', 'C' };

    // Shift of each round of MD5.
    constexpr std::array<std::uint32_t, k_RoundCount> k_Shifts{
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };

    // The constants of MD5: the integer part of 2^32 times the absolute value of the sine of the round number plus one.
    auto Constants() -> const std::array<std::uint32_t, k_RoundCount>&
    {
        static const std::array<std::uint32_t, k_RoundCount> s_Constants{ [] {
            std::array<std::uint32_t, k_RoundCount> table{};
            for (std::size_t i{ 0 }; i < k_RoundCount; ++i)
            {
                table[i] = static_cast<std::uint32_t>(std::floor(std::abs(std::sin(static_cast<double>(i + 1))) * 4294967296.0));
            }
            return table;
        }() };
        return s_Constants;
    }

    auto ReadU32(std::span<const std::byte> bytes, std::size_t offset) -> std::uint32_t
    {
        std::uint32_t value{ 0 };
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    auto WriteU32(std::array<std::uint8_t, k_BlockBytes>& block, std::size_t offset, std::uint32_t value) -> void
    {
        std::memcpy(block.data() + offset, &value, sizeof(value));
    }

    // One block of 64 bytes through the compression function of MD5.
    auto Transform(std::array<std::uint32_t, 4>& state, const std::uint8_t* block) -> void
    {
        std::array<std::uint32_t, k_BlockWords> words{};
        std::memcpy(words.data(), block, k_BlockBytes);

        std::uint32_t a{ state[0] };
        std::uint32_t b{ state[1] };
        std::uint32_t c{ state[2] };
        std::uint32_t d{ state[3] };
        const auto& constants{ Constants() };

        for (std::size_t i{ 0 }; i < k_RoundCount; ++i)
        {
            std::uint32_t mix{ 0 };
            std::size_t index{ 0 };
            if (i < 16)
            {
                mix = (b & c) | (~b & d);
                index = i;
            }
            else if (i < 32)
            {
                mix = (d & b) | (~d & c);
                index = (5 * i + 1) % 16;
            }
            else if (i < 48)
            {
                mix = b ^ c ^ d;
                index = (3 * i + 5) % 16;
            }
            else
            {
                mix = c ^ (b | ~d);
                index = (7 * i) % 16;
            }

            const std::uint32_t sum{ a + mix + constants[i] + words[index] };
            a = d;
            d = c;
            c = b;
            b += std::rotl(sum, static_cast<int>(k_Shifts[i]));
        }

        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
    }
}

namespace Common::Dxbc::System
{
    auto ReadDxbc(std::span<const std::byte> bytes) -> DxbcRead
    {
        if (bytes.size() < k_DxbcHeaderBytes) return DxbcRead{ .Error = DxbcError::TooSmall };
        if (std::memcmp(bytes.data(), k_Magic.data(), k_Magic.size()) != 0) return DxbcRead{ .Error = DxbcError::BadMagic };

        const std::uint32_t total{ ReadU32(bytes, k_TotalSizeOffset) };
        if (total < k_DxbcHeaderBytes || total > bytes.size()) return DxbcRead{ .Error = DxbcError::BadSize };

        const std::uint32_t count{ ReadU32(bytes, k_ChunkCountOffset) };
        const std::uint64_t tableEnd{ k_DxbcHeaderBytes + static_cast<std::uint64_t>(count) * sizeof(std::uint32_t) };
        if (tableEnd > total) return DxbcRead{ .Error = DxbcError::ChunkTableOutOfRange };

        DxbcRead result{};
        std::memcpy(result.Container.Checksum.Bytes.data(), bytes.data() + k_ChecksumOffset, result.Container.Checksum.Bytes.size());
        result.Container.Version = ReadU32(bytes, k_VersionOffset);
        result.Container.TotalSize = total;
        result.Container.Chunks.reserve(count);

        for (std::uint32_t i{ 0 }; i < count; ++i)
        {
            const std::uint32_t offset{ ReadU32(bytes, k_DxbcHeaderBytes + static_cast<std::size_t>(i) * sizeof(std::uint32_t)) };
            if (offset < tableEnd || static_cast<std::uint64_t>(offset) + k_DxbcChunkHeaderBytes > total) return DxbcRead{ .Error = DxbcError::ChunkOutOfRange };

            DxbcChunk chunk{ .Offset = offset, .Size = ReadU32(bytes, static_cast<std::size_t>(offset) + 4) };
            std::memcpy(chunk.FourCc.data(), bytes.data() + offset, chunk.FourCc.size());
            if (static_cast<std::uint64_t>(offset) + k_DxbcChunkHeaderBytes + chunk.Size > total) return DxbcRead{ .Error = DxbcError::ChunkOutOfRange };

            result.Container.Chunks.push_back(chunk);
        }

        return result;
    }

    auto ComputeDxbcChecksum(std::span<const std::byte> bytes) -> std::optional<DxbcChecksum>
    {
        if (bytes.size() < k_DxbcChecksumEnd) return std::nullopt;

        const std::span<const std::byte> data{ bytes.subspan(k_DxbcChecksumEnd) };
        const std::size_t size{ data.size() };
        std::array<std::uint32_t, 4> state{ 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u };

        const std::size_t fullBlocks{ size / k_BlockBytes };
        for (std::size_t i{ 0 }; i < fullBlocks; ++i) Transform(state, reinterpret_cast<const std::uint8_t*>(data.data()) + i * k_BlockBytes);

        // The length in bits (modulo 2^32) goes first in the last block, and that length shifted right by two with the low bit set goes at its end.
        const std::size_t leftover{ size % k_BlockBytes };
        const std::uint32_t bits{ static_cast<std::uint32_t>(size) * 8u };
        const std::uint32_t bitsTail{ (bits >> 2) | 1u };
        const auto* tail{ reinterpret_cast<const std::uint8_t*>(data.data()) + fullBlocks * k_BlockBytes };

        std::array<std::uint8_t, k_BlockBytes> block{};
        if (leftover >= k_LengthTailBytes)
        {
            std::memcpy(block.data(), tail, leftover);
            block[leftover] = k_PaddingMarker;
            Transform(state, block.data());

            block = {};
            WriteU32(block, 0, bits);
            WriteU32(block, k_BlockBytes - sizeof(std::uint32_t), bitsTail);
            Transform(state, block.data());
        }
        else
        {
            WriteU32(block, 0, bits);
            std::memcpy(block.data() + sizeof(std::uint32_t), tail, leftover);
            block[sizeof(std::uint32_t) + leftover] = k_PaddingMarker;
            WriteU32(block, k_BlockBytes - sizeof(std::uint32_t), bitsTail);
            Transform(state, block.data());
        }

        DxbcChecksum checksum{};
        std::memcpy(checksum.Bytes.data(), state.data(), checksum.Bytes.size());
        return checksum;
    }

    auto DescribeDxbcError(DxbcError error) -> std::string_view
    {
        switch (error)
        {
        case DxbcError::None: return "none";
        case DxbcError::TooSmall: return "smaller than the header";
        case DxbcError::BadMagic: return "not a DXBC container";
        case DxbcError::BadSize: return "declared size smaller than the header or larger than the bytes given";
        case DxbcError::ChunkTableOutOfRange: return "table of chunk offsets out of range";
        case DxbcError::ChunkOutOfRange: return "chunk out of range";
        }

        return "unknown";
    }

    auto FormatFourCc(const std::array<char, 4>& fourCc) -> std::string
    {
        std::string text{};
        for (const char letter : fourCc) text += (letter >= k_FirstPrintable && letter <= k_LastPrintable) ? letter : '?';
        return text;
    }
}