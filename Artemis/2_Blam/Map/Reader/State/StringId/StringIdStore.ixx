export module Blam.Map.Reader.State:StringId;

import std;

export namespace Blam::Map::Reader::State
{
    // String id table of the loaded map: the offset of each string, the characters and the count of strings of each namespace.
    // note: Filled once when the map loads (StringIdService::Read) and read-only afterwards. The accessors are thread safe.
    class StringIdStore
    {
    public:
        StringIdStore() = default;
        ~StringIdStore() = default;

        // Replaces the whole table.
        // param offsets: Offset of each string in the characters, by string index.
        // param data: The characters of every string, each one ending with a zero.
        // param namespaceCounts: How many strings each namespace has, in namespace order.
        auto Set(std::vector<std::int32_t> offsets, std::vector<char> data, std::vector<std::int32_t> namespaceCounts) -> void;

        // return: The string of a string index, or empty if the index is out of range or its offset is outside the characters.
        auto GetString(std::size_t index) const -> std::string;

        // return: How many strings each namespace has, empty before a map loads.
        auto GetNamespaceCounts() const -> std::vector<std::int32_t>;

        auto Cleanup() -> void;

    private:
        std::vector<std::int32_t> m_Offsets{};
        std::vector<char> m_Data{};
        std::vector<std::int32_t> m_NamespaceCounts{};
        mutable std::mutex m_Mutex{};
    };
}