module;

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System:GhostVertexDump;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Render::DrawCapture::Type::GhostVertexBuffer;
    using Engine::Render::DrawCapture::Type::GhostVertexConstants;
    using Engine::Render::DrawCapture::Type::GhostVertexPart;
    using Engine::Render::DrawCapture::Type::InputElement;
    using Engine::Render::DrawCapture::Type::ModeLayout;

    using Engine::Render::DrawCapture::Type::k_Float4Bytes;
    using Engine::Render::DrawCapture::Type::k_MaxInputLayouts;
    using Engine::Render::DrawCapture::Type::k_MaxLayoutElements;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_VertexDumpBufferSlots;
    using Engine::Render::DrawCapture::Type::k_VertexDumpConstantBytes;
    using Engine::Render::DrawCapture::Type::k_VertexDumpConstantSlots;
    using Engine::Render::DrawCapture::Type::k_VertexDumpVertices;

    // The bytes of a hex dump of the bytecode of a shader that cannot be disassembled, and of a line of it.
    constexpr std::size_t k_HexLineBytes{ 32 };
    constexpr std::size_t k_FloatsPerLine{ 4 };

    auto DescribePass(std::uint8_t pass) -> std::string_view
    {
        switch (pass)
        {
        case 0: return "albedo";
        case 1: return "color";
        default: return "other";
        }
    }

    auto HexOfBytecode(std::span<const std::byte> bytecode) -> std::string
    {
        std::string text{};
        for (std::size_t at{ 0 }; at < bytecode.size(); at += k_HexLineBytes)
        {
            std::vector<std::uint8_t> line{};
            for (std::size_t index{ at }; index < (std::min)(bytecode.size(), at + k_HexLineBytes); ++index) line.push_back(static_cast<std::uint8_t>(bytecode[index]));
            text += std::format("  {:06X}: {}\n", at, Engine::Render::DrawCapture::System::GhostVertexDump::FormatHex(line));
        }
        return text;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto InputLayoutStore::Add(const void* layout, std::span<const D3D11_INPUT_ELEMENT_DESC> elements) -> void
    {
        if (layout == nullptr || elements.empty()) return;

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto key{ reinterpret_cast<std::uintptr_t>(layout) };
        const auto found{ m_Layouts.find(key) };
        if (found != m_Layouts.end()) m_Layouts.erase(found);

        if (elements.size() > k_MaxLayoutElements || m_Layouts.size() >= k_MaxInputLayouts)
        {
            ++m_Dropped;
            return;
        }

        std::vector<InputElement> kept{};
        for (const D3D11_INPUT_ELEMENT_DESC& element : elements)
        {
            kept.push_back(InputElement{ .Semantic = element.SemanticName != nullptr ? element.SemanticName : "", .Index = element.SemanticIndex,
                .Format = static_cast<std::uint32_t>(element.Format), .Slot = element.InputSlot, .Offset = element.AlignedByteOffset,
                .IsPerInstance = element.InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA, .StepRate = element.InstanceDataStepRate });
        }
        m_Layouts.emplace(key, std::move(kept));
    }

    auto InputLayoutStore::Find(const void* layout) const -> std::optional<std::vector<InputElement>>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Layouts.find(reinterpret_cast<std::uintptr_t>(layout)) };
        if (found == m_Layouts.end()) return std::nullopt;
        return found->second;
    }

    auto InputLayoutStore::GetKept() const -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return static_cast<std::uint32_t>(m_Layouts.size());
    }

    auto InputLayoutStore::GetDropped() const -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Dropped;
    }

    auto GhostVertexDump::GetLayoutStore() -> InputLayoutStore&
    {
        static InputLayoutStore store{};
        return store;
    }

    auto GhostVertexDump::OnCreateInputLayout(const void* layout, std::span<const D3D11_INPUT_ELEMENT_DESC> elements) -> void
    {
        try
        {
            GhostVertexDump::GetLayoutStore().Add(layout, elements);
        }
        catch (...)
        {
        }
    }

    auto GhostVertexDump::Collect(ID3D11DeviceContext* context, GhostVertexPart part) -> GhostVertexPart
    {
        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device == nullptr) return part;

        ComPtr<ID3D11InputLayout> layout{};
        context->IAGetInputLayout(layout.GetAddressOf());
        part.Layout = reinterpret_cast<std::uintptr_t>(layout.Get());
        if (layout != nullptr)
        {
            if (const auto elements{ GhostVertexDump::GetLayoutStore().Find(layout.Get()) })
            {
                part.HasLayout = true;
                part.Elements = *elements;
            }
        }

        D3D11_PRIMITIVE_TOPOLOGY topology{};
        context->IAGetPrimitiveTopology(&topology);
        part.Topology = static_cast<std::uint32_t>(topology);

        // The first indices of the range, with the base vertex added.
        ComPtr<ID3D11Buffer> indexBuffer{};
        DXGI_FORMAT indexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT indexOffset{ 0 };
        context->IAGetIndexBuffer(indexBuffer.GetAddressOf(), &indexFormat, &indexOffset);
        part.IndexFormat = static_cast<std::uint32_t>(indexFormat);
        const UINT indexBytes{ indexFormat == DXGI_FORMAT_R32_UINT ? 4u : 2u };
        if (indexBuffer != nullptr && (indexFormat == DXGI_FORMAT_R32_UINT || indexFormat == DXGI_FORMAT_R16_UINT))
        {
            const std::vector<std::uint8_t> bytes{ GhostLod::ReadBack(device.Get(), context, indexBuffer.Get(), indexOffset + (part.StartIndex * indexBytes),
                indexBytes * k_VertexDumpVertices) };
            for (std::size_t at{ 0 }; at + indexBytes <= bytes.size(); at += indexBytes)
            {
                std::uint32_t value{ 0 };
                std::memcpy(&value, bytes.data() + at, indexBytes);
                part.Indices.push_back(static_cast<std::uint32_t>(static_cast<std::int64_t>(value) + part.BaseVertex));
            }
        }

        // The vertices of those indices in each bound vertex buffer.
        std::array<ID3D11Buffer*, k_VertexDumpBufferSlots> buffers{};
        std::array<UINT, k_VertexDumpBufferSlots> strides{};
        std::array<UINT, k_VertexDumpBufferSlots> offsets{};
        context->IAGetVertexBuffers(0, k_VertexDumpBufferSlots, buffers.data(), strides.data(), offsets.data());
        for (std::uint32_t slot{ 0 }; slot < k_VertexDumpBufferSlots; ++slot)
        {
            ComPtr<ID3D11Buffer> buffer{};
            buffer.Attach(buffers[slot]);
            if (buffer == nullptr) continue;

            D3D11_BUFFER_DESC desc{};
            buffer->GetDesc(&desc);
            GhostVertexBuffer kept{ .Slot = slot, .Stride = strides[slot], .Offset = offsets[slot], .ByteWidth = desc.ByteWidth };
            if (strides[slot] > 0)
            {
                for (const std::uint32_t index : part.Indices)
                {
                    const std::vector<std::uint8_t> vertex{ GhostLod::ReadBack(device.Get(), context, buffer.Get(),
                        offsets[slot] + static_cast<std::uint32_t>(static_cast<std::uint64_t>(index) * strides[slot]), strides[slot]) };
                    kept.Vertices.insert(kept.Vertices.end(), vertex.begin(), vertex.end());
                }
            }
            part.Buffers.push_back(std::move(kept));
        }

        // The constant buffers of the vertex shader but the palette (changed per draw, and not what is asked).
        ComPtr<ID3D11DeviceContext1> context1{};
        context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()));
        for (std::uint32_t slot{ 0 }; slot < k_VertexDumpConstantSlots; ++slot)
        {
            if (slot == k_PaletteSlot) continue;

            ComPtr<ID3D11Buffer> buffer{};
            UINT first{ 0 };
            UINT count{ 0 };
            if (context1 != nullptr) context1->VSGetConstantBuffers1(slot, 1, buffer.GetAddressOf(), &first, &count);
            else context->VSGetConstantBuffers(slot, 1, buffer.GetAddressOf());
            if (buffer == nullptr) continue;

            D3D11_BUFFER_DESC desc{};
            buffer->GetDesc(&desc);
            const std::uint32_t start{ first * static_cast<std::uint32_t>(k_Float4Bytes) };
            const std::uint32_t available{ desc.ByteWidth > start ? desc.ByteWidth - start : 0 };
            const std::uint32_t bytes{ (std::min)(count > 0 ? count * static_cast<std::uint32_t>(k_Float4Bytes) : available, (std::min)(available, k_VertexDumpConstantBytes)) };
            part.Constants.push_back(GhostVertexConstants{ .Slot = slot, .ByteWidth = desc.ByteWidth, .FirstFloat4 = first, .Float4s = count,
                .Bytes = GhostLod::ReadBack(device.Get(), context, buffer.Get(), start, bytes) });
        }
        return part;
    }

    auto GhostVertexDump::Disassemble(std::span<const std::byte> bytecode) -> std::string
    {
        if (bytecode.empty()) return "  (the bytecode was not kept)\n";

        // note: Loaded from the system folder now and not linked: a tool of development that only runs when it is asked for.
        HMODULE library{ ::LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) };
        const auto disassemble{ library != nullptr ? reinterpret_cast<pD3DDisassemble>(::GetProcAddress(library, "D3DDisassemble")) : nullptr };
        if (disassemble == nullptr)
        {
            if (library != nullptr) ::FreeLibrary(library);
            return std::format("  (d3dcompiler_47.dll or D3DDisassemble is not available; hex of the bytecode, {} bytes)\n{}", bytecode.size(), HexOfBytecode(bytecode));
        }

        ComPtr<ID3DBlob> blob{};
        const HRESULT result{ disassemble(bytecode.data(), bytecode.size(), 0, nullptr, blob.GetAddressOf()) };
        std::string text{};
        if (SUCCEEDED(result) && blob != nullptr) text.assign(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize());
        blob.Reset();
        ::FreeLibrary(library);
        if (text.empty()) return std::format("  (D3DDisassemble failed, HRESULT {:08X}; hex of the bytecode, {} bytes)\n{}", static_cast<std::uint32_t>(result), bytecode.size(),
            HexOfBytecode(bytecode));
        return text;
    }

    auto GhostVertexDump::DescribeFormat(std::uint32_t format) -> std::string
    {
        switch (format)
        {
        case DXGI_FORMAT_R32G32B32A32_FLOAT:    return "R32G32B32A32_FLOAT";
        case DXGI_FORMAT_R32G32B32A32_UINT:     return "R32G32B32A32_UINT";
        case DXGI_FORMAT_R32G32B32A32_SINT:     return "R32G32B32A32_SINT";
        case DXGI_FORMAT_R32G32B32_FLOAT:       return "R32G32B32_FLOAT";
        case DXGI_FORMAT_R32G32B32_UINT:        return "R32G32B32_UINT";
        case DXGI_FORMAT_R32G32B32_SINT:        return "R32G32B32_SINT";
        case DXGI_FORMAT_R16G16B16A16_FLOAT:    return "R16G16B16A16_FLOAT";
        case DXGI_FORMAT_R16G16B16A16_UNORM:    return "R16G16B16A16_UNORM";
        case DXGI_FORMAT_R16G16B16A16_UINT:     return "R16G16B16A16_UINT";
        case DXGI_FORMAT_R16G16B16A16_SNORM:    return "R16G16B16A16_SNORM";
        case DXGI_FORMAT_R16G16B16A16_SINT:     return "R16G16B16A16_SINT";
        case DXGI_FORMAT_R32G32_FLOAT:          return "R32G32_FLOAT";
        case DXGI_FORMAT_R32G32_UINT:           return "R32G32_UINT";
        case DXGI_FORMAT_R32G32_SINT:           return "R32G32_SINT";
        case DXGI_FORMAT_R10G10B10A2_UNORM:     return "R10G10B10A2_UNORM";
        case DXGI_FORMAT_R10G10B10A2_UINT:      return "R10G10B10A2_UINT";
        case DXGI_FORMAT_R11G11B10_FLOAT:       return "R11G11B10_FLOAT";
        case DXGI_FORMAT_R8G8B8A8_UNORM:        return "R8G8B8A8_UNORM";
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:   return "R8G8B8A8_UNORM_SRGB";
        case DXGI_FORMAT_R8G8B8A8_UINT:         return "R8G8B8A8_UINT";
        case DXGI_FORMAT_R8G8B8A8_SNORM:        return "R8G8B8A8_SNORM";
        case DXGI_FORMAT_R8G8B8A8_SINT:         return "R8G8B8A8_SINT";
        case DXGI_FORMAT_R16G16_FLOAT:          return "R16G16_FLOAT";
        case DXGI_FORMAT_R16G16_UNORM:          return "R16G16_UNORM";
        case DXGI_FORMAT_R16G16_UINT:           return "R16G16_UINT";
        case DXGI_FORMAT_R16G16_SNORM:          return "R16G16_SNORM";
        case DXGI_FORMAT_R16G16_SINT:           return "R16G16_SINT";
        case DXGI_FORMAT_R32_FLOAT:             return "R32_FLOAT";
        case DXGI_FORMAT_R32_UINT:              return "R32_UINT";
        case DXGI_FORMAT_R32_SINT:              return "R32_SINT";
        case DXGI_FORMAT_R8G8_UNORM:            return "R8G8_UNORM";
        case DXGI_FORMAT_R8G8_UINT:             return "R8G8_UINT";
        case DXGI_FORMAT_R8G8_SNORM:            return "R8G8_SNORM";
        case DXGI_FORMAT_R8G8_SINT:             return "R8G8_SINT";
        case DXGI_FORMAT_R16_FLOAT:             return "R16_FLOAT";
        case DXGI_FORMAT_R16_UNORM:             return "R16_UNORM";
        case DXGI_FORMAT_R16_UINT:              return "R16_UINT";
        case DXGI_FORMAT_R16_SNORM:             return "R16_SNORM";
        case DXGI_FORMAT_R16_SINT:              return "R16_SINT";
        case DXGI_FORMAT_R8_UNORM:              return "R8_UNORM";
        case DXGI_FORMAT_R8_UINT:               return "R8_UINT";
        case DXGI_FORMAT_R8_SNORM:              return "R8_SNORM";
        case DXGI_FORMAT_R8_SINT:               return "R8_SINT";
        case DXGI_FORMAT_B8G8R8A8_UNORM:        return "B8G8R8A8_UNORM";
        default: return std::format("format {}", format);
        }
    }

    auto GhostVertexDump::FormatHex(std::span<const std::uint8_t> bytes) -> std::string
    {
        std::string text{};
        for (const std::uint8_t value : bytes) text += std::format("{}{:02X}", text.empty() ? "" : " ", value);
        return text;
    }

    auto GhostVertexDump::FormatFloats(std::span<const std::uint8_t> bytes) -> std::string
    {
        std::string text{};
        for (std::size_t at{ 0 }; at + sizeof(float) <= bytes.size(); at += sizeof(float))
        {
            float value{ 0.0f };
            std::memcpy(&value, bytes.data() + at, sizeof(float));
            text += std::format("{}{:.7g}", text.empty() ? "" : " ", value);
        }
        return text;
    }

    auto GhostVertexDump::DescribeMode(std::uint32_t definitionTag, const ModeLayout& mode) -> std::vector<std::string>
    {
        std::vector<std::string> lines{};
        lines.push_back(std::format("Model of definition {:08X} (mode tag {:08X}), {} meshes, {} compression entries", definitionTag, mode.Tag, mode.Meshes.size(),
            mode.Compression.size()));
        for (std::size_t mesh{ 0 }; mesh < mode.Meshes.size(); ++mesh)
        {
            lines.push_back(std::format("  mesh {}: vertex type {}, flags 0x{:04X}", mesh, mode.Meshes[mesh].VertexType, mode.Meshes[mesh].Flags));
        }

        for (std::size_t entry{ 0 }; entry < mode.Compression.size(); ++entry)
        {
            const auto& info{ mode.Compression[entry] };
            lines.push_back(std::format("  compression {}: flags 0x{:04X}, position x [{:.7g} {:.7g}] y [{:.7g} {:.7g}] z [{:.7g} {:.7g}], texcoord x [{:.7g} {:.7g}] y [{:.7g} {:.7g}]",
                entry, info.Flags, info.Position[0], info.Position[1], info.Position[2], info.Position[3], info.Position[4], info.Position[5], info.Texcoord[0], info.Texcoord[1],
                info.Texcoord[2], info.Texcoord[3]));
        }
        return lines;
    }

    auto GhostVertexDump::BuildText(const std::vector<GhostVertexPart>& parts, const std::vector<std::string>& modes,
        const std::function<std::string(std::span<const std::byte>)>& disassemble) -> std::string
    {
        std::string text{ std::format("GR9a: vertex format of the instanced ghosts, {} parts. Layouts kept by the hook: {}, not kept: {}.\n",
            parts.size(), GhostVertexDump::GetLayoutStore().GetKept(), GhostVertexDump::GetLayoutStore().GetDropped()) };

        text += "\n=== MODELS (mode tag compression info, read from the game's memory) ===\n";
        if (modes.empty()) text += "none read\n";
        for (const std::string& line : modes) text += line + "\n";

        // The vertex shaders, once each, in the order the parts first use them.
        std::vector<std::uintptr_t> shaders{};
        for (const GhostVertexPart& part : parts)
        {
            if (std::ranges::find(shaders, part.VertexShader) == shaders.end()) shaders.push_back(part.VertexShader);
        }

        text += "\n=== VERTEX SHADERS ===\n";
        for (std::size_t index{ 0 }; index < shaders.size(); ++index)
        {
            const auto user{ std::ranges::find(parts, shaders[index], &GhostVertexPart::VertexShader) };
            text += std::format("\n--- VS {} (0x{:X}, {} bytes of bytecode) ---\n", index, shaders[index], user->Bytecode.size());
            text += disassemble ? disassemble(user->Bytecode) : std::string{ "  (not disassembled)\n" };
        }

        text += "\n=== PARTS ===\n";
        for (std::size_t index{ 0 }; index < parts.size(); ++index)
        {
            const GhostVertexPart& part{ parts[index] };
            const auto shader{ static_cast<std::size_t>(std::ranges::find(shaders, part.VertexShader) - shaders.begin()) };
            text += std::format("\nPart {}: definition {:08X} {} draw {}/{}/{} VS {}, {} objects in the draw\n", index, part.DefinitionTag, DescribePass(part.Pass), part.StartIndex,
                part.IndexCount, part.BaseVertex, shader, part.Objects);
            text += std::format("  topology {}, index format {}, first indices (with the base vertex):", part.Topology, GhostVertexDump::DescribeFormat(part.IndexFormat));
            for (const std::uint32_t value : part.Indices) text += std::format(" {}", value);
            text += "\n";

            if (part.HasLayout)
            {
                text += std::format("  input layout 0x{:X}, {} elements:\n", part.Layout, part.Elements.size());
                for (const InputElement& element : part.Elements)
                {
                    text += std::format("    {}{} slot {} offset {} {} {}", element.Semantic, element.Index, element.Slot, element.Offset,
                        GhostVertexDump::DescribeFormat(element.Format), element.IsPerInstance ? "per instance" : "per vertex");
                    if (element.IsPerInstance) text += std::format(" step {}", element.StepRate);
                    text += "\n";
                }
            }
            else
            {
                text += std::format("  input layout 0x{:X}: elements unknown (made before the hook, or over its caps)\n", part.Layout);
            }

            for (const GhostVertexBuffer& buffer : part.Buffers)
            {
                text += std::format("  vertex buffer slot {}: stride {}, offset {}, {} bytes\n", buffer.Slot, buffer.Stride, buffer.Offset, buffer.ByteWidth);
                for (std::size_t vertex{ 0 }; vertex < part.Indices.size() && (vertex + 1) * buffer.Stride <= buffer.Vertices.size(); ++vertex)
                {
                    const std::span<const std::uint8_t> bytes{ std::span<const std::uint8_t>{ buffer.Vertices }.subspan(vertex * buffer.Stride, buffer.Stride) };
                    text += std::format("    vertex {} hex:    {}\n    vertex {} floats: {}\n", part.Indices[vertex], GhostVertexDump::FormatHex(bytes), part.Indices[vertex],
                        GhostVertexDump::FormatFloats(bytes));
                }
                if (buffer.Vertices.empty()) text += "    (the vertices could not be read)\n";
            }

            for (const GhostVertexConstants& constants : part.Constants)
            {
                text += std::format("  vertex shader cb{}: buffer of {} bytes, bound range first {} count {} (float4), {} bytes read\n", constants.Slot, constants.ByteWidth,
                    constants.FirstFloat4, constants.Float4s, constants.Bytes.size());
                for (std::size_t at{ 0 }; at < constants.Bytes.size(); at += k_FloatsPerLine * sizeof(float))
                {
                    const std::size_t length{ (std::min)(k_FloatsPerLine * sizeof(float), constants.Bytes.size() - at) };
                    text += std::format("    [{}] {}\n", at / k_Float4Bytes,
                        GhostVertexDump::FormatFloats(std::span<const std::uint8_t>{ constants.Bytes }.subspan(at, length)));
                }
            }
        }
        return text;
    }
}