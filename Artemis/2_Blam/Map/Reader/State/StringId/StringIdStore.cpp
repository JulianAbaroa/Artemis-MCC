module Blam.Map.Reader.State;
import :StringId;

namespace Blam::Map::Reader::State
{
    auto StringIdStore::Set(std::vector<std::int32_t> offsets, std::vector<char> data, std::vector<std::int32_t> namespaceCounts) -> void
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Offsets = std::move(offsets);
        m_Data = std::move(data);
        m_NamespaceCounts = std::move(namespaceCounts);
    }

    auto StringIdStore::GetString(std::size_t index) const -> std::string
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (index >= m_Offsets.size()) return {};

        const std::int32_t offset{ m_Offsets[index] };
        if (offset < 0 || static_cast<std::size_t>(offset) >= m_Data.size()) return {};

        // The last string may lack its zero if the table was cut: stop at the end of the characters.
        const auto begin = m_Data.begin() + offset;
        return std::string(begin, std::find(begin, m_Data.end(), '\0'));
    }

    auto StringIdStore::GetNamespaceCounts() const -> std::vector<std::int32_t>
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_NamespaceCounts;
    }

    auto StringIdStore::Cleanup() -> void
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Offsets.clear();
        m_Data.clear();
        m_NamespaceCounts.clear();
    }
}