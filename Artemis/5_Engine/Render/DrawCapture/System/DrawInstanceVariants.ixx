module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:InstanceVariants;

import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL IN.1 C (D427): the vertex shaders of the recipe patched to read the palette of the instance (Common.Dxbc PatchInstancing), made once per vertex shader
    // and step (the same shader is used with palettes of different size) and kept. Whatever fails (no bytecode, patch refused, the check of the patched container
    // fails, the device refuses it) is kept too, so it is tried and logged once, and the draw goes the old way.
    // note: Render thread only. Nothing here throws. The recipe keeps the original shaders alive, so a pointer is not reused while the cache lives: it is cleared
    // when the recipe changes.
    class InstanceVariants
    {
    public:
        InstanceVariants() = default;
        ~InstanceVariants() = default;

        InstanceVariants(const InstanceVariants&) = delete;
        auto operator=(const InstanceVariants&) -> InstanceVariants& = delete;

        // param original: The shader of the draw (the key of its bytecode in the store). step: float4 of the palette of one ghost.
        // return: The variant of that shader at that step, made now if there was none.
        auto Get(ID3D11Device* device, const Engine::Render::DrawCapture::State::ShaderBytecodeStore& store, ID3D11VertexShader* original, std::uint32_t step) noexcept
            -> Engine::Render::DrawCapture::Type::InstanceVariant;

        // Lets the variants go (the recipe changed or the service stopped).
        auto Clear() -> void;

        auto GetMade() const -> std::uint32_t;
        auto GetRefused() const -> std::uint32_t;

    private:
        struct Entry
        {
            Microsoft::WRL::ComPtr<ID3D11VertexShader> Shader{};
            Engine::Render::DrawCapture::Type::InstanceFallback Reason{ Engine::Render::DrawCapture::Type::InstanceFallback::None };
        };

        std::map<std::pair<std::uintptr_t, std::uint32_t>, Entry> m_Entries{};
    };
}