module Engine.Render.DrawCapture.State;
import :Look;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostLook;
    using Engine::Render::DrawCapture::Type::GhostLookRequest;

    using Engine::Render::DrawCapture::Type::k_NoLook;
}

namespace Engine::Render::DrawCapture::State
{
    auto GhostLookStore::Set(GhostLook look) -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::erase_if(m_Looks, [&look](const auto& kept) { return kept.second->Name == look.Name; });
        const std::uint32_t id{ m_NextId++ };
        m_Looks.emplace(id, std::make_shared<const GhostLook>(std::move(look)));
        return id;
    }

    auto GhostLookStore::Find(std::uint32_t id) const -> std::shared_ptr<const GhostLook>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Looks.find(id) };
        return found != m_Looks.end() ? found->second : nullptr;
    }

    auto GhostLookStore::FindId(std::string_view name) const -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ std::ranges::find_if(m_Looks, [name](const auto& kept) { return kept.second->Name == name; }) };
        return found != m_Looks.end() ? found->first : k_NoLook;
    }

    auto GhostLookStore::ListNames() const -> std::vector<std::string>
    {
        std::vector<std::string> names{};
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            for (const auto& kept : m_Looks) names.push_back(kept.second->Name);
        }
        std::ranges::sort(names);
        return names;
    }

    auto GhostLookStore::RequestSave(GhostLookRequest request) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_SaveRequest = std::move(request);
    }

    auto GhostLookStore::TakeSaveRequest() -> std::optional<GhostLookRequest>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_SaveRequest, std::nullopt);
    }

    auto GhostLookStore::SetNote(std::string note) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Note = std::move(note);
    }

    auto GhostLookStore::GetNote() const -> std::string
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Note;
    }
}