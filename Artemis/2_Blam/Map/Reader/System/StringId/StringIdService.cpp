module Blam.Map.Reader.System;
import :StringId;

namespace
{
    using Blam::Map::Reader::Type::Constant::k_StringIdIndexBits;
    using Blam::Map::Reader::Type::Constant::k_StringIdNamespaceMask;

    // Reads a table of values at a pointer of the debug section.
    // return: Nothing if the table is cut short.
    template <typename Value>
    auto ReadTable(std::ifstream& file, std::int64_t fileOffset, std::int32_t count) -> std::optional<std::vector<Value>>
    {
        std::vector<Value> values(static_cast<std::size_t>(count));
        file.seekg(fileOffset, std::ios::beg);
        if (!file) return std::nullopt;

        const std::streamsize bytes{ static_cast<std::streamsize>(values.size() * sizeof(Value)) };
        file.read(reinterpret_cast<char*>(values.data()), bytes);
        if (file.gcount() != bytes) return std::nullopt;
        return values;
    }
}

namespace Blam::Map::Reader::System
{
    auto StringIdToIndex(std::uint32_t stringId, std::span<const std::int32_t> namespaceCounts) -> std::optional<std::size_t>
    {
        const std::uint32_t indexMask{ (1u << k_StringIdIndexBits) - 1u };
        const std::size_t index{ stringId & indexMask };
        const std::size_t space{ (stringId >> k_StringIdIndexBits) & k_StringIdNamespaceMask };
        if (space >= namespaceCounts.size()) return std::nullopt;

        auto countOf = [&namespaceCounts](std::size_t at) -> std::size_t
        {
            return static_cast<std::size_t>((std::max)(namespaceCounts[at], 0));
        };

        std::size_t start{ 0 };
        for (std::size_t at{ 0 }; at < space; ++at) start += countOf(at);
        if (index < countOf(space)) return start + index;
        if (space != 0) return std::nullopt;

        std::size_t total{ 0 };
        for (std::size_t at{ 0 }; at < namespaceCounts.size(); ++at) total += countOf(at);
        return index - countOf(0) + total;
    }

    auto StringIdService::Read(std::ifstream& file, const HeaderInfo& headerInfo) const -> bool
    {
        const std::int32_t maxNamespaces{ static_cast<std::int32_t>(k_StringIdNamespaceMask) + 1 };
        if (headerInfo.StringIdCount < 0 || headerInfo.StringIdDataSize < 0) return false;
        if (headerInfo.StringIdNamespaceCount < 0 || headerInfo.StringIdNamespaceCount > maxNamespaces) return false;

        // The pointers are of the debug section and wrap at 32 bits, as the tag names do (FileNamesService).
        auto debugOffset = [this](std::int32_t pointer) -> std::int64_t
        {
            return static_cast<std::uint32_t>(m_FormulaService.ToDebugOffset(pointer));
        };

        auto offsets = ReadTable<std::int32_t>(file, debugOffset(headerInfo.StringIdIndexTableOffset), headerInfo.StringIdCount);
        auto data = ReadTable<char>(file, debugOffset(headerInfo.StringIdDataOffset), headerInfo.StringIdDataSize);
        auto counts = ReadTable<std::int32_t>(file, debugOffset(headerInfo.StringIdNamespaceTableOffset), headerInfo.StringIdNamespaceCount);
        if (!offsets || !data || !counts) return false;

        m_StringIdStore.Set(std::move(*offsets), std::move(*data), std::move(*counts));
        return true;
    }

    auto StringIdService::Resolve(std::uint32_t stringId) const -> std::string
    {
        const std::vector<std::int32_t> counts{ m_StringIdStore.GetNamespaceCounts() };
        const std::optional<std::size_t> index{ StringIdToIndex(stringId, counts) };
        if (!index) return {};
        return m_StringIdStore.GetString(*index);
    }
}