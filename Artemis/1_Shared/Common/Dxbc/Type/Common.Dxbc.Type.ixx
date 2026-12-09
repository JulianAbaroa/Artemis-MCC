export module Common.Dxbc.Type;

import std;

export namespace Common::Dxbc::Type
{
    // Bytes of the fixed part of a DXBC container: the fourcc, the checksum, the version, the total size and the chunk count.
    inline constexpr std::size_t k_DxbcHeaderBytes{ 32 };

    // Bytes of a chunk header: its fourcc and its size.
    inline constexpr std::size_t k_DxbcChunkHeaderBytes{ 8 };

    // The checksum is of every byte after its own field (the fourcc and the checksum are not hashed).
    inline constexpr std::size_t k_DxbcChecksumEnd{ 20 };

    // The 128 bit checksum of a container.
    struct DxbcChecksum
    {
        std::array<std::uint8_t, 16> Bytes{};

        auto operator==(const DxbcChecksum&) const -> bool = default;
    };

    // Why a container was not read.
    enum class DxbcError : std::uint8_t
    {
        None,
        TooSmall,
        BadMagic,
        BadSize,
        ChunkTableOutOfRange,
        ChunkOutOfRange
    };

    // One chunk of a container. Offset is where its header starts, from the start of the container, and Size the bytes of its data.
    struct DxbcChunk
    {
        std::array<char, 4> FourCc{};
        std::uint32_t Offset{ 0 };
        std::uint32_t Size{ 0 };
    };

    // The header and the chunks of a container (not their data).
    struct DxbcContainer
    {
        DxbcChecksum Checksum{};
        std::uint32_t Version{ 0 };
        std::uint32_t TotalSize{ 0 };
        std::vector<DxbcChunk> Chunks{};
    };

    // What reading a container gave: the container when Error is None.
    struct DxbcRead
    {
        DxbcError Error{ DxbcError::None };
        DxbcContainer Container{};
    };
}