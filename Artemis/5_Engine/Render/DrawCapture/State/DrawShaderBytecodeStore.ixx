export module Engine.Render.DrawCapture.State:Shader;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ShaderBytecodeCounts;
}

export namespace Engine::Render::DrawCapture::State
{
    // IN.1 C: while one of these lives on a thread, the vertex shaders that thread creates are the mod's own (the instanced variants) and the hook of CreateVertexShader does
    // not keep them or count them: ShaderBytecodeStore::Add does nothing on that thread.
    class OwnShaderCreation
    {
    public:
        OwnShaderCreation();
        ~OwnShaderCreation();

        OwnShaderCreation(const OwnShaderCreation&) = delete;
        auto operator=(const OwnShaderCreation&) -> OwnShaderCreation& = delete;
    };

    // A copy of the bytecode of each vertex shader the game creates (TEMPORAL IN.1 B, D427), by the pointer the creation returned, so the bytecode of the shaders
    // the recipe draws with can be read later. No reference is held to the shader: when its pointer comes again the new bytecode replaces the old. The copies
    // together may not pass k_ShaderBytecodeMaxBytes: what does not fit is counted and not kept.
    // note: Any thread: the game creates shaders on loading threads. A mutex guards the data, the flag of the hook is an atomic. Nothing here is saved.
    class ShaderBytecodeStore
    {
    public:
        ShaderBytecodeStore() = default;
        ~ShaderBytecodeStore() = default;

        ShaderBytecodeStore(const ShaderBytecodeStore&) = delete;
        auto operator=(const ShaderBytecodeStore&) -> ShaderBytecodeStore& = delete;

        // Notes the creation of a vertex shader and keeps a copy of its bytecode (replacing the one of the same pointer) if it fits.
        auto Add(const void* shader, std::span<const std::byte> bytecode) -> void;

        // return: Whether there is a copy for the shader.
        auto Contains(const void* shader) const -> bool;

        // return: A copy of the bytecode of the shader, or nothing.
        auto Find(const void* shader) const -> std::optional<std::vector<std::byte>>;

        // The map is loaded again: the creations since the last load start from zero.
        auto MarkMapLoad() -> void;

        // Whether the hook of CreateVertexShader is installed.
        auto SetHooked(bool isHooked) -> void;

        auto GetCounts() const -> ShaderBytecodeCounts;

    private:
        std::atomic<bool> m_IsHooked{ false };

        mutable std::mutex m_Mutex{};
        std::unordered_map<std::uintptr_t, std::vector<std::byte>> m_Shaders{};
        std::uint32_t m_Created{ 0 };
        std::uint32_t m_CreatedSinceLoad{ 0 };
        std::uint32_t m_Dropped{ 0 };
        std::uint64_t m_Bytes{ 0 };
    };
}