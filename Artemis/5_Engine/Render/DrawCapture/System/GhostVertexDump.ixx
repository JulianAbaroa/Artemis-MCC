module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostVertexDump;

import :GhostLod;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // GR9a: the input layouts of the game, by the pointer CreateInputLayout returned (an ID3D11InputLayout cannot be read back), so the dump of the vertex format can
    // say where each vertex element is. No reference is held to a layout: when its pointer comes again the new elements replace the old. At most k_MaxInputLayouts are
    // kept, of at most k_MaxLayoutElements: what does not fit is counted and not kept.
    // note: Any thread (the game makes layouts on loading threads), a mutex guards the data. Nothing here is saved.
    class InputLayoutStore
    {
    public:
        InputLayoutStore() = default;
        ~InputLayoutStore() = default;

        InputLayoutStore(const InputLayoutStore&) = delete;
        auto operator=(const InputLayoutStore&) -> InputLayoutStore& = delete;

        // Keeps a copy of the elements of a created layout (replacing the one of the same pointer) if it fits.
        auto Add(const void* layout, std::span<const D3D11_INPUT_ELEMENT_DESC> elements) -> void;

        // return: The elements of the layout, or nothing.
        auto Find(const void* layout) const -> std::optional<std::vector<Engine::Render::DrawCapture::Type::InputElement>>;

        // return: The layouts kept and the ones not kept for the caps.
        auto GetKept() const -> std::uint32_t;
        auto GetDropped() const -> std::uint32_t;

    private:
        mutable std::mutex m_Mutex{};
        std::unordered_map<std::uintptr_t, std::vector<Engine::Render::DrawCapture::Type::InputElement>> m_Layouts{};
        std::uint32_t m_Dropped{ 0 };
    };

    // GR9a: the dump of the vertex format of the instanced ghosts (what the vertex shader reads and how): the elements of the input layout, the vertex shader (its
    // disassembly), the bindings and the first vertices of each vertex buffer, and the constant buffers of the vertex shader. Read once, when asked, to know how to decode the
    // vertices of a part on the CPU. Nothing here changes what is drawn.
    // note: Collect only on the render thread (it reads the immediate context of the game).
    class GhostVertexDump
    {
    private:
        using GhostVertexPart = Engine::Render::DrawCapture::Type::GhostVertexPart;
        using ModeLayout = Engine::Render::DrawCapture::Type::ModeLayout;

    public:
        // The CreateInputLayout detour calls it after the original, with the layout it made.
        static auto OnCreateInputLayout(const void* layout, std::span<const D3D11_INPUT_ELEMENT_DESC> elements) -> void;

        // return: The store the detour fills.
        static auto GetLayoutStore() -> InputLayoutStore&;

        // Reads the state of the engine's draw that was just made (layout, topology, index and vertex buffers, constant buffers except the palette) into the part.
        // param part: The part with its key, pass, objects and bytecode set.
        // return: The part with the state read.
        static auto Collect(ID3D11DeviceContext* context, GhostVertexPart part) -> GhostVertexPart;

        // return: The D3DDisassemble text of the bytecode (d3dcompiler_47.dll is loaded now and not linked here), or a note and the hex of the bytecode when the
        // library or the function is missing or the disassembly fails.
        static auto Disassemble(std::span<const std::byte> bytecode) -> std::string;

        // return: The text of the file: the models, the vertex shaders (disassembled by disassemble, once each) and each part.
        // param modes: The lines about the models of the definitions (DescribeMode).
        static auto BuildText(const std::vector<GhostVertexPart>& parts, const std::vector<std::string>& modes,
            const std::function<std::string(std::span<const std::byte>)>& disassemble) -> std::string;

        // return: The lines of a model: the vertex type and flags of each mesh, and the compression info entries.
        static auto DescribeMode(std::uint32_t definitionTag, const ModeLayout& mode) -> std::vector<std::string>;

        // return: The name of a DXGI format ('R32G32B32_FLOAT') or its number when it is not one of the vertex formats.
        static auto DescribeFormat(std::uint32_t format) -> std::string;

        // return: The bytes as hex pairs, one space between.
        static auto FormatHex(std::span<const std::uint8_t> bytes) -> std::string;

        // return: The bytes as little endian floats (the last bytes that do not make a float are left out), one space between.
        static auto FormatFloats(std::span<const std::uint8_t> bytes) -> std::string;
    };
}