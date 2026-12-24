module Blam.Map.Reader.System;
import :Geometry.Loader;

namespace
{
    using Blam::Map::Tag::Type::Lbsp::Object::Lbsp_MeshesObject;
    using Blam::Map::Tag::Type::Zone::Object::Zone_TagResourcesObject;
    using Blam::Map::Reader::Type::Geometry::BufferInfo;
}

namespace Blam::Map::Reader::System
{
    auto GeometryLoaderService::ReadRenderGeometry(
        std::vector<std::string>& sbspTagNames) const -> std::vector<SbspGeometry>
    {
        std::vector<SbspGeometry> result{};

        const ZoneObject* zone = m_TagCatalog.Zone.Get("__zone__");
        const PlayObject* play = m_TagCatalog.Play.Get("__play__");
        if (!zone || !play) return result;

        const std::int64_t fixupDataBase = m_GeometryResourcePageService.FixupDataBase(zone);

        std::int32_t processed{};

        result.reserve(sbspTagNames.size());

        for (const std::string& tagName : sbspTagNames)
        {
            const SbspObject* sbsp = m_TagCatalog.Sbsp.Get(tagName);
            if (!sbsp) continue;

            const LbspObject* lbsp = m_TagCatalog.Lbsp.Get(tagName);
            if (!lbsp || lbsp->Meshes.empty()) continue;

            const Zone_TagResourcesObject* lbspEntry{ nullptr };

            std::vector<std::uint8_t> pageData = m_GeometryResourcePageService.Read(
                lbsp->Data.ZoneAssetDatum, &lbspEntry, zone, play);

            if (pageData.empty() || !lbspEntry)
            {
                m_Log.Message("[GeometryLoaderService] INFO: '{}':"
                    " LBSP page is empty or omitted.", tagName);
                continue;
            }

            std::int32_t vbCount{}, ibCount{};
            if (!m_GeometryInfoService.ReadFooter(*lbspEntry, vbCount, ibCount,
                fixupDataBase) || vbCount <= 0)
            {
                m_Log.Message("[GeometryLoaderService] WARNING:"
                    " '{}': Invalid footer.", tagName);
                continue;
            }

            std::vector<BufferInfo> vbInfo{}, ibInfo{};
            if (!m_GeometryInfoService.ReadBufferInfoTables(*lbspEntry, vbCount,
                ibCount, vbInfo, ibInfo, fixupDataBase))
            {
                m_Log.Message("[GeometryLoaderService] WARNING:"
                    " '{}': Invalid buffer info tables.", tagName);
                continue;
            }

            SbspGeometry geometry{};
            geometry.TagName = tagName;

            const char* name = tagName.c_str();

            std::uint32_t trianglesWorld{};

            for (const auto& cluster : sbsp->Clusters)
            {
                int sectionIdx = cluster.MeshIndex;
                if (sectionIdx < 0 || sectionIdx >= (int)lbsp->Meshes.size())
                {
                    continue;
                }

                const Lbsp_MeshesObject& section = lbsp->Meshes[sectionIdx];

                trianglesWorld += m_GeometryMeshDecoderService.EmitSection(
                    pageData, *lbspEntry, vbCount, vbInfo, ibInfo, section,
                    nullptr, name, nullptr, geometry.RenderGeometry);
            }

            std::uint32_t trianglesInstances = m_GeometryMeshDecoderService.
                EmitInstancedGeometry(pageData, *lbspEntry, vbCount, vbInfo, ibInfo,
                    sbsp, lbsp, zone, fixupDataBase, name, geometry.RenderGeometry);

            m_Log.Message("[GeometryLoaderService] INFO:"
                " '{}': {} total tris ({} clusters + {} instances).",
                tagName, trianglesWorld + trianglesInstances,
                trianglesWorld, trianglesInstances);

            result.push_back(std::move(geometry));

            ++processed;
        }

        m_Log.Message("[GeometryLoaderService] INFO:"
            " Processed SBSPs: {}.", processed);

        return result;
    }
    auto GeometryLoaderService::ReadModel(const std::string& tagName) const -> std::vector<ModelMesh>
    {
        const ZoneObject* zone{ m_TagCatalog.Zone.Get("__zone__") };
        const PlayObject* play{ m_TagCatalog.Play.Get("__play__") };
        const ModeObject* mode{ m_TagCatalog.Mode.Get(tagName) };
        if (!zone || !play || !mode) return {};

        const Zone_TagResourcesObject* entry{ nullptr };
        const std::vector<std::uint8_t> page{ m_GeometryResourcePageService.Read(mode->Data.ZoneAssetDatum, &entry, zone, play) };
        if (page.empty() || !entry) return {};

        const std::int64_t fixupDataBase{ m_GeometryResourcePageService.FixupDataBase(zone) };
        std::int32_t vbCount{};
        std::int32_t ibCount{};
        std::vector<BufferInfo> vbInfo{};
        std::vector<BufferInfo> ibInfo{};
        if (!m_GeometryInfoService.ReadFooter(*entry, vbCount, ibCount, fixupDataBase) || vbCount <= 0) return {};
        if (!m_GeometryInfoService.ReadBufferInfoTables(*entry, vbCount, ibCount, vbInfo, ibInfo, fixupDataBase)) return {};

        std::vector<ModelMesh> meshes{};
        for (const auto& region : mode->Regions)
        {
            for (const auto& permutation : region.Permutations)
            {
                meshes.push_back(ModelMesh{ .Region = region.Name, .Permutation = permutation.Name, .MeshIndex = permutation.MeshIndex,
                    .Mesh = m_GeometryMeshDecoderService.ReadSkinnedMesh(page, *entry, vbInfo, ibInfo, *mode, permutation.MeshIndex) });
            }
        }
        return meshes;
    }
}