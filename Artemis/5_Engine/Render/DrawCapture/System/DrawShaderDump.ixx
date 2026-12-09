export module Engine.Render.DrawCapture.System:ShaderDump;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL IN.1 B (D427): the dump of the vertex shaders of the recipe, to see how they index the palette (cb12) before patching them.

    // Lists the vertex shaders the draws of the recipe use, each with the draws that use it (in the order of their first use). A draw whose vertex shader the
    // recipe does not keep (it is taken live) is listed under shader 0. The bytecode facts of each entry are not filled.
    // return: The dump with its entries and the number of draws of the recipe.
    auto CollectRecipeShaders(const Engine::Render::DrawCapture::Type::Recipe& recipe) -> Engine::Render::DrawCapture::Type::ShaderDump;

    // Fills the facts of the bytecode of an entry: its size, the FNV-1a 64 hash, the chunks of the DXBC container (or why it could not be read) and the
    // checksum the container stores and the one that is computed again.
    auto DescribeShaderBytecode(Engine::Render::DrawCapture::Type::ShaderDumpEntry& entry, std::span<const std::byte> bytecode) -> void;

    // return: The text of the file of the dump: the counts of the hook, then each shader with its bytecode facts, the text of the compiler (reflection and
    // disassembly, when it was loaded) and the draws that use it.
    auto FormatShaderDump(const Engine::Render::DrawCapture::Type::ShaderDump& dump) -> std::string;

    // The shader compiler of the system (d3dcompiler_47.dll), loaded from System32 only while an object of this class lives. It is a development tool: the
    // dump asks for it when the button is pressed, nothing else does. Without the library every method gives empty text.
    class ShaderCompiler
    {
    public:
        ShaderCompiler();
        ~ShaderCompiler();

        ShaderCompiler(const ShaderCompiler&) = delete;
        auto operator=(const ShaderCompiler&) -> ShaderCompiler& = delete;

        // return: Whether the library and its two functions were found.
        auto IsLoaded() const -> bool;

        // return: The reflection of a bytecode (constant buffers with slot, size and variables, the input signature with its semantics and registers, and whether
        // it reads SV_InstanceID and SV_VertexID) and its disassembly. A failure of the compiler is written in the text.
        auto Describe(std::span<const std::byte> bytecode) const -> Engine::Render::DrawCapture::Type::ShaderText;

    private:
        void* m_Library{ nullptr };
        void* m_Reflect{ nullptr };
        void* m_Disassemble{ nullptr };
    };
}