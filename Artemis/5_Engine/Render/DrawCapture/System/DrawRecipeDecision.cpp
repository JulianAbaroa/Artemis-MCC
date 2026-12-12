module Engine.Render.DrawCapture.System;
import :RecipeDecision;

import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ConstantBufferBinding;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSegment;
    using Engine::Render::DrawCapture::Type::EmitChoice;
    using Engine::Render::DrawCapture::Type::EmitDecision;
    using Engine::Render::DrawCapture::Type::ExcludedShape;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::k_InstanceConstants;
    using Engine::Render::DrawCapture::Type::k_InstanceFallbackCount;
    using Engine::Render::DrawCapture::Type::RecipeExclusion;
    using Engine::Render::DrawCapture::Type::RecipeFrameCounts;
    using Engine::Render::DrawCapture::Type::RecipeLive;
    using Engine::Render::DrawCapture::Type::RecipePlan;
    using Engine::Render::DrawCapture::Type::RecipePlanDraw;
    using Engine::Render::DrawCapture::Type::RecipeShape;
    using Engine::Render::DrawCapture::Type::RecipeSource;
    using Engine::Render::DrawCapture::Type::RecipeState;
    using Engine::Render::DrawCapture::Type::SegmentAnalysis;
    using Engine::Render::DrawCapture::Type::SegmentShape;
    using Engine::Render::DrawCapture::Type::SlotClass;
    using Engine::Render::DrawCapture::Type::SlotClassKind;
    using Engine::Render::DrawCapture::Type::SlotKind;
    using Engine::Render::DrawCapture::Type::WriteState;

    using Engine::Render::DrawCapture::Type::k_NoPassMark;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_RecipeHookTargets;
    using Engine::Render::DrawCapture::Type::k_RecipeHookTargetsAndUavs;
    using Engine::Render::DrawCapture::Type::k_RecipeHookViewports;
    using Engine::Render::DrawCapture::Type::k_RecipeFirstCopiedVertexSlot;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxCopyBytes;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxDraws;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxShapes;

    auto FindSegment(const SegmentAnalysis& analysis, std::int32_t index) -> const DrawSegment*
    {
        if (index < 0 || static_cast<std::size_t>(index) >= analysis.SegmentsC.size()) return nullptr;
        return &analysis.SegmentsC[static_cast<std::size_t>(index)];
    }

    auto FindShape(const std::vector<RecipeShape>& shapes, const SegmentShape& shape) -> std::int32_t
    {
        for (std::size_t i{ 0 }; i < shapes.size(); ++i)
        {
            if (shapes[i].Shape == shape) return static_cast<std::int32_t>(i);
        }

        return -1;
    }

    template <typename Array>
    auto SetLive(Array& flags, std::uint32_t index) -> void
    {
        if (index < flags.size()) flags[index] = true;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto ExcludeRecipeDraw(const DrawRecord& draw) -> RecipeExclusion
    {
        if (draw.GeometryShader != 0 || draw.HullShader != 0 || draw.DomainShader != 0) return RecipeExclusion::OtherShader;
        // P8: a plain Draw is kept (the flag cloth), the instanced one is not.
        const DrawKind kind{ draw.Brief.Signature.Kind };
        if (kind != DrawKind::DrawIndexed && kind != DrawKind::DrawIndexedInstanced && kind != DrawKind::Draw) return RecipeExclusion::NotIndexed;
        if (draw.VertexConstants[k_PaletteSlot].Buffer == 0) return RecipeExclusion::NoPalette;
        return RecipeExclusion::None;
    }

    auto CanKeepRecipeDraw(std::size_t kept) -> bool
    {
        return kept < k_RecipeMaxDraws;
    }

    auto CanKeepRecipeBytes(std::uint64_t used, std::uint64_t added) -> bool
    {
        return used <= k_RecipeMaxCopyBytes && added <= k_RecipeMaxCopyBytes - used;
    }

    auto PlanRecipe(std::span<const DrawRecord> records, const SegmentAnalysis& analysis) -> RecipePlan
    {
        RecipePlan plan{};

        // The shapes of the segments of C with draws of the target that have a pair in B (without the pass: that is the one of each draw).
        std::vector<SegmentShape> emittable{};
        for (const auto& pair : analysis.Pairs)
        {
            const DrawSegment* segment{ FindSegment(analysis, pair.Segment) };
            if (segment == nullptr || pair.Match < 0 || segment->TargetDraws == 0) continue;
            if (std::ranges::find(emittable, segment->Shape) == emittable.end()) emittable.push_back(segment->Shape);
        }

        std::size_t kept{ 0 };
        for (std::size_t i{ 0 }; i < records.size(); ++i)
        {
            const DrawRecord& draw{ records[i] };
            RecipePlanDraw item{ .Record = static_cast<std::uint32_t>(i) };

            // The shape of a draw is the one of its segment with the pass mark of the draw: the opaque and the transparent draws are not the same shape.
            const DrawSegment* segment{ FindSegment(analysis, draw.Segment) };
            std::int32_t shape{ -1 };
            if (segment != nullptr && std::ranges::find(emittable, segment->Shape) != emittable.end())
            {
                SegmentShape key{ segment->Shape };
                key.Pass = draw.Brief.Pass;
                shape = FindShape(plan.Shapes, key);
                if (shape < 0 && plan.Shapes.size() < k_RecipeMaxShapes)
                {
                    plan.Shapes.push_back(RecipeShape{ .Shape = key });
                    shape = static_cast<std::int32_t>(plan.Shapes.size() - 1);
                }
            }

            if (shape < 0)
            {
                item.Exclusion = RecipeExclusion::NotEmittableShape;
                if (segment != nullptr)
                {
                    const auto found{ std::ranges::find_if(plan.OutOfShape, [segment](const ExcludedShape& other) { return other.Shape == segment->Shape; }) };
                    if (found != plan.OutOfShape.end()) ++found->Draws;
                    else plan.OutOfShape.push_back(ExcludedShape{ .Shape = segment->Shape, .Draws = 1 });
                }
            }
            else
            {
                item.Shape = shape;
                item.Exclusion = ExcludeRecipeDraw(draw);
                if (item.Exclusion == RecipeExclusion::None && !CanKeepRecipeDraw(kept)) item.Exclusion = RecipeExclusion::TooManyDraws;
                if (item.Exclusion == RecipeExclusion::None)
                {
                    ++kept;
                    ++plan.Shapes[static_cast<std::size_t>(shape)].Draws;
                }
            }

            if (item.Exclusion != RecipeExclusion::None) ++plan.Excluded[static_cast<std::size_t>(item.Exclusion)];
            plan.Draws.push_back(item);
        }

        // The classes of each shape come from the largest segment of its shape (without the pass) with draws of the target, the one of its own pass first.
        for (RecipeShape& shape : plan.Shapes)
        {
            SegmentShape plain{ shape.Shape };
            plain.Pass = k_NoPassMark;

            const DrawSegment* largest{ nullptr };
            bool isOwnPass{ false };
            for (const DrawSegment& segment : analysis.SegmentsC)
            {
                if (segment.TargetDraws == 0 || !(segment.Shape == plain)) continue;

                const bool isOwn{ segment.Pass == shape.Shape.Pass };
                if (largest == nullptr || (isOwn && !isOwnPass) || (isOwn == isOwnPass && segment.Count > largest->Count))
                {
                    largest = &segment;
                    isOwnPass = isOwn;
                }
            }

            if (largest == nullptr) continue;

            shape.Largest = largest->Index;
            const auto classes{ std::ranges::find_if(analysis.Classes, [largest](const auto& item) { return item.Segment == largest->Index; }) };
            if (classes != analysis.Classes.end()) shape.Classes = classes->Slots;
        }

        return plan;
    }

    auto MakeRecipeLive(const std::vector<SlotClass>& classes) -> RecipeLive
    {
        RecipeLive live{};
        for (const SlotClass& item : classes)
        {
            if (item.Kind != SlotClassKind::Global) continue;

            const std::uint32_t index{ item.Slot.Index };
            switch (item.Slot.Kind)
            {
            case SlotKind::VertexConstant: SetLive(live.VertexConstants, index); break;
            case SlotKind::PixelConstant: SetLive(live.PixelConstants, index); break;
            case SlotKind::VertexResource: SetLive(live.VertexResources, index); break;
            case SlotKind::PixelResource: SetLive(live.PixelResources, index); break;
            case SlotKind::VertexSampler: SetLive(live.VertexSamplers, index); break;
            case SlotKind::PixelSampler: SetLive(live.PixelSamplers, index); break;
            case SlotKind::VertexBuffer: SetLive(live.VertexBuffers, index); break;
            case SlotKind::IndexBuffer: live.IsIndexBuffer = true; break;
            case SlotKind::VertexShader: live.IsVertexShader = true; break;
            case SlotKind::PixelShader: live.IsPixelShader = true; break;
            case SlotKind::InputLayout: live.IsInputLayout = true; break;
            case SlotKind::BlendState: live.IsBlendState = true; break;
            case SlotKind::DepthStencilState: live.IsDepthStencilState = true; break;
            case SlotKind::RasterizerState: live.IsRasterizerState = true; break;
            default: break;
            }
        }

        return live;
    }

    auto CountLiveSlots(const RecipeLive& live) -> std::uint32_t
    {
        const auto count = [](const auto& flags) { return static_cast<std::uint32_t>(std::ranges::count(flags, true)); };
        return count(live.VertexConstants) + count(live.PixelConstants) + count(live.VertexResources) + count(live.PixelResources) + count(live.VertexSamplers) +
            count(live.PixelSamplers) + count(live.VertexBuffers) + (live.IsIndexBuffer ? 1u : 0u) + (live.IsVertexShader ? 1u : 0u) + (live.IsPixelShader ? 1u : 0u) +
            (live.IsInputLayout ? 1u : 0u) + (live.IsBlendState ? 1u : 0u) + (live.IsDepthStencilState ? 1u : 0u) + (live.IsRasterizerState ? 1u : 0u);
    }

    auto ChooseConstantSource(const ConstantBufferBinding& binding, bool isLive, bool isPalette) -> RecipeSource
    {
        if (isPalette) return RecipeSource::Palette;
        if (isLive) return RecipeSource::Live;
        if (binding.Buffer == 0) return RecipeSource::Empty;

        switch (binding.State)
        {
        case WriteState::Static: return RecipeSource::Engine;
        case WriteState::Hashed: return RecipeSource::Copy;
        case WriteState::Partial: return RecipeSource::GpuCopy;
        }

        return RecipeSource::Empty;
    }

    auto IsVertexBufferCopied(const RecipeShape& shape, std::uint32_t slot) -> bool
    {
        if (slot < k_RecipeFirstCopiedVertexSlot) return false;

        const auto found{ std::ranges::find_if(shape.Classes, [slot](const SlotClass& item) { return item.Slot.Kind == SlotKind::VertexBuffer && item.Slot.Index == slot; }) };
        return found != shape.Classes.end() && found->Kind == SlotClassKind::Object;
    }

    auto DecideEmission(std::span<const SegmentShape> shapes, const SegmentShape& current, bool isNewEpoch, std::uint32_t emittedMask) -> EmitChoice
    {
        if (shapes.empty()) return EmitChoice{ .Decision = EmitDecision::NoRecipe };
        if (!isNewEpoch) return EmitChoice{ .Decision = EmitDecision::SameEpoch };

        for (std::size_t i{ 0 }; i < shapes.size(); ++i)
        {
            if (!(shapes[i] == current)) continue;

            if (i < 32 && (emittedMask & (1u << i)) != 0) return EmitChoice{ .Decision = EmitDecision::AlreadyEmitted, .Shape = i };
            return EmitChoice{ .Decision = EmitDecision::Emit, .Shape = i };
        }

        return EmitChoice{ .Decision = EmitDecision::NotRecipeShape };
    }

    auto DecideInstancing(bool isOldPath, bool isVertexShaderLive, DrawKind kind, std::size_t paletteBytes, bool hasBuffer) -> InstanceFallback
    {
        if (isOldPath) return InstanceFallback::SwitchedOff;
        if (isVertexShaderLive) return InstanceFallback::VsLive;
        if (kind != DrawKind::DrawIndexed) return InstanceFallback::NotPlain;
        constexpr std::size_t float4Bytes{ 16 };
        if (paletteBytes == 0 || (paletteBytes % float4Bytes) != 0 || paletteBytes / float4Bytes > k_InstanceConstants) return InstanceFallback::BadPalette;
        if (!hasBuffer) return InstanceFallback::NoBuffer;
        return InstanceFallback::None;
    }

    auto ChooseInstanceBatch(std::uint32_t stepFloat4s, std::uint32_t remaining) -> std::uint32_t
    {
        if (stepFloat4s == 0 || stepFloat4s > k_InstanceConstants) return 0;
        return (std::min)(remaining, k_InstanceConstants / stepFloat4s);
    }

    auto SummarizeRecipeFrames(const std::vector<RecipeFrameCounts>& frames, DrawRecipeStatus status) -> DrawRecipeStatus
    {
        if (frames.empty()) return status;

        double emissions{ 0 };
        double draws{ 0 };
        double skipped{ 0 };
        double noSet{ 0 };
        double hazards{ 0 };
        double ghosts{ 0 };
        double microseconds{ 0 };
        double calls{ 0 };
        double batches{ 0 };
        double instanced{ 0 };
        double oldPath{ 0 };
        double theaterGhosts{ 0 };
        double theaterMissing{ 0 };
        double teamColored{ 0 };
        std::array<double, k_InstanceFallbackCount> fallbacks{};
        for (const RecipeFrameCounts& frame : frames)
        {
            calls += frame.DrawCalls;
            batches += frame.InstancedBatches;
            instanced += frame.InstancedGhostDraws;
            oldPath += frame.OldPathGhostDraws;
            theaterGhosts += frame.TheaterGhosts;
            theaterMissing += frame.TheaterMissing;
            teamColored += frame.TeamColored;
            for (std::size_t i{ 0 }; i < k_InstanceFallbackCount; ++i) fallbacks[i] += frame.Fallbacks[i];
            emissions += frame.Emissions;
            draws += frame.Draws;
            skipped += frame.SkippedDraws;
            noSet += frame.NoSet;
            hazards += frame.SrvHazards;
            ghosts += frame.Ghosts;
            microseconds += frame.Microseconds;
        }

        const double count{ static_cast<double>(frames.size()) };
        status.DrawCallsPerFrame = static_cast<float>(calls / count);
        status.InstancedBatchesPerFrame = static_cast<float>(batches / count);
        status.InstancedGhostDrawsPerFrame = static_cast<float>(instanced / count);
        status.OldPathGhostDrawsPerFrame = static_cast<float>(oldPath / count);
        status.TheaterGhostsPerFrame = static_cast<float>(theaterGhosts / count);
        status.TheaterMissingPerFrame = static_cast<float>(theaterMissing / count);
        status.TeamColoredPerFrame = static_cast<float>(teamColored / count);
        for (std::size_t i{ 0 }; i < k_InstanceFallbackCount; ++i) status.FallbacksPerFrame[i] = static_cast<float>(fallbacks[i] / count);
        status.EmissionsPerFrame = static_cast<float>(emissions / count);
        status.DrawsPerFrame = static_cast<float>(draws / count);
        status.SkippedPerFrame = static_cast<float>(skipped / count);
        status.NoSetPerFrame = static_cast<float>(noSet / count);
        status.SrvHazardsPerFrame = static_cast<float>(hazards / count);
        status.MicrosecondsPerFrame = static_cast<float>(microseconds / count);
        status.GhostsPerFrame = static_cast<float>(ghosts / count);
        status.MicrosecondsPerGhost = ghosts > 0 ? static_cast<float>(microseconds / ghosts) : 0.0f;
        status.MicrosecondsPerDraw = draws > 0 ? static_cast<float>(microseconds / draws) : 0.0f;
        return status;
    }

    auto CollidesWithOutput(std::uint64_t resource, std::span<const std::uint64_t> outputs) -> bool
    {
        return resource != 0 && std::ranges::find(outputs, resource) != outputs.end();
    }

    auto DescribeMissingHooks(std::uint32_t mask) -> std::string
    {
        std::string names{};
        const auto add = [&names, mask](std::uint32_t bit, std::string_view name)
        {
            if ((mask & bit) == 0) return;
            if (!names.empty()) names += ", ";
            names += name;
        };

        add(k_RecipeHookTargets, "OMSetRenderTargets");
        add(k_RecipeHookTargetsAndUavs, "OMSetRenderTargetsAndUnorderedAccessViews");
        add(k_RecipeHookViewports, "RSSetViewports");
        return names;
    }

    auto DescribeRecipeExclusion(RecipeExclusion exclusion) -> std::string_view
    {
        switch (exclusion)
        {
        case RecipeExclusion::None: return "none";
        case RecipeExclusion::OtherShader: return "geometry, hull or domain shader";
        case RecipeExclusion::NotIndexed: return "not indexed";
        case RecipeExclusion::NoPalette: return "no palette in cb12";
        case RecipeExclusion::NotEmittableShape: return "shape with no pair in the hidden frame";
        case RecipeExclusion::TooManyDraws: return "too many draws";
        case RecipeExclusion::NoMatch: return "palette matches no list";
        case RecipeExclusion::NoCopy: return "no copy of a constant buffer";
        case RecipeExclusion::TooManyBytes: return "too many bytes of copies";
        }

        return "?";
    }

    auto DescribeInstanceFallback(InstanceFallback reason) -> std::string_view
    {
        switch (reason)
        {
        case InstanceFallback::None: return "instanced";
        case InstanceFallback::NoBytecode: return "no bytecode";
        case InstanceFallback::PatchRefused: return "patch refused";
        case InstanceFallback::DeviceRefused: return "device refused";
        case InstanceFallback::SwitchedOff: return "old path switch";
        case InstanceFallback::NotPlain: return "not a plain indexed draw";
        case InstanceFallback::BadPalette: return "palette size";
        case InstanceFallback::NoBuffer: return "no buffer";
        case InstanceFallback::VsLive: return "vertex shader slot is live";
        }
        return "unknown";
    }

    auto DescribeRecipeState(RecipeState state) -> std::string_view
    {
        switch (state)
        {
        case RecipeState::Off: return "off";
        case RecipeState::NoRecipe: return "on, no recipe";
        case RecipeState::Emitting: return "emitting";
        case RecipeState::Capturing: return "capturing";
        case RecipeState::Failed: return "failed";
        }

        return "?";
    }
}