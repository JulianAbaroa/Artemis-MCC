module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:WorldCloth;

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // P8 (flag cloth, 2026-12-13): the vertex shader of the cloth reads its vertices in world space (the CPU of the game writes the simulated cloth there every
    // frame) and reads no palette, so a cloth drawn from the copy of its vertices stays where it was captured. This is our version of that shader: the same inputs
    // and outputs, with each vertex first moved by the matrix of the palette (cb12, float3x4), which the emitter writes as the skin of node 0 of the flag of the
    // ghost times the inverse of the one at capture.
    inline constexpr const char* k_WorldClothSource{ R"(
cbuffer ViewVS : register(b0)
{
    float4 ViewRows[9];
};

cbuffer SkinningVS : register(b12)
{
    float4 Nodes[3];
};

struct VertexIn
{
    float4 Position : POSITION0;
    float2 Uv : TEXCOORD0;
    float3 Normal : NORMAL0;
    float3 Tangent : TANGENT0;
};

struct VertexOut
{
    float4 Position : SV_Position;
    float Clip : SV_ClipDistance0;
    float2 Uv : TEXCOORD0;
    float3 Normal : TEXCOORD1;
    float3 Binormal : TEXCOORD2;
    float3 Tangent : TEXCOORD3;
    float3 ToCamera : TEXCOORD4;
};

VertexOut main(VertexIn input)
{
    const float4 place = float4(input.Position.xyz, 1.0);
    const float4 world = float4(dot(Nodes[0], place), dot(Nodes[1], place), dot(Nodes[2], place), 1.0);
    const float3 normal = float3(dot(Nodes[0].xyz, input.Normal), dot(Nodes[1].xyz, input.Normal), dot(Nodes[2].xyz, input.Normal));
    const float3 tangent = float3(dot(Nodes[0].xyz, input.Tangent), dot(Nodes[1].xyz, input.Tangent), dot(Nodes[2].xyz, input.Tangent));

    VertexOut output;
    output.Position = float4(dot(world, ViewRows[0]), dot(world, ViewRows[1]), dot(world, ViewRows[2]), dot(world, ViewRows[3]));
    output.Clip = dot(output.Position, ViewRows[8]);
    output.Uv = input.Uv;
    output.Normal = normal;

    const float3 binormal = cross(normal, tangent) * (input.Position.w * 2.0 - 1.0);
    const float length2 = dot(binormal, binormal);
    output.Binormal = length2 > 0.0 ? binormal * rsqrt(length2) : float3(0.0, 0.0, 0.0);
    output.Tangent = tangent;
    output.ToCamera = ViewRows[7].xyz - world.xyz;
    return output;
}
)" };

    // return: Whether two shader containers have the same input and the same output signature (the semantics, their indices, system values, component types,
    // registers and masks, in order). What each reads or writes of them is not compared. Then one can take the place of the other with the same input layout and
    // the same pixel shader. False when either is not a container or lacks a signature.
    auto HaveSameSignatures(std::span<const std::byte> first, std::span<const std::byte> second) -> bool;

    // P8: our cloth shader, compiled once, and for each vertex shader of the game a cloth is drawn with, whether ours can take its place. Whatever fails (the
    // compiler, no bytecode of the original, other signatures, the device) is kept too, so it is tried and logged once and the cloth is drawn as captured.
    // note: Render thread only. Nothing here throws. The recipe keeps the original shaders alive, so a pointer is not reused while the cache lives: it is cleared
    // when the recipe changes.
    class WorldClothShaders
    {
    public:
        WorldClothShaders() = default;
        ~WorldClothShaders() = default;

        WorldClothShaders(const WorldClothShaders&) = delete;
        auto operator=(const WorldClothShaders&) -> WorldClothShaders& = delete;

        // param original: The vertex shader the cloth was captured with (the key of its bytecode in the store).
        auto Get(ID3D11Device* device, const Engine::Render::DrawCapture::State::ShaderBytecodeStore& store, ID3D11VertexShader* original) noexcept -> Engine::Render::DrawCapture::Type::WorldClothShader;

        // Lets the entries go (the recipe changed or the service stopped). The compiled shader is kept.
        auto Clear() -> void;

    private:
        struct Entry
        {
            bool IsUsable{ false };
        };

        bool m_IsCompiled{ false };
        std::vector<std::byte> m_Bytecode{};
        std::string m_CompileError{};
        Microsoft::WRL::ComPtr<ID3D11VertexShader> m_Shader{};
        std::map<std::uintptr_t, Entry> m_Entries{};
    };
}