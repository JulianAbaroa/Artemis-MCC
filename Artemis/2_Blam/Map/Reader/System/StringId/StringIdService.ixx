export module Blam.Map.Reader.System:StringId;

import :Formula;

import Blam.Map.Reader.Type;
import Blam.Map.Reader.State;
import std;

export namespace Blam::Map::Reader::System
{
    // Turns a string id into the index of its string in the table of the map (DA-nueva-1, AN.0).
    // note: Pure. The namespaces are laid out one after the other. In namespace 0 an index at or past its own count is a string of
    // the map itself, stored after every namespace. The same name has a different string id in each map, so a string id is only
    // meaningful with the counts of the map it came from.
    // param namespaceCounts: How many strings each namespace has, as the map header gives them.
    // return: Nothing if the namespace does not exist or the index is past the end of its namespace.
    auto StringIdToIndex(std::uint32_t stringId, std::span<const std::int32_t> namespaceCounts) -> std::optional<std::size_t>;

    // Reads the string id table of the map and gives the string of a string id.
    class StringIdService
    {
    private:
        using HeaderInfo = Blam::Map::Reader::Type::Info::HeaderInfo;

        using StringIdStore = Blam::Map::Reader::State::StringIdStore;
        using FormulaService = Blam::Map::Reader::System::FormulaService;

    public:
        StringIdService(StringIdStore& stringIdStore, FormulaService& formulaService) :
            m_StringIdStore(stringIdStore),
            m_FormulaService(formulaService) {}
        ~StringIdService() = default;

        // Reads the string offsets, the characters and the namespace counts into the string id store.
        // return: False if a table is cut short or a count is not valid. The store is left as it was then.
        auto Read(std::ifstream& file, const HeaderInfo& headerInfo) const -> bool;

        // return: The string of a string id of the loaded map, or empty if it does not resolve.
        auto Resolve(std::uint32_t stringId) const -> std::string;

    private:
        StringIdStore& m_StringIdStore;
        FormulaService& m_FormulaService;
    };
}