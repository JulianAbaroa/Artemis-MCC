module;

#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

export module Tests.Support.Shader;

import std;

export namespace Tests::Support::Shader
{
    // Compiles a shader with the compiler of the system (d3dcompiler_47.dll, loaded at run time from System32 and not linked).
    // return: The bytecode, or nothing when the compiler is not there or the source does not compile: the test that needs it skips itself.
    inline auto Compile(const std::string& source, const char* target = "vs_5_0") -> std::vector<std::byte>
    {
        static const HMODULE s_Library{ LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) };
        if (s_Library == nullptr) return {};

        const auto compile{ reinterpret_cast<pD3DCompile>(GetProcAddress(s_Library, "D3DCompile")) };
        if (compile == nullptr) return {};

        Microsoft::WRL::ComPtr<ID3DBlob> code{};
        Microsoft::WRL::ComPtr<ID3DBlob> errors{};
        if (FAILED(compile(source.data(), source.size(), "test.hlsl", nullptr, nullptr, "main", target, 0, 0, code.GetAddressOf(), errors.GetAddressOf()))) return {};

        const auto* data{ static_cast<const std::byte*>(code->GetBufferPointer()) };
        return std::vector<std::byte>{ data, data + code->GetBufferSize() };
    }

    // A skinning like vertex shader with a palette in cb12 (an index per vertex and an immediate read), with as many extra reads as asked so the size of the
    // code changes.
    inline auto MakeSkinSource(int reads) -> std::string
    {
        std::string source{ "cbuffer Palette : register(b12) { float4 g[64]; };\n"
            "struct In { float4 p : POSITION; uint4 b : BLENDINDICES; };\n"
            "float4 main(In i) : SV_Position\n{\n    float4 r = g[i.b.x] * i.p;\n" };
        for (int k{ 0 }; k < reads; ++k) source += std::format("    r += g[i.b.y + {}] * {}.0;\n", k, k + 1);
        source += "    return r;\n}\n";
        return source;
    }
}