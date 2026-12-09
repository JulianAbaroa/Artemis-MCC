#include <gtest/gtest.h>

#include <d3d11.h>
#include <wrl/client.h>

import Common.Hash.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import std;

#pragma comment(lib, "d3d11.lib")

// RE-G2d.A: the segments of a frame, the class of each slot (global, object, draw, absent), the pair of a segment in the hidden frame, the CPU shadow of the
// constant buffers and the new reads of the state of a draw. Pure, except the reader, which runs on a software device.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Common::Hash::System::Fnv1a64;
    using Engine::Render::DrawCapture::System::AnalyzeCapture;
    using Engine::Render::DrawCapture::System::AnnotateConstants;
    using Engine::Render::DrawCapture::System::AssignSegments;
    using Engine::Render::DrawCapture::System::BeginShadowMap;
    using Engine::Render::DrawCapture::System::BuildCaptureText;
    using Engine::Render::DrawCapture::System::ClassifyShadowMap;
    using Engine::Render::DrawCapture::System::ClassifySegment;
    using Engine::Render::DrawCapture::System::DescribeSlot;
    using Engine::Render::DrawCapture::System::EndShadowMap;
    using Engine::Render::DrawCapture::System::IsShadowedBuffer;
    using Engine::Render::DrawCapture::System::ListSlots;
    using Engine::Render::DrawCapture::System::PairSegments;
    using Engine::Render::DrawCapture::System::ReadDrawState;
    using Engine::Render::DrawCapture::System::RecordShadowUpdate;
    using Engine::Render::DrawCapture::System::ResetShadowCounts;
    using Engine::Render::DrawCapture::System::SnapshotWrites;
    using Engine::Render::DrawCapture::Type::BufferShadows;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSegment;
    using Engine::Render::DrawCapture::Type::SegmentClasses;
    using Engine::Render::DrawCapture::Type::ShadowMapKind;
    using Engine::Render::DrawCapture::Type::SlotClass;
    using Engine::Render::DrawCapture::Type::SlotClassKind;
    using Engine::Render::DrawCapture::Type::SlotId;
    using Engine::Render::DrawCapture::Type::SlotKind;
    using Engine::Render::DrawCapture::Type::StateDescriptions;
    using Engine::Render::DrawCapture::Type::WriteState;
    using Engine::Render::DrawCapture::Type::k_StagedConstantBytes;

    constexpr std::uint32_t k_Format{ 28 };

    // A draw into the target view with a 64x64 viewport.
    auto MakeDraw(std::uint64_t view, bool isTarget = false, std::uint32_t format = k_Format) -> DrawRecord
    {
        DrawRecord draw{ .IsDifference = isTarget };
        draw.Targets[0] = { .Format = format, .Width = 64, .Height = 64, .View = view };
        draw.Depth = { .Format = 45, .Width = 64, .Height = 64, .View = 0xD0 };
        draw.ViewportCount = 1;
        draw.Viewport = { .Width = 64, .Height = 64, .MaxDepth = 1 };
        return draw;
    }

    auto SetVertexConstant(DrawRecord& draw, std::size_t slot, std::uint64_t buffer, WriteState state, std::uint64_t hash) -> void
    {
        draw.VertexConstants[slot] = { .Buffer = buffer, .ByteWidth = 64, .State = state, .Hash = hash };
    }

    auto FindClass(const SegmentClasses& classes, const SlotId& slot) -> const SlotClass*
    {
        const auto found{ std::ranges::find_if(classes.Slots, [&slot](const SlotClass& item) { return item.Slot == slot; }) };
        return found == classes.Slots.end() ? nullptr : &*found;
    }

    auto VertexConstantSlot(std::uint32_t index) -> SlotId
    {
        return SlotId{ .Kind = SlotKind::VertexConstant, .Index = index };
    }
}

TEST(DrawSegmentTests, DrawsInARowWithTheSameKeyAreOneSegmentAndTheKeyIsViewsAndViewport)
{
    std::vector<DrawRecord> draws{ MakeDraw(0xA0), MakeDraw(0xA0, true), MakeDraw(0xB0), MakeDraw(0xA0) };
    draws[2].Viewport.Width = 32;
    draws[3].Viewport.Width = 32;

    const std::vector<DrawSegment> segments{ AssignSegments(draws) };

    // Same view and viewport again after another segment starts a new one: segments are runs, not groups.
    ASSERT_EQ(segments.size(), 3u);
    EXPECT_EQ(segments[0].First, 0u);
    EXPECT_EQ(segments[0].Count, 2u);
    EXPECT_EQ(segments[0].TargetDraws, 1u);
    EXPECT_EQ(segments[1].First, 2u);
    EXPECT_EQ(segments[1].Count, 1u);
    EXPECT_EQ(segments[2].First, 3u);
    EXPECT_EQ(draws[0].Segment, 0);
    EXPECT_EQ(draws[1].Segment, 0);
    EXPECT_EQ(draws[2].Segment, 1);
    EXPECT_EQ(draws[3].Segment, 2);

    // A change of the depth stencil view alone, or of one target slot, also cuts.
    std::vector<DrawRecord> cuts{ MakeDraw(0xA0), MakeDraw(0xA0), MakeDraw(0xA0), MakeDraw(0xA0) };
    cuts[1].Depth.View = 0xD1;
    cuts[2].Depth.View = 0xD1;
    cuts[2].Targets[3].View = 0x77;
    cuts[3].Depth.View = 0xD1;
    cuts[3].Targets[3].View = 0x77;
    cuts[3].Viewport.MaxDepth = 0.5f;
    EXPECT_EQ(AssignSegments(cuts).size(), 4u);
    std::vector<DrawRecord> none{};
    EXPECT_TRUE(AssignSegments(none).empty());
}

TEST(DrawSegmentTests, EverySlotGetsGlobalObjectDrawOrAbsentFromTheValuesOfTheSegment)
{
    // Two draws of the target (the last two) and two of the rest.
    std::vector<DrawRecord> draws{ MakeDraw(0xA0), MakeDraw(0xA0), MakeDraw(0xA0, true), MakeDraw(0xA0, true) };

    // cb0: the same buffer and bytes in every draw.
    for (DrawRecord& draw : draws) SetVertexConstant(draw, 0, 0x100, WriteState::Hashed, 7);

    // cb1: the target binds one buffer, the rest bind another.
    SetVertexConstant(draws[0], 1, 0x200, WriteState::Hashed, 1);
    SetVertexConstant(draws[1], 1, 0x201, WriteState::Hashed, 1);
    SetVertexConstant(draws[2], 1, 0x202, WriteState::Hashed, 1);
    SetVertexConstant(draws[3], 1, 0x202, WriteState::Hashed, 1);

    // cb12: the same buffer with other bytes at each draw of the target.
    for (std::size_t i{ 0 }; i < draws.size(); ++i) SetVertexConstant(draws[i], 12, 0x300, WriteState::Hashed, 100 + i);

    // cb2: the same buffer and the same bytes in the target, other bytes in the rest.
    SetVertexConstant(draws[0], 2, 0x400, WriteState::Hashed, 1);
    SetVertexConstant(draws[1], 2, 0x400, WriteState::Hashed, 2);
    SetVertexConstant(draws[2], 2, 0x400, WriteState::Hashed, 3);
    SetVertexConstant(draws[3], 2, 0x400, WriteState::Hashed, 3);

    // srv3 of the pixel stage: only the rest bind it. sampler1: the same in every draw. vb1: the target binds another offset of the same buffer.
    draws[0].PixelResources[3].Resource = 0x500;
    draws[1].PixelResources[3].Resource = 0x500;
    for (DrawRecord& draw : draws) draw.PixelSamplers[1] = 0x600;
    draws[0].VertexBuffers[1] = { .Buffer = 0x700, .Stride = 16, .Offset = 0 };
    draws[1].VertexBuffers[1] = { .Buffer = 0x700, .Stride = 16, .Offset = 0 };
    draws[2].VertexBuffers[1] = { .Buffer = 0x700, .Stride = 16, .Offset = 32 };
    draws[3].VertexBuffers[1] = { .Buffer = 0x700, .Stride = 16, .Offset = 32 };

    const std::vector<DrawSegment> segments{ AssignSegments(draws) };
    ASSERT_EQ(segments.size(), 1u);
    const SegmentClasses classes{ ClassifySegment(draws, segments[0]) };

    EXPECT_EQ(FindClass(classes, VertexConstantSlot(0))->Kind, SlotClassKind::Global);
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(1))->Kind, SlotClassKind::Object);
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(1))->ValuesInSegment, 3u);
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(1))->ValuesInTarget, 1u);
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(2))->Kind, SlotClassKind::Object);
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(12))->Kind, SlotClassKind::Draw);
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(12))->ValuesInTarget, 2u);
    EXPECT_EQ(FindClass(classes, SlotId{ .Kind = SlotKind::PixelResource, .Index = 3 })->Kind, SlotClassKind::Absent);
    EXPECT_EQ(FindClass(classes, SlotId{ .Kind = SlotKind::PixelSampler, .Index = 1 })->Kind, SlotClassKind::Global);
    EXPECT_EQ(FindClass(classes, SlotId{ .Kind = SlotKind::VertexBuffer, .Index = 1 })->Kind, SlotClassKind::Object);

    // Slots nothing binds are not listed, and no class is uncertain here.
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(5)), nullptr);
    EXPECT_TRUE(std::ranges::none_of(classes.Slots, [](const SlotClass& item) { return item.IsUncertain; }));
}

TEST(DrawSegmentTests, AValueWithAPartialWriteIsComparedByItsPointerAndMarkedUncertain)
{
    std::vector<DrawRecord> draws{ MakeDraw(0xA0), MakeDraw(0xA0, true), MakeDraw(0xA0, true) };

    // cb4: the same buffer, one write partial: the bytes cannot be told apart, so the class is the one of the pointer (global) and it is marked.
    SetVertexConstant(draws[0], 4, 0x100, WriteState::Hashed, 1);
    SetVertexConstant(draws[1], 4, 0x100, WriteState::Partial, 0);
    SetVertexConstant(draws[2], 4, 0x100, WriteState::Hashed, 1);

    // cb5: another buffer in the target draws: DRAW by the pointer, and nothing partial, so not uncertain.
    SetVertexConstant(draws[0], 5, 0x200, WriteState::Hashed, 1);
    SetVertexConstant(draws[1], 5, 0x201, WriteState::Hashed, 1);
    SetVertexConstant(draws[2], 5, 0x202, WriteState::Hashed, 1);

    // cb6: static in one draw and hashed in another (written between the two): different values.
    SetVertexConstant(draws[0], 6, 0x300, WriteState::Static, 0);
    SetVertexConstant(draws[1], 6, 0x300, WriteState::Hashed, 5);
    SetVertexConstant(draws[2], 6, 0x300, WriteState::Hashed, 5);

    const std::vector<DrawSegment> segments{ AssignSegments(draws) };
    const SegmentClasses classes{ ClassifySegment(draws, segments[0]) };

    const SlotClass* partial{ FindClass(classes, VertexConstantSlot(4)) };
    ASSERT_NE(partial, nullptr);
    EXPECT_EQ(partial->Kind, SlotClassKind::Global);
    EXPECT_TRUE(partial->IsUncertain);

    EXPECT_EQ(FindClass(classes, VertexConstantSlot(5))->Kind, SlotClassKind::Draw);
    EXPECT_FALSE(FindClass(classes, VertexConstantSlot(5))->IsUncertain);
    EXPECT_EQ(FindClass(classes, VertexConstantSlot(6))->Kind, SlotClassKind::Object);
}

TEST(DrawSegmentTests, ASegmentOfTheTargetPairsWithTheSegmentOfTheHiddenFrameByShapeEvenWhenThePointersChange)
{
    // Frame C: a segment with no target (32 wide, format 10), then three of format 28 (64 wide with the target, 32 wide without, 64 wide with the target) and a
    // G-buffer one with the target. Frame B has the same shapes in the same order and other pointers.
    std::vector<DrawRecord> frameC{ MakeDraw(0xA1, false, 10), MakeDraw(0xA2, true), MakeDraw(0xA3), MakeDraw(0xA2, true), MakeDraw(0xA4, true, 24) };
    frameC[0].Viewport.Width = 32;
    frameC[2].Viewport.Width = 32;
    frameC[3].Viewport.Width = 64;
    std::vector<DrawRecord> frameB{ MakeDraw(0xB1, false, 10), MakeDraw(0xB2), MakeDraw(0xB3), MakeDraw(0xB4), MakeDraw(0xB5, false, 24) };
    frameB[0].Viewport.Width = 32;
    frameB[2].Viewport.Width = 32;

    const std::vector<DrawSegment> segmentsC{ AssignSegments(frameC) };
    const std::vector<DrawSegment> segmentsB{ AssignSegments(frameB) };
    const std::vector<Engine::Render::DrawCapture::Type::SegmentPair> pairs{ PairSegments(segmentsC, segmentsB) };

    // Only the segments with draws of the target are paired: C has segments 1, 3 and 4 with the target (segment 0 has none, 2 none).
    ASSERT_EQ(pairs.size(), 3u);
    EXPECT_EQ(pairs[0].Segment, 1);
    EXPECT_EQ(pairs[0].Match, 1);
    EXPECT_EQ(pairs[0].FirstDraw, 1u);
    EXPECT_FALSE(pairs[0].ArePointersSame);
    EXPECT_EQ(pairs[0].SameShapeInC, 2u);
    EXPECT_EQ(pairs[0].SameShapeInB, 2u);

    // The second 64 wide segment of C pairs with the second one of B: the 32 wide ones of the same format are another shape.
    EXPECT_EQ(pairs[1].Segment, 3);
    EXPECT_EQ(pairs[1].Match, 3);
    EXPECT_EQ(pairs[1].FirstDraw, 3u);

    // The G-buffer one has a pair of the same shape in B.
    EXPECT_EQ(pairs[2].Segment, 4);
    EXPECT_EQ(pairs[2].Match, 4);

    // A segment of C with no segment of that shape in B has no pair, and one with the same views is told so.
    std::vector<DrawRecord> onlyC{ MakeDraw(0xA1, true, 99) };
    std::vector<DrawRecord> onlyB{ MakeDraw(0xA1, false, 10) };
    const std::vector<Engine::Render::DrawCapture::Type::SegmentPair> none{ PairSegments(AssignSegments(onlyC), AssignSegments(onlyB)) };
    ASSERT_EQ(none.size(), 1u);
    EXPECT_EQ(none[0].Match, -1);
    EXPECT_EQ(none[0].SameShapeInB, 0u);

    std::vector<DrawRecord> sameC{ MakeDraw(0xA1, true) };
    std::vector<DrawRecord> sameB{ MakeDraw(0xA1) };
    const auto same{ PairSegments(AssignSegments(sameC), AssignSegments(sameB)) };
    ASSERT_EQ(same.size(), 1u);
    EXPECT_TRUE(same[0].ArePointersSame);
}

TEST(DrawSegmentTests, AMapWithDiscardKeepsTheHashAndACopyAndAMapWithNoOverwriteIsPartial)
{
    BufferShadows shadows{};
    std::vector<std::uint8_t> bytes(64);
    for (std::size_t i{ 0 }; i < bytes.size(); ++i) bytes[i] = static_cast<std::uint8_t>(i * 3);

    EXPECT_EQ(ClassifyShadowMap(D3D11_MAP_WRITE_DISCARD), ShadowMapKind::Discard);
    EXPECT_EQ(ClassifyShadowMap(D3D11_MAP_WRITE_NO_OVERWRITE), ShadowMapKind::NoOverwrite);
    EXPECT_EQ(ClassifyShadowMap(D3D11_MAP_WRITE), ShadowMapKind::Other);
    EXPECT_TRUE(IsShadowedBuffer(D3D11_BIND_CONSTANT_BUFFER));
    EXPECT_TRUE(IsShadowedBuffer(D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE));
    EXPECT_FALSE(IsShadowedBuffer(D3D11_BIND_INDEX_BUFFER));

    BeginShadowMap(shadows, 0x10, 64, D3D11_BIND_CONSTANT_BUFFER, ShadowMapKind::Discard, bytes.data());
    EndShadowMap(shadows, 0x10);
    ASSERT_TRUE(shadows.contains(0x10));
    EXPECT_EQ(shadows.at(0x10).State, WriteState::Hashed);
    EXPECT_EQ(shadows.at(0x10).Hash, Fnv1a64(bytes));
    EXPECT_EQ(shadows.at(0x10).Bytes, bytes);
    EXPECT_EQ(shadows.at(0x10).Discards, 1u);
    EXPECT_EQ(shadows.at(0x10).Mapped, nullptr);

    // The memory is read at the Unmap: what the game wrote after the Map and before it is what is kept.
    bytes[5] = 0xEE;
    BeginShadowMap(shadows, 0x10, 64, D3D11_BIND_CONSTANT_BUFFER, ShadowMapKind::Discard, bytes.data());
    bytes[6] = 0xEF;
    EndShadowMap(shadows, 0x10);
    EXPECT_EQ(shadows.at(0x10).Hash, Fnv1a64(bytes));
    EXPECT_EQ(shadows.at(0x10).Bytes[6], 0xEF);

    // NO_OVERWRITE makes the hash invalid, and a later DISCARD makes it valid again.
    BeginShadowMap(shadows, 0x10, 64, D3D11_BIND_CONSTANT_BUFFER, ShadowMapKind::NoOverwrite, bytes.data());
    EndShadowMap(shadows, 0x10);
    EXPECT_EQ(shadows.at(0x10).State, WriteState::Partial);
    EXPECT_EQ(shadows.at(0x10).Hash, 0u);
    EXPECT_TRUE(shadows.at(0x10).Bytes.empty());
    EXPECT_EQ(shadows.at(0x10).NoOverwrites, 1u);
    EXPECT_EQ(shadows.at(0x10).Writes, 3u);

    BeginShadowMap(shadows, 0x10, 64, D3D11_BIND_CONSTANT_BUFFER, ShadowMapKind::Discard, bytes.data());
    EndShadowMap(shadows, 0x10);
    EXPECT_EQ(shadows.at(0x10).State, WriteState::Hashed);

    // A Map of another kind (WRITE, READ_WRITE) is partial too. An Unmap of a buffer with no open Map changes nothing.
    BeginShadowMap(shadows, 0x10, 64, D3D11_BIND_CONSTANT_BUFFER, ShadowMapKind::Other, bytes.data());
    EndShadowMap(shadows, 0x10);
    EXPECT_EQ(shadows.at(0x10).State, WriteState::Partial);
    EndShadowMap(shadows, 0x10);
    EndShadowMap(shadows, 0x9999);
    EXPECT_FALSE(shadows.contains(0x9999));
}

TEST(DrawSegmentTests, UpdateSubresourceIsWholeWithoutABoxAndPartialWithOne)
{
    BufferShadows shadows{};
    const std::vector<std::uint8_t> bytes(256, 0x5A);

    RecordShadowUpdate(shadows, 0x20, 256, D3D11_BIND_CONSTANT_BUFFER, false, bytes.data());
    EXPECT_EQ(shadows.at(0x20).State, WriteState::Hashed);
    EXPECT_EQ(shadows.at(0x20).Hash, Fnv1a64(bytes));
    EXPECT_EQ(shadows.at(0x20).Bytes, bytes);
    EXPECT_EQ(shadows.at(0x20).Updates, 1u);

    RecordShadowUpdate(shadows, 0x20, 256, D3D11_BIND_CONSTANT_BUFFER, true, bytes.data());
    EXPECT_EQ(shadows.at(0x20).State, WriteState::Partial);
    EXPECT_EQ(shadows.at(0x20).Hash, 0u);

    // Without data it is partial as well.
    RecordShadowUpdate(shadows, 0x20, 256, D3D11_BIND_CONSTANT_BUFFER, false, bytes.data());
    RecordShadowUpdate(shadows, 0x20, 256, D3D11_BIND_CONSTANT_BUFFER, false, nullptr);
    EXPECT_EQ(shadows.at(0x20).State, WriteState::Partial);
    EXPECT_EQ(shadows.at(0x20).Updates, 4u);
}

TEST(DrawSegmentTests, ACopyKeepsAtMost64KbAndTheHashCoversEveryByte)
{
    BufferShadows shadows{};
    std::vector<std::uint8_t> bytes(k_StagedConstantBytes + 4096, 1);
    bytes.back() = 9;

    RecordShadowUpdate(shadows, 0x30, static_cast<std::uint32_t>(bytes.size()), D3D11_BIND_CONSTANT_BUFFER, false, bytes.data());
    EXPECT_EQ(shadows.at(0x30).Bytes.size(), k_StagedConstantBytes);
    EXPECT_EQ(shadows.at(0x30).Hash, Fnv1a64(bytes));
}

TEST(DrawSegmentTests, AVertexBufferOnlyCountsItsWritesAndTheCountsResetEachFrame)
{
    BufferShadows shadows{};
    std::vector<std::uint8_t> bytes(128, 3);

    BeginShadowMap(shadows, 0x40, 128, D3D11_BIND_VERTEX_BUFFER, ShadowMapKind::Discard, bytes.data());
    EndShadowMap(shadows, 0x40);
    BeginShadowMap(shadows, 0x40, 128, D3D11_BIND_VERTEX_BUFFER, ShadowMapKind::NoOverwrite, bytes.data());
    EndShadowMap(shadows, 0x40);
    RecordShadowUpdate(shadows, 0x40, 128, D3D11_BIND_VERTEX_BUFFER, false, bytes.data());

    EXPECT_EQ(shadows.at(0x40).State, WriteState::Static);
    EXPECT_TRUE(shadows.at(0x40).Bytes.empty());
    EXPECT_EQ(shadows.at(0x40).Writes, 3u);
    EXPECT_EQ(shadows.at(0x40).Discards, 1u);
    EXPECT_EQ(shadows.at(0x40).NoOverwrites, 1u);
    EXPECT_EQ(shadows.at(0x40).Updates, 1u);

    // The counts go to zero at the next frame and the hash of a constant buffer stays.
    RecordShadowUpdate(shadows, 0x41, 128, D3D11_BIND_CONSTANT_BUFFER, false, bytes.data());
    const auto before{ SnapshotWrites(shadows) };
    EXPECT_EQ(before.at(0x40).Writes, 3u);
    ResetShadowCounts(shadows);
    EXPECT_EQ(shadows.at(0x40).Writes, 0u);
    EXPECT_EQ(shadows.at(0x41).Updates, 0u);
    EXPECT_EQ(shadows.at(0x41).State, WriteState::Hashed);
}

TEST(DrawSegmentTests, EachSlotOfADrawTakesTheStateOfItsBufferAndAnUnwrittenOneIsStatic)
{
    BufferShadows shadows{};
    const std::vector<std::uint8_t> bytes(64, 8);
    RecordShadowUpdate(shadows, 0x50, 64, D3D11_BIND_CONSTANT_BUFFER, false, bytes.data());
    RecordShadowUpdate(shadows, 0x51, 64, D3D11_BIND_CONSTANT_BUFFER, true, bytes.data());

    DrawRecord draw{};
    draw.VertexConstants[0] = { .Buffer = 0x50, .ByteWidth = 64 };
    draw.VertexConstants[1] = { .Buffer = 0x51, .ByteWidth = 64 };
    draw.PixelConstants[2] = { .Buffer = 0x52, .ByteWidth = 64, .State = WriteState::Hashed, .Hash = 77 };
    AnnotateConstants(draw, shadows);

    EXPECT_EQ(draw.VertexConstants[0].State, WriteState::Hashed);
    EXPECT_EQ(draw.VertexConstants[0].Hash, Fnv1a64(bytes));
    EXPECT_EQ(draw.VertexConstants[1].State, WriteState::Partial);
    EXPECT_EQ(draw.PixelConstants[2].State, WriteState::Static);
    EXPECT_EQ(draw.PixelConstants[2].Hash, 0u);
}

TEST(DrawSegmentTests, TheFileHasTheSegmentsTheClassesTheBuffersAndTheShadowBytesOfTheTarget)
{
    DrawCaptureResult result{ .Target = 0x10005 };
    result.FrameC = { MakeDraw(0xA0), MakeDraw(0xA0, true), MakeDraw(0xA0, true) };
    result.StateB = { MakeDraw(0xB0), MakeDraw(0xB0) };
    for (std::size_t i{ 0 }; i < result.FrameC.size(); ++i)
    {
        SetVertexConstant(result.FrameC[i], 0, 0x100, WriteState::Hashed, 7);
        SetVertexConstant(result.FrameC[i], 12, 0x300, WriteState::Hashed, 100 + i);
    }

    SetVertexConstant(result.FrameC[0], 1, 0x200, WriteState::Hashed, 1);
    SetVertexConstant(result.FrameC[1], 1, 0x201, WriteState::Hashed, 2);
    SetVertexConstant(result.FrameC[2], 1, 0x201, WriteState::Hashed, 2);
    result.FrameC[1].VertexBuffers[1] = { .Buffer = 0x700, .Stride = 16 };
    result.Copies[{ 0x201, 2 }] = std::vector<std::uint8_t>{ 0x11, 0x22, 0x33 };
    result.Copies[{ 0x300, 101 }] = std::vector<std::uint8_t>{ 0x44 };
    result.States[0x700] = "buffer: usage 0 cpu access 0 bind 0x1 misc 0 bytes 256 stride 0";
    result.Writes[0x700] = { .ByteWidth = 256, .BindFlags = D3D11_BIND_VERTEX_BUFFER, .Writes = 2, .Discards = 1, .NoOverwrites = 1 };
    result.Cost[1] = { .Draws = 2, .ReadMicroseconds = 10, .ShadowCalls = 4, .ShadowMicroseconds = 3 };

    AnalyzeCapture(result);
    EXPECT_EQ(result.FrameC[1].Segment, 0);
    EXPECT_EQ(result.Analysis.SegmentsC.size(), 1u);
    EXPECT_EQ(result.Analysis.SegmentsB.size(), 1u);
    ASSERT_EQ(result.Analysis.Pairs.size(), 1u);
    EXPECT_EQ(result.Analysis.Pairs[0].Match, 0);
    EXPECT_FALSE(result.Analysis.Pairs[0].ArePointersSame);

    const std::string text{ BuildCaptureText(result) };
    EXPECT_EQ(text.rfind("REG2d.A", 0), 0u);
    EXPECT_NE(text.find("SEGMENTS"), std::string::npos);
    EXPECT_NE(text.find("segments: frame A 0, frame B 1, frame C 1"), std::string::npos);
    EXPECT_NE(text.find("pair in B: segment 0, first draw 0, pointers change"), std::string::npos);
    EXPECT_NE(text.find("SLOT CLASSES"), std::string::npos);
    EXPECT_NE(text.find("  vs cb0: GLOBAL (values in the segment 1, in the target 1)"), std::string::npos);
    EXPECT_NE(text.find("  vs cb1: OBJECT (values in the segment 2, in the target 1)"), std::string::npos);
    EXPECT_NE(text.find("  vs cb12: DRAW (values in the segment 3, in the target 2)"), std::string::npos);
    EXPECT_NE(text.find("BUFFERS"), std::string::npos);
    EXPECT_NE(text.find("0x700: vb1"), std::string::npos);
    EXPECT_NE(text.find("frame C: 2 writes (1 map discard, 1 map no overwrite, 0 update subresource)"), std::string::npos);
    EXPECT_NE(text.find("read cost frame B: 2 draws read in 10 us (5.0 us per draw), shadow of the writes 4 calls in 3 us"), std::string::npos);

    // The dump of a draw of the target gives the class of its slots and the shadow bytes of the constant buffers of class OBJECT and DRAW only.
    EXPECT_NE(text.find("slot classes"), std::string::npos);
    EXPECT_NE(text.find("vs cb1 OBJECT"), std::string::npos);
    EXPECT_NE(text.find("shadow vs cb1 OBJECT (hashed, 64 bytes"), std::string::npos);
    EXPECT_NE(text.find("00000: 11 22 33"), std::string::npos);
    EXPECT_NE(text.find("shadow vs cb12 DRAW (hashed, 64 bytes"), std::string::npos);
    EXPECT_NE(text.find("00000: 44"), std::string::npos);
    EXPECT_EQ(text.find("shadow vs cb0"), std::string::npos);
}

TEST(DrawSegmentTests, EverySlotHasADistinctNameAndTheListHasTheExpectedSize)
{
    const auto& slots{ ListSlots() };
    // 14 + 14 constant buffers, 16 + 16 resources, 16 + 16 samplers, 4 vertex buffers, the index buffer, 5 shaders, the layout and 3 states.
    EXPECT_EQ(slots.size(), 14u + 14u + 16u + 16u + 16u + 16u + 4u + 1u + 5u + 1u + 3u);

    std::set<std::string> names{};
    for (const SlotId& slot : slots) names.insert(DescribeSlot(slot));
    EXPECT_EQ(names.size(), slots.size());
    EXPECT_TRUE(names.contains("vs cb12"));
    EXPECT_TRUE(names.contains("ps srv15"));
    EXPECT_TRUE(names.contains("rasterizer"));
}

TEST(DrawSegmentTests, TheReaderGivesTheSamplersViewportsBlendFactorAndViewPointers)
{
    ComPtr<ID3D11Device> device{};
    ComPtr<ID3D11DeviceContext> context{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())))
    {
        GTEST_SKIP() << "No software D3D11 device.";
    }

    ComPtr<ID3D11Texture2D> texture{};
    const D3D11_TEXTURE2D_DESC textureDesc{ .Width = 16, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET };
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&textureDesc, nullptr, texture.GetAddressOf())));
    ComPtr<ID3D11RenderTargetView> target{};
    ASSERT_TRUE(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf())));
    ComPtr<ID3D11Texture2D> shaderTexture{};
    const D3D11_TEXTURE2D_DESC shaderDesc{ .Width = 16, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE };
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&shaderDesc, nullptr, shaderTexture.GetAddressOf())));
    ComPtr<ID3D11ShaderResourceView> textureView{};
    ASSERT_TRUE(SUCCEEDED(device->CreateShaderResourceView(shaderTexture.Get(), nullptr, textureView.GetAddressOf())));

    ComPtr<ID3D11Texture2D> depthTexture{};
    const D3D11_TEXTURE2D_DESC depthDesc{ .Width = 16, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = { .Count = 1 },
        .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL };
    ASSERT_TRUE(SUCCEEDED(device->CreateTexture2D(&depthDesc, nullptr, depthTexture.GetAddressOf())));
    ComPtr<ID3D11DepthStencilView> depth{};
    ASSERT_TRUE(SUCCEEDED(device->CreateDepthStencilView(depthTexture.Get(), nullptr, depth.GetAddressOf())));

    ComPtr<ID3D11SamplerState> sampler{};
    const D3D11_SAMPLER_DESC samplerDesc{ .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX };
    ASSERT_TRUE(SUCCEEDED(device->CreateSamplerState(&samplerDesc, sampler.GetAddressOf())));

    ComPtr<ID3D11BlendState> blend{};
    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0] = { FALSE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD,
        D3D11_COLOR_WRITE_ENABLE_ALL };
    ASSERT_TRUE(SUCCEEDED(device->CreateBlendState(&blendDesc, blend.GetAddressOf())));

    ID3D11RenderTargetView* targets[1]{ target.Get() };
    context->OMSetRenderTargets(1, targets, depth.Get());
    ID3D11SamplerState* samplers[1]{ sampler.Get() };
    context->VSSetSamplers(1, 1, samplers);
    context->PSSetSamplers(4, 1, samplers);
    ID3D11ShaderResourceView* views[1]{ textureView.Get() };
    context->PSSetShaderResources(6, 1, views);
    const D3D11_VIEWPORT viewports[2]{ { .TopLeftX = 1, .TopLeftY = 2, .Width = 16, .Height = 8, .MinDepth = 0.25f, .MaxDepth = 0.75f },
        { .Width = 4, .Height = 4, .MaxDepth = 1 } };
    context->RSSetViewports(2, viewports);
    const D3D11_RECT scissor{ .left = 1, .top = 2, .right = 9, .bottom = 7 };
    context->RSSetScissorRects(1, &scissor);
    const FLOAT factor[4]{ 0.5f, 0.25f, 0.125f, 1.0f };
    context->OMSetBlendState(blend.Get(), factor, 0xFFFF00FF);
    context->OMSetDepthStencilState(nullptr, 7);

    const auto countReferences = [](IUnknown* object)
    {
        object->AddRef();
        return object->Release();
    };
    const std::array<ULONG, 6> before{ countReferences(target.Get()), countReferences(depth.Get()), countReferences(sampler.Get()), countReferences(textureView.Get()),
        countReferences(blend.Get()), countReferences(shaderTexture.Get()) };

    DrawRecord record{};
    StateDescriptions states{};
    ReadDrawState(context.Get(), DrawArguments{}, 0, record, states);

    EXPECT_EQ(record.Targets[0].View, reinterpret_cast<std::uint64_t>(target.Get()));
    EXPECT_EQ(record.Depth.View, reinterpret_cast<std::uint64_t>(depth.Get()));
    EXPECT_EQ(record.Depth.Width, 16u);
    EXPECT_EQ(record.Depth.Height, 8u);
    EXPECT_EQ(record.VertexSamplers[1], reinterpret_cast<std::uint64_t>(sampler.Get()));
    EXPECT_EQ(record.VertexSamplers[0], 0u);
    EXPECT_EQ(record.PixelSamplers[4], reinterpret_cast<std::uint64_t>(sampler.Get()));
    EXPECT_EQ(record.ViewportCount, 2u);
    EXPECT_FLOAT_EQ(record.Viewport.X, 1.0f);
    EXPECT_FLOAT_EQ(record.Viewport.Y, 2.0f);
    EXPECT_FLOAT_EQ(record.Viewport.Width, 16.0f);
    EXPECT_FLOAT_EQ(record.Viewport.MinDepth, 0.25f);
    EXPECT_FLOAT_EQ(record.Viewport.MaxDepth, 0.75f);
    EXPECT_EQ(record.ScissorCount, 1u);
    EXPECT_EQ(record.Scissor.Left, 1);
    EXPECT_EQ(record.Scissor.Bottom, 7);
    EXPECT_FLOAT_EQ(record.BlendFactor[0], 0.5f);
    EXPECT_FLOAT_EQ(record.BlendFactor[2], 0.125f);
    EXPECT_EQ(record.SampleMask, 0xFFFF00FFu);
    EXPECT_EQ(record.StencilRef, 7u);
    EXPECT_EQ(record.PixelResources[6].Resource, reinterpret_cast<std::uint64_t>(shaderTexture.Get()));

    // The sampler and the texture of the view are described once each, by their pointer.
    ASSERT_TRUE(states.contains(reinterpret_cast<std::uint64_t>(sampler.Get())));
    EXPECT_NE(states.at(reinterpret_cast<std::uint64_t>(sampler.Get())).find("sampler: filter 21 address 1 3 1"), std::string::npos);
    ASSERT_TRUE(states.contains(reinterpret_cast<std::uint64_t>(shaderTexture.Get())));
    EXPECT_NE(states.at(reinterpret_cast<std::uint64_t>(shaderTexture.Get())).find("texture2d: usage 0"), std::string::npos);
    EXPECT_NE(states.at(reinterpret_cast<std::uint64_t>(shaderTexture.Get())).find("width 16 height 8"), std::string::npos);

    const std::array<ULONG, 6> after{ countReferences(target.Get()), countReferences(depth.Get()), countReferences(sampler.Get()), countReferences(textureView.Get()),
        countReferences(blend.Get()), countReferences(shaderTexture.Get()) };
    EXPECT_EQ(after, before);

    // A second read describes nothing again.
    const std::size_t described{ states.size() };
    DrawRecord second{};
    ReadDrawState(context.Get(), DrawArguments{}, 0, second, states);
    EXPECT_EQ(states.size(), described);
}