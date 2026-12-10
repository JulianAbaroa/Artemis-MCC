module Engine.Render.DrawCapture.State;
import :Shader;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ShaderBytecodeCounts;

    using Engine::Render::DrawCapture::Type::k_ShaderBytecodeMaxBytes;

    // How many own creations are open on this thread.
    thread_local std::uint32_t t_OwnCreations{ 0 };
}

namespace Engine::Render::DrawCapture::State
{
    OwnShaderCreation::OwnShaderCreation()
    {
        ++t_OwnCreations;
    }

    OwnShaderCreation::~OwnShaderCreation()
    {
        --t_OwnCreations;
    }

    auto ShaderBytecodeStore::Add(const void* shader, std::span<const std::byte> bytecode) -> void
    {
        if (t_OwnCreations > 0) return;

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        ++m_Created;
        ++m_CreatedSinceLoad;

        // The same pointer again is another shader that got its place: the old copy is of something that is gone.
        const auto key{ reinterpret_cast<std::uintptr_t>(shader) };
        if (const auto found{ m_Shaders.find(key) }; found != m_Shaders.end())
        {
            m_Bytes -= found->second.size();
            m_Shaders.erase(found);
        }

        if (m_Bytes + bytecode.size() > k_ShaderBytecodeMaxBytes)
        {
            ++m_Dropped;
            return;
        }

        m_Shaders.emplace(key, std::vector<std::byte>{ bytecode.begin(), bytecode.end() });
        m_Bytes += bytecode.size();
    }

    auto ShaderBytecodeStore::Contains(const void* shader) const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Shaders.contains(reinterpret_cast<std::uintptr_t>(shader));
    }

    auto ShaderBytecodeStore::Find(const void* shader) const -> std::optional<std::vector<std::byte>>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Shaders.find(reinterpret_cast<std::uintptr_t>(shader)) };
        if (found == m_Shaders.end()) return std::nullopt;
        return found->second;
    }

    auto ShaderBytecodeStore::MarkMapLoad() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_CreatedSinceLoad = 0;
    }

    auto ShaderBytecodeStore::SetHooked(bool isHooked) -> void
    {
        m_IsHooked.store(isHooked, std::memory_order_release);
    }

    auto ShaderBytecodeStore::GetCounts() const -> ShaderBytecodeCounts
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return ShaderBytecodeCounts{ .IsHooked = m_IsHooked.load(std::memory_order_acquire), .Created = m_Created, .CreatedSinceLoad = m_CreatedSinceLoad,
            .Stored = static_cast<std::uint32_t>(m_Shaders.size()), .Bytes = m_Bytes, .Dropped = m_Dropped };
    }
}