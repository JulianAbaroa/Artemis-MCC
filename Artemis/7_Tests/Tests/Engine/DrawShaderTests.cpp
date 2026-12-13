#include <gtest/gtest.h>

#include <d3d11.h>
#include <wrl/client.h>

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Tests.Support.Shader;
import std;

#pragma comment(lib, "d3d11.lib")

// IN.1 B: the store of the bytecode of the vertex shaders, the list of the vertex shaders of a recipe, the facts of a bytecode, the text of the dump and, with the
// compiler of the system, the reflection of a shader that reads a palette at the slot 12.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Engine::Render::DrawCapture::State::ShaderBytecodeStore;
    using Engine::Render::DrawCapture::System::CollectRecipeShaders;
    using Engine::Render::DrawCapture::System::DescribeShaderBytecode;
    using Engine::Render::DrawCapture::System::FormatShaderDump;
    using Engine::Render::DrawCapture::System::HaveSameSignatures;
    using Engine::Render::DrawCapture::System::k_WorldClothSource;
    using Engine::Render::DrawCapture::System::ShaderCompiler;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::Recipe;
    using Engine::Render::DrawCapture::Type::RecipeDraw;
    using Engine::Render::DrawCapture::Type::RecipeShapeData;
    using Engine::Render::DrawCapture::Type::ShaderDump;
    using Engine::Render::DrawCapture::Type::ShaderDumpEntry;
    using Tests::Support::Shader::Compile;
    using Tests::Support::Shader::MakeSkinSource;

    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_ShaderBytecodeMaxBytes;

    auto Bytes(std::size_t count, std::uint8_t value) -> std::vector<std::byte>
    {
        return std::vector<std::byte>(count, static_cast<std::byte>(value));
    }

    auto MakeDevice(ComPtr<ID3D11Device>& device) -> bool
    {
        ComPtr<ID3D11DeviceContext> context{};
        return SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()));
    }

    auto MakeDraw(ID3D11VertexShader* shader, std::uint32_t count, DrawKind kind = DrawKind::DrawIndexed) -> RecipeDraw
    {
        RecipeDraw draw{};
        draw.VertexShader = shader;
        draw.Arguments.Kind = kind;
        draw.Arguments.Count = count;
        draw.Arguments.InstanceCount = kind == DrawKind::DrawIndexedInstanced ? 4 : 1;
        draw.Palette.assign(2048, std::byte{ 0 });
        return draw;
    }
}

TEST(DrawShaderTests, TheStoreKeepsACopyByPointerAndGivesItBack)
{
    ShaderBytecodeStore store{};
    int first{};
    int second{};
    EXPECT_FALSE(store.Contains(&first));
    EXPECT_FALSE(store.Find(&first).has_value());

    store.Add(&first, Bytes(100, 1));
    store.Add(&second, Bytes(50, 2));
    EXPECT_TRUE(store.Contains(&first));
    ASSERT_TRUE(store.Find(&second).has_value());
    EXPECT_EQ(store.Find(&second)->size(), 50u);
    EXPECT_EQ(store.Find(&first)->front(), std::byte{ 1 });

    const auto counts{ store.GetCounts() };
    EXPECT_EQ(counts.Created, 2u);
    EXPECT_EQ(counts.CreatedSinceLoad, 2u);
    EXPECT_EQ(counts.Stored, 2u);
    EXPECT_EQ(counts.Bytes, 150u);
    EXPECT_EQ(counts.Dropped, 0u);
}

TEST(DrawShaderTests, ThePointerThatComesAgainReplacesTheOldCopy)
{
    ShaderBytecodeStore store{};
    int shader{};
    store.Add(&shader, Bytes(100, 1));
    store.Add(&shader, Bytes(30, 9));

    EXPECT_EQ(store.Find(&shader)->size(), 30u);
    EXPECT_EQ(store.Find(&shader)->front(), std::byte{ 9 });
    EXPECT_EQ(store.GetCounts().Stored, 1u);
    EXPECT_EQ(store.GetCounts().Bytes, 30u);
    EXPECT_EQ(store.GetCounts().Created, 2u);
}

TEST(DrawShaderTests, WhatPassesTheCapIsCountedAndNotKeptAndTheOldCopyOfThatPointerGoes)
{
    ShaderBytecodeStore store{};
    int big{};
    int next{};
    int again{};
    store.Add(&big, Bytes(static_cast<std::size_t>(k_ShaderBytecodeMaxBytes) - 10, 1));
    EXPECT_EQ(store.GetCounts().Dropped, 0u);

    store.Add(&next, Bytes(11, 2));
    EXPECT_FALSE(store.Contains(&next));
    EXPECT_EQ(store.GetCounts().Dropped, 1u);
    EXPECT_EQ(store.GetCounts().Created, 2u);

    store.Add(&again, Bytes(10, 3));
    EXPECT_TRUE(store.Contains(&again));
    EXPECT_EQ(store.GetCounts().Bytes, k_ShaderBytecodeMaxBytes);

    // The same pointer with bytes that do not fit loses its old copy: it described a shader that is gone.
    store.Add(&again, Bytes(static_cast<std::size_t>(k_ShaderBytecodeMaxBytes), 4));
    EXPECT_FALSE(store.Contains(&again));
    EXPECT_EQ(store.GetCounts().Dropped, 2u);
    EXPECT_TRUE(store.Contains(&big));
}

TEST(DrawShaderTests, TheCreationsSinceTheLastMapLoadStartFromZeroAndTheHookFlagIsKept)
{
    ShaderBytecodeStore store{};
    int shader{};
    store.Add(&shader, Bytes(4, 1));
    store.Add(&shader, Bytes(4, 1));
    store.MarkMapLoad();
    store.Add(&shader, Bytes(4, 1));

    EXPECT_EQ(store.GetCounts().Created, 3u);
    EXPECT_EQ(store.GetCounts().CreatedSinceLoad, 1u);
    EXPECT_FALSE(store.GetCounts().IsHooked);
    store.SetHooked(true);
    EXPECT_TRUE(store.GetCounts().IsHooked);
}

TEST(DrawShaderTests, SeveralThreadsCanCreateShadersAtOnce)
{
    ShaderBytecodeStore store{};
    std::array<int, 8> shaders{};
    {
        std::vector<std::jthread> threads{};
        for (std::size_t i{ 0 }; i < shaders.size(); ++i)
        {
            threads.emplace_back([&store, &shaders, i] {
                for (int n{ 0 }; n < 200; ++n) store.Add(&shaders[i], Bytes(16, static_cast<std::uint8_t>(i)));
            });
        }
    }

    EXPECT_EQ(store.GetCounts().Created, 1600u);
    EXPECT_EQ(store.GetCounts().Stored, 8u);
    EXPECT_EQ(store.GetCounts().Bytes, 128u);
}

TEST(DrawShaderTests, TheShadersOfARecipeAreListedOnceEachWithTheirDrawsAndNoShaderIsKeptUnderZero)
{
    ComPtr<ID3D11Device> device{};
    const std::vector<std::byte> codeA{ Compile(MakeSkinSource(1)) };
    const std::vector<std::byte> codeB{ Compile(MakeSkinSource(5)) };
    if (codeA.empty() || codeB.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";
    if (!MakeDevice(device)) GTEST_SKIP() << "No software D3D11 device.";

    ComPtr<ID3D11VertexShader> shaderA{};
    ComPtr<ID3D11VertexShader> shaderB{};
    ASSERT_TRUE(SUCCEEDED(device->CreateVertexShader(codeA.data(), codeA.size(), nullptr, shaderA.GetAddressOf())));
    ASSERT_TRUE(SUCCEEDED(device->CreateVertexShader(codeB.data(), codeB.size(), nullptr, shaderB.GetAddressOf())));

    Recipe recipe{};
    recipe.Shapes.resize(2);
    recipe.Shapes[0].Draws = { MakeDraw(shaderA.Get(), 30), MakeDraw(shaderB.Get(), 60), MakeDraw(shaderA.Get(), 90, DrawKind::DrawIndexedInstanced) };
    recipe.Shapes[1].Draws = { MakeDraw(nullptr, 12), MakeDraw(shaderB.Get(), 24) };
    recipe.Shapes[1].Draws[1].VertexFirst[k_PaletteSlot] = 4;
    recipe.Shapes[1].Draws[1].VertexCount[k_PaletteSlot] = 32;

    const ShaderDump dump{ CollectRecipeShaders(recipe) };
    EXPECT_EQ(dump.Draws, 5u);
    ASSERT_EQ(dump.Entries.size(), 3u);

    EXPECT_EQ(dump.Entries[0].Shader, reinterpret_cast<std::uint64_t>(shaderA.Get()));
    ASSERT_EQ(dump.Entries[0].Draws.size(), 2u);
    EXPECT_EQ(dump.Entries[0].Draws[0].Shape, 0u);
    EXPECT_EQ(dump.Entries[0].Draws[0].Draw, 0u);
    EXPECT_EQ(dump.Entries[0].Draws[1].Draw, 2u);
    EXPECT_EQ(dump.Entries[0].Draws[1].Kind, DrawKind::DrawIndexedInstanced);
    EXPECT_EQ(dump.Entries[0].Draws[1].InstanceCount, 4u);
    EXPECT_EQ(dump.Entries[0].Draws[1].Count, 90u);
    EXPECT_EQ(dump.Entries[0].Draws[0].PaletteBytes, 2048u);
    EXPECT_FALSE(dump.Entries[0].HasBytecode);

    EXPECT_EQ(dump.Entries[1].Shader, reinterpret_cast<std::uint64_t>(shaderB.Get()));
    ASSERT_EQ(dump.Entries[1].Draws.size(), 2u);
    EXPECT_EQ(dump.Entries[1].Draws[1].Shape, 1u);
    EXPECT_EQ(dump.Entries[1].Draws[1].BoundFirst, 4u);
    EXPECT_EQ(dump.Entries[1].Draws[1].BoundCount, 32u);

    EXPECT_EQ(dump.Entries[2].Shader, 0u);
    ASSERT_EQ(dump.Entries[2].Draws.size(), 1u);
    EXPECT_EQ(dump.Entries[2].Draws[0].Count, 12u);
}

TEST(DrawShaderTests, TheFactsOfABytecodeAreItsSizeHashChunksAndBothChecksums)
{
    const std::vector<std::byte> code{ Compile(MakeSkinSource(3)) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    ShaderDumpEntry entry{};
    DescribeShaderBytecode(entry, code);
    EXPECT_TRUE(entry.HasBytecode);
    EXPECT_EQ(entry.Size, code.size());
    EXPECT_NE(entry.Hash, 0u);
    EXPECT_FALSE(entry.Chunks.empty());
    ASSERT_TRUE(entry.Stored.has_value());
    ASSERT_TRUE(entry.Computed.has_value());
    EXPECT_EQ(*entry.Stored, *entry.Computed);

    // Bytes that are not a container give the size and the hash and say why there are no chunks.
    ShaderDumpEntry broken{};
    DescribeShaderBytecode(broken, Bytes(40, 7));
    EXPECT_TRUE(broken.HasBytecode);
    EXPECT_EQ(broken.Size, 40u);
    EXPECT_NE(broken.Error, Common::Dxbc::Type::DxbcError::None);
    EXPECT_TRUE(broken.Chunks.empty());
    EXPECT_FALSE(broken.Stored.has_value());
}

TEST(DrawShaderTests, TheFileSaysWhatTheHookSawWhatEachShaderIsAndWhichDrawsUseIt)
{
    ShaderDump dump{};
    dump.Counts = { .IsHooked = true, .Created = 700, .CreatedSinceLoad = 650, .Stored = 690, .Bytes = 123456, .Dropped = 3 };
    dump.IsCompilerLoaded = false;
    dump.Draws = 3;

    ShaderDumpEntry withCode{ .Shader = 0xABC };
    DescribeShaderBytecode(withCode, Bytes(40, 7));
    withCode.Draws.push_back({ .Shape = 1, .Draw = 2, .Kind = DrawKind::DrawIndexedInstanced, .Count = 90, .InstanceCount = 4, .PaletteBytes = 2048, .BoundFirst = 8, .BoundCount = 16, .Layout = 0x55 });
    dump.Entries.push_back(withCode);
    dump.Entries.push_back(ShaderDumpEntry{ .Shader = 0xDEF, .Draws = { { .Shape = 0, .Draw = 1, .Count = 6 } } });
    dump.Entries.push_back(ShaderDumpEntry{ .Shader = 0, .Draws = { { .Shape = 0, .Draw = 0, .Count = 3 } } });

    const std::string text{ FormatShaderDump(dump) };
    EXPECT_TRUE(text.starts_with("IN1.B\n"));
    EXPECT_NE(text.find("hook of CreateVertexShader: installed"), std::string::npos);
    EXPECT_NE(text.find("700 in all, 650 since the last map load"), std::string::npos);
    EXPECT_NE(text.find("690 (123456 bytes), not kept because of the cap: 3"), std::string::npos);
    EXPECT_NE(text.find("not available, only the chunks are written"), std::string::npos);
    EXPECT_NE(text.find("vertex shader 0xABC"), std::string::npos);
    EXPECT_NE(text.find("size 40 bytes"), std::string::npos);
    EXPECT_NE(text.find("container: not a DXBC container"), std::string::npos);
    EXPECT_NE(text.find("shape 1 draw 2: indexed instanced, count 90, instances 4, cb12 2048 bytes (bound range from constant 8 count 16), input layout 0x55"), std::string::npos);
    EXPECT_NE(text.find("vertex shader 0xDEF"), std::string::npos);
    EXPECT_NE(text.find("no bytecode: the shader was created before the hook"), std::string::npos);
    EXPECT_NE(text.find("does not keep this shader"), std::string::npos);

    // Nothing more than the counts when there is no recipe.
    ShaderDump empty{};
    empty.Note = "there is no recipe";
    const std::string emptyText{ FormatShaderDump(empty) };
    EXPECT_NE(emptyText.find("hook of CreateVertexShader: NOT installed"), std::string::npos);
    EXPECT_NE(emptyText.find("note: there is no recipe"), std::string::npos);
}

TEST(DrawShaderTests, AGoodContainerShowsItsChunksAndTheSameChecksum)
{
    const std::vector<std::byte> code{ Compile(MakeSkinSource(2)) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    ShaderDump dump{};
    ShaderDumpEntry entry{ .Shader = 0x10 };
    DescribeShaderBytecode(entry, code);
    dump.Entries.push_back(entry);

    const std::string text{ FormatShaderDump(dump) };
    EXPECT_NE(text.find("ISGN offset"), std::string::npos);
    EXPECT_NE(text.find(" (same)"), std::string::npos);
    EXPECT_EQ(text.find("DIFFERENT"), std::string::npos);

    // A byte of the code that is changed makes the stored checksum a different one.
    std::vector<std::byte> changed{ code };
    changed.back() ^= std::byte{ 0x01 };
    ShaderDumpEntry other{ .Shader = 0x20 };
    DescribeShaderBytecode(other, changed);
    dump.Entries.push_back(other);
    EXPECT_NE(FormatShaderDump(dump).find("DIFFERENT"), std::string::npos);
}

TEST(DrawShaderTests, TheCompilerGivesTheConstantBufferSlotAndTheInputsOfAShader)
{
    const std::vector<std::byte> code{ Compile(MakeSkinSource(2)) };
    const ShaderCompiler compiler{};
    if (code.empty() || !compiler.IsLoaded()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    const auto text{ compiler.Describe(code) };
    EXPECT_NE(text.Reflection.find("cbuffer 'Palette' slot 12 size 1024 bytes (64 float4)"), std::string::npos) << text.Reflection;
    EXPECT_NE(text.Reflection.find("POSITION0"), std::string::npos);
    EXPECT_NE(text.Reflection.find("BLENDINDICES0"), std::string::npos);
    EXPECT_NE(text.Reflection.find("reads SV_InstanceID: no"), std::string::npos);
    EXPECT_NE(text.Reflection.find("reads SV_VertexID: no"), std::string::npos);
    EXPECT_NE(text.Disassembly.find("vs_5_0"), std::string::npos) << text.Disassembly;
    EXPECT_NE(text.Disassembly.find("cb12["), std::string::npos);

    // A shader that reads the instance and the vertex numbers says so.
    const std::vector<std::byte> ids{ Compile("float4 main(uint i : SV_InstanceID, uint v : SV_VertexID) : SV_Position { return float4(i, v, 0, 1); }") };
    ASSERT_FALSE(ids.empty());
    const auto idsText{ compiler.Describe(ids) };
    EXPECT_NE(idsText.Reflection.find("reads SV_InstanceID: yes"), std::string::npos) << idsText.Reflection;
    EXPECT_NE(idsText.Reflection.find("reads SV_VertexID: yes"), std::string::npos);

    // Bytes that are not a shader do not stop the dump.
    const auto bad{ compiler.Describe(Bytes(40, 1)) };
    EXPECT_NE(bad.Reflection.find("D3DReflect failed"), std::string::npos);
}

// P8 (flag cloth): our cloth shader compiles and has the inputs and outputs of the one of the game (written here from its disassembly, IN1 of 2026-12-13: world
// space positions, no palette), so it can take its place; a shader with other inputs cannot.
TEST(DrawShaderTests, WorldClothShaderHasTheSignaturesOfTheGameCloth)
{
    const std::string game{ R"(
cbuffer ViewVS : register(b0) { float4 ViewRows[9]; };
struct VertexIn { float4 Position : POSITION0; float2 Uv : TEXCOORD0; float3 Normal : NORMAL0; float3 Tangent : TANGENT0; };
struct VertexOut { float4 Position : SV_Position; float Clip : SV_ClipDistance0; float2 Uv : TEXCOORD0; float3 Normal : TEXCOORD1; float3 Binormal : TEXCOORD2;
    float3 Tangent : TEXCOORD3; float3 ToCamera : TEXCOORD4; };
VertexOut main(VertexIn input)
{
    const float4 world = float4(input.Position.xyz, 1.0);
    VertexOut output;
    output.Position = float4(dot(world, ViewRows[0]), dot(world, ViewRows[1]), dot(world, ViewRows[2]), dot(world, ViewRows[3]));
    output.Clip = dot(output.Position, ViewRows[8]);
    output.Uv = input.Uv;
    output.Normal = input.Normal;
    const float3 binormal = cross(input.Normal, input.Tangent) * (input.Position.w * 2.0 - 1.0);
    const float length2 = dot(binormal, binormal);
    output.Binormal = length2 > 0.0 ? binormal * rsqrt(length2) : float3(0.0, 0.0, 0.0);
    output.Tangent = input.Tangent;
    output.ToCamera = ViewRows[7].xyz - world.xyz;
    return output;
}
)" };

    const std::vector<std::byte> original{ Compile(game) };
    const std::vector<std::byte> ours{ Compile(k_WorldClothSource) };
    const std::vector<std::byte> other{ Compile(MakeSkinSource(0)) };
    if (original.empty() || other.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";

    ASSERT_FALSE(ours.empty()) << "Our cloth shader does not compile.";
    EXPECT_TRUE(HaveSameSignatures(original, ours));
    EXPECT_FALSE(HaveSameSignatures(original, other));
    EXPECT_FALSE(HaveSameSignatures(original, std::vector<std::byte>(64)));
}