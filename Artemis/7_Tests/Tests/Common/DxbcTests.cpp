#include <gtest/gtest.h>

import Common.Dxbc.Type;
import Common.Dxbc.System;
import Tests.Support.Shader;
import std;

// IN.1 B3: the reader of the DXBC container and its checksum, against shaders compiled here with the compiler of the system. The compiler (d3dcompiler_47.dll) is
// loaded at run time from System32 and not linked: when it is not there the tests that need it are skipped.

namespace
{
    using Common::Dxbc::System::ComputeDxbcChecksum;
    using Common::Dxbc::System::DescribeDxbcError;
    using Common::Dxbc::System::DescribeDxbcPatchError;
    using Common::Dxbc::System::PatchInstancing;
    using Common::Dxbc::System::ValidateDxbc;
    using Common::Dxbc::Type::DxbcPatchError;
    using Common::Dxbc::Type::DxbcValidation;
    using Common::Dxbc::System::FormatFourCc;
    using Common::Dxbc::System::ReadDxbc;
    using Common::Dxbc::Type::DxbcError;
    using Common::Dxbc::Type::k_DxbcHeaderBytes;
    using Tests::Support::Shader::Compile;
    using Tests::Support::Shader::MakeSkinSource;
}

TEST(DxbcTests, TheContainerOfACompiledShaderIsReadWithItsChunks)
{
    const std::vector<std::byte> code{ Compile(MakeSkinSource(2)) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    const auto read{ ReadDxbc(code) };
    ASSERT_EQ(read.Error, DxbcError::None);
    EXPECT_EQ(read.Container.TotalSize, code.size());
    EXPECT_EQ(read.Container.Version, 1u);
    ASSERT_GE(read.Container.Chunks.size(), 3u);

    std::set<std::string> names{};
    for (const auto& chunk : read.Container.Chunks) names.insert(FormatFourCc(chunk.FourCc));

    // A vertex shader has its input and output signatures and its code. The compiler may add others (the resource definition, the statistics).
    EXPECT_TRUE(names.contains("ISGN"));
    EXPECT_TRUE(names.contains("SHEX") || names.contains("SHDR"));
    EXPECT_TRUE(names.contains("OSGN") || names.contains("OSG5"));
    for (const auto& chunk : read.Container.Chunks)
    {
        EXPECT_LE(static_cast<std::size_t>(chunk.Offset) + 8 + chunk.Size, code.size());
    }
}

TEST(DxbcTests, TheRecomputedChecksumIsTheOneTheCompilerStoredForShadersOfAllSizes)
{
    if (Compile(MakeSkinSource(0)).empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    // The last block has a different layout when 56 or more bytes are left over: both cases have to be among the sizes.
    std::size_t longTails{ 0 };
    std::size_t shortTails{ 0 };
    std::set<std::size_t> sizes{};
    for (int reads{ 0 }; reads < 60; ++reads)
    {
        const std::vector<std::byte> code{ Compile(MakeSkinSource(reads)) };
        ASSERT_FALSE(code.empty()) << reads;

        const auto read{ ReadDxbc(code) };
        ASSERT_EQ(read.Error, DxbcError::None) << reads;

        const auto checksum{ ComputeDxbcChecksum(code) };
        ASSERT_TRUE(checksum.has_value()) << reads;
        EXPECT_EQ(*checksum, read.Container.Checksum) << "reads " << reads << ", " << code.size() << " bytes";

        sizes.insert(code.size());
        ((code.size() - 20) % 64 >= 56 ? longTails : shortTails) += 1;
    }

    EXPECT_GT(longTails, 0u);
    EXPECT_GT(shortTails, 0u);
    EXPECT_GT(sizes.size(), 20u);
}

TEST(DxbcTests, ThePixelShaderAndAShaderWithoutPaletteAlsoMatch)
{
    const std::vector<std::byte> pixel{ Compile("float4 main(float4 p : SV_Position) : SV_Target { return p * 2.0; }", "ps_5_0") };
    if (pixel.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    const auto read{ ReadDxbc(pixel) };
    ASSERT_EQ(read.Error, DxbcError::None);
    EXPECT_EQ(*ComputeDxbcChecksum(pixel), read.Container.Checksum);
}

TEST(DxbcTests, AChangedByteChangesTheChecksumAndTheChecksumFieldIsNotHashed)
{
    std::vector<std::byte> code{ Compile(MakeSkinSource(3)) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    const auto original{ ComputeDxbcChecksum(code) };
    ASSERT_TRUE(original.has_value());

    std::vector<std::byte> changed{ code };
    changed[code.size() - 1] ^= std::byte{ 0x01 };
    EXPECT_NE(*ComputeDxbcChecksum(changed), *original);

    changed = code;
    changed[24] ^= std::byte{ 0x01 };
    EXPECT_NE(*ComputeDxbcChecksum(changed), *original);

    changed = code;
    for (std::size_t i{ 4 }; i < 20; ++i) changed[i] = std::byte{ 0xAA };
    changed[0] = std::byte{ 'X' };
    EXPECT_EQ(*ComputeDxbcChecksum(changed), *original);
}

TEST(DxbcTests, ATruncatedOrBrokenContainerIsAnError)
{
    const std::vector<std::byte> code{ Compile(MakeSkinSource(1)) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    EXPECT_EQ(ReadDxbc(std::span<const std::byte>{ code }.first(10)).Error, DxbcError::TooSmall);
    EXPECT_EQ(ReadDxbc(std::span<const std::byte>{ code }.first(code.size() - 1)).Error, DxbcError::BadSize);
    EXPECT_EQ(ReadDxbc(std::span<const std::byte>{}).Error, DxbcError::TooSmall);

    std::vector<std::byte> broken{ code };
    broken[1] = std::byte{ 'Y' };
    EXPECT_EQ(ReadDxbc(broken).Error, DxbcError::BadMagic);

    // A table that does not fit in the container.
    broken = code;
    const std::uint32_t manyChunks{ 0x01000000 };
    std::memcpy(broken.data() + 28, &manyChunks, sizeof(manyChunks));
    EXPECT_EQ(ReadDxbc(broken).Error, DxbcError::ChunkTableOutOfRange);

    // The first chunk starts past the end, inside the table, or is larger than what is left.
    broken = code;
    std::uint32_t value{ static_cast<std::uint32_t>(code.size()) };
    std::memcpy(broken.data() + k_DxbcHeaderBytes, &value, sizeof(value));
    EXPECT_EQ(ReadDxbc(broken).Error, DxbcError::ChunkOutOfRange);

    broken = code;
    value = 4;
    std::memcpy(broken.data() + k_DxbcHeaderBytes, &value, sizeof(value));
    EXPECT_EQ(ReadDxbc(broken).Error, DxbcError::ChunkOutOfRange);

    broken = code;
    std::uint32_t offset{};
    std::memcpy(&offset, broken.data() + k_DxbcHeaderBytes, sizeof(offset));
    value = static_cast<std::uint32_t>(code.size());
    std::memcpy(broken.data() + offset + 4, &value, sizeof(value));
    EXPECT_EQ(ReadDxbc(broken).Error, DxbcError::ChunkOutOfRange);

    // A declared size that is not the container's.
    broken = code;
    value = static_cast<std::uint32_t>(code.size() + 1);
    std::memcpy(broken.data() + 24, &value, sizeof(value));
    EXPECT_EQ(ReadDxbc(broken).Error, DxbcError::BadSize);
}

TEST(DxbcTests, AContainerMadeByHandIsReadAndBytesAfterItsSizeAreIgnored)
{
    // Header, a table of two chunks, and the chunks 'AAAA' (3 bytes) and 'BBBB' (no bytes).
    std::vector<std::byte> bytes(k_DxbcHeaderBytes + 8 + 8 + 3 + 8, std::byte{ 0 });
    const auto put = [&bytes](std::size_t offset, std::uint32_t value) { std::memcpy(bytes.data() + offset, &value, sizeof(value)); };
    std::memcpy(bytes.data(), "DXBC", 4);
    put(20, 1);
    put(24, static_cast<std::uint32_t>(bytes.size()));
    put(28, 2);
    put(32, 40);
    put(36, 51);
    std::memcpy(bytes.data() + 40, "AAAA", 4);
    put(44, 3);
    std::memcpy(bytes.data() + 51, "BBBB", 4);
    put(55, 0);

    bytes.push_back(std::byte{ 0x77 });
    bytes.push_back(std::byte{ 0x77 });
    const auto read{ ReadDxbc(bytes) };
    ASSERT_EQ(read.Error, DxbcError::None);
    EXPECT_EQ(read.Container.TotalSize, bytes.size() - 2);
    ASSERT_EQ(read.Container.Chunks.size(), 2u);
    EXPECT_EQ(FormatFourCc(read.Container.Chunks[0].FourCc), "AAAA");
    EXPECT_EQ(read.Container.Chunks[0].Size, 3u);
    EXPECT_EQ(read.Container.Chunks[1].Offset, 51u);
    EXPECT_EQ(read.Container.Chunks[1].Size, 0u);

    EXPECT_FALSE(ComputeDxbcChecksum(std::span<const std::byte>{ bytes }.first(19)).has_value());
    EXPECT_TRUE(ComputeDxbcChecksum(std::span<const std::byte>{ bytes }.first(20)).has_value());
    EXPECT_FALSE(DescribeDxbcError(DxbcError::ChunkOutOfRange).empty());
    EXPECT_EQ(FormatFourCc(std::array<char, 4>{ 'A', '\x01', 'z', '~' }), "A?z~");
}

namespace
{
    // The two shapes of the shaders of the recipe: a palette read with a relative index (one index per vertex, three rows each) and one read with immediate indices.
    const std::string k_SkinnedSource{ "cbuffer SkinningVS : register(b12) { float4 Nodes[210]; };\n"
        "float4 main(float4 p : POSITION, uint4 b : BLENDINDICES) : SV_Position\n{\n"
        "    uint i = b.x * 3; uint j = b.y * 3;\n"
        "    float4 r = Nodes[i + 0] * p.x + Nodes[i + 1] * p.y + Nodes[i + 2] * p.z + Nodes[j + 1] * p.w;\n    return r;\n}\n" };
    const std::string k_RigidSource{ "cbuffer SkinningVS : register(b12) { float4 Rows[3]; };\n"
        "float4 main(float4 p : POSITION) : SV_Position\n{\n"
        "    return float4(dot(p, Rows[0]), dot(p, Rows[1]), dot(p, Rows[2]), 1);\n}\n" };
}

TEST(DxbcTests, TheValidatorAcceptsACompiledShaderAndRefusesAChangedOne)
{
    const std::vector<std::byte> code{ Compile(k_SkinnedSource) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    EXPECT_EQ(ValidateDxbc(code), DxbcValidation::Valid);

    std::vector<std::byte> changed{ code };
    changed[changed.size() / 2] ^= std::byte{ 0x01 };
    EXPECT_EQ(ValidateDxbc(changed), DxbcValidation::BadChecksum);

    std::vector<std::byte> longer{ code };
    longer.push_back(std::byte{ 0 });
    EXPECT_EQ(ValidateDxbc(longer), DxbcValidation::SizeMismatch);
    EXPECT_EQ(ValidateDxbc(std::span<const std::byte>{ code.data(), 10 }), DxbcValidation::BadContainer);
}

TEST(DxbcTests, ARelativeIndexedPaletteIsPatchedToReadByInstance)
{
    const std::vector<std::byte> code{ Compile(k_SkinnedSource) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    const auto patch{ PatchInstancing(code, 12, 210, false) };
    ASSERT_EQ(patch.Error, DxbcPatchError::None) << DescribeDxbcPatchError(patch.Error);
    EXPECT_EQ(ValidateDxbc(patch.Bytes), DxbcValidation::Valid);
    EXPECT_GT(patch.Bytes.size(), code.size());
    EXPECT_GE(patch.PatchedOperands, 4u);
    EXPECT_GE(patch.AddedInstructions, 2u);
    EXPECT_NE(patch.Bytes, code);
}

TEST(DxbcTests, WithOneBoneTheRelativeIndicesLoseTheirRegisterAndNeedNoAdd)
{
    const std::vector<std::byte> code{ Compile(k_SkinnedSource) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    const auto full{ PatchInstancing(code, 12, 210, false) };
    const auto patch{ PatchInstancing(code, 12, 210, true) };
    ASSERT_EQ(patch.Error, DxbcPatchError::None) << DescribeDxbcPatchError(patch.Error);
    EXPECT_EQ(ValidateDxbc(patch.Bytes), DxbcValidation::Valid);
    EXPECT_EQ(patch.PatchedOperands, full.PatchedOperands);
    EXPECT_EQ(patch.AddedInstructions, 1u);
    EXPECT_LT(patch.Bytes.size(), full.Bytes.size());
}

TEST(DxbcTests, AnImmediateIndexedPaletteIsPatchedToReadByInstance)
{
    const std::vector<std::byte> code{ Compile(k_RigidSource) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    const auto patch{ PatchInstancing(code, 12, 4, false) };
    ASSERT_EQ(patch.Error, DxbcPatchError::None) << DescribeDxbcPatchError(patch.Error);
    EXPECT_EQ(ValidateDxbc(patch.Bytes), DxbcValidation::Valid);
    EXPECT_EQ(patch.PatchedOperands, 3u);
    EXPECT_EQ(patch.AddedInstructions, 1u);
}

TEST(DxbcTests, APatchIsRefusedWithItsReason)
{
    const std::vector<std::byte> code{ Compile(k_SkinnedSource) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    EXPECT_EQ(PatchInstancing(code, 12, 0, false).Error, DxbcPatchError::BadStep);
    EXPECT_EQ(PatchInstancing(code, 12, 4097, false).Error, DxbcPatchError::BadStep);
    EXPECT_EQ(PatchInstancing(code, 13, 4, false).Error, DxbcPatchError::NoPaletteBuffer);
    EXPECT_EQ(PatchInstancing(std::span<const std::byte>{ code.data(), 12 }, 12, 4, false).Error, DxbcPatchError::NotContainer);

    // A second patch finds the instance already read.
    const auto first{ PatchInstancing(code, 12, 4, false) };
    ASSERT_EQ(first.Error, DxbcPatchError::None);
    EXPECT_EQ(PatchInstancing(first.Bytes, 12, 4, false).Error, DxbcPatchError::AlreadyInstanced);

    const std::vector<std::byte> own{ Compile("float4 main(uint i : SV_InstanceID) : SV_Position { return float4(i, 0, 0, 1); }") };
    ASSERT_FALSE(own.empty());
    EXPECT_EQ(PatchInstancing(own, 12, 4, false).Error, DxbcPatchError::AlreadyInstanced);

    const std::vector<std::byte> plain{ Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }") };
    ASSERT_FALSE(plain.empty());
    EXPECT_EQ(PatchInstancing(plain, 12, 4, false).Error, DxbcPatchError::NoPaletteBuffer);

    const std::vector<std::byte> pixel{ Compile("float4 main() : SV_Target { return 1; }", "ps_5_0") };
    ASSERT_FALSE(pixel.empty());
    EXPECT_NE(PatchInstancing(pixel, 12, 4, false).Error, DxbcPatchError::None);
}
