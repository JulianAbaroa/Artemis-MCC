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

    // Patches a vertex shader (vs_4_0 or vs_5_0, the container as the compiler wrote it) so that a draw of K instances reads the constant buffer of the palette at
    // the slot with the offset SV_InstanceID * step float4: it declares SV_InstanceID in a new input register (and in the input signature), one more temporary,
    // the constant buffer of the slot as dynamically indexed with 4096 float4, computes InstanceID * step once at the start and adds that offset to every index
    // that reads the buffer (an immediate index gets the offset as a relative one, a relative index gets one iadd before its instruction). The rest of the
    // shader is copied, the lengths, the offsets of the chunks and the checksum are written. Nothing is read outside the span and nothing throws.
    // With one bone (a test of what the bones cost) a relative index loses its register and keeps only its immediate part and the offset, so every vertex
    // of an instance reads the rows of the first bone at the same address.
    // param bytes: The container of the shader.
    // param slot: The constant buffer of the palette (12).
    // param stepFloat4s: float4 between the palette of one instance and the next (at least 1, at most 4096).
    // param isOneBone: Whether every vertex reads the first bone of its instance (a test, false for the real skinning).
    // return: The patched container, or the reason it was refused (the original is not touched).
    auto PatchInstancing(std::span<const std::byte> bytes, std::uint32_t slot, std::uint32_t stepFloat4s, bool isOneBone) -> Common::Dxbc::Type::DxbcPatch;

    // Checks a container the way the device would before it accepts it: the container and its sizes, the checksum, the length of the shader chunk and that the
    // tokens of the shader are exactly consumed by instructions whose lengths and operands are consistent.
    // return: Valid, or the first problem.
    auto ValidateDxbc(std::span<const std::byte> bytes) -> Common::Dxbc::Type::DxbcValidation;

    // return: A short text for the validation result ("checksum does not match").
    auto DescribeDxbcValidation(Common::Dxbc::Type::DxbcValidation validation) -> std::string_view;

    // return: A short text for the patch error ("no constant buffer at the slot").
    auto DescribeDxbcPatchError(Common::Dxbc::Type::DxbcPatchError error) -> std::string_view;
}