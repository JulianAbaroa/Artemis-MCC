module;

#include <d3d11_1.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :RecipeObjects;
import :RecipeDecision;
import :PaletteMap;
import :CloneDecision;
import :Segments;
import :TheaterGhosts;

import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::DrawCapture::Type::AttachedMatch;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::DrawSignature;
    using Engine::Render::DrawCapture::Type::EmissionSaved;
    using Engine::Render::DrawCapture::Type::PaletteMatch;
    using Engine::Render::DrawCapture::Type::PlainDrawNote;
    using Engine::Render::DrawCapture::Type::Recipe;
    using Engine::Render::DrawCapture::Type::RecipeCapture;
    using Engine::Render::DrawCapture::Type::RecipeDraw;
    using Engine::Render::DrawCapture::Type::RecipeExclusion;
    using Engine::Render::DrawCapture::Type::RecipeLive;
    using Engine::Render::DrawCapture::Type::RecipePlan;
    using Engine::Render::DrawCapture::Type::RecipeShapeData;
    using Engine::Render::DrawCapture::Type::RecipeSource;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::ShadowCopyKey;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetSet;
    using Engine::Render::DrawCapture::Type::TeamColorMatch;
    using Engine::Render::DrawCapture::Type::WriteState;

    using Engine::Render::DrawCapture::Type::k_ConstantBufferSlots;
    using Engine::Render::DrawCapture::Type::k_ConstantBytes;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_RecipeFirstCopiedVertexSlot;
    using Engine::Render::DrawCapture::Type::k_RecipeMaxStreamedBytes;
    using Engine::Render::DrawCapture::Type::k_RecipeVertexCopyBytes;
    using Engine::Render::DrawCapture::Type::k_ResourceSlots;
    using Engine::Render::DrawCapture::Type::k_SamplerSlots;
    using Engine::Render::DrawCapture::Type::k_TargetSlots;
    using Engine::Render::DrawCapture::Type::k_TeamColorSlot;
    using Engine::Render::DrawCapture::Type::k_VertexBufferSlots;

    // The largest buffer that is copied whole to a constant buffer of ours (4096 constants).
    constexpr std::uint32_t k_MaxConstantBytes{ 65536 };

    // Turns the predication off for as long as it lives and puts it back, because a predicated copy may be skipped by the GPU.
    class PredicationOff
    {
    public:
        explicit PredicationOff(ID3D11DeviceContext* context) : m_Context(context)
        {
            m_Context->GetPredication(m_Predicate.GetAddressOf(), &m_Value);
            if (m_Predicate != nullptr) m_Context->SetPredication(nullptr, FALSE);
        }

        ~PredicationOff()
        {
            if (m_Predicate != nullptr) m_Context->SetPredication(m_Predicate.Get(), m_Value);
        }

        PredicationOff(const PredicationOff&) = delete;
        auto operator=(const PredicationOff&) -> PredicationOff& = delete;

    private:
        ID3D11DeviceContext* m_Context{ nullptr };
        ComPtr<ID3D11Predicate> m_Predicate{};
        BOOL m_Value{ FALSE };
    };

    // Reads the constant buffers of one stage with their ranges. A binding that is not ranged has a range of zero.
    template <typename Get, typename Get1>
    auto ReadConstants(ID3D11DeviceContext1* context1, std::array<ComPtr<ID3D11Buffer>, k_ConstantBufferSlots>& buffers, std::array<UINT, k_ConstantBufferSlots>& first,
        std::array<UINT, k_ConstantBufferSlots>& count, Get get, Get1 get1) -> void
    {
        ID3D11Buffer* raw[k_ConstantBufferSlots]{};
        UINT firsts[k_ConstantBufferSlots]{};
        UINT counts[k_ConstantBufferSlots]{};
        if (context1 != nullptr) get1(raw, firsts, counts);
        else get(raw);

        for (std::size_t i{ 0 }; i < k_ConstantBufferSlots; ++i)
        {
            buffers[i].Attach(raw[i]);
            first[i] = 0;
            count[i] = 0;
            if (context1 == nullptr || buffers[i] == nullptr) continue;

            D3D11_BUFFER_DESC desc{};
            buffers[i]->GetDesc(&desc);
            if (!Engine::Render::DrawCapture::System::NeedsRangedBind(firsts[i], counts[i], desc.ByteWidth)) continue;

            first[i] = firsts[i];
            count[i] = counts[i];
        }
    }

    template <typename View, std::size_t Count>
    auto AttachAll(View* (&raw)[Count], std::array<ComPtr<View>, Count>& target) -> void
    {
        for (std::size_t i{ 0 }; i < Count; ++i) target[i].Attach(raw[i]);
    }

    // Reads the state a draw is made with into the draw (not the arguments).
    auto ReadBound(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, RecipeDraw& draw) -> void
    {
        context->VSGetShader(draw.VertexShader.GetAddressOf(), nullptr, nullptr);
        context->PSGetShader(draw.PixelShader.GetAddressOf(), nullptr, nullptr);
        context->IAGetInputLayout(draw.Layout.GetAddressOf());

        D3D11_PRIMITIVE_TOPOLOGY topology{ D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED };
        context->IAGetPrimitiveTopology(&topology);
        draw.Topology = topology;

        ID3D11Buffer* vertexBuffers[k_VertexBufferSlots]{};
        context->IAGetVertexBuffers(0, static_cast<UINT>(k_VertexBufferSlots), vertexBuffers, draw.Strides.data(), draw.Offsets.data());
        AttachAll(vertexBuffers, draw.VertexBuffers);
        context->IAGetIndexBuffer(draw.IndexBuffer.GetAddressOf(), &draw.IndexFormat, &draw.IndexOffset);

        ReadConstants(context1, draw.VertexConstants, draw.VertexFirst, draw.VertexCount,
            [context](ID3D11Buffer** raw) { context->VSGetConstantBuffers(0, static_cast<UINT>(k_ConstantBufferSlots), raw); },
            [context1](ID3D11Buffer** raw, UINT* first, UINT* count) { context1->VSGetConstantBuffers1(0, static_cast<UINT>(k_ConstantBufferSlots), raw, first, count); });
        ReadConstants(context1, draw.PixelConstants, draw.PixelFirst, draw.PixelCount,
            [context](ID3D11Buffer** raw) { context->PSGetConstantBuffers(0, static_cast<UINT>(k_ConstantBufferSlots), raw); },
            [context1](ID3D11Buffer** raw, UINT* first, UINT* count) { context1->PSGetConstantBuffers1(0, static_cast<UINT>(k_ConstantBufferSlots), raw, first, count); });

        ID3D11ShaderResourceView* views[k_ResourceSlots]{};
        context->VSGetShaderResources(0, static_cast<UINT>(k_ResourceSlots), views);
        AttachAll(views, draw.VertexResources);
        context->PSGetShaderResources(0, static_cast<UINT>(k_ResourceSlots), views);
        AttachAll(views, draw.PixelResources);

        ID3D11SamplerState* samplers[k_SamplerSlots]{};
        context->VSGetSamplers(0, static_cast<UINT>(k_SamplerSlots), samplers);
        AttachAll(samplers, draw.VertexSamplers);
        context->PSGetSamplers(0, static_cast<UINT>(k_SamplerSlots), samplers);
        AttachAll(samplers, draw.PixelSamplers);

        context->OMGetBlendState(draw.Blend.GetAddressOf(), draw.BlendFactor.data(), &draw.SampleMask);
        context->OMGetDepthStencilState(draw.DepthStencil.GetAddressOf(), &draw.StencilRef);
        context->RSGetState(draw.Rasterizer.GetAddressOf());
    }

    // Binds the slots of a run that are not skipped with one call for each run of consecutive slots.
    template <typename Skip, typename Set>
    auto ForRuns(std::size_t count, Skip skip, Set set) -> void
    {
        for (std::size_t i{ 0 }; i < count;)
        {
            if (skip(i))
            {
                ++i;
                continue;
            }

            std::size_t end{ i };
            while (end < count && !skip(end)) ++end;
            set(i, end - i);
            i = end;
        }
    }

    template <typename View, std::size_t Count>
    auto RawPointers(const std::array<ComPtr<View>, Count>& source) -> std::array<View*, Count>
    {
        std::array<View*, Count> raw{};
        for (std::size_t i{ 0 }; i < Count; ++i) raw[i] = source[i].Get();
        return raw;
    }

    // Binds the constant buffers of one stage that are not skipped: a ranged one alone with its range, the rest in runs.
    template <typename Set, typename SetRanged>
    auto BindConstants(const std::array<ComPtr<ID3D11Buffer>, k_ConstantBufferSlots>& buffers, const std::array<UINT, k_ConstantBufferSlots>& first,
        const std::array<UINT, k_ConstantBufferSlots>& count, const std::array<bool, k_ConstantBufferSlots>* live, bool isPaletteSkipped, ID3D11DeviceContext1* context1,
        Set set, SetRanged setRanged) -> void
    {
        const std::array<ID3D11Buffer*, k_ConstantBufferSlots> raw{ RawPointers(buffers) };
        const auto isSkipped = [&](std::size_t i) { return (live != nullptr && (*live)[i]) || (isPaletteSkipped && i == k_PaletteSlot); };
        const auto isRanged = [&](std::size_t i) { return context1 != nullptr && count[i] != 0 && buffers[i] != nullptr; };

        ForRuns(k_ConstantBufferSlots, [&](std::size_t i) { return isSkipped(i) || isRanged(i); }, [&](std::size_t from, std::size_t length) { set(from, length, raw.data() + from); });
        for (std::size_t i{ 0 }; i < k_ConstantBufferSlots; ++i)
        {
            if (!isSkipped(i) && isRanged(i)) setRanged(i, raw[i], first[i], count[i]);
        }
    }

    // Binds what a draw has, but the slots that are live.
    auto Apply(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, const RecipeDraw& draw, const RecipeLive* live, bool isPaletteSkipped,
        std::span<const std::uint64_t> outputs, std::uint32_t& hazards) -> void
    {
        const bool isAll{ live == nullptr };
        const RecipeLive none{};
        const RecipeLive& skip{ isAll ? none : *live };

        if (!skip.IsVertexShader) context->VSSetShader(draw.VertexShader.Get(), nullptr, 0);
        if (!skip.IsPixelShader) context->PSSetShader(draw.PixelShader.Get(), nullptr, 0);
        if (!skip.IsInputLayout) context->IASetInputLayout(draw.Layout.Get());
        context->IASetPrimitiveTopology(static_cast<D3D11_PRIMITIVE_TOPOLOGY>(draw.Topology));

        for (std::size_t i{ 0 }; i < k_VertexBufferSlots; ++i)
        {
            if (skip.VertexBuffers[i]) continue;

            ID3D11Buffer* buffer{ draw.VertexBuffers[i].Get() };
            context->IASetVertexBuffers(static_cast<UINT>(i), 1, &buffer, &draw.Strides[i], &draw.Offsets[i]);
        }

        if (!skip.IsIndexBuffer) context->IASetIndexBuffer(draw.IndexBuffer.Get(), draw.IndexFormat, draw.IndexOffset);

        BindConstants(draw.VertexConstants, draw.VertexFirst, draw.VertexCount, &skip.VertexConstants, isPaletteSkipped, context1,
            [context](std::size_t from, std::size_t length, ID3D11Buffer* const* raw) { context->VSSetConstantBuffers(static_cast<UINT>(from), static_cast<UINT>(length), raw); },
            [context1](std::size_t slot, ID3D11Buffer* buffer, UINT first, UINT count)
            {
                context1->VSSetConstantBuffers1(static_cast<UINT>(slot), 1, &buffer, &first, &count);
            });
        BindConstants(draw.PixelConstants, draw.PixelFirst, draw.PixelCount, &skip.PixelConstants, false, context1,
            [context](std::size_t from, std::size_t length, ID3D11Buffer* const* raw) { context->PSSetConstantBuffers(static_cast<UINT>(from), static_cast<UINT>(length), raw); },
            [context1](std::size_t slot, ID3D11Buffer* buffer, UINT first, UINT count)
            {
                context1->PSSetConstantBuffers1(static_cast<UINT>(slot), 1, &buffer, &first, &count);
            });

        auto vertexViews{ RawPointers(draw.VertexResources) };
        auto pixelViews{ RawPointers(draw.PixelResources) };
        for (std::size_t i{ 0 }; i < k_ResourceSlots && !outputs.empty(); ++i)
        {
            if (!skip.VertexResources[i] && Engine::Render::DrawCapture::System::CollidesWithOutput(draw.VertexResourceIds[i], outputs))
            {
                vertexViews[i] = nullptr;
                ++hazards;
            }

            if (!skip.PixelResources[i] && Engine::Render::DrawCapture::System::CollidesWithOutput(draw.PixelResourceIds[i], outputs))
            {
                pixelViews[i] = nullptr;
                ++hazards;
            }
        }

        ForRuns(k_ResourceSlots, [&skip](std::size_t i) { return skip.VertexResources[i]; },
            [&](std::size_t from, std::size_t length) { context->VSSetShaderResources(static_cast<UINT>(from), static_cast<UINT>(length), vertexViews.data() + from); });
        ForRuns(k_ResourceSlots, [&skip](std::size_t i) { return skip.PixelResources[i]; },
            [&](std::size_t from, std::size_t length) { context->PSSetShaderResources(static_cast<UINT>(from), static_cast<UINT>(length), pixelViews.data() + from); });
        const auto vertexSamplers{ RawPointers(draw.VertexSamplers) };
        ForRuns(k_SamplerSlots, [&skip](std::size_t i) { return skip.VertexSamplers[i]; },
            [&](std::size_t from, std::size_t length) { context->VSSetSamplers(static_cast<UINT>(from), static_cast<UINT>(length), vertexSamplers.data() + from); });
        const auto pixelSamplers{ RawPointers(draw.PixelSamplers) };
        ForRuns(k_SamplerSlots, [&skip](std::size_t i) { return skip.PixelSamplers[i]; },
            [&](std::size_t from, std::size_t length) { context->PSSetSamplers(static_cast<UINT>(from), static_cast<UINT>(length), pixelSamplers.data() + from); });

        if (!skip.IsBlendState) context->OMSetBlendState(draw.Blend.Get(), draw.BlendFactor.data(), draw.SampleMask);
        if (!skip.IsDepthStencilState) context->OMSetDepthStencilState(draw.DepthStencil.Get(), draw.StencilRef);
        if (!skip.IsRasterizerState) context->RSSetState(draw.Rasterizer.Get());
    }

    // Copies a range of a buffer into a new DEFAULT buffer of ours on the GPU, at this point of the stream.
    auto MakeGpuCopy(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Buffer* source, std::uint32_t offset, std::uint32_t bytes, UINT bindFlags) -> ComPtr<ID3D11Buffer>
    {
        ComPtr<ID3D11Buffer> copy{};
        if (source == nullptr || bytes == 0) return copy;

        const D3D11_BUFFER_DESC desc{ .ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bindFlags };
        if (FAILED(device->CreateBuffer(&desc, nullptr, copy.GetAddressOf()))) return nullptr;

        const D3D11_BOX box{ .left = offset, .top = 0, .front = 0, .right = offset + bytes, .bottom = 1, .back = 1 };
        context->CopySubresourceRegion(copy.Get(), 0, 0, 0, 0, source, 0, &box);
        return copy;
    }

    // Makes the own copies the draw needs on the GPU.
    auto MakeOwnCopies(ID3D11DeviceContext* context, const DrawRecord& record, RecipeDraw& draw) -> void
    {
        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device == nullptr) return;

        const PredicationOff predication{ context };

        const auto copyConstants = [&](const auto& bindings, const auto& buffers, auto& own, bool isVertexStage)
        {
            for (std::size_t i{ 0 }; i < k_ConstantBufferSlots; ++i)
            {
                if ((isVertexStage && i == k_PaletteSlot) || bindings[i].Buffer == 0 || bindings[i].State != WriteState::Partial) continue;
                if (bindings[i].ByteWidth == 0 || bindings[i].ByteWidth > k_MaxConstantBytes) continue;

                own[i] = MakeGpuCopy(device.Get(), context, buffers[i].Get(), 0, bindings[i].ByteWidth, D3D11_BIND_CONSTANT_BUFFER);
                if (own[i] != nullptr) draw.CopyBytes += bindings[i].ByteWidth;
            }
        };
        copyConstants(record.VertexConstants, draw.VertexConstants, draw.OwnVertex, true);
        copyConstants(record.PixelConstants, draw.PixelConstants, draw.OwnPixel, false);

        // P8: a plain Draw says which vertices it reads (Start + Count), so its buffers are copied up to the last one, the slot 0 too when the game writes it
        // every frame (the ring buffer of a cloth: what is there now is gone by the next frame).
        const DrawSignature& signature{ record.Brief.Signature };
        const bool isPlain{ signature.Kind == DrawKind::Draw };
        for (std::size_t i{ 0 }; i < k_VertexBufferSlots; ++i)
        {
            ID3D11Buffer* source{ draw.VertexBuffers[i].Get() };
            if (source == nullptr) continue;

            D3D11_BUFFER_DESC desc{};
            source->GetDesc(&desc);
            if (draw.Offsets[i] >= desc.ByteWidth) continue;

            const bool isStreamed{ isPlain && desc.Usage == D3D11_USAGE_DYNAMIC };
            if (!isStreamed && (i < k_RecipeFirstCopiedVertexSlot || desc.Usage != D3D11_USAGE_DEFAULT)) continue;

            const std::uint64_t read{ (static_cast<std::uint64_t>(signature.Start) + signature.Count) * draw.Strides[i] };
            const std::uint32_t wanted{ isPlain ? static_cast<std::uint32_t>((std::min)(read, static_cast<std::uint64_t>(k_RecipeMaxStreamedBytes))) : k_RecipeVertexCopyBytes };
            const std::uint32_t bytes{ (std::min)(wanted, desc.ByteWidth - draw.Offsets[i]) };
            draw.VertexCopies[i] = MakeGpuCopy(device.Get(), context, source, draw.Offsets[i], bytes, D3D11_BIND_VERTEX_BUFFER);
            if (draw.VertexCopies[i] == nullptr) continue;

            draw.CopyBytes += bytes;
            if (isStreamed) draw.StreamedVertexSlots |= 1u << i;
        }
    }

    // return: The resource behind a view, as the number the draws compare, or 0.
    auto ResourceOf(ID3D11View* view) -> std::uint64_t
    {
        if (view == nullptr) return 0;

        ComPtr<ID3D11Resource> resource{};
        view->GetResource(resource.GetAddressOf());
        return reinterpret_cast<std::uint64_t>(resource.Get());
    }

    auto AsBytes(const std::vector<std::uint8_t>& bytes) -> std::span<const std::byte>
    {
        return std::span<const std::byte>{ reinterpret_cast<const std::byte*>(bytes.data()), bytes.size() };
    }

    // return: An IMMUTABLE constant buffer with the bytes, or null.
    auto MakeImmutable(ID3D11Device* device, const std::vector<std::uint8_t>& bytes) -> ComPtr<ID3D11Buffer>
    {
        ComPtr<ID3D11Buffer> buffer{};
        if (bytes.empty() || bytes.size() % k_ConstantBytes != 0) return buffer;

        const D3D11_BUFFER_DESC desc{ .ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER };
        const D3D11_SUBRESOURCE_DATA data{ .pSysMem = bytes.data() };
        if (FAILED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()))) return nullptr;
        return buffer;
    }

    struct ImmutableCache : std::map<ShadowCopyKey, ComPtr<ID3D11Buffer>>
    {
        using map::map;
    };

    // Settles the constant buffers of one stage of a draw: the live and palette slots let go, a never written buffer keeps the reference of the engine, a whole write
    // gets an own buffer from the shadow bytes (shared by buffer and hash) and a partial write the own copy made at capture.
    // return: False when a slot has no copy to use.
    auto SettleConstants(ID3D11Device* device, const RecipeCapture& capture, const auto& bindings, bool isVertexStage, const std::array<bool, k_ConstantBufferSlots>& live,
        std::array<ComPtr<ID3D11Buffer>, k_ConstantBufferSlots>& buffers, std::array<UINT, k_ConstantBufferSlots>& counts,
        std::array<ComPtr<ID3D11Buffer>, k_ConstantBufferSlots>& own, ImmutableCache& cache, std::uint64_t& bytes, std::uint32_t& copied) -> bool
    {
        for (std::size_t i{ 0 }; i < k_ConstantBufferSlots; ++i)
        {
            const RecipeSource source{ Engine::Render::DrawCapture::System::ChooseConstantSource(bindings[i], live[i], isVertexStage && i == k_PaletteSlot) };
            switch (source)
            {
            case RecipeSource::Live:
            case RecipeSource::Palette:
            case RecipeSource::Empty:
                buffers[i].Reset();
                counts[i] = 0;
                break;
            case RecipeSource::Engine:
                break;
            case RecipeSource::Copy:
            {
                const ShadowCopyKey key{ bindings[i].Buffer, bindings[i].Hash };
                auto found{ cache.find(key) };
                if (found == cache.end())
                {
                    const auto bytesFound{ capture.Copies.find(key) };
                    ComPtr<ID3D11Buffer> made{};
                    if (bytesFound != capture.Copies.end() && bytesFound->second.size() == bindings[i].ByteWidth) made = MakeImmutable(device, bytesFound->second);
                    if (made != nullptr) bytes += bindings[i].ByteWidth;
                    found = cache.emplace(key, std::move(made)).first;
                }

                if (found->second == nullptr) return false;

                buffers[i] = found->second;
                counts[i] = 0;
                ++copied;
                break;
            }
            case RecipeSource::GpuCopy:
                if (own[i] == nullptr) return false;

                buffers[i] = std::move(own[i]);
                counts[i] = 0;
                ++copied;
                break;
            }
        }

        return true;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto CaptureRecipeDraw(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, const DrawArguments& arguments, const DrawRecord& record) -> RecipeDraw
    {
        RecipeDraw draw{ .Arguments = arguments, .Pass = record.Brief.Pass };
        draw.HasOtherShader = record.GeometryShader != 0 || record.HullShader != 0 || record.DomainShader != 0;
        ReadBound(context, context1, draw);
        MakeOwnCopies(context, record, draw);
        return draw;
    }

    auto SaveEmissionState(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1) -> EmissionSaved
    {
        EmissionSaved saved{};
        ReadBound(context, context1, saved.State);
        context->GSGetShader(saved.GeometryShader.GetAddressOf(), nullptr, nullptr);
        context->HSGetShader(saved.HullShader.GetAddressOf(), nullptr, nullptr);
        context->DSGetShader(saved.DomainShader.GetAddressOf(), nullptr, nullptr);
        context->GetPredication(saved.Predicate.GetAddressOf(), &saved.PredicateValue);
        return saved;
    }

    auto RestoreEmissionState(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, const EmissionSaved& saved) -> void
    {
        std::uint32_t hazards{ 0 };
        Apply(context, context1, saved.State, nullptr, false, {}, hazards);
        context->GSSetShader(saved.GeometryShader.Get(), nullptr, 0);
        context->HSSetShader(saved.HullShader.Get(), nullptr, 0);
        context->DSSetShader(saved.DomainShader.Get(), nullptr, 0);
        context->SetPredication(saved.Predicate.Get(), saved.PredicateValue);
    }

    auto BindRecipeDraw(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, const RecipeDraw& draw, const RecipeLive& live, std::span<const std::uint64_t> outputs)
        -> std::uint32_t
    {
        std::uint32_t hazards{ 0 };
        Apply(context, context1, draw, &live, true, outputs, hazards);
        return hazards;
    }

    auto ReadOutputResources(ID3D11DeviceContext* context) -> std::vector<std::uint64_t>
    {
        std::vector<std::uint64_t> resources{};
        ID3D11RenderTargetView* targets[k_TargetSlots]{};
        ComPtr<ID3D11DepthStencilView> depth{};
        context->OMGetRenderTargets(static_cast<UINT>(k_TargetSlots), targets, depth.GetAddressOf());

        const auto add = [&resources](ID3D11View* view)
        {
            ComPtr<ID3D11Resource> resource{};
            view->GetResource(resource.GetAddressOf());
            if (resource != nullptr) resources.push_back(reinterpret_cast<std::uint64_t>(resource.Get()));
        };

        for (ID3D11RenderTargetView* target : targets)
        {
            if (target == nullptr) continue;

            add(target);
            target->Release();
        }

        if (depth != nullptr) add(depth.Get());
        return resources;
    }

    auto MaterializeRecipe(ID3D11Device* device, const TargetSet& set, RecipeCapture&& capture) -> Recipe
    {
        const RecipePlan plan{ PlanRecipe(capture.Records, capture.Analysis) };
        Recipe recipe{ .Target = capture.Target, .Excluded = plan.Excluded, .OutOfShape = plan.OutOfShape };
        for (const auto& shape : plan.Shapes) recipe.Shapes.push_back(RecipeShapeData{ .Shape = shape.Shape, .Live = MakeRecipeLive(shape.Classes) });

        ImmutableCache cache{};
        const std::span<const SetObject> objects{ set.Objects.data(), set.Count };

        // P8: the object captured, the only one a plain Draw may follow.
        const auto targetObject{ std::ranges::find_if(objects, [&capture](const SetObject& object) { return object.Handle == capture.Target; }) };

        for (const auto& item : plan.Draws)
        {
            const DrawRecord& record{ capture.Records[item.Record] };
            const bool isPlain{ record.Brief.Signature.Kind == DrawKind::Draw };

            // P8: each plain Draw leaves a note for the log (one push per draw, so the pointer holds for this turn of the loop).
            PlainDrawNote* note{ nullptr };
            if (isPlain)
            {
                recipe.PlainDraws.push_back(PlainDrawNote{ .Pass = record.Brief.Pass, .Count = record.Brief.Signature.Count, .Start = record.Brief.Signature.Start,
                    .Exclusion = item.Exclusion });
                note = &recipe.PlainDraws.back();
            }

            const auto exclude = [&recipe, note](RecipeExclusion reason)
            {
                ++recipe.Excluded[static_cast<std::size_t>(reason)];
                if (note != nullptr) note->Exclusion = reason;
            };

            if (item.Exclusion != RecipeExclusion::None) continue;

            RecipeDraw& draw{ capture.Draws[item.Record] };
            const auto& shape{ plan.Shapes[static_cast<std::size_t>(item.Shape)] };
            RecipeShapeData& data{ recipe.Shapes[static_cast<std::size_t>(item.Shape)] };

            // The palette: its shadow bytes and the list of nodes of the object of the set that they match.
            const auto& palette{ record.VertexConstants[k_PaletteSlot] };
            const auto bytes{ palette.State == WriteState::Hashed ? capture.Copies.find(ShadowCopyKey{ palette.Buffer, palette.Hash }) : capture.Copies.end() };
            if (bytes == capture.Copies.end() || bytes->second.size() > k_MaxPaletteBytes)
            {
                exclude(RecipeExclusion::NoCopy);
                continue;
            }

            // P8 (flag cloth): an indexed draw goes by the lists of the models. A plain Draw only follows node 0 of the object captured, when that object has one
            // node, at a fixed place (list 0 is node 0 alone): the cloth of a flag. Pinning the one matrix palettes of a spartan (S[15] / S[21], A23 sec. 8) or its
            // plain draws (effects) to the knife or the sheath put a part of the armor and a glow on every ghost where they do not belong.
            PaletteMatch match{};
            std::optional<SkinMatrix> attachment{};
            std::optional<SkinMatrix> worldPlace{};
            if (!isPlain) match = MatchPaletteSet(objects, AsBytes(bytes->second));
            else if (targetObject != objects.end())
            {
                const std::size_t index{ static_cast<std::size_t>(targetObject - objects.begin()) };
                const AttachedMatch attached{ MatchAttachedPalette(objects.subspan(index, 1), AsBytes(bytes->second)) };
                if (attached.IsMatch)
                {
                    match = PaletteMatch{ .IsMatch = true, .List = 0, .Count = 1, .Object = static_cast<std::int32_t>(index) };
                    attachment = attached.Local;
                    worldPlace = attached.Inverse;
                    note->IsAttached = true;
                    note->Distance = attached.Distance;
                }
            }

            if (!match.IsMatch || match.Object < 0 || static_cast<std::size_t>(match.Object) >= objects.size())
            {
                exclude(RecipeExclusion::NoMatch);
                continue;
            }

            std::uint64_t added{ draw.CopyBytes };
            std::uint32_t copied{ 0 };
            if (!SettleConstants(device, capture, record.VertexConstants, true, data.Live.VertexConstants, draw.VertexConstants, draw.VertexCount, draw.OwnVertex, cache, added, copied) ||
                !SettleConstants(device, capture, record.PixelConstants, false, data.Live.PixelConstants, draw.PixelConstants, draw.PixelCount, draw.OwnPixel, cache, added, copied))
            {
                exclude(RecipeExclusion::NoCopy);
                continue;
            }

            if (!CanKeepRecipeBytes(recipe.CopyBytes, added))
            {
                exclude(RecipeExclusion::TooManyBytes);
                continue;
            }

            for (std::size_t i{ 0 }; i < k_VertexBufferSlots; ++i)
            {
                if (data.Live.VertexBuffers[i]) draw.VertexBuffers[i].Reset();
                else if ((IsVertexBufferCopied(shape, static_cast<std::uint32_t>(i)) || (draw.StreamedVertexSlots & (1u << i)) != 0) && draw.VertexCopies[i] != nullptr)
                {
                    draw.VertexBuffers[i] = draw.VertexCopies[i];
                    draw.Offsets[i] = 0;
                    ++copied;
                }
            }

            if (data.Live.IsIndexBuffer) draw.IndexBuffer.Reset();
            if (data.Live.IsVertexShader) draw.VertexShader.Reset();
            if (data.Live.IsPixelShader) draw.PixelShader.Reset();
            if (data.Live.IsInputLayout) draw.Layout.Reset();
            if (data.Live.IsBlendState) draw.Blend.Reset();
            if (data.Live.IsDepthStencilState) draw.DepthStencil.Reset();
            if (data.Live.IsRasterizerState) draw.Rasterizer.Reset();
            for (std::size_t i{ 0 }; i < k_ResourceSlots; ++i)
            {
                if (data.Live.VertexResources[i]) draw.VertexResources[i].Reset();
                else draw.VertexResourceIds[i] = ResourceOf(draw.VertexResources[i].Get());

                if (data.Live.PixelResources[i]) draw.PixelResources[i].Reset();
                else draw.PixelResourceIds[i] = ResourceOf(draw.PixelResources[i].Get());
            }

            for (std::size_t i{ 0 }; i < k_SamplerSlots; ++i)
            {
                if (data.Live.VertexSamplers[i]) draw.VertexSamplers[i].Reset();
                if (data.Live.PixelSamplers[i]) draw.PixelSamplers[i].Reset();
            }

            draw.OwnVertex = {};
            draw.OwnPixel = {};
            draw.VertexCopies = {};
            draw.Palette.assign(AsBytes(bytes->second).begin(), AsBytes(bytes->second).end());
            draw.ObjectHandle = objects[static_cast<std::size_t>(match.Object)].Handle;
            draw.List = match.List;
            draw.Attachment = attachment;
            if (draw.StreamedVertexSlots != 0) draw.WorldPlace = worldPlace;

            // P6, team color: a pixel cb0 of our own (a whole write) that holds the team color of the target keeps its bytes, so a ghost of another team is drawn
            // with a copy of it in its own color.
            const auto& teamBinding{ record.PixelConstants[k_TeamColorSlot] };
            if (draw.PixelConstants[k_TeamColorSlot] != nullptr && draw.PixelCount[k_TeamColorSlot] == 0 && teamBinding.State == WriteState::Hashed)
            {
                const auto teamBytes{ capture.Copies.find(ShadowCopyKey{ teamBinding.Buffer, teamBinding.Hash }) };
                if (teamBytes != capture.Copies.end() && teamBytes->second.size() == teamBinding.ByteWidth)
                {
                    const TeamColorMatch team{ FindTeamColor(AsBytes(teamBytes->second)) };
                    if (team.Slots != 0)
                    {
                        draw.TeamConstants.assign(AsBytes(teamBytes->second).begin(), AsBytes(teamBytes->second).end());
                        draw.TeamSlots = team.Slots;
                        draw.TeamOfConstants = team.Team;
                    }
                }
            }

            if (note != nullptr)
            {
                note->Shape = item.Shape;
                note->StreamedVertexSlots = draw.StreamedVertexSlots;
                for (std::size_t i{ 0 }; i < k_VertexBufferSlots; ++i)
                {
                    if (data.Live.VertexBuffers[i]) note->LiveVertexBuffers |= 1u << i;
                }

                note->IsLayoutLive = data.Live.IsInputLayout;
                note->IsVertexShaderLive = data.Live.IsVertexShader;
                note->IsPixelShaderLive = data.Live.IsPixelShader;
                note->IsWorldPlaced = draw.WorldPlace.has_value();
            }

            recipe.CopyBytes += added;
            data.CopiedSlots += copied;
            data.Draws.push_back(std::move(draw));
        }

        for (RecipeShapeData& data : recipe.Shapes) data.LiveSlots = CountLiveSlots(data.Live);
        return recipe;
    }
}