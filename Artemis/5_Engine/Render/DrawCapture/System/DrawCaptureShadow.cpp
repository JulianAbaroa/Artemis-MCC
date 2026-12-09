module;

#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :Shadow;

import Common.Hash.System;
import std;

namespace
{
    using Common::Hash::System::Fnv1a64;

    using Engine::Render::DrawCapture::Type::BufferShadow;
    using Engine::Render::DrawCapture::Type::BufferShadows;
    using Engine::Render::DrawCapture::Type::BufferWrites;
    using Engine::Render::DrawCapture::Type::BufferWritesByBuffer;
    using Engine::Render::DrawCapture::Type::ConstantBufferBinding;
    using Engine::Render::DrawCapture::Type::DrawRecord;
    using Engine::Render::DrawCapture::Type::ShadowMapKind;
    using Engine::Render::DrawCapture::Type::WriteState;

    using Engine::Render::DrawCapture::Type::k_StagedConstantBytes;

    auto IsConstantBuffer(const BufferShadow& shadow) -> bool
    {
        return (shadow.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0;
    }

    // Finds the shadow of the buffer or adds it.
    auto Touch(BufferShadows& shadows, std::uint64_t buffer, std::uint32_t byteWidth, std::uint32_t bindFlags) -> BufferShadow&
    {
        BufferShadow& shadow{ shadows[buffer] };
        shadow.ByteWidth = byteWidth;
        shadow.BindFlags = bindFlags;
        return shadow;
    }

    // A whole write of known bytes: the hash of all of them and a copy of the first ones.
    auto SetWhole(BufferShadow& shadow, const void* source) -> void
    {
        const auto* bytes{ static_cast<const std::uint8_t*>(source) };
        shadow.State = WriteState::Hashed;
        shadow.Hash = Fnv1a64(std::span<const std::uint8_t>{ bytes, shadow.ByteWidth });
        shadow.Bytes.assign(bytes, bytes + (std::min)(shadow.ByteWidth, k_StagedConstantBytes));
    }

    // A write whose bytes are not known: the hash is not valid and the copy is dropped.
    auto SetPartial(BufferShadow& shadow) -> void
    {
        shadow.State = WriteState::Partial;
        shadow.Hash = 0;
        shadow.Bytes.clear();
    }

    auto AnnotateStage(auto& constants, const BufferShadows& shadows) -> void
    {
        for (ConstantBufferBinding& binding : constants)
        {
            binding.State = WriteState::Static;
            binding.Hash = 0;
            if (binding.Buffer == 0) continue;

            const auto found{ shadows.find(binding.Buffer) };
            if (found == shadows.end()) continue;

            binding.State = found->second.State;
            binding.Hash = found->second.Hash;
        }
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto ClassifyShadowMap(std::uint32_t mapType) -> ShadowMapKind
    {
        if (mapType == D3D11_MAP_WRITE_DISCARD) return ShadowMapKind::Discard;
        if (mapType == D3D11_MAP_WRITE_NO_OVERWRITE) return ShadowMapKind::NoOverwrite;
        return ShadowMapKind::Other;
    }

    auto IsShadowedBuffer(std::uint32_t bindFlags) -> bool
    {
        return (bindFlags & (D3D11_BIND_CONSTANT_BUFFER | D3D11_BIND_VERTEX_BUFFER)) != 0;
    }

    auto BeginShadowMap(BufferShadows& shadows, std::uint64_t buffer, std::uint32_t byteWidth, std::uint32_t bindFlags, ShadowMapKind kind, void* mapped) -> void
    {
        BufferShadow& shadow{ Touch(shadows, buffer, byteWidth, bindFlags) };
        ++shadow.Writes;
        if (kind == ShadowMapKind::Discard) ++shadow.Discards;
        if (kind == ShadowMapKind::NoOverwrite) ++shadow.NoOverwrites;

        shadow.Mapped = mapped;
        shadow.MapKind = kind;
    }

    auto EndShadowMap(BufferShadows& shadows, std::uint64_t buffer) -> void
    {
        const auto found{ shadows.find(buffer) };
        if (found == shadows.end() || found->second.Mapped == nullptr) return;

        BufferShadow& shadow{ found->second };
        if (IsConstantBuffer(shadow))
        {
            if (shadow.MapKind == ShadowMapKind::Discard) SetWhole(shadow, shadow.Mapped);
            else SetPartial(shadow);
        }

        shadow.Mapped = nullptr;
    }

    auto RecordShadowUpdate(BufferShadows& shadows, std::uint64_t buffer, std::uint32_t byteWidth, std::uint32_t bindFlags, bool hasBox, const void* source) -> void
    {
        BufferShadow& shadow{ Touch(shadows, buffer, byteWidth, bindFlags) };
        ++shadow.Writes;
        ++shadow.Updates;
        if (!IsConstantBuffer(shadow)) return;

        if (!hasBox && source != nullptr) SetWhole(shadow, source);
        else SetPartial(shadow);
    }

    auto ResetShadowCounts(BufferShadows& shadows) -> void
    {
        for (auto& [buffer, shadow] : shadows)
        {
            shadow.Writes = 0;
            shadow.Discards = 0;
            shadow.NoOverwrites = 0;
            shadow.Updates = 0;
        }
    }

    auto AnnotateConstants(DrawRecord& record, const BufferShadows& shadows) -> void
    {
        AnnotateStage(record.VertexConstants, shadows);
        AnnotateStage(record.PixelConstants, shadows);
    }

    auto SnapshotWrites(const BufferShadows& shadows) -> BufferWritesByBuffer
    {
        BufferWritesByBuffer writes{};
        for (const auto& [buffer, shadow] : shadows)
        {
            writes[buffer] = BufferWrites{ .ByteWidth = shadow.ByteWidth, .BindFlags = shadow.BindFlags, .State = shadow.State, .Writes = shadow.Writes,
                .Discards = shadow.Discards, .NoOverwrites = shadow.NoOverwrites, .Updates = shadow.Updates };
        }

        return writes;
    }
}