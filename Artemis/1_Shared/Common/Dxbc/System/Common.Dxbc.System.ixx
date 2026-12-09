export module Common.Dxbc.System;

import Common.Dxbc.Type;
import std;

export namespace Common::Dxbc::System
{
    // Reads the header and the chunk table of a DXBC container (the format of the compiled shaders of Direct3D) and checks every size: the fourcc, the total
    // size (at least the header and at most the bytes given), the table of offsets inside the container and each chunk inside it. The data of the chunks is not read.
    // param bytes: The container. Bytes after its declared size are ignored.
    // return: The container, or the first error.
    auto ReadDxbc(std::span<const std::byte> bytes) -> Common::Dxbc::Type::DxbcRead;

    // Computes the checksum of a container: the MD5 variant of the format, over the bytes after the checksum field, whose last block carries the length
    // in bits and that length shifted right by two with the low bit set.
    // param bytes: The whole container, exactly its declared size.
    // return: The checksum, or nothing when there are fewer bytes than the header up to the end of the checksum field.
    auto ComputeDxbcChecksum(std::span<const std::byte> bytes) -> std::optional<Common::Dxbc::Type::DxbcChecksum>;

    // return: A short text for the error ("chunk out of range").
    auto DescribeDxbcError(Common::Dxbc::Type::DxbcError error) -> std::string_view;

    // return: The fourcc as text, a byte that is not printable shown as '?'.
    auto FormatFourCc(const std::array<char, 4>& fourCc) -> std::string;
}