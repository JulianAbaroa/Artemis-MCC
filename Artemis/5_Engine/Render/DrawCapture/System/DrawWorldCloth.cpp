module;

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System;
import :WorldCloth;

import Common.Dxbc.Type;
import Common.Dxbc.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import std;

namespace
{
    using Common::Dxbc::Type::DxbcError;
    using Common::Dxbc::Type::k_DxbcChunkHeaderBytes;
    using Engine::Render::DrawCapture::System::k_WorldClothSource;
    using Engine::Render::DrawCapture::Type::WorldClothShader;

    // An element of an ISGN or OSGN chunk: the offset of its name (from the start of the chunk data), the semantic index, the system value, the component type,
    // the register (4 u32 each), then the mask, the mask it reads or writes and 2 bytes of padding.
    constexpr std::size_t k_ElementBytes{ 24 };
    constexpr std::size_t k_ElementHeaderBytes{ 8 };
    constexpr std::size_t k_MaskOffset{ 20 };

    struct SignatureElement
    {
        std::string Name{};
        std::array<std::uint32_t, 4> Values{};
        std::uint8_t Mask{ 0 };

        auto operator==(const SignatureElement&) const -> bool = default;
    };

    auto ReadU32(std::span<const std::byte> bytes, std::size_t offset) -> std::uint32_t
    {
        std::uint32_t value{ 0 };
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    // return: The elements of the chunk of that fourcc, or nothing when the container has no such chunk or it does not read.
    auto ReadSignature(std::span<const std::byte> bytes, std::string_view fourCc) -> std::optional<std::vector<SignatureElement>>
    {
        const auto read{ Common::Dxbc::System::ReadDxbc(bytes) };
        if (read.Error != DxbcError::None) return std::nullopt;

        const auto chunk{ std::ranges::find_if(read.Container.Chunks, [fourCc](const auto& item) { return std::string_view{ item.FourCc.data(), item.FourCc.size() } == fourCc; }) };
        if (chunk == read.Container.Chunks.end() || chunk->Size < k_ElementHeaderBytes) return std::nullopt;

        const std::span<const std::byte> data{ bytes.subspan(static_cast<std::size_t>(chunk->Offset) + k_DxbcChunkHeaderBytes, chunk->Size) };
        const std::uint32_t count{ ReadU32(data, 0) };
        if (k_ElementHeaderBytes + (static_cast<std::uint64_t>(count) * k_ElementBytes) > data.size()) return std::nullopt;

        std::vector<SignatureElement> elements{};
        elements.reserve(count);
        for (std::uint32_t i{ 0 }; i < count; ++i)
        {
            const std::size_t at{ k_ElementHeaderBytes + (static_cast<std::size_t>(i) * k_ElementBytes) };
            const std::uint32_t nameOffset{ ReadU32(data, at) };
            if (nameOffset >= data.size()) return std::nullopt;

            SignatureElement element{};
            for (std::size_t j{ nameOffset }; j < data.size() && data[j] != std::byte{ 0 }; ++j) element.Name.push_back(static_cast<char>(data[j]));
            for (std::size_t k{ 0 }; k < element.Values.size(); ++k) element.Values[k] = ReadU32(data, at + 4 + (k * 4));
            element.Mask = static_cast<std::uint8_t>(data[at + k_MaskOffset]);
            elements.push_back(std::move(element));
        }
        return elements;
    }

    // return: The bytecode of our cloth shader, or the errors of the compiler.
    auto CompileWorldCloth(std::vector<std::byte>& bytecode) -> std::string
    {
        const std::string_view source{ k_WorldClothSource };
        Microsoft::WRL::ComPtr<ID3DBlob> blob{};
        Microsoft::WRL::ComPtr<ID3DBlob> errors{};
        const HRESULT result{ D3DCompile(source.data(), source.size(), "WorldCloth", nullptr, nullptr, "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
            blob.GetAddressOf(), errors.GetAddressOf()) };
        if (FAILED(result) || blob == nullptr)
        {
            return errors != nullptr ? std::string{ static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize() }
                                     : std::format("D3DCompile failed: 0x{:08X}", static_cast<std::uint32_t>(result));
        }

        const auto* begin{ static_cast<const std::byte*>(blob->GetBufferPointer()) };
        bytecode.assign(begin, begin + blob->GetBufferSize());
        return {};
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto HaveSameSignatures(std::span<const std::byte> first, std::span<const std::byte> second) -> bool
    {
        for (const std::string_view fourCc : { std::string_view{ "ISGN" }, std::string_view{ "OSGN" } })
        {
            const auto a{ ReadSignature(first, fourCc) };
            const auto b{ ReadSignature(second, fourCc) };
            if (!a || !b || *a != *b) return false;
        }
        return true;
    }

    auto WorldClothShaders::Get(ID3D11Device* device, const Engine::Render::DrawCapture::State::ShaderBytecodeStore& store, ID3D11VertexShader* original) noexcept
        -> WorldClothShader
    {
        try
        {
            const auto key{ reinterpret_cast<std::uintptr_t>(original) };
            if (const auto found{ m_Entries.find(key) }; found != m_Entries.end())
            {
                return WorldClothShader{ .Shader = found->second.IsUsable ? m_Shader.Get() : nullptr };
            }

            WorldClothShader result{ .IsNew = true };
            if (!m_IsCompiled && device != nullptr)
            {
                m_IsCompiled = true;
                m_CompileError = CompileWorldCloth(m_Bytecode);
                if (m_CompileError.empty())
                {
                    // Our own creation: the hook of CreateVertexShader does not keep or count it.
                    const Engine::Render::DrawCapture::State::OwnShaderCreation own{};
                    const HRESULT created{ device->CreateVertexShader(m_Bytecode.data(), m_Bytecode.size(), nullptr, m_Shader.GetAddressOf()) };
                    if (FAILED(created)) m_CompileError = std::format("the device refused it (HRESULT {:#010x})", static_cast<std::uint32_t>(created));
                }
            }

            const auto bytecode{ original != nullptr ? store.Find(original) : std::nullopt };
            Entry entry{};
            if (device == nullptr || original == nullptr) result.Detail = "no device or no shader (the vertex shader of the cloth is taken live)";
            else if (!m_CompileError.empty() || m_Shader == nullptr) result.Detail = std::format("our cloth shader was not made: {}", m_CompileError);
            else if (!bytecode) result.Detail = "the bytecode of the shader of the cloth was not kept (made before the hook, or over the cap)";
            else if (!HaveSameSignatures(*bytecode, m_Bytecode)) result.Detail = "the shader of the cloth has other inputs or outputs than ours";
            else entry.IsUsable = true;

            result.Shader = entry.IsUsable ? m_Shader.Get() : nullptr;
            m_Entries.emplace(key, entry);
            return result;
        }
        catch (...)
        {
            return WorldClothShader{};
        }
    }

    auto WorldClothShaders::Clear() -> void
    {
        m_Entries.clear();
    }
}