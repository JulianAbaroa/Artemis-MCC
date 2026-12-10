#include <gtest/gtest.h>

#include <d3d11.h>
#include <wrl/client.h>

import Engine.Render.DrawCapture.System;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.Type;
import Common.Dxbc.System;
import Common.Dxbc.Type;
import Tests.Support.Shader;
import std;

#pragma comment(lib, "d3d11.lib")

// IN.1 C: the patched vertex shaders, on a software device. A point per instance is drawn into a row of pixels, and the position and the colour of each point
// come from the palette of its own instance, so what the pixels hold says which palette every instance read.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Engine::Render::DrawCapture::State::DrawRecipeStore;
    using Engine::Render::DrawCapture::State::ShaderBytecodeStore;
    using Engine::Render::DrawCapture::System::ChooseInstanceBatch;
    using Engine::Render::DrawCapture::System::DecideInstancing;
    using Engine::Render::DrawCapture::System::InstanceVariants;
    using Engine::Render::DrawCapture::System::SummarizeRecipeFrames;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::RecipeFrameCounts;
    using Common::Dxbc::System::PatchInstancing;
    using Common::Dxbc::System::ValidateDxbc;
    using Common::Dxbc::Type::DxbcPatchError;
    using Common::Dxbc::Type::DxbcValidation;
    using Tests::Support::Shader::Compile;

    constexpr std::uint32_t k_Slot{ 12 };
    constexpr std::uint32_t k_PaletteBytes{ 65536 };

    const std::string k_SkinnedSource{ "cbuffer SkinningVS : register(b12) { float4 Nodes[210]; };\n"
        "struct Out { float4 pos : SV_Position; float4 color : COLOR0; };\n"
        "Out main(float4 p : POSITION, uint4 b : BLENDINDICES)\n{\n"
        "    Out o; uint i = b.x * 3;\n    o.pos = Nodes[i + 0] + p * 0;\n    o.color = Nodes[i + 1] + Nodes[i + 2];\n    return o;\n}\n" };
    const std::string k_RigidSource{ "cbuffer SkinningVS : register(b12) { float4 Rows[3]; };\n"
        "struct Out { float4 pos : SV_Position; float4 color : COLOR0; };\n"
        "Out main(float4 p : POSITION, uint4 b : BLENDINDICES)\n{\n"
        "    Out o;\n    o.pos = float4(dot(p, Rows[0]), 0, 0, 1);\n    o.color = float4(dot(p, Rows[2]), 0.25, 0.5, 1);\n    return o;\n}\n" };
    const std::string k_PixelSource{ "float4 main(float4 pos : SV_Position, float4 color : COLOR0) : SV_Target { return color; }\n" };

    struct Vertex
    {
        std::array<float, 4> Position{ 1.0f, 1.0f, 1.0f, 1.0f };
        std::array<std::uint32_t, 4> Blend{ 0, 0, 0, 0 };
    };

    // The row of pixels the draw wrote: the colour of each.
    using Row = std::vector<std::array<float, 4>>;

    class Rig
    {
    public:
        auto Create() -> bool
        {
            const D3D_FEATURE_LEVEL level{ D3D_FEATURE_LEVEL_11_0 };
            if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION, m_Device.GetAddressOf(), nullptr, m_Context.GetAddressOf()))) return false;

            const std::vector<std::byte> pixel{ Compile(k_PixelSource, "ps_5_0") };
            if (pixel.empty() || FAILED(m_Device->CreatePixelShader(pixel.data(), pixel.size(), nullptr, m_Pixel.GetAddressOf()))) return false;

            const Vertex vertex{};
            D3D11_BUFFER_DESC vertexDesc{};
            vertexDesc.ByteWidth = sizeof(Vertex);
            vertexDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            const D3D11_SUBRESOURCE_DATA vertexData{ &vertex, 0, 0 };
            if (FAILED(m_Device->CreateBuffer(&vertexDesc, &vertexData, m_Vertices.GetAddressOf()))) return false;

            D3D11_BUFFER_DESC paletteDesc{};
            paletteDesc.ByteWidth = k_PaletteBytes;
            paletteDesc.Usage = D3D11_USAGE_DYNAMIC;
            paletteDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            paletteDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            return SUCCEEDED(m_Device->CreateBuffer(&paletteDesc, nullptr, m_Palette.GetAddressOf()));
        }

        auto GetDevice() const -> ID3D11Device* { return m_Device.Get(); }

        // Draws one point per instance into a row of pixels, one pixel per instance, with the palette given (step float4 per instance).
        auto Draw(const std::vector<std::byte>& code, std::uint32_t count, bool instanced, const std::vector<std::array<float, 4>>& palette, Row& row) -> bool
        {
            ComPtr<ID3D11VertexShader> shader{};
            const HRESULT created{ m_Device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf()) };
            if (FAILED(created))
            {
                const Engine::Render::DrawCapture::System::ShaderCompiler compiler{};
                const auto text{ compiler.Describe(code) };
                ADD_FAILURE() << std::format("CreateVertexShader refused the shader: {:#x}.\n{}\n{}", static_cast<std::uint32_t>(created), text.Reflection, text.Disassembly);
                return false;
            }

            // The layout is made with the original code, as the game made it: the instance id has no element.
            ComPtr<ID3D11InputLayout> layout{};
            const std::array<D3D11_INPUT_ELEMENT_DESC, 2> elements{ {
                { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 } } };
            if (FAILED(m_Device->CreateInputLayout(elements.data(), 2, m_OriginalCode.data(), m_OriginalCode.size(), layout.GetAddressOf()))) return false;

            D3D11_TEXTURE2D_DESC target{};
            target.Width = count;
            target.Height = 1;
            target.MipLevels = 1;
            target.ArraySize = 1;
            target.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            target.SampleDesc.Count = 1;
            target.BindFlags = D3D11_BIND_RENDER_TARGET;
            ComPtr<ID3D11Texture2D> texture{};
            ComPtr<ID3D11RenderTargetView> view{};
            if (FAILED(m_Device->CreateTexture2D(&target, nullptr, texture.GetAddressOf())) || FAILED(m_Device->CreateRenderTargetView(texture.Get(), nullptr, view.GetAddressOf()))) return false;
            target.Usage = D3D11_USAGE_STAGING;
            target.BindFlags = 0;
            target.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> staging{};
            if (FAILED(m_Device->CreateTexture2D(&target, nullptr, staging.GetAddressOf()))) return false;

            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(m_Context->Map(m_Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
            std::memset(mapped.pData, 0, k_PaletteBytes);
            std::memcpy(mapped.pData, palette.data(), palette.size() * sizeof(palette[0]));
            m_Context->Unmap(m_Palette.Get(), 0);

            const std::array<float, 4> clear{ 0, 0, 0, 0 };
            m_Context->ClearRenderTargetView(view.Get(), clear.data());
            const UINT stride{ sizeof(Vertex) };
            const UINT offset{ 0 };
            ID3D11Buffer* vertices{ m_Vertices.Get() };
            ID3D11Buffer* palettes{ m_Palette.Get() };
            ID3D11RenderTargetView* views{ view.Get() };
            const D3D11_VIEWPORT viewport{ 0, 0, static_cast<float>(count), 1, 0, 1 };
            m_Context->IASetInputLayout(layout.Get());
            m_Context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
            m_Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
            m_Context->VSSetShader(shader.Get(), nullptr, 0);
            m_Context->VSSetConstantBuffers(k_Slot, 1, &palettes);
            m_Context->PSSetShader(m_Pixel.Get(), nullptr, 0);
            m_Context->RSSetViewports(1, &viewport);
            m_Context->OMSetRenderTargets(1, &views, nullptr);
            if (instanced) m_Context->DrawInstanced(1, count, 0, 0);
            else m_Context->Draw(1, 0);
            m_Context->CopyResource(staging.Get(), texture.Get());

            if (FAILED(m_Context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
            row.resize(count);
            std::memcpy(row.data(), mapped.pData, count * sizeof(row[0]));
            m_Context->Unmap(staging.Get(), 0);
            return true;
        }

        std::vector<std::byte> m_OriginalCode{};

    private:
        ComPtr<ID3D11Device> m_Device{};
        ComPtr<ID3D11DeviceContext> m_Context{};
        ComPtr<ID3D11PixelShader> m_Pixel{};
        ComPtr<ID3D11Buffer> m_Vertices{};
        ComPtr<ID3D11Buffer> m_Palette{};
    };

    // The palette of count instances: the first row of each is the clip position of the pixel i (the centre of the pixel), the second one its colour.
    auto MakePalette(std::uint32_t count, std::uint32_t step, bool rowsAreDotted) -> std::vector<std::array<float, 4>>
    {
        std::vector<std::array<float, 4>> palette(static_cast<std::size_t>(count) * step, std::array<float, 4>{});
        for (std::uint32_t i{ 0 }; i < count; ++i)
        {
            const float x{ (2.0f * static_cast<float>(i) + 1.0f) / static_cast<float>(count) - 1.0f };
            const float value{ static_cast<float>(i + 1) / static_cast<float>(count) };
            auto* rows{ palette.data() + static_cast<std::size_t>(i) * step };
            rows[0] = { x, 0.0f, 0.0f, rowsAreDotted ? 0.0f : 1.0f };
            // A skinned shader reads the colour in the rows 1 and 2 (summed), a rigid one dots the row 2 with a point of ones.
            if (rowsAreDotted) rows[2] = { value, 0.0f, 0.0f, 0.0f };
            else rows[1] = { value, 0.25f, 0.5f, 1.0f };
        }
        return palette;
    }

    auto CheckRow(const Row& row, std::uint32_t count, bool rowsAreDotted) -> void
    {
        ASSERT_EQ(row.size(), count);
        for (std::uint32_t i{ 0 }; i < count; ++i)
        {
            const float value{ static_cast<float>(i + 1) / static_cast<float>(count) };
            EXPECT_NEAR(row[i][0], value, 1e-4f) << "pixel " << i;
            EXPECT_NEAR(row[i][1], 0.25f, 1e-4f) << "pixel " << i;
        }
    }

    auto RunShape(const std::string& source, std::uint32_t step, bool rowsAreDotted) -> void
    {
        const std::vector<std::byte> code{ Compile(source) };
        if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";
        Rig rig{};
        rig.m_OriginalCode = code;
        if (!rig.Create()) GTEST_SKIP() << "No software device.";

        const auto patch{ PatchInstancing(code, k_Slot, step) };
        ASSERT_EQ(patch.Error, DxbcPatchError::None);
        ASSERT_EQ(ValidateDxbc(patch.Bytes), DxbcValidation::Valid);

        // One instance: the patched shader draws what the original draws.
        Row original{};
        Row single{};
        const auto one{ MakePalette(1, step, rowsAreDotted) };
        ASSERT_TRUE(rig.Draw(code, 1, false, one, original));
        ASSERT_TRUE(rig.Draw(patch.Bytes, 1, true, one, single));
        EXPECT_EQ(original, single);
        CheckRow(single, 1, rowsAreDotted);

        // Many: each instance reads its own palette.
        for (const std::uint32_t count : { 2u, 8u, 19u })
        {
            if (count * step > k_PaletteBytes / 16) continue;
            Row row{};
            ASSERT_TRUE(rig.Draw(patch.Bytes, count, true, MakePalette(count, step, rowsAreDotted), row));
            CheckRow(row, count, rowsAreDotted);
        }
    }
}

TEST(DrawInstancingTests, EachInstanceOfASkinnedShaderReadsItsOwnPalette)
{
    RunShape(k_SkinnedSource, 3, false);
}

TEST(DrawInstancingTests, EachInstanceOfARigidShaderReadsItsOwnPalette)
{
    RunShape(k_RigidSource, 3, true);
}

TEST(DrawInstancingTests, AStepWiderThanTheShaderBufferStillSeparatesTheInstances)
{
    RunShape(k_SkinnedSource, 210, false);
}

TEST(DrawInstancingTests, ABatchHoldsAsManyGhostsAsTheBufferAllowsAndNeverMoreThanAreLeft)
{
    EXPECT_EQ(ChooseInstanceBatch(210, 40), 19u);
    EXPECT_EQ(ChooseInstanceBatch(210, 5), 5u);
    EXPECT_EQ(ChooseInstanceBatch(128, 100), 32u);
    EXPECT_EQ(ChooseInstanceBatch(16, 1000), 256u);
    EXPECT_EQ(ChooseInstanceBatch(4, 5000), 1024u);
    EXPECT_EQ(ChooseInstanceBatch(4096, 3), 1u);
    EXPECT_EQ(ChooseInstanceBatch(4097, 3), 0u);
    EXPECT_EQ(ChooseInstanceBatch(0, 3), 0u);
}

TEST(DrawInstancingTests, ADrawGoesByInstancingOnlyWhenItIsAPlainIndexedDrawWithAPaletteThatFits)
{
    EXPECT_EQ(DecideInstancing(false, false, DrawKind::DrawIndexed, 3360, true), InstanceFallback::None);
    EXPECT_EQ(DecideInstancing(true, false, DrawKind::DrawIndexed, 3360, true), InstanceFallback::SwitchedOff);
    EXPECT_EQ(DecideInstancing(false, false, DrawKind::DrawIndexedInstanced, 3360, true), InstanceFallback::NotPlain);
    EXPECT_EQ(DecideInstancing(false, false, DrawKind::DrawIndexed, 0, true), InstanceFallback::BadPalette);
    EXPECT_EQ(DecideInstancing(false, false, DrawKind::DrawIndexed, 3361, true), InstanceFallback::BadPalette);
    EXPECT_EQ(DecideInstancing(false, false, DrawKind::DrawIndexed, 65552, true), InstanceFallback::BadPalette);
    EXPECT_EQ(DecideInstancing(false, false, DrawKind::DrawIndexed, 3360, false), InstanceFallback::NoBuffer);
    EXPECT_EQ(DecideInstancing(false, true, DrawKind::DrawIndexed, 3360, true), InstanceFallback::VsLive);
}

TEST(DrawInstancingTests, TheStoreStartsWithTheInstancingOffAndKeepsTheOldPathSwitchesWithTheOthers)
{
    DrawRecipeStore store{};
    EXPECT_FALSE(store.IsInstanced());
    store.SetInstanced(true);
    EXPECT_TRUE(store.IsInstanced());

    const auto before{ store.GetSwitchVersion() };
    store.SetDrawOldPath(1, 2, true);
    EXPECT_GT(store.GetSwitchVersion(), before);
    EXPECT_TRUE(store.GetSwitches().OldPath.contains(Engine::Render::DrawCapture::Type::MakeDrawSwitchKey(1, 2)));
    store.SetDrawOldPath(1, 2, false);
    EXPECT_TRUE(store.GetSwitches().OldPath.empty());

    store.SetDrawOldPath(0, 0, true);
    store.ClearSwitches();
    EXPECT_TRUE(store.GetSwitches().OldPath.empty());
    EXPECT_TRUE(store.IsInstanced());
}

TEST(DrawInstancingTests, TheStatusAveragesTheCountsOfTheInstancing)
{
    RecipeFrameCounts a{ .DrawCalls = 100, .InstancedBatches = 40, .InstancedGhostDraws = 800, .OldPathGhostDraws = 20 };
    RecipeFrameCounts b{ .DrawCalls = 300, .InstancedBatches = 60, .InstancedGhostDraws = 1000, .OldPathGhostDraws = 40 };
    a.Fallbacks[static_cast<std::size_t>(InstanceFallback::NoBytecode)] = 2;
    b.Fallbacks[static_cast<std::size_t>(InstanceFallback::NoBytecode)] = 4;

    const auto status{ SummarizeRecipeFrames({ a, b }, DrawRecipeStatus{}) };
    EXPECT_FLOAT_EQ(status.DrawCallsPerFrame, 200.0f);
    EXPECT_FLOAT_EQ(status.InstancedBatchesPerFrame, 50.0f);
    EXPECT_FLOAT_EQ(status.InstancedGhostDrawsPerFrame, 900.0f);
    EXPECT_FLOAT_EQ(status.OldPathGhostDrawsPerFrame, 30.0f);
    EXPECT_FLOAT_EQ(status.FallbacksPerFrame[static_cast<std::size_t>(InstanceFallback::NoBytecode)], 3.0f);
}

TEST(DrawInstancingTests, TheVariantsAreMadeOncePerShaderAndStepAndWhatFailsIsKeptWithItsReason)
{
    const std::vector<std::byte> skinned{ Compile(k_SkinnedSource) };
    const std::vector<std::byte> plain{ Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }") };
    if (skinned.empty() || plain.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";
    Rig rig{};
    rig.m_OriginalCode = skinned;
    if (!rig.Create()) GTEST_SKIP() << "No software device.";

    ComPtr<ID3D11VertexShader> skinnedShader{};
    ComPtr<ID3D11VertexShader> plainShader{};
    ComPtr<ID3D11VertexShader> unknownShader{};
    ASSERT_TRUE(SUCCEEDED(rig.GetDevice()->CreateVertexShader(skinned.data(), skinned.size(), nullptr, skinnedShader.GetAddressOf())));
    ASSERT_TRUE(SUCCEEDED(rig.GetDevice()->CreateVertexShader(plain.data(), plain.size(), nullptr, plainShader.GetAddressOf())));
    ASSERT_TRUE(SUCCEEDED(rig.GetDevice()->CreateVertexShader(skinned.data(), skinned.size(), nullptr, unknownShader.GetAddressOf())));

    ShaderBytecodeStore store{};
    store.Add(skinnedShader.Get(), skinned);
    store.Add(plainShader.Get(), plain);

    InstanceVariants variants{};
    const auto first{ variants.Get(rig.GetDevice(), store, skinnedShader.Get(), 3) };
    EXPECT_NE(first.Shader, nullptr);
    EXPECT_EQ(first.Reason, InstanceFallback::None);
    EXPECT_TRUE(first.IsNew);

    const auto again{ variants.Get(rig.GetDevice(), store, skinnedShader.Get(), 3) };
    EXPECT_EQ(again.Shader, first.Shader);
    EXPECT_FALSE(again.IsNew);

    const auto otherStep{ variants.Get(rig.GetDevice(), store, skinnedShader.Get(), 210) };
    EXPECT_NE(otherStep.Shader, nullptr);
    EXPECT_NE(otherStep.Shader, first.Shader);

    const auto noPalette{ variants.Get(rig.GetDevice(), store, plainShader.Get(), 3) };
    EXPECT_EQ(noPalette.Shader, nullptr);
    EXPECT_EQ(noPalette.Reason, InstanceFallback::PatchRefused);
    EXPECT_TRUE(noPalette.IsNew);
    EXPECT_FALSE(noPalette.Detail.empty());

    const auto unknown{ variants.Get(rig.GetDevice(), store, unknownShader.Get(), 3) };
    EXPECT_EQ(unknown.Shader, nullptr);
    EXPECT_EQ(unknown.Reason, InstanceFallback::NoBytecode);

    EXPECT_EQ(variants.Get(rig.GetDevice(), store, skinnedShader.Get(), 0).Reason, InstanceFallback::PatchRefused);
    EXPECT_EQ(variants.GetMade(), 2u);
    EXPECT_EQ(variants.GetRefused(), 3u);

    variants.Clear();
    EXPECT_EQ(variants.GetMade(), 0u);
    EXPECT_EQ(variants.GetRefused(), 0u);
}

TEST(DrawInstancingTests, GhostsBeyondTheBufferGoInSeveralBatchesAndEachReadsItsOwnPalette)
{
    const std::vector<std::byte> code{ Compile(k_SkinnedSource) };
    if (code.empty()) GTEST_SKIP() << "No d3dcompiler_47.dll.";
    Rig rig{};
    rig.m_OriginalCode = code;
    if (!rig.Create()) GTEST_SKIP() << "No software device.";

    constexpr std::uint32_t step{ 210 };
    constexpr std::uint32_t ghosts{ 45 };
    const auto patch{ PatchInstancing(code, k_Slot, step) };
    ASSERT_EQ(patch.Error, DxbcPatchError::None);

    // The loop of the emission: batches of ChooseInstanceBatch ghosts. The colour of each ghost is its number in the whole set, so the pixels say which palette each read.
    std::uint32_t done{ 0 };
    std::uint32_t batches{ 0 };
    while (done < ghosts)
    {
        const std::uint32_t batch{ ChooseInstanceBatch(step, ghosts - done) };
        ASSERT_GT(batch, 0u);
        auto part{ MakePalette(batch, step, false) };
        for (std::uint32_t i{ 0 }; i < batch; ++i) part[static_cast<std::size_t>(i) * step + 1][0] = static_cast<float>(done + i + 1) / static_cast<float>(ghosts);

        Row row{};
        ASSERT_TRUE(rig.Draw(patch.Bytes, batch, true, part, row));
        for (std::uint32_t i{ 0 }; i < batch; ++i) EXPECT_NEAR(row[i][0], static_cast<float>(done + i + 1) / static_cast<float>(ghosts), 1e-5f) << "ghost " << done + i;
        done += batch;
        ++batches;
    }
    EXPECT_EQ(batches, 3u);
}

TEST(DrawInstancingTests, TheShadersTheModCreatesItselfAreNotKeptNorCounted)
{
    ShaderBytecodeStore store{};
    int own{};
    int game{};
    {
        const Engine::Render::DrawCapture::State::OwnShaderCreation scope{};
        store.Add(&own, std::vector<std::byte>(10, std::byte{ 1 }));
    }
    store.Add(&game, std::vector<std::byte>(20, std::byte{ 2 }));

    EXPECT_FALSE(store.Contains(&own));
    EXPECT_TRUE(store.Contains(&game));
    EXPECT_EQ(store.GetCounts().Created, 1u);
    EXPECT_EQ(store.GetCounts().Stored, 1u);
}
