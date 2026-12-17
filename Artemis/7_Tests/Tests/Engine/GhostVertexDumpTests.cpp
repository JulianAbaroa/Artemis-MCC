#include <gtest/gtest.h>

#include <d3d11_1.h>

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

// GR9a: the store of the input layouts of the game and the text of the dump of the vertex format of the instanced ghosts. The reads of the GPU (Collect) need the
// game, so they are not tested here.

namespace
{
    using Engine::Render::DrawCapture::System::GhostVertexDump;
    using Engine::Render::DrawCapture::System::InputLayoutStore;
    using Engine::Render::DrawCapture::Type::GhostVertexBuffer;
    using Engine::Render::DrawCapture::Type::GhostVertexConstants;
    using Engine::Render::DrawCapture::Type::GhostVertexPart;
    using Engine::Render::DrawCapture::Type::InputElement;
    using Engine::Render::DrawCapture::Type::ModeCompression;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeMeshInfo;
    using Engine::Render::DrawCapture::Type::k_MaxInputLayouts;
    using Engine::Render::DrawCapture::Type::k_MaxLayoutElements;

    auto Element(const char* name, UINT index, DXGI_FORMAT format, UINT offset, UINT slot = 0) -> D3D11_INPUT_ELEMENT_DESC
    {
        return D3D11_INPUT_ELEMENT_DESC{ .SemanticName = name, .SemanticIndex = index, .Format = format, .InputSlot = slot, .AlignedByteOffset = offset,
            .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA, .InstanceDataStepRate = 0 };
    }

    auto FloatBytes(std::initializer_list<float> values) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> bytes(values.size() * sizeof(float));
        std::memcpy(bytes.data(), values.begin(), bytes.size());
        return bytes;
    }

    auto MakePart() -> GhostVertexPart
    {
        GhostVertexPart part{ .DefinitionTag = 0x9A4F3083, .StartIndex = 12, .IndexCount = 90, .BaseVertex = -3, .VertexShader = 0xABC, .Pass = 1, .Objects = 40, .Topology = 5,
            .IndexFormat = DXGI_FORMAT_R16_UINT, .Layout = 0x1000, .HasLayout = true };
        part.Elements = { InputElement{ .Semantic = "POSITION", .Format = DXGI_FORMAT_R32G32B32_FLOAT }, InputElement{ .Semantic = "BLENDINDICES", .Format = DXGI_FORMAT_R8G8B8A8_UINT,
            .Offset = 32 }, InputElement{ .Semantic = "TEXCOORD", .Index = 1, .Format = DXGI_FORMAT_R32G32_FLOAT, .Slot = 1, .Offset = 8, .IsPerInstance = true, .StepRate = 1 } };
        part.Bytecode = { std::byte{ 1 }, std::byte{ 2 } };
        part.Indices = { 7, 8 };
        part.Buffers.push_back(GhostVertexBuffer{ .Slot = 0, .Stride = 8, .Offset = 16, .ByteWidth = 1024, .Vertices = FloatBytes({ 1.0f, 2.5f, -3.0f, 0.5f }) });
        part.Buffers.push_back(GhostVertexBuffer{ .Slot = 1, .Stride = 4, .Offset = 0, .ByteWidth = 64 });
        part.Constants.push_back(GhostVertexConstants{ .Slot = 11, .ByteWidth = 32, .FirstFloat4 = 0, .Float4s = 2, .Bytes = FloatBytes({ 1, 2, 3, 4, 5, 6, 7, 8 }) });
        return part;
    }
}

TEST(GhostVertexDumpTests, TheStoreKeepsTheElementsOfALayoutAndReplacesThemWhenThePointerComesAgain)
{
    InputLayoutStore store{};
    int first{ 0 };
    int second{ 0 };
    const std::array<D3D11_INPUT_ELEMENT_DESC, 2> elements{ Element("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0), Element("BLENDWEIGHT", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 12, 1) };
    store.Add(&first, elements);
    store.Add(&second, std::span{ elements }.first(1));

    const auto found{ store.Find(&first) };
    ASSERT_TRUE(found.has_value());
    ASSERT_EQ(found->size(), 2u);
    EXPECT_EQ((*found)[0], (InputElement{ .Semantic = "POSITION", .Index = 0, .Format = DXGI_FORMAT_R32G32B32_FLOAT, .Slot = 0, .Offset = 0 }));
    EXPECT_EQ((*found)[1], (InputElement{ .Semantic = "BLENDWEIGHT", .Index = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .Slot = 1, .Offset = 12 }));
    EXPECT_EQ(store.Find(&second)->size(), 1u);
    EXPECT_FALSE(store.Find(this).has_value());
    EXPECT_EQ(store.GetKept(), 2u);

    // The same pointer again: the new elements.
    store.Add(&first, std::span{ elements }.first(1));
    EXPECT_EQ(store.Find(&first)->size(), 1u);
    EXPECT_EQ(store.GetKept(), 2u);

    // A per instance element keeps its flag and step.
    D3D11_INPUT_ELEMENT_DESC instanced{ Element("TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 0) };
    instanced.InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA;
    instanced.InstanceDataStepRate = 3;
    store.Add(&first, std::span{ &instanced, 1 });
    EXPECT_TRUE(store.Find(&first)->front().IsPerInstance);
    EXPECT_EQ(store.Find(&first)->front().StepRate, 3u);
}

TEST(GhostVertexDumpTests, TheStoreIgnoresNothingAndCountsWhatDoesNotFit)
{
    InputLayoutStore store{};
    int layout{ 0 };
    store.Add(nullptr, std::span<const D3D11_INPUT_ELEMENT_DESC>{});
    store.Add(&layout, std::span<const D3D11_INPUT_ELEMENT_DESC>{});
    EXPECT_EQ(store.GetKept(), 0u);
    EXPECT_EQ(store.GetDropped(), 0u);

    // Too many elements: not kept, and the old elements of the pointer are gone.
    const D3D11_INPUT_ELEMENT_DESC one{ Element("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0) };
    store.Add(&layout, std::span{ &one, 1 });
    const std::vector<D3D11_INPUT_ELEMENT_DESC> many(k_MaxLayoutElements + 1, one);
    store.Add(&layout, many);
    EXPECT_FALSE(store.Find(&layout).has_value());
    EXPECT_EQ(store.GetDropped(), 1u);

    // Too many layouts.
    std::vector<std::uint8_t> pointers(k_MaxInputLayouts + 2);
    for (std::size_t index{ 0 }; index < pointers.size(); ++index) store.Add(&pointers[index], std::span{ &one, 1 });
    EXPECT_EQ(store.GetKept(), static_cast<std::uint32_t>(k_MaxInputLayouts));
    EXPECT_EQ(store.GetDropped(), 3u);
    EXPECT_TRUE(store.Find(&pointers[0]).has_value());
    EXPECT_FALSE(store.Find(&pointers[k_MaxInputLayouts]).has_value());
}

TEST(GhostVertexDumpTests, TheBytesAreWrittenAsHexAndAsFloats)
{
    const std::vector<std::uint8_t> bytes{ FloatBytes({ 1.0f, -2.5f, 0.0f }) };
    EXPECT_EQ(GhostVertexDump::FormatHex(std::span{ bytes }.first(4)), "00 00 80 3F");
    EXPECT_EQ(GhostVertexDump::FormatFloats(bytes), "1 -2.5 0");
    EXPECT_EQ(GhostVertexDump::FormatFloats(std::span{ bytes }.first(6)), "1");
    EXPECT_EQ(GhostVertexDump::FormatHex({}), "");
    EXPECT_EQ(GhostVertexDump::DescribeFormat(DXGI_FORMAT_R16G16B16A16_SNORM), "R16G16B16A16_SNORM");
    EXPECT_EQ(GhostVertexDump::DescribeFormat(9999), "format 9999");
}

TEST(GhostVertexDumpTests, TheTextHasTheModelsTheShadersOnceEachAndEveryPart)
{
    GhostVertexPart first{ MakePart() };
    GhostVertexPart second{ MakePart() };
    second.StartIndex = 100;
    second.Pass = 0;
    second.HasLayout = false;
    second.Elements.clear();
    second.Buffers.clear();
    second.Constants.clear();
    second.Indices.clear();
    GhostVertexPart third{ MakePart() };
    third.VertexShader = 0xDEF;

    int calls{ 0 };
    const std::string text{ GhostVertexDump::BuildText({ first, second, third }, { "Model of definition 9A4F3083: test" },
        [&calls](std::span<const std::byte> bytecode) { ++calls; return std::format("  disassembly of {} bytes\n", bytecode.size()); }) };

    EXPECT_EQ(calls, 2);
    EXPECT_NE(text.find("3 parts"), std::string::npos);
    EXPECT_NE(text.find("Model of definition 9A4F3083: test"), std::string::npos);
    EXPECT_NE(text.find("--- VS 0 (0xABC, 2 bytes of bytecode) ---\n  disassembly of 2 bytes"), std::string::npos);
    EXPECT_NE(text.find("--- VS 1 (0xDEF"), std::string::npos);
    EXPECT_EQ(text.find("--- VS 2"), std::string::npos);
    EXPECT_NE(text.find("Part 0: definition 9A4F3083 color draw 12/90/-3 VS 0, 40 objects in the draw"), std::string::npos);
    EXPECT_NE(text.find("Part 1: definition 9A4F3083 albedo draw 100/90/-3 VS 0"), std::string::npos);
    EXPECT_NE(text.find("Part 2: definition 9A4F3083 color draw 12/90/-3 VS 1"), std::string::npos);
    EXPECT_NE(text.find("first indices (with the base vertex): 7 8"), std::string::npos);
    EXPECT_NE(text.find("    POSITION0 slot 0 offset 0 R32G32B32_FLOAT per vertex\n"), std::string::npos);
    EXPECT_NE(text.find("    BLENDINDICES0 slot 0 offset 32 R8G8B8A8_UINT per vertex\n"), std::string::npos);
    EXPECT_NE(text.find("    TEXCOORD1 slot 1 offset 8 R32G32_FLOAT per instance step 1\n"), std::string::npos);
    EXPECT_NE(text.find("elements unknown"), std::string::npos);
    EXPECT_NE(text.find("vertex buffer slot 0: stride 8, offset 16, 1024 bytes"), std::string::npos);
    EXPECT_NE(text.find("vertex 7 floats: 1 2.5\n"), std::string::npos);
    EXPECT_NE(text.find("vertex 8 floats: -3 0.5\n"), std::string::npos);
    EXPECT_NE(text.find("(the vertices could not be read)"), std::string::npos);
    EXPECT_NE(text.find("vertex shader cb11: buffer of 32 bytes, bound range first 0 count 2 (float4), 32 bytes read\n    [0] 1 2 3 4\n    [1] 5 6 7 8\n"), std::string::npos);
}

TEST(GhostVertexDumpTests, TheModelLinesGiveTheMeshesAndTheCompressionBounds)
{
    ModeLayout mode{ .Tag = 0x1234 };
    mode.Meshes = { ModeMeshInfo{ .VertexType = 2, .Flags = 0x0300 } };
    mode.Compression = { ModeCompression{ .Flags = 1, .Position = { -1.0f, 1.0f, 0.0f, 2.0f, -0.5f, 0.5f }, .Texcoord = { 0.0f, 1.0f, 0.0f, 1.0f } } };
    const std::vector<std::string> lines{ GhostVertexDump::DescribeMode(0xAB, mode) };
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0], "Model of definition 000000AB (mode tag 00001234), 1 meshes, 1 compression entries");
    EXPECT_EQ(lines[1], "  mesh 0: vertex type 2, flags 0x0300");
    EXPECT_EQ(lines[2], "  compression 0: flags 0x0001, position x [-1 1] y [0 2] z [-0.5 0.5], texcoord x [0 1] y [0 1]");
}

TEST(GhostVertexDumpTests, ABytecodeThatCannotBeDisassembledIsSaidAndGivenAsHex)
{
    EXPECT_NE(GhostVertexDump::Disassemble({}).find("not kept"), std::string::npos);

    const std::vector<std::byte> garbage(40, std::byte{ 0x5A });
    const std::string text{ GhostVertexDump::Disassemble(garbage) };
    EXPECT_NE(text.find("hex of the bytecode, 40 bytes"), std::string::npos);
    EXPECT_NE(text.find("000000: 5A 5A"), std::string::npos);
    EXPECT_NE(text.find("000020: 5A"), std::string::npos);
}