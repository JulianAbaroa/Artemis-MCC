export module Engine.Match.System:MapVariantCatalog;

import Common.Log.System;
import Engine.Match.Type;
import std;

export namespace Engine::Match::System
{
    // Lists the .mvar files of Forge that MCC keeps on disk under their GUID names, by the name inside them (Q106, DA0291), and the films of
    // matches played on a map variant (BOT3).
    // note: The .mvar files live in <LocalAppDataLow>/MCC/LocalFiles/<xuid>/HaloReach/Map/, one folder per account, with the films saved by each
    // account in Movie/ next to it. The films MCC downloads are in Temporary/UserContent/HaloReach/Movie/. Only the first bytes of each file are
    // read. It touches the disk: a user action or the open of a combo, never every frame, never the game thread.
    class MapVariantCatalogService
    {
    private:
        using path = std::filesystem::path;

        using Log = Common::Log::System::Log;

        using MapVariantEntry = Engine::Match::Type::MapVariantEntry;

    public:
        explicit MapVariantCatalogService(Log& log) : m_Log(log) {}
        ~MapVariantCatalogService() = default;

        MapVariantCatalogService(const MapVariantCatalogService&) = delete;
        auto operator=(const MapVariantCatalogService&) -> MapVariantCatalogService& = delete;

        // return: The .mvar files of every account folder of MCC and its films, the .mvar files first, each group sorted by name then path. Empty if the
        // folder of MCC is not found. A file that is not a map variant file is skipped with a WARNING, a film without a map variant with an INFO.
        auto List() const -> std::vector<MapVariantEntry>;

        // return: The files of every account folder under a LocalFiles folder, sorted as List does.
        auto ListIn(const path& localFiles) const -> std::vector<MapVariantEntry>;

        // return: The films (.film, .mov) of a folder that carry a map variant, sorted by its name then path. Empty if there is no such folder.
        // param account: The account of the entries.
        auto ListFilmsIn(const path& folder, std::string_view account) const -> std::vector<MapVariantEntry>;

    private:
        Log& m_Log;
    };
}