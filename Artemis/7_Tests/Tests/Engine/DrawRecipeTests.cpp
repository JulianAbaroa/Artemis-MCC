#include <gtest/gtest.h>

#include <d3d11_1.h>
#include <wrl/client.h>

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import std;

#pragma comment(lib, "d3d11.lib")

// RE-G2d.B: the shape of a segment and the shapes that can be emitted, the class of the slots of a recipe, which slots are copied and which stay live, the draws
// that are left out and why, the decision to emit once per shape and frame, the palette of a ghost, the caps, the stores and, on a software device, the reading
// of the state of a draw, the own copies, the binding of a recipe and the exact restore of what the emission changes.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::State::DrawCaptureStore;
    using Engine::Render::DrawCapture::State::DrawRecipeStore;
    using Engine::Render::DrawCapture::System::AnalyzeCapture;
    using Engine::Render::DrawCapture::System::BindRecipeDraw;
    using Engine::Render::DrawCapture::System::BuildMirrorPalette;
    using Engine::Render::DrawCapture::System::CanKeepRecipeBytes;
    using Engine::Render::DrawCapture::System::CanKeepRecipeDraw;
    using Engine::Render::DrawCapture::System::CaptureRecipeDraw;
    using Engine::Render::DrawCapture::System::ChooseConstantSource;
    using Engine::Render::DrawCapture::System::CloneOffset;
    using Engine::Render::DrawCapture::System::CollidesWithOutput;
    using Engine::Render::DrawCapture::System::DescribeMissingHooks;
    using Engine::Render::DrawCapture::System::ReadOutputResources;
    using Engine::Render::DrawCapture::System::CountLiveSlots;
    using Engine::Render::DrawCapture::System::DecideEmission;
    using Engine::Render::DrawCapture::System::DescribeRecipeExclusion;
    using Engine::Render::DrawCapture::System::DescribeRecipeState;
    using Engine::Render::DrawCapture::System::ExcludeRecipeDraw;
    using Engine::Render::DrawCapture::System::IsVertexBufferCopied;
    using Engine::Render::DrawCapture::System::MakeRecipeLive;
    using Engine::Render::DrawCapture::System::MaterializeRecipe;
    using Engine::Render::DrawCapture::System::PlanRecipe;
    using Engine::Render::DrawCapture::System::ReadDepthShape;
    using Engine::Render::DrawCapture::System::ReadTargetShape;
    using Engine::Render::DrawCapture::System::RestoreEmissionState;
    using Engine::Render::DrawCapture::System::SaveEmissionState;
    using Engine::Render::DrawCapture::System::SummarizeRecipeFrames;
    using Engine::Render::DrawCapture::Type::BoundTargets;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::EmitDecision;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::Recipe;
    using Engine::Render::DrawCapture::Type::RecipeCapture;
    using Engine::Render::DrawCapture::Type::RecipeDraw;
    using Engine::Render::DrawCapture::Type::RecipeExclusion;
    using Engine::Render::DrawCapture::Type::RecipeFrameCounts;
    using Engine::Render::DrawCapture::Type::RecipeLive;
    using Engine::Render::DrawCapture::Type::RecipePlan;
    using Engine::Render::DrawCapture::Type::RecipeShape;
    using Engine::Render::DrawCapture::Type::RecipeSource;
    using Engine::Render::DrawCapture::Type::RecipeState;
    using Engine::Render::DrawCapture::Type::SegmentShape;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::SlotClass;
    using Engine::Render::DrawCapture::Type::SlotClassKind;
    using Engine::Render::DrawCapture::Type::SlotKind;
    using Engine::Render::DrawCapture::Type::TargetSet;
    using Engine::Render::DrawCapture::Type::WriteState;

    using Engine::Render::DrawCapture::Type::k_NoPassMark;
    using Engine::Render::DrawCapture::Type::k_OMSetRenderTargetsAndUavsSlot;
    using Engine::Render::DrawCapture::Type::k_OMSetRenderTargetsSlot;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_CreateVertexShaderSlot;
    using Engine::Render::DrawCapture::Type::k_RSSetViewportsSlot;
    using Engine::Render::DrawCapture::Type::k_RecipeAllHooks;
    using Engine::Render::DrawCapture::Type::k_RecipeExclusionCount;
    using Engine::Render::DrawCapture::Type::k_RecipeHookTargetsAndUavs;
    using Engine::Render::DrawCapture::Type::k_RecipeHookViewports;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxCopyBytes;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxDraws;
    using Engine::Render::DrawCapture::Type::k_RecipeVertexCopyBytes;

    constexpr std::uint32_t k_Format{ 28 };

    // A draw into the target view with a 64x64 viewport. A draw of the target is indexed and has a palette in cb12.
    auto MakeDraw(std::uint64_t view, bool isTarget = false, std::uint32_t format = k_Format, std::uint32_t size = 64) -> DrawRecord
    {
        DrawRecord draw{ .IsDifference = isTarget };
        draw.Brief.Signature.Kind = DrawKind::DrawIndexed;
        draw.Targets[0] = { .Format = format, .Width = size, .Height = size, .View = view };
        draw.Depth = { .Format = 45, .Width = size, .Height = size, .View = 0xD0 };
        draw.ViewportCount = 1;
        draw.Viewport = { .Width = static_cast<float>(size), .Height = static_cast<float>(size), .MaxDepth = 1 };
        if (isTarget) draw.VertexConstants[12] = { .Buffer = 0x300, .ByteWidth = 96, .State = WriteState::Hashed, .Hash = 5 };
        return draw;
    }

    auto TargetRecords(const DrawCaptureResult& result) -> std::vector<DrawRecord>
    {
        std::vector<DrawRecord> records{};
        for (const DrawRecord& draw : result.FrameC)
        {
            if (draw.IsDifference) records.push_back(draw);
        }

        return records;
    }

    // Frame C: a big segment of the shape with 4 draws (2 of the target), another segment (the shadow of the object: other size, no pair in B) with 2 draws of the
    // target, and a small segment of the first shape with 1 draw of the target. Frame B has the shape once.
    auto MakeResult() -> DrawCaptureResult
    {
        DrawCaptureResult result{ .Target = 0x10005 };
        result.FrameC = { MakeDraw(0xA0), MakeDraw(0xA0), MakeDraw(0xA0, true), MakeDraw(0xA0, true),
            MakeDraw(0xE0, true, 10, 32), MakeDraw(0xE0, true, 10, 32),
            MakeDraw(0xA1, true) };
        result.FrameC[1].VertexConstants[1] = { .Buffer = 0x201, .ByteWidth = 64, .State = WriteState::Hashed, .Hash = 9 };
        for (DrawRecord& draw : result.FrameC) draw.VertexConstants[0] = { .Buffer = 0x100, .ByteWidth = 64, .State = WriteState::Hashed, .Hash = 7 };
        result.FrameC[2].VertexConstants[1] = { .Buffer = 0x202, .ByteWidth = 64, .State = WriteState::Hashed, .Hash = 1 };
        result.FrameC[3].VertexConstants[1] = { .Buffer = 0x202, .ByteWidth = 64, .State = WriteState::Hashed, .Hash = 1 };
        result.FrameC[6].VertexConstants[1] = { .Buffer = 0x202, .ByteWidth = 64, .State = WriteState::Hashed, .Hash = 1 };
        result.StateB = { MakeDraw(0xB0), MakeDraw(0xB0) };

        // The palette of each draw of the target has other bytes: class DRAW.
        for (std::size_t i{ 0 }; i < result.FrameC.size(); ++i)
        {
            if (result.FrameC[i].IsDifference) result.FrameC[i].VertexConstants[12].Hash = 3 + i;
        }

        return result;
    }

    // return: The slot of a virtual method, read from the thunk that MSVC makes for a pointer to it ("mov rax,[rcx]; jmp [rax+disp]").
    template <typename Method>
    auto VirtualSlot(Method method) -> std::optional<std::size_t>
    {
        static_assert(sizeof(Method) == sizeof(void*));
        const std::uint8_t* code{ nullptr };
        std::memcpy(&code, &method, sizeof(code));

        if (code[0] == 0xE9)
        {
            std::int32_t relative{};
            std::memcpy(&relative, code + 1, sizeof(relative));
            code += 5 + relative;
        }

        if (code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x01 || code[3] != 0xFF) return std::nullopt;
        if (code[4] == 0x20) return 0;
        if (code[4] == 0x60) return code[5] / 8;
        if (code[4] == 0xA0)
        {
            std::uint32_t displacement{};
            std::memcpy(&displacement, code + 5, sizeof(displacement));
            return displacement / 8;
        }

        return std::nullopt;
    }

    auto MakeDevice(ComPtr<ID3D11Device>& device, ComPtr<ID3D11DeviceContext>& context) -> bool
    {
        return SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()));
    }

    auto MakeBuffer(ID3D11Device* device, UINT bytes, UINT bindFlags, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) -> ComPtr<ID3D11Buffer>
    {
        ComPtr<ID3D11Buffer> buffer{};
        const D3D11_BUFFER_DESC desc{ .ByteWidth = bytes, .Usage = usage, .BindFlags = bindFlags, .CPUAccessFlags = usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : 0u };
        device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf());
        return buffer;
    }
}

TEST(DrawRecipeTests, TheSlotsOfTheHooksOfTheRecipeAreTheOnesOfTheInterface)
{
    const std::optional<std::size_t> targets{ VirtualSlot(&ID3D11DeviceContext::OMSetRenderTargets) };
    const std::optional<std::size_t> targetsAndUavs{ VirtualSlot(&ID3D11DeviceContext::OMSetRenderTargetsAndUnorderedAccessViews) };
    const std::optional<std::size_t> viewports{ VirtualSlot(&ID3D11DeviceContext::RSSetViewports) };
    if (!targets || !targetsAndUavs || !viewports) GTEST_SKIP() << "The thunk of a virtual method does not have the expected code.";

    EXPECT_EQ(*targets, k_OMSetRenderTargetsSlot);
    EXPECT_EQ(*targetsAndUavs, k_OMSetRenderTargetsAndUavsSlot);
    EXPECT_EQ(*viewports, k_RSSetViewportsSlot);
    std::cout << "[ vtable   ] OMSetRenderTargets " << *targets << ", OMSetRenderTargetsAndUnorderedAccessViews " << *targetsAndUavs << ", RSSetViewports " << *viewports << "\n";
}

TEST(DrawRecipeTests, TheSlotOfTheHookOfCreateVertexShaderIsTheOneOfTheInterface)
{
    const std::optional<std::size_t> createVertexShader{ VirtualSlot(&ID3D11Device::CreateVertexShader) };
    if (!createVertexShader) GTEST_SKIP() << "The thunk of a virtual method does not have the expected code.";

    EXPECT_EQ(*createVertexShader, k_CreateVertexShaderSlot);
    std::cout << "[ vtable   ] ID3D11Device::CreateVertexShader " << *createVertexShader << "\n";
}

TEST(DrawRecipeTests, TheShapeIsFormatsAndSizesAndViewportAndOnlyAShapeWithAPairInBCanBeEmitted)
{
    DrawCaptureResult result{ MakeResult() };
    AnalyzeCapture(result);
    std::vector<DrawRecord> records{ TargetRecords(result) };
    ASSERT_EQ(records.size(), 5u);

    const RecipePlan plan{ PlanRecipe(records, result.Analysis) };

    // Only the shape of the big segment has a pair in B: the pointers of the small segment differ and the shape is the same, so its draw goes in the same shape.
    ASSERT_EQ(plan.Shapes.size(), 1u);
    EXPECT_EQ(plan.Shapes[0].Shape.Targets[0].Format, k_Format);
    EXPECT_EQ(plan.Shapes[0].Shape.Targets[0].Width, 64u);
    EXPECT_EQ(plan.Shapes[0].Shape.Viewport.Width, 64.0f);
    EXPECT_EQ(plan.Shapes[0].Draws, 3u);

    // The shadow of the object (other format and size) has no pair: its two draws are left out and counted by shape.
    ASSERT_EQ(plan.Draws.size(), 5u);
    EXPECT_EQ(plan.Draws[0].Exclusion, RecipeExclusion::None);
    EXPECT_EQ(plan.Draws[2].Exclusion, RecipeExclusion::NotEmittableShape);
    EXPECT_EQ(plan.Draws[3].Exclusion, RecipeExclusion::NotEmittableShape);
    EXPECT_EQ(plan.Draws[4].Exclusion, RecipeExclusion::None);
    EXPECT_EQ(plan.Draws[4].Shape, 0);
    EXPECT_EQ(plan.Excluded[static_cast<std::size_t>(RecipeExclusion::NotEmittableShape)], 2u);
    ASSERT_EQ(plan.OutOfShape.size(), 1u);
    EXPECT_EQ(plan.OutOfShape[0].Draws, 2u);
    EXPECT_EQ(plan.OutOfShape[0].Shape.Targets[0].Format, 10u);
}

TEST(DrawRecipeTests, TheClassesOfTheSlotsComeFromTheLargestSegmentOfTheShape)
{
    DrawCaptureResult result{ MakeResult() };
    AnalyzeCapture(result);
    const std::vector<DrawRecord> records{ TargetRecords(result) };
    const RecipePlan plan{ PlanRecipe(records, result.Analysis) };
    ASSERT_EQ(plan.Shapes.size(), 1u);

    // The big segment is the first of C (4 draws), not the small one (1 draw).
    EXPECT_EQ(plan.Shapes[0].Largest, 0);
    ASSERT_FALSE(plan.Shapes[0].Classes.empty());

    const RecipeLive live{ MakeRecipeLive(plan.Shapes[0].Classes) };

    // cb0 is the same in the big segment (GLOBAL: live), cb1 has other values per object (OBJECT: from the recipe) and cb12 is not live.
    EXPECT_TRUE(live.VertexConstants[0]);
    EXPECT_FALSE(live.VertexConstants[1]);
    EXPECT_FALSE(live.VertexConstants[12]);
    EXPECT_GE(CountLiveSlots(live), 1u);
}

TEST(DrawRecipeTests, OnlyTheGlobalSlotsAreLiveAndTheOthersAreBoundFromTheRecipe)
{
    const std::vector<SlotClass> classes{
        { .Slot = { .Kind = SlotKind::VertexConstant, .Index = 0 }, .Kind = SlotClassKind::Global },
        { .Slot = { .Kind = SlotKind::VertexConstant, .Index = 1 }, .Kind = SlotClassKind::Object },
        { .Slot = { .Kind = SlotKind::VertexConstant, .Index = 2 }, .Kind = SlotClassKind::Draw },
        { .Slot = { .Kind = SlotKind::PixelResource, .Index = 3 }, .Kind = SlotClassKind::Global },
        { .Slot = { .Kind = SlotKind::PixelSampler, .Index = 1 }, .Kind = SlotClassKind::Absent },
        { .Slot = { .Kind = SlotKind::VertexBuffer, .Index = 0 }, .Kind = SlotClassKind::Global },
        { .Slot = { .Kind = SlotKind::BlendState, .Index = 0 }, .Kind = SlotClassKind::Global },
        { .Slot = { .Kind = SlotKind::VertexShader, .Index = 0 }, .Kind = SlotClassKind::Object } };

    const RecipeLive live{ MakeRecipeLive(classes) };
    EXPECT_TRUE(live.VertexConstants[0]);
    EXPECT_FALSE(live.VertexConstants[1]);
    EXPECT_FALSE(live.VertexConstants[2]);
    EXPECT_TRUE(live.PixelResources[3]);
    EXPECT_FALSE(live.PixelSamplers[1]);
    EXPECT_TRUE(live.VertexBuffers[0]);
    EXPECT_TRUE(live.IsBlendState);
    EXPECT_FALSE(live.IsVertexShader);
    EXPECT_EQ(CountLiveSlots(live), 4u);
    EXPECT_EQ(CountLiveSlots(MakeRecipeLive({})), 0u);

    // Which constant buffers are copied, referenced or written by the emitter.
    const auto binding = [](std::uint64_t buffer, WriteState state) { return Engine::Render::DrawCapture::Type::ConstantBufferBinding{ .Buffer = buffer, .ByteWidth = 64, .State = state }; };
    EXPECT_EQ(ChooseConstantSource(binding(1, WriteState::Hashed), true, false), RecipeSource::Live);
    EXPECT_EQ(ChooseConstantSource(binding(1, WriteState::Hashed), false, true), RecipeSource::Palette);
    EXPECT_EQ(ChooseConstantSource(binding(1, WriteState::Static), false, false), RecipeSource::Engine);
    EXPECT_EQ(ChooseConstantSource(binding(1, WriteState::Hashed), false, false), RecipeSource::Copy);
    EXPECT_EQ(ChooseConstantSource(binding(1, WriteState::Partial), false, false), RecipeSource::GpuCopy);
    EXPECT_EQ(ChooseConstantSource(binding(0, WriteState::Hashed), false, false), RecipeSource::Empty);

    // The vertex buffers from slot 1 of class OBJECT are copied, the one of slot 0 or of another class is not.
    RecipeShape shape{};
    shape.Classes = { { .Slot = { .Kind = SlotKind::VertexBuffer, .Index = 0 }, .Kind = SlotClassKind::Object },
        { .Slot = { .Kind = SlotKind::VertexBuffer, .Index = 1 }, .Kind = SlotClassKind::Object },
        { .Slot = { .Kind = SlotKind::VertexBuffer, .Index = 2 }, .Kind = SlotClassKind::Global } };
    EXPECT_FALSE(IsVertexBufferCopied(shape, 0));
    EXPECT_TRUE(IsVertexBufferCopied(shape, 1));
    EXPECT_FALSE(IsVertexBufferCopied(shape, 2));
    EXPECT_FALSE(IsVertexBufferCopied(shape, 3));
}

TEST(DrawRecipeTests, ADrawIsLeftOutForTheFirstReasonThatAppliesAndCountedByIt)
{
    DrawRecord draw{ MakeDraw(0xA0, true) };
    EXPECT_EQ(ExcludeRecipeDraw(draw), RecipeExclusion::None);

    draw.GeometryShader = 0x11;
    draw.Brief.Signature.Kind = DrawKind::Draw;
    EXPECT_EQ(ExcludeRecipeDraw(draw), RecipeExclusion::OtherShader);

    draw.GeometryShader = 0;
    draw.DomainShader = 0x12;
    EXPECT_EQ(ExcludeRecipeDraw(draw), RecipeExclusion::OtherShader);

    // P8: a plain Draw is kept (the flag cloth), an instanced one that is not indexed is not.
    draw.DomainShader = 0;
    EXPECT_EQ(ExcludeRecipeDraw(draw), RecipeExclusion::None);

    draw.Brief.Signature.Kind = DrawKind::DrawInstanced;
    EXPECT_EQ(ExcludeRecipeDraw(draw), RecipeExclusion::NotIndexed);

    draw.Brief.Signature.Kind = DrawKind::DrawIndexedInstanced;
    EXPECT_EQ(ExcludeRecipeDraw(draw), RecipeExclusion::None);

    draw.VertexConstants[12] = {};
    EXPECT_EQ(ExcludeRecipeDraw(draw), RecipeExclusion::NoPalette);

    // The plan counts them: one draw with a geometry shader, one not indexed and one good.
    DrawCaptureResult result{ MakeResult() };
    result.FrameC[2].GeometryShader = 0x11;
    result.FrameC[3].Brief.Signature.Kind = DrawKind::DrawInstanced;
    AnalyzeCapture(result);
    const std::vector<DrawRecord> records{ TargetRecords(result) };
    const RecipePlan plan{ PlanRecipe(records, result.Analysis) };
    EXPECT_EQ(plan.Excluded[static_cast<std::size_t>(RecipeExclusion::OtherShader)], 1u);
    EXPECT_EQ(plan.Excluded[static_cast<std::size_t>(RecipeExclusion::NotIndexed)], 1u);
    EXPECT_EQ(plan.Shapes[0].Draws, 1u);
}

TEST(DrawRecipeTests, TheRecipeHasACapOfDrawsAndOfBytes)
{
    EXPECT_TRUE(CanKeepRecipeDraw(0));
    EXPECT_TRUE(CanKeepRecipeDraw(k_RecipeMaxDraws - 1));
    EXPECT_FALSE(CanKeepRecipeDraw(k_RecipeMaxDraws));

    EXPECT_TRUE(CanKeepRecipeBytes(0, k_RecipeMaxCopyBytes));
    EXPECT_FALSE(CanKeepRecipeBytes(0, k_RecipeMaxCopyBytes + 1));
    EXPECT_TRUE(CanKeepRecipeBytes(k_RecipeMaxCopyBytes - 64, 64));
    EXPECT_FALSE(CanKeepRecipeBytes(k_RecipeMaxCopyBytes - 64, 65));
    EXPECT_FALSE(CanKeepRecipeBytes(k_RecipeMaxCopyBytes + 1, 0));

    // 1030 draws of the target in one segment: the last six do not enter.
    DrawCaptureResult result{ .Target = 1 };
    for (std::size_t i{ 0 }; i < k_RecipeMaxDraws + 6; ++i) result.FrameC.push_back(MakeDraw(0xA0, true));
    result.StateB = { MakeDraw(0xB0) };
    AnalyzeCapture(result);
    const RecipePlan plan{ PlanRecipe(result.FrameC, result.Analysis) };
    ASSERT_EQ(plan.Shapes.size(), 1u);
    EXPECT_EQ(plan.Shapes[0].Draws, k_RecipeMaxDraws);
    EXPECT_EQ(plan.Excluded[static_cast<std::size_t>(RecipeExclusion::TooManyDraws)], 6u);
}

TEST(DrawRecipeTests, ItEmitsOncePerShapeAndFrameAtTheFirstDrawOfAnEpoch)
{
    SegmentShape gbuffer{};
    gbuffer.Targets[0] = { .Format = 28, .Width = 64, .Height = 64 };
    SegmentShape opaque{};
    opaque.Targets[0] = { .Format = 10, .Width = 64, .Height = 64 };
    SegmentShape other{};
    other.Targets[0] = { .Format = 2, .Width = 8, .Height = 8 };
    const std::vector<SegmentShape> shapes{ gbuffer, opaque };

    EXPECT_EQ(DecideEmission({}, gbuffer, true, 0).Decision, EmitDecision::NoRecipe);

    // Draws of the same epoch do not decide again, a shape that is not of the recipe is not emitted.
    EXPECT_EQ(DecideEmission(shapes, gbuffer, false, 0).Decision, EmitDecision::SameEpoch);
    EXPECT_EQ(DecideEmission(shapes, other, true, 0).Decision, EmitDecision::NotRecipeShape);

    // The first epoch of the shape emits and gives its index, the next epoch of the same shape in the frame does not, and the other shape still does.
    const auto first{ DecideEmission(shapes, opaque, true, 0) };
    EXPECT_EQ(first.Decision, EmitDecision::Emit);
    EXPECT_EQ(first.Shape, 1u);
    EXPECT_EQ(DecideEmission(shapes, opaque, true, 1u << 1).Decision, EmitDecision::AlreadyEmitted);
    EXPECT_EQ(DecideEmission(shapes, gbuffer, true, 1u << 1).Decision, EmitDecision::Emit);

    // A new frame starts with the mask empty, so the shape emits again.
    EXPECT_EQ(DecideEmission(shapes, opaque, true, 0).Decision, EmitDecision::Emit);

    // The viewport is part of the shape.
    SegmentShape narrow{ gbuffer };
    narrow.Viewport.Width = 32;
    EXPECT_EQ(DecideEmission(shapes, narrow, true, 0).Decision, EmitDecision::NotRecipeShape);
}

TEST(DrawRecipeTests, ThePaletteOfAGhostIsTheSkinsOfTheListMovedByTheOffsetTimesItsNumber)
{
    // Two skins, the list takes the second then the first, and the third matrix of the shadow is padding that is kept.
    std::vector<SkinMatrix> skins(2);
    skins[0].Values = { 1, 0, 0, 5, 0, 1, 0, 6, 0, 0, 1, 7 };
    skins[1].Values = { 1, 0, 0, 8, 0, 1, 0, 9, 0, 0, 1, 10 };
    const PaletteList list{ .Mesh = 0, .Nodes = { 1, 0 } };

    std::vector<std::byte> shadow(144, std::byte{ 0xAB });
    std::vector<std::byte> output(144, std::byte{ 0 });
    const Vec3 step{ .X = 2.0f, .Y = 0.0f, .Z = 0.5f };

    ASSERT_TRUE(BuildMirrorPalette(skins, list, CloneOffset(step, 3), shadow, output));

    std::array<float, 12> first{};
    std::array<float, 12> second{};
    std::memcpy(first.data(), output.data(), 48);
    std::memcpy(second.data(), output.data() + 48, 48);
    EXPECT_FLOAT_EQ(first[3], 8.0f + 6.0f);
    EXPECT_FLOAT_EQ(first[7], 9.0f);
    EXPECT_FLOAT_EQ(first[11], 10.0f + 1.5f);
    EXPECT_FLOAT_EQ(second[3], 5.0f + 6.0f);
    EXPECT_EQ(output[96], std::byte{ 0xAB });

    // A list that does not fit the skins builds nothing.
    EXPECT_FALSE(BuildMirrorPalette(skins, PaletteList{ .Mesh = 0, .Nodes = { 0, 1, 2 } }, CloneOffset(step, 1), shadow, output));
}

TEST(DrawRecipeTests, TheStatusAveragesTheFramesAndTheNamesAreKnown)
{
    std::vector<RecipeFrameCounts> frames{ { .Emissions = 2, .Draws = 40, .SkippedDraws = 2, .NoSet = 0, .Microseconds = 100.0 },
        { .Emissions = 4, .Draws = 80, .SkippedDraws = 0, .NoSet = 2, .Microseconds = 300.0 } };
    DrawRecipeStatus base{};
    base.State = RecipeState::Emitting;
    const DrawRecipeStatus status{ SummarizeRecipeFrames(frames, base) };
    EXPECT_FLOAT_EQ(status.EmissionsPerFrame, 3.0f);
    EXPECT_FLOAT_EQ(status.DrawsPerFrame, 60.0f);
    EXPECT_FLOAT_EQ(status.SkippedPerFrame, 1.0f);
    EXPECT_FLOAT_EQ(status.NoSetPerFrame, 1.0f);
    EXPECT_FLOAT_EQ(status.MicrosecondsPerFrame, 200.0f);
    EXPECT_NEAR(status.MicrosecondsPerDraw, 400.0f / 120.0f, 1e-4f);
    EXPECT_EQ(status.State, RecipeState::Emitting);
    EXPECT_FLOAT_EQ(SummarizeRecipeFrames({}, base).DrawsPerFrame, 0.0f);

    for (std::size_t i{ 0 }; i < k_RecipeExclusionCount; ++i) EXPECT_NE(DescribeRecipeExclusion(static_cast<RecipeExclusion>(i)), "?");
    EXPECT_EQ(DescribeRecipeState(RecipeState::Emitting), "emitting");
    EXPECT_EQ(DescribeRecipeState(RecipeState::NoRecipe), "on, no recipe");
}

TEST(DrawRecipeTests, TheStoreKeepsTheGhostCountClampedAndTheOffset)
{
    DrawRecipeStore store{};
    EXPECT_EQ(store.GetCount(), 1u);
    EXPECT_FLOAT_EQ(store.GetOffset().X, 1.0f);
    EXPECT_FLOAT_EQ(store.GetOffset().Y, 0.0f);

    store.SetCount(500);
    store.SetOffset(Vec3{ .X = 0.5f, .Y = 2.0f, .Z = -1.0f });
    EXPECT_EQ(store.GetCount(), 256u);
    store.SetCount(0);
    EXPECT_EQ(store.GetCount(), 1u);
    EXPECT_FLOAT_EQ(store.GetOffset().Y, 2.0f);
    EXPECT_FLOAT_EQ(store.GetOffset().Z, -1.0f);
}

TEST(DrawRecipeTests, TheStoresKeepTheRequestsAndHandOverTheCaptureOnce)
{
    DrawRecipeStore store{};
    EXPECT_FALSE(store.IsEmitting());
    EXPECT_FALSE(store.IsHideTarget());
    store.SetEmitting(true);
    store.SetHideTarget(true);
    EXPECT_TRUE(store.IsEmitting());
    EXPECT_TRUE(store.IsHideTarget());
    store.PublishStatus(DrawRecipeStatus{ .State = RecipeState::NoRecipe, .Draws = 3 });
    EXPECT_EQ(store.GetStatus().Draws, 3u);

    DrawCaptureStore capture{};
    EXPECT_FALSE(capture.TakeRecipeRequested());
    capture.RequestRecipe(0x10005);
    EXPECT_EQ(capture.TakeRequest(), 0x10005u);
    EXPECT_TRUE(capture.TakeRecipeRequested());
    EXPECT_FALSE(capture.TakeRecipeRequested());

    // A plain request is not a recipe, even after one that nobody took.
    capture.RequestRecipe(0x10005);
    capture.Request(0x10006);
    EXPECT_EQ(capture.TakeRequest(), 0x10006u);
    EXPECT_FALSE(capture.TakeRecipeRequested());

    // P6: a flag to add to the recipe is a recipe capture that says so, and a later recipe of a bot is not an addition.
    EXPECT_FALSE(capture.TakeAdditionRequested());
    capture.RequestRecipeAddition(0x10007);
    EXPECT_EQ(capture.TakeRequest(), 0x10007u);
    EXPECT_TRUE(capture.TakeRecipeRequested());
    EXPECT_TRUE(capture.TakeAdditionRequested());
    EXPECT_FALSE(capture.TakeAdditionRequested());
    capture.RequestRecipeAddition(0x10007);
    capture.RequestRecipe(0x10005);
    EXPECT_EQ(capture.TakeRequest(), 0x10005u);
    EXPECT_TRUE(capture.TakeRecipeRequested());
    EXPECT_FALSE(capture.TakeAdditionRequested());

    EXPECT_FALSE(capture.TakeRecipeCapture().has_value());
    capture.PutRecipeCapture(RecipeCapture{ .Target = 7 });
    const auto taken{ capture.TakeRecipeCapture() };
    ASSERT_TRUE(taken.has_value());
    EXPECT_EQ(taken->Target, 7u);
    EXPECT_FALSE(capture.TakeRecipeCapture().has_value());
}

TEST(DrawRecipeTests, TheShapeOfAViewIsTheSameTheHooksAndTheReaderGive)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (!MakeDevice(device, context)) GTEST_SKIP() << "No software D3D11 device.";

    ComPtr<ID3D11Texture2D> texture{};
    const D3D11_TEXTURE2D_DESC colorDesc{ .Width = 16, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET };
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&colorDesc, nullptr, texture.GetAddressOf())));
    ComPtr<ID3D11RenderTargetView> target{};
    ASSERT_TRUE(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf())));

    ComPtr<ID3D11Texture2D> depthTexture{};
    const D3D11_TEXTURE2D_DESC depthDesc{ .Width = 16, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL };
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&depthDesc, nullptr, depthTexture.GetAddressOf())));
    ComPtr<ID3D11DepthStencilView> depth{};
    ASSERT_TRUE(SUCCEEDED(device->CreateDepthStencilView(depthTexture.Get(), nullptr, depth.GetAddressOf())));

    const auto targetShape{ ReadTargetShape(target.Get()) };
    EXPECT_EQ(targetShape.Format, static_cast<std::uint32_t>(DXGI_FORMAT_R8G8B8A8_UNORM));
    EXPECT_EQ(targetShape.Width, 16u);
    EXPECT_EQ(targetShape.Height, 8u);
    const auto depthShape{ ReadDepthShape(depth.Get()) };
    EXPECT_EQ(depthShape.Format, static_cast<std::uint32_t>(DXGI_FORMAT_D32_FLOAT));
    EXPECT_EQ(depthShape.Width, 16u);
    EXPECT_EQ(ReadTargetShape(nullptr).Format, 0u);
    EXPECT_EQ(ReadDepthShape(nullptr).Format, 0u);
}

TEST(DrawRecipeTests, TheStateOfADrawIsKeptWithOwnCopiesAndTheEmissionPutsEverythingBackExactly)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (!MakeDevice(device, context)) GTEST_SKIP() << "No software D3D11 device.";

    const ComPtr<ID3D11Buffer> global{ MakeBuffer(device.Get(), 64, D3D11_BIND_CONSTANT_BUFFER) };
    const ComPtr<ID3D11Buffer> partial{ MakeBuffer(device.Get(), 64, D3D11_BIND_CONSTANT_BUFFER) };
    const ComPtr<ID3D11Buffer> palette{ MakeBuffer(device.Get(), 96, D3D11_BIND_CONSTANT_BUFFER) };
    const ComPtr<ID3D11Buffer> vertices0{ MakeBuffer(device.Get(), 256, D3D11_BIND_VERTEX_BUFFER) };
    const ComPtr<ID3D11Buffer> vertices1{ MakeBuffer(device.Get(), 8192, D3D11_BIND_VERTEX_BUFFER) };
    const ComPtr<ID3D11Buffer> indices{ MakeBuffer(device.Get(), 64, D3D11_BIND_INDEX_BUFFER) };
    ASSERT_TRUE(global && partial && palette && vertices0 && vertices1 && indices);

    ComPtr<ID3D11SamplerState> sampler{};
    const D3D11_SAMPLER_DESC samplerDesc{ .Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX };
    ASSERT_TRUE(SUCCEEDED(device->CreateSamplerState(&samplerDesc, sampler.GetAddressOf())));
    ComPtr<ID3D11BlendState> blend{};
    const D3D11_BLEND_DESC blendDesc{ .RenderTarget = { { .BlendEnable = FALSE, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL } } };
    ASSERT_TRUE(SUCCEEDED(device->CreateBlendState(&blendDesc, blend.GetAddressOf())));

    ID3D11Buffer* constants[]{ global.Get(), partial.Get() };
    context->VSSetConstantBuffers(0, 2, constants);
    ID3D11Buffer* paletteBuffer{ palette.Get() };
    context->VSSetConstantBuffers(k_PaletteSlot, 1, &paletteBuffer);
    ID3D11Buffer* vertexBuffers[]{ vertices0.Get(), vertices1.Get() };
    const UINT strides[]{ 16, 32 };
    const UINT offsets[]{ 0, 64 };
    context->IASetVertexBuffers(0, 2, vertexBuffers, strides, offsets);
    context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 8);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11SamplerState* samplerState{ sampler.Get() };
    context->PSSetSamplers(2, 1, &samplerState);
    const std::array<float, 4> factor{ 0.25f, 0.5f, 0.75f, 1.0f };
    context->OMSetBlendState(blend.Get(), factor.data(), 0xFFFF00FF);
    context->OMSetDepthStencilState(nullptr, 7);

    DrawRecord record{ MakeDraw(0xA0, true) };
    record.VertexConstants[0] = { .Buffer = reinterpret_cast<std::uintptr_t>(global.Get()), .ByteWidth = 64, .State = WriteState::Static };
    record.VertexConstants[1] = { .Buffer = reinterpret_cast<std::uintptr_t>(partial.Get()), .ByteWidth = 64, .State = WriteState::Partial };
    record.VertexConstants[12] = { .Buffer = reinterpret_cast<std::uintptr_t>(palette.Get()), .ByteWidth = 96, .State = WriteState::Hashed, .Hash = 3 };

    const RecipeDraw draw{ CaptureRecipeDraw(context.Get(), nullptr, DrawArguments{ .Kind = DrawKind::DrawIndexed, .Count = 6, .Start = 2, .BaseVertex = -1 }, record) };
    EXPECT_EQ(draw.Arguments.Count, 6u);
    EXPECT_EQ(draw.Arguments.BaseVertex, -1);
    EXPECT_EQ(draw.Topology, static_cast<std::uint32_t>(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP));
    EXPECT_EQ(draw.VertexConstants[0].Get(), global.Get());
    EXPECT_EQ(draw.VertexConstants[1].Get(), partial.Get());
    EXPECT_EQ(draw.VertexConstants[12].Get(), palette.Get());
    EXPECT_EQ(draw.VertexBuffers[1].Get(), vertices1.Get());
    EXPECT_EQ(draw.Strides[1], 32u);
    EXPECT_EQ(draw.Offsets[1], 64u);
    EXPECT_EQ(draw.IndexBuffer.Get(), indices.Get());
    EXPECT_EQ(draw.IndexOffset, 8u);
    EXPECT_EQ(draw.PixelSamplers[2].Get(), sampler.Get());
    EXPECT_EQ(draw.Blend.Get(), blend.Get());
    EXPECT_EQ(draw.SampleMask, 0xFFFF00FFu);
    EXPECT_EQ(draw.StencilRef, 7u);

    // Own copies on the GPU: the partial constant buffer (64 bytes) and the vertex buffer of slot 1 from its offset (4096 bytes of the 8192 - 64 left), not slot 0 and
    // not the constant buffer that was never written or the palette.
    ASSERT_TRUE(draw.OwnVertex[1] != nullptr);
    EXPECT_NE(draw.OwnVertex[1].Get(), partial.Get());
    EXPECT_TRUE(draw.OwnVertex[0] == nullptr);
    EXPECT_TRUE(draw.OwnVertex[12] == nullptr);
    ASSERT_TRUE(draw.VertexCopies[1] != nullptr);
    EXPECT_TRUE(draw.VertexCopies[0] == nullptr);
    D3D11_BUFFER_DESC copyDesc{};
    draw.VertexCopies[1]->GetDesc(&copyDesc);
    EXPECT_EQ(copyDesc.ByteWidth, k_RecipeVertexCopyBytes);
    EXPECT_EQ(draw.CopyBytes, 64u + k_RecipeVertexCopyBytes);

    // The emission saves what is bound, changes it and puts it back: every slot, the ranges, the offsets, the topology, the states and the predicate.
    {
        const auto saved{ SaveEmissionState(context.Get(), nullptr) };
        ID3D11Buffer* none[]{ nullptr, nullptr };
        context->VSSetConstantBuffers(0, 2, none);
        context->VSSetConstantBuffers(k_PaletteSlot, 1, none);
        context->IASetVertexBuffers(0, 2, none, strides, strides);
        context->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        ID3D11SamplerState* noSampler{ nullptr };
        context->PSSetSamplers(2, 1, &noSampler);
        context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        context->OMSetDepthStencilState(nullptr, 0);
        RestoreEmissionState(context.Get(), nullptr, saved);
    }

    ID3D11Buffer* readConstants[2]{};
    context->VSGetConstantBuffers(0, 2, readConstants);
    EXPECT_EQ(readConstants[0], global.Get());
    EXPECT_EQ(readConstants[1], partial.Get());
    for (ID3D11Buffer* buffer : readConstants) if (buffer != nullptr) buffer->Release();

    ComPtr<ID3D11Buffer> readPalette{};
    context->VSGetConstantBuffers(k_PaletteSlot, 1, readPalette.GetAddressOf());
    EXPECT_EQ(readPalette.Get(), palette.Get());

    ID3D11Buffer* readVertices[2]{};
    UINT readStrides[2]{};
    UINT readOffsets[2]{};
    context->IAGetVertexBuffers(0, 2, readVertices, readStrides, readOffsets);
    EXPECT_EQ(readVertices[0], vertices0.Get());
    EXPECT_EQ(readVertices[1], vertices1.Get());
    EXPECT_EQ(readStrides[1], 32u);
    EXPECT_EQ(readOffsets[1], 64u);
    for (ID3D11Buffer* buffer : readVertices) if (buffer != nullptr) buffer->Release();

    ComPtr<ID3D11Buffer> readIndices{};
    DXGI_FORMAT indexFormat{};
    UINT indexOffset{};
    context->IAGetIndexBuffer(readIndices.GetAddressOf(), &indexFormat, &indexOffset);
    EXPECT_EQ(readIndices.Get(), indices.Get());
    EXPECT_EQ(indexFormat, DXGI_FORMAT_R16_UINT);
    EXPECT_EQ(indexOffset, 8u);

    D3D11_PRIMITIVE_TOPOLOGY topology{};
    context->IAGetPrimitiveTopology(&topology);
    EXPECT_EQ(topology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

    ComPtr<ID3D11SamplerState> readSampler{};
    context->PSGetSamplers(2, 1, readSampler.GetAddressOf());
    EXPECT_EQ(readSampler.Get(), sampler.Get());

    ComPtr<ID3D11BlendState> readBlend{};
    std::array<float, 4> readFactor{};
    UINT readMask{};
    context->OMGetBlendState(readBlend.GetAddressOf(), readFactor.data(), &readMask);
    EXPECT_EQ(readBlend.Get(), blend.Get());
    EXPECT_EQ(readFactor, factor);
    EXPECT_EQ(readMask, 0xFFFF00FFu);

    ComPtr<ID3D11DepthStencilState> readDepth{};
    UINT readRef{};
    context->OMGetDepthStencilState(readDepth.GetAddressOf(), &readRef);
    EXPECT_EQ(readRef, 7u);

    // Binding a recipe leaves the live slots and the palette as the anchor had them and binds the rest.
    const ComPtr<ID3D11Buffer> anchor{ MakeBuffer(device.Get(), 64, D3D11_BIND_CONSTANT_BUFFER) };
    const ComPtr<ID3D11Buffer> anchorPalette{ MakeBuffer(device.Get(), 96, D3D11_BIND_CONSTANT_BUFFER) };
    ID3D11Buffer* anchorBuffer{ anchor.Get() };
    ID3D11Buffer* anchorPaletteBuffer{ anchorPalette.Get() };
    ID3D11Buffer* clear[]{ nullptr, nullptr };
    context->VSSetConstantBuffers(0, 2, clear);
    context->VSSetConstantBuffers(0, 1, &anchorBuffer);
    context->VSSetConstantBuffers(k_PaletteSlot, 1, &anchorPaletteBuffer);

    RecipeLive live{};
    live.VertexConstants[0] = true;
    BindRecipeDraw(context.Get(), nullptr, draw, live);

    ID3D11Buffer* bound[2]{};
    context->VSGetConstantBuffers(0, 2, bound);
    EXPECT_EQ(bound[0], anchor.Get());
    EXPECT_EQ(bound[1], draw.VertexConstants[1].Get());
    for (ID3D11Buffer* buffer : bound) if (buffer != nullptr) buffer->Release();

    ComPtr<ID3D11Buffer> boundPalette{};
    context->VSGetConstantBuffers(k_PaletteSlot, 1, boundPalette.GetAddressOf());
    EXPECT_EQ(boundPalette.Get(), anchorPalette.Get());
}

TEST(DrawRecipeTests, WithNoObjectInTheSetTheDrawsAreLeftOutByTheirReasonAndNothingIsKept)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (!MakeDevice(device, context)) GTEST_SKIP() << "No software D3D11 device.";

    DrawCaptureResult result{ MakeResult() };
    AnalyzeCapture(result);
    RecipeCapture capture{ .Target = result.Target, .Records = TargetRecords(result), .Analysis = result.Analysis };
    capture.Draws.resize(capture.Records.size());

    // The shadow bytes of the palette of the first draw of the target exist (hash 5), the others have none.
    capture.Copies[{ 0x300, 5 }] = std::vector<std::uint8_t>(96, 0);

    const TargetSet set{};
    const Recipe recipe{ MaterializeRecipe(device.Get(), set, std::move(capture)) };

    // One shape with no draws: without objects the palette matches no list, and a palette with no shadow bytes cannot be matched at all.
    ASSERT_EQ(recipe.Shapes.size(), 1u);
    EXPECT_TRUE(recipe.Shapes[0].Draws.empty());
    EXPECT_EQ(recipe.Excluded[static_cast<std::size_t>(RecipeExclusion::NoMatch)], 1u);
    EXPECT_EQ(recipe.Excluded[static_cast<std::size_t>(RecipeExclusion::NoCopy)], 2u);
    EXPECT_EQ(recipe.Excluded[static_cast<std::size_t>(RecipeExclusion::NotEmittableShape)], 2u);
    EXPECT_EQ(recipe.CopyBytes, 0u);
    ASSERT_EQ(recipe.OutOfShape.size(), 1u);
    EXPECT_EQ(recipe.OutOfShape[0].Draws, 2u);
}

TEST(DrawRecipeTests, AViewThatReadsABoundTargetCollidesAndNothingCollidesWithNothing)
{
    const std::vector<std::uint64_t> outputs{ 0x10, 0x20 };
    EXPECT_TRUE(CollidesWithOutput(0x20, outputs));
    EXPECT_FALSE(CollidesWithOutput(0x30, outputs));
    EXPECT_FALSE(CollidesWithOutput(0, outputs));
    EXPECT_FALSE(CollidesWithOutput(0x10, {}));
}

TEST(DrawRecipeTests, TheHooksThatAreMissingAreNamedAndTheStoreStartsWithAllOfThemMissing)
{
    EXPECT_EQ(DescribeMissingHooks(0), "");
    EXPECT_EQ(DescribeMissingHooks(k_RecipeHookViewports), "RSSetViewports");
    EXPECT_EQ(DescribeMissingHooks(k_RecipeHookTargetsAndUavs | k_RecipeHookViewports), "OMSetRenderTargetsAndUnorderedAccessViews, RSSetViewports");
    EXPECT_NE(DescribeMissingHooks(k_RecipeAllHooks).find("OMSetRenderTargets,"), std::string::npos);

    DrawRecipeStore store{};
    EXPECT_EQ(store.GetMissingHooks(), k_RecipeAllHooks);
    store.SetMissingHooks(0);
    EXPECT_EQ(store.GetMissingHooks(), 0u);

    const std::vector<RecipeFrameCounts> frames{ { .SrvHazards = 2 }, { .SrvHazards = 4 } };
    EXPECT_FLOAT_EQ(SummarizeRecipeFrames(frames, DrawRecipeStatus{}).SrvHazardsPerFrame, 3.0f);
}

TEST(DrawRecipeTests, ARecipeViewOfTheBoundTargetIsBoundAsNullAndTheTargetStaysBound)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (!MakeDevice(device, context)) GTEST_SKIP() << "No software D3D11 device.";

    ComPtr<ID3D11Texture2D> texture{};
    const D3D11_TEXTURE2D_DESC desc{ .Width = 16, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE };
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())));
    ComPtr<ID3D11Texture2D> other{};
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, other.GetAddressOf())));
    ComPtr<ID3D11RenderTargetView> target{};
    ASSERT_TRUE(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf())));
    ComPtr<ID3D11ShaderResourceView> collides{};
    ComPtr<ID3D11ShaderResourceView> harmless{};
    ASSERT_TRUE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, collides.GetAddressOf())));
    ASSERT_TRUE(SUCCEEDED(device->CreateShaderResourceView(other.Get(), nullptr, harmless.GetAddressOf())));

    ID3D11RenderTargetView* targets[]{ target.Get() };
    context->OMSetRenderTargets(1, targets, nullptr);

    const std::vector<std::uint64_t> outputs{ ReadOutputResources(context.Get()) };
    ASSERT_EQ(outputs.size(), 1u);
    EXPECT_EQ(outputs[0], reinterpret_cast<std::uint64_t>(texture.Get()));

    RecipeDraw draw{};
    draw.PixelResources[0] = collides;
    draw.PixelResourceIds[0] = reinterpret_cast<std::uint64_t>(texture.Get());
    draw.PixelResources[1] = harmless;
    draw.PixelResourceIds[1] = reinterpret_cast<std::uint64_t>(other.Get());

    EXPECT_EQ(BindRecipeDraw(context.Get(), nullptr, draw, RecipeLive{}, outputs), 1u);

    ID3D11ShaderResourceView* views[2]{};
    context->PSGetShaderResources(0, 2, views);
    EXPECT_EQ(views[0], nullptr);
    EXPECT_EQ(views[1], harmless.Get());
    if (views[1] != nullptr) views[1]->Release();

    // The target of the game is still bound.
    const std::vector<std::uint64_t> after{ ReadOutputResources(context.Get()) };
    EXPECT_EQ(after, outputs);

    // A live slot is the game's own and is left alone.
    RecipeLive live{};
    live.PixelResources[0] = true;
    EXPECT_EQ(BindRecipeDraw(context.Get(), nullptr, draw, live, outputs), 0u);
}


TEST(DrawRecipeTests, TheOpaqueAndTheTransparentDrawsOfTheSameTargetsAreDifferentShapes)
{
    // One segment (same views and viewport) with draws of the target of two passes: the body (pass 1) and the visor (pass 2).
    DrawCaptureResult result{ .Target = 1 };
    result.FrameC = { MakeDraw(0xA0, true), MakeDraw(0xA0, true), MakeDraw(0xA0, true), MakeDraw(0xA0, true) };
    result.FrameC[0].Brief.Pass = 1;
    result.FrameC[1].Brief.Pass = 1;
    result.FrameC[2].Brief.Pass = 2;
    result.FrameC[3].Brief.Pass = 1;
    result.StateB = { MakeDraw(0xB0) };
    for (std::size_t i{ 0 }; i < result.FrameC.size(); ++i) result.FrameC[i].VertexConstants[12].Hash = 10 + i;
    AnalyzeCapture(result);

    const RecipePlan plan{ PlanRecipe(result.FrameC, result.Analysis) };
    ASSERT_EQ(plan.Shapes.size(), 2u);
    EXPECT_EQ(plan.Shapes[0].Shape.Pass, 1);
    EXPECT_EQ(plan.Shapes[1].Shape.Pass, 2);
    EXPECT_EQ(plan.Shapes[0].Draws, 3u);
    EXPECT_EQ(plan.Shapes[1].Draws, 1u);
    EXPECT_EQ(plan.Draws[2].Shape, 1);
    EXPECT_EQ(plan.Draws[3].Shape, 0);

    // The targets and viewport are the same, only the mark differs, and the shape of A keeps no mark.
    EXPECT_EQ(plan.Shapes[0].Shape.Targets[0], plan.Shapes[1].Shape.Targets[0]);
    EXPECT_FALSE(plan.Shapes[0].Shape == plan.Shapes[1].Shape);
    EXPECT_EQ(result.Analysis.SegmentsC[0].Shape.Pass, k_NoPassMark);
}

TEST(DrawRecipeTests, TheAnchorOfAShapeIsTheFirstDrawOfTheEpochWithThatShapeAndThatPass)
{
    SegmentShape opaque{};
    opaque.Targets[0] = { .Format = 28, .Width = 64, .Height = 64 };
    opaque.Pass = 1;
    SegmentShape transparent{ opaque };
    transparent.Pass = 2;
    const std::vector<SegmentShape> shapes{ opaque, transparent };

    // Same targets, the pass tells them apart: each one emits once, in its own pass.
    EXPECT_EQ(DecideEmission(shapes, opaque, true, 0).Shape, 0u);
    EXPECT_EQ(DecideEmission(shapes, transparent, true, 1u).Decision, EmitDecision::Emit);
    EXPECT_EQ(DecideEmission(shapes, transparent, true, 1u).Shape, 1u);
    EXPECT_EQ(DecideEmission(shapes, transparent, true, 3u).Decision, EmitDecision::AlreadyEmitted);

    // A draw with no mark, or another one, is not a shape of the recipe.
    SegmentShape unmarked{ opaque };
    unmarked.Pass = k_NoPassMark;
    EXPECT_EQ(DecideEmission(shapes, unmarked, true, 0).Decision, EmitDecision::NotRecipeShape);
}

TEST(DrawRecipeTests, TheSwitchesOfTheShapesAndTheDrawsAreKeptAndForgottenTogether)
{
    DrawRecipeStore store{};
    const std::uint64_t first{ store.GetSwitchVersion() };
    EXPECT_TRUE(store.GetSwitches().ShapesOff.empty());

    store.SetShapeEnabled(1, false);
    store.SetDrawEnabled(0, 7, false);
    EXPECT_NE(store.GetSwitchVersion(), first);
    EXPECT_TRUE(store.GetSwitches().ShapesOff.contains(1));
    EXPECT_FALSE(store.GetSwitches().ShapesOff.contains(0));
    EXPECT_TRUE(store.GetSwitches().DrawsOff.contains(Engine::Render::DrawCapture::Type::MakeDrawSwitchKey(0, 7)));
    EXPECT_FALSE(store.GetSwitches().DrawsOff.contains(Engine::Render::DrawCapture::Type::MakeDrawSwitchKey(7, 0)));

    store.SetShapeEnabled(1, true);
    store.SetDrawEnabled(0, 7, true);
    EXPECT_TRUE(store.GetSwitches().ShapesOff.empty());
    EXPECT_TRUE(store.GetSwitches().DrawsOff.empty());

    store.SetShapeEnabled(2, false);
    store.ClearSwitches();
    EXPECT_TRUE(store.GetSwitches().ShapesOff.empty());
}
