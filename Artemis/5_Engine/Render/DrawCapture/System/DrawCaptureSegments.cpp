module Engine.Render.DrawCapture.System;
import :Segments;

import std;

namespace
{
    using Engine::Render::DrawCapture::Type::DrawCaptureResult;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSegment;
    using Engine::Render::DrawCapture::Type::SegmentClasses;
    using Engine::Render::DrawCapture::Type::SegmentKey;
    using Engine::Render::DrawCapture::Type::SegmentPair;
    using Engine::Render::DrawCapture::Type::SegmentShape;
    using Engine::Render::DrawCapture::Type::SlotClass;
    using Engine::Render::DrawCapture::Type::SlotClassKind;
    using Engine::Render::DrawCapture::Type::SlotId;
    using Engine::Render::DrawCapture::Type::SlotKind;
    using Engine::Render::DrawCapture::Type::SlotValue;
    using Engine::Render::DrawCapture::Type::TargetShape;
    using Engine::Render::DrawCapture::Type::WriteState;

    using Engine::Render::DrawCapture::Type::k_ConstantBufferSlots;
    using Engine::Render::DrawCapture::Type::k_ResourceSlots;
    using Engine::Render::DrawCapture::Type::k_SamplerSlots;
    using Engine::Render::DrawCapture::Type::k_TargetSlots;
    using Engine::Render::DrawCapture::Type::k_VertexBufferSlots;

    constexpr std::uint32_t k_HighShift{ 32 };

    auto MakeKey(const DrawRecord& draw) -> SegmentKey
    {
        SegmentKey key{ .Depth = draw.Depth.View, .Viewport = draw.Viewport };
        for (std::size_t i{ 0 }; i < k_TargetSlots; ++i) key.Targets[i] = draw.Targets[i].View;
        return key;
    }

    auto MakeShape(const DrawRecord& draw) -> SegmentShape
    {
        SegmentShape shape{ .Depth = TargetShape{ .Format = draw.Depth.Format, .Width = draw.Depth.Width, .Height = draw.Depth.Height }, .Viewport = draw.Viewport };
        for (std::size_t i{ 0 }; i < k_TargetSlots; ++i)
        {
            shape.Targets[i] = TargetShape{ .Format = draw.Targets[i].Format, .Width = draw.Targets[i].Width, .Height = draw.Targets[i].Height };
        }

        return shape;
    }

    auto MakeSlots() -> std::vector<SlotId>
    {
        std::vector<SlotId> slots{};
        const auto add = [&slots](SlotKind kind, std::size_t count)
        {
            for (std::size_t i{ 0 }; i < count; ++i) slots.push_back(SlotId{ .Kind = kind, .Index = static_cast<std::uint32_t>(i) });
        };

        add(SlotKind::VertexConstant, k_ConstantBufferSlots);
        add(SlotKind::PixelConstant, k_ConstantBufferSlots);
        add(SlotKind::VertexResource, k_ResourceSlots);
        add(SlotKind::PixelResource, k_ResourceSlots);
        add(SlotKind::VertexSampler, k_SamplerSlots);
        add(SlotKind::PixelSampler, k_SamplerSlots);
        add(SlotKind::VertexBuffer, k_VertexBufferSlots);
        for (const SlotKind kind : { SlotKind::IndexBuffer, SlotKind::VertexShader, SlotKind::PixelShader, SlotKind::GeometryShader, SlotKind::HullShader,
            SlotKind::DomainShader, SlotKind::InputLayout, SlotKind::BlendState, SlotKind::DepthStencilState, SlotKind::RasterizerState })
        {
            add(kind, 1);
        }

        return slots;
    }

    auto ResourceValue(const Engine::Render::DrawCapture::Type::ResourceBinding& binding) -> SlotValue
    {
        const std::uint64_t range{ binding.IsBuffer ? (static_cast<std::uint64_t>(binding.FirstElement) << k_HighShift) | binding.NumElements : 0ull };
        return SlotValue{ .Pointer = binding.Resource, .Extra = range };
    }

    // return: Whether two values are the same. Two values of one buffer where one has a partial write cannot be told apart, they count as the same and set
    // isUncertain.
    auto IsSameValue(const SlotValue& a, const SlotValue& b, bool& isUncertain) -> bool
    {
        if (a.Pointer == 0 || b.Pointer == 0) return a.Pointer == b.Pointer;
        if (a.Pointer != b.Pointer || a.Extra != b.Extra) return false;

        if (a.State == WriteState::Partial || b.State == WriteState::Partial)
        {
            isUncertain = true;
            return true;
        }

        return a.State == b.State && (a.State != WriteState::Hashed || a.Hash == b.Hash);
    }

    // What tells two values apart when they are counted.
    auto ValueKey(const SlotValue& value) -> std::array<std::uint64_t, 3>
    {
        return { value.Pointer, value.State == WriteState::Hashed ? value.Hash : 0ull, value.Extra };
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto AssignSegments(std::vector<DrawRecord>& draws) -> std::vector<DrawSegment>
    {
        std::vector<DrawSegment> segments{};
        for (std::size_t i{ 0 }; i < draws.size(); ++i)
        {
            DrawRecord& draw{ draws[i] };
            const SegmentKey key{ MakeKey(draw) };
            if (segments.empty() || !(segments.back().Key == key))
            {
                segments.push_back(DrawSegment{ .Index = static_cast<std::int32_t>(segments.size()), .First = static_cast<std::uint32_t>(i), .Key = key,
                    .Shape = MakeShape(draw), .Pass = draw.Brief.Pass });
            }

            DrawSegment& segment{ segments.back() };
            ++segment.Count;
            if (draw.IsDifference) ++segment.TargetDraws;
            draw.Segment = segment.Index;
        }

        return segments;
    }

    auto ListSlots() -> const std::vector<SlotId>&
    {
        static const std::vector<SlotId> s_Slots{ MakeSlots() };
        return s_Slots;
    }

    auto ReadSlotValue(const DrawRecord& draw, const SlotId& slot) -> SlotValue
    {
        const std::size_t i{ slot.Index };
        switch (slot.Kind)
        {
        case SlotKind::VertexConstant: return SlotValue{ .Pointer = draw.VertexConstants[i].Buffer, .State = draw.VertexConstants[i].State, .Hash = draw.VertexConstants[i].Hash };
        case SlotKind::PixelConstant: return SlotValue{ .Pointer = draw.PixelConstants[i].Buffer, .State = draw.PixelConstants[i].State, .Hash = draw.PixelConstants[i].Hash };
        case SlotKind::VertexResource: return ResourceValue(draw.VertexResources[i]);
        case SlotKind::PixelResource: return ResourceValue(draw.PixelResources[i]);
        case SlotKind::VertexSampler: return SlotValue{ .Pointer = draw.VertexSamplers[i] };
        case SlotKind::PixelSampler: return SlotValue{ .Pointer = draw.PixelSamplers[i] };
        case SlotKind::VertexBuffer:
            return SlotValue{ .Pointer = draw.VertexBuffers[i].Buffer, .Extra = (static_cast<std::uint64_t>(draw.VertexBuffers[i].Stride) << k_HighShift) | draw.VertexBuffers[i].Offset };
        case SlotKind::IndexBuffer:
            return SlotValue{ .Pointer = draw.IndexBuffer.Buffer, .Extra = (static_cast<std::uint64_t>(draw.IndexBuffer.Format) << k_HighShift) | draw.IndexBuffer.Offset };
        case SlotKind::VertexShader: return SlotValue{ .Pointer = draw.Brief.Signature.VertexShader };
        case SlotKind::PixelShader: return SlotValue{ .Pointer = draw.Brief.Signature.PixelShader };
        case SlotKind::GeometryShader: return SlotValue{ .Pointer = draw.GeometryShader };
        case SlotKind::HullShader: return SlotValue{ .Pointer = draw.HullShader };
        case SlotKind::DomainShader: return SlotValue{ .Pointer = draw.DomainShader };
        case SlotKind::InputLayout: return SlotValue{ .Pointer = draw.Brief.Signature.InputLayout };
        case SlotKind::BlendState: return SlotValue{ .Pointer = draw.BlendState };
        case SlotKind::DepthStencilState: return SlotValue{ .Pointer = draw.DepthStencilState };
        case SlotKind::RasterizerState: return SlotValue{ .Pointer = draw.RasterizerState };
        }

        return SlotValue{};
    }

    auto DescribeSlot(const SlotId& slot) -> std::string
    {
        switch (slot.Kind)
        {
        case SlotKind::VertexConstant: return std::format("vs cb{}", slot.Index);
        case SlotKind::PixelConstant: return std::format("ps cb{}", slot.Index);
        case SlotKind::VertexResource: return std::format("vs srv{}", slot.Index);
        case SlotKind::PixelResource: return std::format("ps srv{}", slot.Index);
        case SlotKind::VertexSampler: return std::format("vs sampler{}", slot.Index);
        case SlotKind::PixelSampler: return std::format("ps sampler{}", slot.Index);
        case SlotKind::VertexBuffer: return std::format("vb{}", slot.Index);
        case SlotKind::IndexBuffer: return "ib";
        case SlotKind::VertexShader: return "vs shader";
        case SlotKind::PixelShader: return "ps shader";
        case SlotKind::GeometryShader: return "gs shader";
        case SlotKind::HullShader: return "hs shader";
        case SlotKind::DomainShader: return "ds shader";
        case SlotKind::InputLayout: return "input layout";
        case SlotKind::BlendState: return "blend";
        case SlotKind::DepthStencilState: return "depth stencil";
        case SlotKind::RasterizerState: return "rasterizer";
        }

        return "?";
    }

    auto DescribeSlotClass(SlotClassKind kind) -> std::string_view
    {
        switch (kind)
        {
        case SlotClassKind::Absent: return "ABSENT";
        case SlotClassKind::Global: return "GLOBAL";
        case SlotClassKind::Object: return "OBJECT";
        case SlotClassKind::Draw: return "DRAW";
        }

        return "?";
    }

    auto ClassifySegment(std::span<const DrawRecord> draws, const DrawSegment& segment) -> SegmentClasses
    {
        SegmentClasses classes{ .Segment = segment.Index };
        const std::size_t end{ (std::min)(draws.size(), static_cast<std::size_t>(segment.First) + segment.Count) };

        for (const SlotId& slot : ListSlots())
        {
            SlotValue referenceAll{};
            SlotValue referenceTarget{};
            bool hasReferenceAll{ false };
            bool hasReferenceTarget{ false };
            bool isBound{ false };
            bool isTargetBound{ false };
            bool isAllSame{ true };
            bool isTargetSame{ true };
            bool isUncertain{ false };
            std::set<std::array<std::uint64_t, 3>> inSegment{};
            std::set<std::array<std::uint64_t, 3>> inTarget{};

            for (std::size_t i{ segment.First }; i < end; ++i)
            {
                const DrawRecord& draw{ draws[i] };
                const SlotValue value{ ReadSlotValue(draw, slot) };

                if (value.Pointer != 0)
                {
                    isBound = true;
                    if (!hasReferenceAll)
                    {
                        referenceAll = value;
                        hasReferenceAll = true;
                    }
                    else if (!IsSameValue(referenceAll, value, isUncertain)) isAllSame = false;

                    inSegment.insert(ValueKey(value));
                }

                if (!draw.IsDifference) continue;

                if (value.Pointer != 0)
                {
                    isTargetBound = true;
                    inTarget.insert(ValueKey(value));
                }

                if (!hasReferenceTarget)
                {
                    referenceTarget = value;
                    hasReferenceTarget = true;
                }
                else if (!IsSameValue(referenceTarget, value, isUncertain)) isTargetSame = false;
            }

            if (!isBound) continue;

            SlotClassKind kind{ SlotClassKind::Draw };
            if (!isTargetBound) kind = SlotClassKind::Absent;
            else if (isTargetSame) kind = isAllSame ? SlotClassKind::Global : SlotClassKind::Object;

            classes.Slots.push_back(SlotClass{ .Slot = slot, .Kind = kind, .IsUncertain = isUncertain, .ValuesInSegment = static_cast<std::uint32_t>(inSegment.size()),
                .ValuesInTarget = static_cast<std::uint32_t>(inTarget.size()) });
        }

        return classes;
    }

    auto PairSegments(const std::vector<DrawSegment>& frameC, const std::vector<DrawSegment>& frameB) -> std::vector<SegmentPair>
    {
        std::vector<SegmentPair> pairs{};
        for (const DrawSegment& segment : frameC)
        {
            if (segment.TargetDraws == 0) continue;

            std::uint32_t before{ 0 };
            std::uint32_t inC{ 0 };
            for (const DrawSegment& other : frameC)
            {
                if (!(other.Shape == segment.Shape)) continue;

                ++inC;
                if (other.Index < segment.Index) ++before;
            }

            std::uint32_t inB{ 0 };
            const DrawSegment* match{ nullptr };
            for (const DrawSegment& other : frameB)
            {
                if (!(other.Shape == segment.Shape)) continue;

                if (inB == before) match = &other;
                ++inB;
            }

            SegmentPair pair{ .Segment = segment.Index, .SameShapeInC = inC, .SameShapeInB = inB };
            if (match != nullptr)
            {
                pair.Match = match->Index;
                pair.FirstDraw = match->First;
                pair.ArePointersSame = match->Key == segment.Key;
            }

            pairs.push_back(pair);
        }

        return pairs;
    }

    auto AnalyzeCapture(DrawCaptureResult& result) -> void
    {
        result.Analysis = {};
        result.Analysis.SegmentsA = AssignSegments(result.StateA);
        result.Analysis.SegmentsB = AssignSegments(result.StateB);
        result.Analysis.SegmentsC = AssignSegments(result.FrameC);

        for (const DrawSegment& segment : result.Analysis.SegmentsC)
        {
            if (segment.TargetDraws > 0) result.Analysis.Classes.push_back(ClassifySegment(result.FrameC, segment));
        }

        result.Analysis.Pairs = PairSegments(result.Analysis.SegmentsC, result.Analysis.SegmentsB);
    }
}