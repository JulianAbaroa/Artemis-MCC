export module Blam.Map.Layer;

import Common.Log.System;
import Blam.Map.Reader.State;
import Blam.Map.Reader.System;
import Blam.Map.Tag.Type;
import Blam.Map.Tag.State;
import Blam.Map.Builder.System;

export namespace Blam::Map
{
    // Root of the Map layer. Owns the stores and services that read the '.map' file and fill the tag catalog.
    // The map is loaded when the owner reports the file the engine opened (MapLoaderService::OpenFile) and cleaned up with Cleanup.
    // note: Members are built in declaration order, so stores come first, then services. Pure: it knows nothing of the game
    // process, and the owner connects the lifecycle (DA0178).
    class Layer
    {
    private:
        using Log = Common::Log::System::Log;
        using TagCatalog = Blam::Map::Tag::State::TagCatalog;

        using FileStore = Blam::Map::Reader::State::FileStore;
        using TagIndexStore = Blam::Map::Reader::State::TagIndexStore;
        using StringIdStore = Blam::Map::Reader::State::StringIdStore;
        using FormulaService = Blam::Map::Reader::System::FormulaService;
        using DataStreamService = Blam::Map::Reader::System::DataStreamService;
        using FileLocatorService = Blam::Map::Reader::System::FileLocatorService;
        using HeaderService = Blam::Map::Reader::System::HeaderService;
        using TagIndexService = Blam::Map::Reader::System::TagIndexService;
        using FileNamesService = Blam::Map::Reader::System::FileNamesService;
        using StringIdService = Blam::Map::Reader::System::StringIdService;
        using TagReferenceService = Blam::Map::Reader::System::TagReferenceService;
        using TagStructureService = Blam::Map::Reader::System::TagStructureService;
        using GeometryInfoService = Blam::Map::Reader::System::GeometryInfoService;
        using GeometryMeshDecoderService = Blam::Map::Reader::System::GeometryMeshDecoderService;
        using GeometryResourcePageService = Blam::Map::Reader::System::GeometryResourcePageService;
        using GeometryLoaderService = Blam::Map::Reader::System::GeometryLoaderService;
        using GeometryCollisionService = Blam::Map::Reader::System::GeometryCollisionService;
        using BitmapService = Blam::Map::Reader::System::BitmapService;
        using MapLoaderService = Blam::Map::Reader::System::MapLoaderService;

        using MapBuilderService = Blam::Map::Builder::System::MapBuilderService;

    public:
        explicit Layer(Log& log) :
            m_FileLocatorService(m_FileStore),
            m_HeaderService(m_FormulaService),
            m_TagIndexService(m_TagIndexStore, m_FormulaService),
            m_FileNamesService(m_TagIndexStore, m_FormulaService),
            m_StringIdService(m_StringIdStore, m_FormulaService),
            m_TagReferenceService(m_TagIndexStore, m_FormulaService),
            m_TagStructureService(m_TagIndexStore),
            m_GeometryInfoService(m_FileStore, m_DataStreamService),
            m_GeometryMeshDecoderService(log, m_FileStore, m_DataStreamService, m_FormulaService),
            m_GeometryResourcePageService(log, m_FileStore, m_FileLocatorService, m_DataStreamService, m_FormulaService),
            m_GeometryLoaderService(log, m_TagCatalog, m_GeometryResourcePageService, m_GeometryInfoService, m_GeometryMeshDecoderService),
            m_GeometryCollisionService(log, m_TagCatalog, m_GeometryResourcePageService, m_GeometryInfoService, m_GeometryMeshDecoderService, m_FormulaService),
            m_BitmapService(m_TagCatalog, m_GeometryResourcePageService),
            m_MapLoaderService(log, m_FileStore, m_TagIndexStore, m_StringIdStore, m_FileLocatorService, m_FileNamesService, m_HeaderService,
                m_StringIdService, m_TagIndexService),
            m_MapBuilderService(log, m_TagCatalog, m_FileStore, m_TagIndexStore, m_FileLocatorService, m_TagReferenceService) {}
        ~Layer() = default;

        // Not copyable. Members hold references to each other.
        Layer(const Layer&) = delete;
        auto operator=(const Layer&) -> Layer& = delete;

        // --- State ---
        TagCatalog m_TagCatalog{};
        FileStore m_FileStore{};
        TagIndexStore m_TagIndexStore{};

        // The string ids of the map: their strings and the counts of the namespaces (AN.0).
        StringIdStore m_StringIdStore{};

        // --- System ---
        FormulaService m_FormulaService{};
        DataStreamService m_DataStreamService{};
        FileLocatorService m_FileLocatorService;
        HeaderService m_HeaderService;
        TagIndexService m_TagIndexService;
        FileNamesService m_FileNamesService;
        StringIdService m_StringIdService;
        TagReferenceService m_TagReferenceService;
        TagStructureService m_TagStructureService;
        GeometryInfoService m_GeometryInfoService;
        GeometryMeshDecoderService m_GeometryMeshDecoderService;
        GeometryResourcePageService m_GeometryResourcePageService;
        GeometryLoaderService m_GeometryLoaderService;
        GeometryCollisionService m_GeometryCollisionService;
        BitmapService m_BitmapService;
        MapLoaderService m_MapLoaderService;
        MapBuilderService m_MapBuilderService;

        // Clears the map, the built catalog and the formula state, so the next map starts from scratch.
        auto Cleanup() -> void
        {
            m_MapLoaderService.Cleanup();
            m_MapBuilderService.Cleanup();
            m_FormulaService.Cleanup();
        }
    };
}