module Engine.Render.DrawCapture.System;
import :Dump;
import :Decision;

import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ConstantBufferBinding;
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawCaptureSummary;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSignature;
    using Engine::Render::DrawCapture::Type::ResourceBinding;
    using Engine::Render::DrawCapture::Type::StagedBuffer;
    using Engine::Render::DrawCapture::Type::StagedKind;

    using Engine::Render::DrawCapture::System::DescribePassMark;
    using Engine::Render::DrawCapture::System::SummarizeCapture;

    constexpr std::size_t k_HexBytesPerLine{ 32 };
    constexpr std::string_view k_HexDigits{ "0123456789abcdef" };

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

    auto AppendConstants(std::string& text, std::string_view stage, const auto& constants) -> void
    {
        for (std::size_t i{ 0 }; i < constants.size(); ++i)
        {
            const ConstantBufferBinding& binding{ constants[i] };
            if (binding.Buffer != 0) text += std::format("    {} cb{}: {:#x}, {} bytes\n", stage, i, binding.Buffer, binding.ByteWidth);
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

    auto AppendDraw(std::string& text, const DrawRecord& draw) -> void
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
            if (target.Format != 0) text += std::format("    rtv{}: format {}, {}x{}\n", i, target.Format, target.Width, target.Height);
        }

        text += std::format("    dsv: format {}, flags {}, predicated {}\n", draw.Depth.Format, draw.Depth.Flags, draw.IsPredicated);
        text += std::format("    blend {:#x}, depth stencil {:#x}, rasterizer {:#x}\n", draw.BlendState, draw.DepthStencilState, draw.RasterizerState);

        for (const StagedBuffer& staged : draw.Staged)
        {
            text += std::format("    staged {} slot {}: {:#x}, size {}, copied {}\n", DescribeStagedKind(staged.Kind), staged.Slot, staged.Buffer, staged.Size,
                staged.Bytes.size());
            if (staged.IsRepeat) text += std::format("      same bytes as the copy of draw {}\n", staged.RepeatOf);
            AppendHex(text, staged.Bytes);
        }
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto BuildCaptureText(const DrawCaptureResult& result) -> std::string
    {
        const DrawCaptureSummary summary{ SummarizeCapture(result) };

        std::string text{ "REG2a draw capture: target against hidden\n\nSUMMARY\n" };
        AppendSummary(text, result, summary);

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
            if (draw.IsDifference) AppendDraw(text, draw);
        }

        return text;
    }
}