module;

#include <windows.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :ShaderDump;

import Common.Dxbc.Type;
import Common.Dxbc.System;
import Common.Hash.System;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Common::Dxbc::System::ComputeDxbcChecksum;
    using Common::Dxbc::System::DescribeDxbcError;
    using Common::Dxbc::System::FormatFourCc;
    using Common::Dxbc::System::ReadDxbc;
    using Common::Dxbc::Type::DxbcChecksum;
    using Common::Dxbc::Type::DxbcError;
    using Common::Hash::System::Fnv1a64;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::Recipe;
    using Engine::Render::DrawCapture::Type::ShaderDump;
    using Engine::Render::DrawCapture::Type::ShaderDumpDraw;
    using Engine::Render::DrawCapture::Type::ShaderDumpEntry;
    using Engine::Render::DrawCapture::Type::ShaderText;

    using Engine::Render::DrawCapture::Type::k_PaletteSlot;

    using ReflectFunction = decltype(&D3DReflect);
    using DisassembleFunction = decltype(&D3DDisassemble);

    auto FormatChecksum(const DxbcChecksum& checksum) -> std::string
    {
        std::string text{};
        for (const std::uint8_t byte : checksum.Bytes) text += std::format("{:02x}", byte);
        return text;
    }

    auto DescribeKind(DrawKind kind) -> std::string_view
    {
        switch (kind)
        {
        case DrawKind::DrawIndexed: return "indexed";
        case DrawKind::Draw: return "not indexed";
        case DrawKind::DrawIndexedInstanced: return "indexed instanced";
        case DrawKind::DrawInstanced: return "instanced";
        }

        return "unknown";
    }

    auto DescribeComponent(D3D_REGISTER_COMPONENT_TYPE type) -> std::string_view
    {
        switch (type)
        {
        case D3D_REGISTER_COMPONENT_UINT32: return "uint";
        case D3D_REGISTER_COMPONENT_SINT32: return "int";
        case D3D_REGISTER_COMPONENT_FLOAT32: return "float";
        default: return "unknown";
        }
    }

    auto DescribeMask(std::uint8_t mask) -> std::string
    {
        std::string text{};
        constexpr std::string_view k_Letters{ "xyzw" };
        for (std::size_t i{ 0 }; i < k_Letters.size(); ++i)
        {
            if ((mask & (1u << i)) != 0) text += k_Letters[i];
        }

        return text;
    }

    // return: The reflection of a shader as lines of text.
    auto FormatReflection(ID3D11ShaderReflection& reflection) -> std::string
    {
        D3D11_SHADER_DESC desc{};
        if (FAILED(reflection.GetDesc(&desc))) return "GetDesc failed.\n";

        std::string text{ std::format("version 0x{:08X}, {} instructions, {} temporaries, {} constant buffers, {} bound resources, {} inputs, {} outputs\n", desc.Version,
            desc.InstructionCount, desc.TempRegisterCount, desc.ConstantBuffers, desc.BoundResources, desc.InputParameters, desc.OutputParameters) };

        text += "constant buffers:\n";
        for (UINT i{ 0 }; i < desc.ConstantBuffers; ++i)
        {
            ID3D11ShaderReflectionConstantBuffer* buffer{ reflection.GetConstantBufferByIndex(i) };
            D3D11_SHADER_BUFFER_DESC bufferDesc{};
            if (buffer == nullptr || FAILED(buffer->GetDesc(&bufferDesc))) continue;

            const char* name{ bufferDesc.Name != nullptr ? bufferDesc.Name : "" };
            D3D11_SHADER_INPUT_BIND_DESC bind{};
            const bool hasSlot{ SUCCEEDED(reflection.GetResourceBindingDescByName(name, &bind)) };
            text += std::format("  cbuffer '{}' slot {} size {} bytes ({} float4), {} variables\n", name, hasSlot ? static_cast<int>(bind.BindPoint) : -1, bufferDesc.Size,
                bufferDesc.Size / 16, bufferDesc.Variables);

            for (UINT variable{ 0 }; variable < bufferDesc.Variables; ++variable)
            {
                ID3D11ShaderReflectionVariable* item{ buffer->GetVariableByIndex(variable) };
                D3D11_SHADER_VARIABLE_DESC variableDesc{};
                if (item == nullptr || FAILED(item->GetDesc(&variableDesc))) continue;

                text += std::format("    '{}' offset {} size {}\n", variableDesc.Name != nullptr ? variableDesc.Name : "", variableDesc.StartOffset, variableDesc.Size);
            }
        }

        bool isInstanceId{ false };
        bool isVertexId{ false };
        text += "input signature:\n";
        for (UINT i{ 0 }; i < desc.InputParameters; ++i)
        {
            D3D11_SIGNATURE_PARAMETER_DESC parameter{};
            if (FAILED(reflection.GetInputParameterDesc(i, &parameter))) continue;

            isInstanceId = isInstanceId || parameter.SystemValueType == D3D_NAME_INSTANCE_ID;
            isVertexId = isVertexId || parameter.SystemValueType == D3D_NAME_VERTEX_ID;
            text += std::format("  v{} {}{} mask {} read {} type {} system value {}\n", parameter.Register, parameter.SemanticName != nullptr ? parameter.SemanticName : "",
                parameter.SemanticIndex, DescribeMask(parameter.Mask), DescribeMask(parameter.ReadWriteMask), DescribeComponent(parameter.ComponentType),
                static_cast<int>(parameter.SystemValueType));
        }

        text += std::format("reads SV_InstanceID: {}\nreads SV_VertexID: {}\n", isInstanceId ? "yes" : "no", isVertexId ? "yes" : "no");
        return text;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto CollectRecipeShaders(const Recipe& recipe) -> ShaderDump
    {
        ShaderDump dump{};
        std::map<std::uint64_t, std::size_t> indices{};

        for (std::size_t shape{ 0 }; shape < recipe.Shapes.size(); ++shape)
        {
            for (std::size_t index{ 0 }; index < recipe.Shapes[shape].Draws.size(); ++index)
            {
                const auto& draw{ recipe.Shapes[shape].Draws[index] };
                const auto shader{ reinterpret_cast<std::uint64_t>(draw.VertexShader.Get()) };

                auto found{ indices.find(shader) };
                if (found == indices.end())
                {
                    found = indices.emplace(shader, dump.Entries.size()).first;
                    dump.Entries.push_back(ShaderDumpEntry{ .Shader = shader });
                }

                dump.Entries[found->second].Draws.push_back(ShaderDumpDraw{ .Shape = static_cast<std::uint32_t>(shape), .Draw = static_cast<std::uint32_t>(index),
                    .Kind = draw.Arguments.Kind, .Count = draw.Arguments.Count, .InstanceCount = draw.Arguments.InstanceCount,
                    .PaletteBytes = static_cast<std::uint32_t>(draw.Palette.size()), .BoundFirst = draw.VertexFirst[k_PaletteSlot], .BoundCount = draw.VertexCount[k_PaletteSlot],
                    .Layout = reinterpret_cast<std::uint64_t>(draw.Layout.Get()) });
                ++dump.Draws;
            }
        }

        return dump;
    }

    auto DescribeShaderBytecode(ShaderDumpEntry& entry, std::span<const std::byte> bytecode) -> void
    {
        entry.HasBytecode = true;
        entry.Size = bytecode.size();
        entry.Hash = Fnv1a64(std::span<const std::uint8_t>{ reinterpret_cast<const std::uint8_t*>(bytecode.data()), bytecode.size() });

        const auto read{ ReadDxbc(bytecode) };
        entry.Error = read.Error;
        if (read.Error != DxbcError::None) return;

        entry.Chunks = read.Container.Chunks;
        entry.Stored = read.Container.Checksum;
        entry.Computed = ComputeDxbcChecksum(bytecode.first(read.Container.TotalSize));
    }

    auto FormatShaderDump(const ShaderDump& dump) -> std::string
    {
        std::string text{ "IN1.B\n" };
        const auto& counts{ dump.Counts };
        text += std::format("hook of CreateVertexShader: {}\n", counts.IsHooked ? "installed" : "NOT installed");
        text += std::format("creations of vertex shaders seen: {} in all, {} since the last map load\n", counts.Created, counts.CreatedSinceLoad);
        text += std::format("copies of bytecode kept: {} ({} bytes), not kept because of the cap: {}\n", counts.Stored, counts.Bytes, counts.Dropped);
        text += std::format("compiler: {}\n", dump.IsCompilerLoaded ? "d3dcompiler_47.dll loaded" : "not available, only the chunks are written");
        text += std::format("draws of the recipe: {}, vertex shaders: {}\n", dump.Draws, dump.Entries.size());
        if (!dump.Note.empty()) text += std::format("note: {}\n", dump.Note);

        for (const ShaderDumpEntry& entry : dump.Entries)
        {
            text += std::format("\n=== vertex shader 0x{:X} ===\n", entry.Shader);
            if (entry.Shader == 0) text += "the recipe does not keep this shader (the draws take the one the engine has bound), so there is no bytecode\n";
            else if (!entry.HasBytecode) text += "no bytecode: the shader was created before the hook was installed, or the copy was not kept\n";
            else
            {
                text += std::format("size {} bytes, fnv1a64 {:016x}\n", entry.Size, entry.Hash);
                if (entry.Error != DxbcError::None)
                {
                    text += std::format("container: {}\n", DescribeDxbcError(entry.Error));
                }
                else
                {
                    text += std::format("container: {} chunks\n", entry.Chunks.size());
                    for (const auto& chunk : entry.Chunks) text += std::format("  {} offset {} size {}\n", FormatFourCc(chunk.FourCc), chunk.Offset, chunk.Size);

                    const std::string stored{ entry.Stored ? FormatChecksum(*entry.Stored) : "none" };
                    const std::string computed{ entry.Computed ? FormatChecksum(*entry.Computed) : "none" };
                    text += std::format("checksum stored {}\nchecksum computed {} ({})\n", stored, computed, stored == computed ? "same" : "DIFFERENT");
                }

                if (!entry.Text.Reflection.empty()) text += std::format("reflection:\n{}", entry.Text.Reflection);
                if (!entry.Text.Disassembly.empty()) text += std::format("disassembly:\n{}\n", entry.Text.Disassembly);
            }

            text += std::format("draws that use it: {}\n", entry.Draws.size());
            for (const ShaderDumpDraw& draw : entry.Draws)
            {
                text += std::format("  shape {} draw {}: {}, count {}, instances {}, cb12 {} bytes{}, input layout 0x{:X} (its elements are not known: CreateInputLayout is not hooked)\n",
                    draw.Shape, draw.Draw, DescribeKind(draw.Kind), draw.Count, draw.InstanceCount, draw.PaletteBytes,
                    draw.BoundCount != 0 ? std::format(" (bound range from constant {} count {})", draw.BoundFirst, draw.BoundCount) : std::string{}, draw.Layout);
            }
        }

        return text;
    }

    ShaderCompiler::ShaderCompiler()
    {
        HMODULE library{ LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) };
        if (library == nullptr) return;

        void* reflect{ reinterpret_cast<void*>(GetProcAddress(library, "D3DReflect")) };
        void* disassemble{ reinterpret_cast<void*>(GetProcAddress(library, "D3DDisassemble")) };
        if (reflect == nullptr || disassemble == nullptr)
        {
            FreeLibrary(library);
            return;
        }

        m_Library = library;
        m_Reflect = reflect;
        m_Disassemble = disassemble;
    }

    ShaderCompiler::~ShaderCompiler()
    {
        if (m_Library != nullptr) FreeLibrary(static_cast<HMODULE>(m_Library));
    }

    auto ShaderCompiler::IsLoaded() const -> bool
    {
        return m_Library != nullptr;
    }

    auto ShaderCompiler::Describe(std::span<const std::byte> bytecode) const -> ShaderText
    {
        ShaderText text{};
        if (!this->IsLoaded()) return text;

        ComPtr<ID3D11ShaderReflection> reflection{};
        const HRESULT reflected{ reinterpret_cast<ReflectFunction>(m_Reflect)(bytecode.data(), bytecode.size(), __uuidof(ID3D11ShaderReflection),
            reinterpret_cast<void**>(reflection.GetAddressOf())) };
        text.Reflection = SUCCEEDED(reflected) && reflection != nullptr ? FormatReflection(*reflection.Get()) : std::format("D3DReflect failed: 0x{:08X}\n", static_cast<std::uint32_t>(reflected));

        ComPtr<ID3DBlob> disassembly{};
        const HRESULT disassembled{ reinterpret_cast<DisassembleFunction>(m_Disassemble)(bytecode.data(), bytecode.size(), 0, nullptr, disassembly.GetAddressOf()) };
        if (SUCCEEDED(disassembled) && disassembly != nullptr) text.Disassembly.assign(static_cast<const char*>(disassembly->GetBufferPointer()), disassembly->GetBufferSize());
        else text.Disassembly = std::format("D3DDisassemble failed: 0x{:08X}", static_cast<std::uint32_t>(disassembled));

        return text;
    }
}