export module Blam.Map.Reader.System:MapLoader;

import :FileLocator;
import :FileNames;
import :Header;
import :StringId;
import :TagIndex;

import Common.Log.System;
import Blam.Map.Reader.Type;
import Blam.Map.Reader.State;
import std;

export namespace Blam::Map::Reader::System
{
    // Loads the '.map' file: its header, tag index, tag names and string ids.
    // note: Based on Assembly (https://github.com/xboxchaos/assembly) and Reclaimer (https://github.com/Gravemind2401/Reclaimer).
    class MapLoaderService
    {
    private:
        using HeaderInfo = Blam::Map::Reader::Type::Info::HeaderInfo;

        using Log = Common::Log::System::Log;
        using FileStore = Blam::Map::Reader::State::FileStore;
        using TagIndexStore = Blam::Map::Reader::State::TagIndexStore;
        using StringIdStore = Blam::Map::Reader::State::StringIdStore;
        using FileLocatorService = Blam::Map::Reader::System::FileLocatorService;
        using FileNamesService = Blam::Map::Reader::System::FileNamesService;
        using HeaderService = Blam::Map::Reader::System::HeaderService;
        using StringIdService = Blam::Map::Reader::System::StringIdService;
        using TagIndexService = Blam::Map::Reader::System::TagIndexService;

    public:
        explicit MapLoaderService(Log& log, FileStore& fileStore,
            TagIndexStore& tagIndexStore, StringIdStore& stringIdStore,
            FileLocatorService& fileLocatorService,
            FileNamesService& fileNamesService, HeaderService& headerService,
            StringIdService& stringIdService, TagIndexService& tagIndexService) : m_Log(log),
            m_FileStore(fileStore), m_TagIndexStore(tagIndexStore),
            m_StringIdStore(stringIdStore),
            m_FileLocatorService(fileLocatorService),
            m_FileNamesService(fileNamesService), m_HeaderService(headerService),
            m_StringIdService(stringIdService), m_TagIndexService(tagIndexService) {}
        ~MapLoaderService() = default;

        // Takes a cache file the engine opened: campaign and shared only record their path, any other file is loaded as
        // the map (LoadMap).
        // note: Decides by the file name only. Runs on the thread that reports the file (today the game thread, in the hook).
        auto OpenFile(const std::string& filePath) -> void;

        // Reads the map and marks it as loaded in the file store, or as not loaded if any step fails. The result is logged.
        // note: A string id table that cannot be read logs a WARNING and leaves the map loaded: only the names of string ids
        // depend on it.
        auto LoadMap(const std::string& filePath) -> void;

        // Clears the header, the file store, the tag index store and the string id store.
        auto Cleanup() -> void;

    private:
        Log& m_Log;
        FileStore& m_FileStore;
        TagIndexStore& m_TagIndexStore;
        StringIdStore& m_StringIdStore;
        FileLocatorService& m_FileLocatorService;
        FileNamesService& m_FileNamesService;
        HeaderService& m_HeaderService;
        StringIdService& m_StringIdService;
        TagIndexService& m_TagIndexService;

        HeaderInfo m_HeaderInfo{};
    };
}