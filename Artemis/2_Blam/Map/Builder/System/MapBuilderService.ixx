export module Blam.Map.Builder.System;

import Common.Log.System;
import Blam.Map.Reader.State;
import Blam.Map.Reader.System;
import Blam.Map.Tag.State;
import Blam.Map.Tag.System;
import std;

export namespace Blam::Map::Builder::System
{
    // Reads the tags of the loaded map that have a descriptor and stores them in the tag catalog.
    class MapBuilderService
    {
    private:
        using TagCatalog = Blam::Map::Tag::State::TagCatalog;

        using Log = Common::Log::System::Log;
        using FileStore = Blam::Map::Reader::State::FileStore;
        using TagIndexStore = Blam::Map::Reader::State::TagIndexStore;
        using FileLocatorService = Blam::Map::Reader::System::FileLocatorService;
        using TagReferenceService = Blam::Map::Reader::System::TagReferenceService;
        using TagGroupService = Blam::Map::Reader::System::TagGroupService;

    public:
        MapBuilderService(Log& log, TagCatalog& tagCatalog,
            FileStore& fileStore, TagIndexStore& tagIndexStore,
            FileLocatorService& fileLocatorService,
            TagReferenceService& tagReferenceService) :
            m_Log(log), m_TagCatalog(tagCatalog), m_FileStore(fileStore),
            m_TagIndexStore(tagIndexStore), m_FileLocatorService(fileLocatorService),
            m_TagReferenceService(tagReferenceService) {}
        ~MapBuilderService() = default;

        // Fills the tag catalog from the loaded map and freezes it. Logs the result.
        // note: Needs the map to be loaded first. Bitm and Rmsh stay empty: LoadTextureTags fills them.
        auto LoadForMap() -> void;

        // Fills Bitm and Rmsh, which LoadForMap leaves empty. Only for the tools and the tests: the game never calls it.
        // note: Call it after LoadForMap, with nothing reading the catalog. Pointers to tags of those two groups stop being valid.
        auto LoadTextureTags() -> void;

        // Empties the tag catalog.
        auto Cleanup() -> void;

    private:
        // Tags read of each group of a load, in the order of the catalog.
        struct TagCounts : std::array<std::size_t, 21> {};

        Log& m_Log;
        TagCatalog& m_TagCatalog;
        FileStore& m_FileStore;
        TagIndexStore& m_TagIndexStore;
        FileLocatorService& m_FileLocatorService;
        TagReferenceService& m_TagReferenceService;

        // Reads the two groups of the textures, or every group but them, and freezes the catalog.
        auto LoadTags(std::ifstream& file, TagGroupService& reader, bool textures) -> TagCounts;
    };
}