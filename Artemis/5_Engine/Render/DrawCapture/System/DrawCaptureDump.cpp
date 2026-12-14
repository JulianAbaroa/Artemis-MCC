module Engine.Render.DrawCapture.System;
import :Dump;
import :Decision;
import :Segments;

import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ConstantBufferBinding;
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawCaptureSummary;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSegment;
    using Engine::Render::DrawCapture::Type::DrawSignature;
    using Engine::Render::DrawCapture::Type::FrameCost;
    using Engine::Render::DrawCapture::Type::SegmentClasses;
    using Engine::Render::DrawCapture::Type::SegmentPair;
    using Engine::Render::DrawCapture::Type::ShadowCopyKey;
    using Engine::Render::DrawCapture::Type::SlotClass;
    using Engine::Render::DrawCapture::Type::SlotClassKind;
    using Engine::Render::DrawCapture::Type::SlotId;
    using Engine::Render::DrawCapture::Type::SlotKind;
    using Engine::Render::DrawCapture::Type::SlotValue;
    using Engine::Render::DrawCapture::Type::TargetShape;
    using Engine::Render::DrawCapture::Type::WriteState;
    using Engine::Render::DrawCapture::Type::ResourceBinding;
    using Engine::Render::DrawCapture::Type::StagedBuffer;
    using Engine::Render::DrawCapture::Type::StagedKind;

    using Engine::Render::DrawCapture::System::DescribePassMark;
    using Engine::Render::DrawCapture::System::DescribeSlot;
    using Engine::Render::DrawCapture::System::DescribeSlotClass;
    using Engine::Render::DrawCapture::System::ListSlots;
    using Engine::Render::DrawCapture::System::ReadSlotValue;
    using Engine::Render::DrawCapture::System::SummarizeCapture;

    using Engine::Render::DrawCapture::Type::k_CostFrames;

    constexpr std::size_t k_HexBytesPerLine{ 32 };
    constexpr std::string_view k_HexDigits{ "0123456789abcdef" };
    constexpr std::size_t k_ClassesPerLine{ 6 };

    auto DescribeKind(DrawKind kind) -> std::string_view
    {
        switch (kind)
        {
        case DrawKind::DrawIndexed: return "DrawIndexed";
        case DrawKind::Draw: return "Draw";
        case DrawKind::DrawIndexedInstanced: return "DrawIndexedInstanced";
        case DrawKind::DrawInstanced: return "DrawInstanced";
        }

        return "?";
    }

    auto DescribeStagedKind(StagedKind kind) -> std::string_view
    {
        switch (kind)
        {
        case StagedKind::VertexConstant: return "vs constant buffer";
        case StagedKind::PixelConstant: return "ps constant buffer";
        case StagedKind::VertexResource: return "vs buffer resource";
        }

        return "?";
    }

    auto DescribeSignature(const DrawSignature& signature) -> std::string
    {
        return std::format("{} vs {:#x} ps {:#x} il {:#x} vb0 {:#x} ib {:#x} ibfmt {} count {} instances {} start {} base {}", DescribeKind(signature.Kind),
            signature.VertexShader, signature.PixelShader, signature.InputLayout, signature.VertexBuffer, signature.IndexBuffer, signature.IndexFormat,
            signature.Count, signature.InstanceCount, signature.Start, signature.BaseVertex);
    }

    auto AppendSummary(std::string& text, const DrawCaptureResult& result, const DrawCaptureSummary& summary) -> void
    {
        text += std::format("target handle {:#x}\n", result.Target);
        text += "not captured: indirect and auto draws (DrawIndexedInstancedIndirect, DrawInstancedIndirect, DrawAuto), draws of other contexts. Draws that a third party "
            "overlay chains after Present are not excluded.\n";
        text += std::format("draws A {} (not kept {}), B {} (not kept {}), C {} (not kept {})\n", summary.DrawsA, result.DroppedA, summary.DrawsB, result.DroppedB,
            summary.DrawsC, result.DroppedC);
        text += std::format("difference A - B {} draws, C - B {} draws (the dump below is the C - B one)\n", summary.DifferenceAB, summary.DifferenceCB);
        text += "by pass: A, B, C, difference A - B, difference C - B\n";
        for (const auto& [mark, counts] : summary.ByPass)
        {
            text += std::format("  {}: {}, {}, {}, {}, {}\n", DescribePassMark(mark), counts.FrameA, counts.FrameB, counts.FrameC, counts.DifferenceAB, counts.DifferenceCB);
        }

        constexpr std::array<std::string_view, k_CostFrames> k_FrameNames{ "A", "B", "C" };
        for (std::size_t i{ 0 }; i < k_FrameNames.size(); ++i)
        {
            const FrameCost& cost{ result.Cost[i] };
            const double perDraw{ cost.Draws > 0 ? static_cast<double>(cost.ReadMicroseconds) / cost.Draws : 0.0 };
            text += std::format("read cost frame {}: {} draws read in {} us ({:.1f} us per draw), shadow of the writes {} calls in {} us\n", k_FrameNames[i], cost.Draws,
                cost.ReadMicroseconds, perDraw, cost.ShadowCalls, cost.ShadowMicroseconds);
        }

        text += std::format("staging: {} draws staged ({} bytes kept), {} difference draws not staged for having no pass mark, {} not staged for the caps\n",
            result.StagedDraws, result.StagedBytes, result.SkippedUnmarked, result.SkippedByCap);

        if (!result.HasSourceNodes)
        {
            text += "source nodes in the mirror: not read\n";
            return;
        }

        text += std::format("source nodes in the mirror: {} nodes, translation of node 0 ({}, {}, {}), of node {} ({}, {}, {})\n", result.SourceNodes,
            result.SourceFirst.X, result.SourceFirst.Y, result.SourceFirst.Z, result.SourceNodes - 1, result.SourceHead.X, result.SourceHead.Y, result.SourceHead.Z);
    }

    auto AppendHex(std::string& text, const std::vector<std::uint8_t>& bytes) -> void
    {
        for (std::size_t offset{ 0 }; offset < bytes.size(); offset += k_HexBytesPerLine)
        {
            text += std::format("      {:05x}:", offset);
            const std::size_t end{ (std::min)(bytes.size(), offset + k_HexBytesPerLine) };
            for (std::size_t i{ offset }; i < end; ++i)
            {
                text += ' ';
                text += k_HexDigits[bytes[i] >> 4];
                text += k_HexDigits[bytes[i] & 0xF];
            }
            text += '\n';
        }
    }

    auto DescribeWriteState(WriteState state) -> std::string_view
    {
        switch (state)
        {
        case WriteState::Static: return "static";
        case WriteState::Hashed: return "hashed";
        case WriteState::Partial: return "partial";
        }

        return "?";
    }

    auto AppendConstants(std::string& text, std::string_view stage, const auto& constants) -> void
    {
        for (std::size_t i{ 0 }; i < constants.size(); ++i)
        {
            const ConstantBufferBinding& binding{ constants[i] };
            if (binding.Buffer == 0) continue;

            text += std::format("    {} cb{}: {:#x}, {} bytes, {}", stage, i, binding.Buffer, binding.ByteWidth, DescribeWriteState(binding.State));
            if (binding.State == WriteState::Hashed) text += std::format(" fnv {:#018x}", binding.Hash);
            text += '\n';
        }
    }

    auto AppendResources(std::string& text, std::string_view stage, const auto& resources) -> void
    {
        for (std::size_t i{ 0 }; i < resources.size(); ++i)
        {
            const ResourceBinding& binding{ resources[i] };
            if (binding.Resource == 0) continue;

            text += std::format("    {} srv{}: {:#x}, dimension {}, format {}", stage, i, binding.Resource, binding.Dimension, binding.Format);
            if (binding.IsBuffer) text += std::format(", buffer {} bytes, first element {}, {} elements", binding.ByteWidth, binding.FirstElement, binding.NumElements);
            text += '\n';
        }
    }

    auto DescribeTarget(const TargetShape& shape, std::uint64_t view) -> std::string
    {
        return std::format("format {} {}x{} view {:#x}", shape.Format, shape.Width, shape.Height, view);
    }

    auto DescribeViewport(const Engine::Render::DrawCapture::Type::ViewportBinding& viewport) -> std::string
    {
        return std::format("({}, {}) {}x{} depth {} to {}", viewport.X, viewport.Y, viewport.Width, viewport.Height, viewport.MinDepth, viewport.MaxDepth);
    }

    // return: The class of the slot in the segment, or null when the segment has none for it.
    auto FindSlotClass(const SegmentClasses* classes, const SlotId& slot) -> const SlotClass*
    {
        if (classes == nullptr) return nullptr;

        const auto found{ std::ranges::find_if(classes->Slots, [&slot](const SlotClass& item) { return item.Slot == slot; }) };
        return found == classes->Slots.end() ? nullptr : &*found;
    }

    auto DescribeClass(const SlotClass& item) -> std::string
    {
        return std::format("{}{}", DescribeSlotClass(item.Kind), item.IsUncertain ? "?" : "");
    }

    // return: The constant buffer of the slot the draw has bound.
    auto FindConstant(const DrawRecord& draw, const SlotId& slot) -> const Engine::Render::DrawCapture::Type::ConstantBufferBinding*
    {
        if (slot.Kind == SlotKind::VertexConstant) return &draw.VertexConstants[slot.Index];
        if (slot.Kind == SlotKind::PixelConstant) return &draw.PixelConstants[slot.Index];
        return nullptr;
    }

    // The class of each slot the draw binds, and the shadow bytes of its constant buffers of class OBJECT or DRAW (what a copy of the draw would need).
    auto AppendClasses(std::string& text, const DrawRecord& draw, const SegmentClasses* classes, const DrawCaptureResult& result) -> void
    {
        if (classes == nullptr) return;

        text += std::format("    segment {}, slot classes (? = from the pointer only):", draw.Segment);
        std::size_t count{ 0 };
        for (const SlotId& slot : ListSlots())
        {
            const SlotClass* item{ FindSlotClass(classes, slot) };
            if (item == nullptr || ReadSlotValue(draw, slot).Pointer == 0) continue;

            if (count++ % k_ClassesPerLine == 0) text += "\n     ";
            text += std::format(" {} {},", DescribeSlot(slot), DescribeClass(*item));
        }

        text += '\n';
        for (const SlotId& slot : ListSlots())
        {
            const auto* constant{ FindConstant(draw, slot) };
            const SlotClass* item{ FindSlotClass(classes, slot) };
            if (constant == nullptr || item == nullptr || constant->Buffer == 0) continue;
            if (item->Kind != SlotClassKind::Object && item->Kind != SlotClassKind::Draw) continue;

            text += std::format("    shadow {} {} ({}, {}", DescribeSlot(slot), DescribeClass(*item), DescribeWriteState(constant->State), constant->ByteWidth);
            if (constant->State != WriteState::Hashed)
            {
                text += " bytes, no bytes kept)\n";
                continue;
            }

            const auto copy{ result.Copies.find(ShadowCopyKey{ constant->Buffer, constant->Hash }) };
            text += std::format(" bytes, fnv {:#018x}, copied {})\n", constant->Hash, copy == result.Copies.end() ? 0 : copy->second.size());
            if (copy != result.Copies.end()) AppendHex(text, copy->second);
        }
    }

    auto AppendDraw(std::string& text, const DrawRecord& draw, const SegmentClasses* classes, const DrawCaptureResult& result) -> void
    {
        text += std::format("draw {} pass {}: {}\n", draw.Position, DescribePassMark(draw.Brief.Pass), DescribeSignature(draw.Brief.Signature));
        text += std::format("    topology {}, gs {:#x}, hs {:#x}, ds {:#x}\n", draw.Topology, draw.GeometryShader, draw.HullShader, draw.DomainShader);

        for (std::size_t i{ 0 }; i < draw.VertexBuffers.size(); ++i)
        {
            const auto& buffer{ draw.VertexBuffers[i] };
            if (buffer.Buffer != 0) text += std::format("    vb{}: {:#x}, stride {}, offset {}, {} bytes\n", i, buffer.Buffer, buffer.Stride, buffer.Offset, buffer.ByteWidth);
        }

        if (draw.IndexBuffer.Buffer != 0)
        {
            text += std::format("    ib: {:#x}, format {}, offset {}, {} bytes\n", draw.IndexBuffer.Buffer, draw.IndexBuffer.Format, draw.IndexBuffer.Offset,
                draw.IndexBuffer.ByteWidth);
        }

        AppendConstants(text, "vs", draw.VertexConstants);
        AppendConstants(text, "ps", draw.PixelConstants);
        AppendResources(text, "vs", draw.VertexResources);
        AppendResources(text, "ps", draw.PixelResources);

        for (std::size_t i{ 0 }; i < draw.Targets.size(); ++i)
        {
            const auto& target{ draw.Targets[i] };
            if (target.Format != 0) text += std::format("    rtv{}: format {}, {}x{}, view {:#x}\n", i, target.Format, target.Width, target.Height, target.View);
        }

        text += std::format("    dsv: format {}, flags {}, {}x{}, view {:#x}, predicated {}\n", draw.Depth.Format, draw.Depth.Flags, draw.Depth.Width, draw.Depth.Height,
            draw.Depth.View, draw.IsPredicated);
        text += std::format("    blend {:#x}, depth stencil {:#x}, rasterizer {:#x}\n", draw.BlendState, draw.DepthStencilState, draw.RasterizerState);
        text += std::format("    blend factor ({}, {}, {}, {}), sample mask {:#x}, stencil ref {}\n", draw.BlendFactor[0], draw.BlendFactor[1], draw.BlendFactor[2], draw.BlendFactor[3],
            draw.SampleMask, draw.StencilRef);
        text += std::format("    viewports {}: {}, scissors {}: ({}, {}, {}, {})\n", draw.ViewportCount, DescribeViewport(draw.Viewport), draw.ScissorCount, draw.Scissor.Left,
            draw.Scissor.Top, draw.Scissor.Right, draw.Scissor.Bottom);
        for (std::size_t i{ 0 }; i < draw.VertexSamplers.size(); ++i)
        {
            if (draw.VertexSamplers[i] != 0) text += std::format("    vs sampler{}: {:#x}\n", i, draw.VertexSamplers[i]);
        }

        for (std::size_t i{ 0 }; i < draw.PixelSamplers.size(); ++i)
        {
            if (draw.PixelSamplers[i] != 0) text += std::format("    ps sampler{}: {:#x}\n", i, draw.PixelSamplers[i]);
        }

        AppendClasses(text, draw, classes, result);

        for (const StagedBuffer& staged : draw.Staged)
        {
            text += std::format("    staged {} slot {}: {:#x}, size {}, copied {}\n", DescribeStagedKind(staged.Kind), staged.Slot, staged.Buffer, staged.Size,
                staged.Bytes.size());
            if (staged.IsRepeat) text += std::format("      same bytes as the copy of draw {}\n", staged.RepeatOf);
            AppendHex(text, staged.Bytes);
        }
    }

    auto AppendTargets(std::string& text, const DrawSegment& segment) -> void
    {
        for (std::size_t i{ 0 }; i < segment.Shape.Targets.size(); ++i)
        {
            if (segment.Shape.Targets[i].Format != 0) text += std::format("    rtv{}: {}\n", i, DescribeTarget(segment.Shape.Targets[i], segment.Key.Targets[i]));
        }

        text += std::format("    dsv: {}\n", DescribeTarget(segment.Shape.Depth, segment.Key.Depth));
    }

    auto AppendSegments(std::string& text, const DrawCaptureResult& result) -> void
    {
        const auto& analysis{ result.Analysis };
        text += std::format("segments: frame A {}, frame B {}, frame C {} (a segment is draws in a row with the same render target views, depth stencil view and viewport 0)\n",
            analysis.SegmentsA.size(), analysis.SegmentsB.size(), analysis.SegmentsC.size());

        for (const DrawSegment& segment : analysis.SegmentsC)
        {
            text += std::format("segment {}: {} draws from {}, pass {}, {} draws of the target\n", segment.Index, segment.Count, segment.First, DescribePassMark(segment.Pass),
                segment.TargetDraws);
            AppendTargets(text, segment);
            text += std::format("    viewport {}\n", DescribeViewport(segment.Shape.Viewport));

            const auto pair{ std::ranges::find_if(analysis.Pairs, [&segment](const SegmentPair& item) { return item.Segment == segment.Index; }) };
            if (pair == analysis.Pairs.end()) continue;

            if (pair->Match < 0)
            {
                text += std::format("    pair in B: none ({} segments of this shape in C, {} in B)\n", pair->SameShapeInC, pair->SameShapeInB);
                continue;
            }

            text += std::format("    pair in B: segment {}, first draw {}, pointers {} ({} segments of this shape in C, {} in B{})\n", pair->Match, pair->FirstDraw,
                pair->ArePointersSame ? "the same" : "change", pair->SameShapeInC, pair->SameShapeInB, pair->SameShapeInC == pair->SameShapeInB ? "" : ", a guess");
        }
    }

    auto AppendSlotClasses(std::string& text, const DrawCaptureResult& result) -> void
    {
        text += "class of each slot the draws of a segment bind, for the segments with draws of the target (? = a value had a partial write, from the pointer only)\n";
        for (const SegmentClasses& classes : result.Analysis.Classes)
        {
            const auto segment{ std::ranges::find_if(result.Analysis.SegmentsC, [&classes](const DrawSegment& item) { return item.Index == classes.Segment; }) };
            if (segment == result.Analysis.SegmentsC.end()) continue;

            text += std::format("segment {}: {} draws, {} of the target\n", segment->Index, segment->Count, segment->TargetDraws);
            for (const SlotClass& item : classes.Slots)
            {
                text += std::format("  {}: {} (values in the segment {}, in the target {})\n", DescribeSlot(item.Slot), DescribeClass(item), item.ValuesInSegment, item.ValuesInTarget);
            }
        }
    }

    auto AppendBuffers(std::string& text, const DrawCaptureResult& result) -> void
    {
        std::map<std::uint64_t, std::set<std::string>> roles{};
        for (const DrawRecord& draw : result.FrameC)
        {
            if (!draw.IsDifference) continue;

            for (const SlotId& slot : ListSlots())
            {
                const bool isBuffer{ slot.Kind == SlotKind::VertexBuffer || slot.Kind == SlotKind::IndexBuffer || slot.Kind == SlotKind::VertexConstant ||
                    slot.Kind == SlotKind::PixelConstant || slot.Kind == SlotKind::VertexResource || slot.Kind == SlotKind::PixelResource };
                const SlotValue value{ ReadSlotValue(draw, slot) };
                if (isBuffer && value.Pointer != 0) roles[value.Pointer].insert(DescribeSlot(slot));
            }
        }

        text += "buffers and resources the draws of the target bind (writes are watched for constant and vertex buffers in frame C only)\n";
        for (const auto& [pointer, slots] : roles)
        {
            std::string joined{};
            for (const std::string& slot : slots) joined += (joined.empty() ? "" : ", ") + slot;

            const auto description{ result.States.find(pointer) };
            text += std::format("{:#x}: {}\n    {}\n", pointer, joined, description == result.States.end() ? "no description" : description->second);

            const auto writes{ result.Writes.find(pointer) };
            if (writes == result.Writes.end())
            {
                text += "    no write seen in the capture\n";
                continue;
            }

            text += std::format("    frame C: {} writes ({} map discard, {} map no overwrite, {} update subresource), last write {}\n", writes->second.Writes, writes->second.Discards,
                writes->second.NoOverwrites, writes->second.Updates, DescribeWriteState(writes->second.State));
        }
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto BuildCaptureText(const DrawCaptureResult& result) -> std::string
    {
        const DrawCaptureSummary summary{ SummarizeCapture(result) };

        std::string text{ "REG2d.A draw capture: target against hidden (segments, classes of the slots, shadow of the constant buffers)\n\nSUMMARY\n" };
        AppendSummary(text, result, summary);

        text += "\nSEGMENTS\n";
        AppendSegments(text, result);

        text += "\nSLOT CLASSES\n";
        AppendSlotClasses(text, result);

        text += "\nBUFFERS\n";
        AppendBuffers(text, result);

        text += "\nDRAWS (frame C, * marks the difference)\n";
        for (const DrawRecord& draw : result.FrameC)
        {
            text += std::format("{:5} {} pass {}: {}\n", draw.Position, draw.IsDifference ? '*' : ' ', DescribePassMark(draw.Brief.Pass), DescribeSignature(draw.Brief.Signature));
        }

        text += "\nSTATES\n";
        for (const auto& [pointer, description] : result.States) text += std::format("{:#x} {}\n", pointer, description);

        text += "\nDUMP of the draws of the difference\n";
        for (const DrawRecord& draw : result.FrameC)
        {
            if (!draw.IsDifference) continue;

            const auto classes{ std::ranges::find_if(result.Analysis.Classes, [&draw](const SegmentClasses& item) { return item.Segment == draw.Segment; }) };
            AppendDraw(text, draw, classes == result.Analysis.Classes.end() ? nullptr : &*classes, result);
        }

        return text;
    }
}