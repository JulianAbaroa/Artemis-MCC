module Blam.Map.Builder.System;

import Blam.Map.Reader.Type;

namespace
{
    namespace TagTable = Blam::Map::Reader::Type::Structure::TagTable;

    using Blam::Map::Reader::Type::Magic::Tag::k_Bitm;
    using Blam::Map::Reader::Type::Magic::Tag::k_Play;
    using Blam::Map::Reader::Type::Magic::Tag::k_Rmsh;
    using Blam::Map::Reader::Type::Magic::Tag::k_Zone;

    // The groups that only the tools and the tests read. LoadForMap leaves them empty, so the game never pays for them.
    constexpr auto IsTextureGroup(std::uint32_t magic) -> bool { return magic == k_Bitm || magic == k_Rmsh; }
}

namespace Blam::Map::Builder::System
{
    auto MapBuilderService::LoadForMap() -> void
    {
        const std::string& filePath = m_FileStore.GetMapFilePath();

        std::ifstream file = m_FileLocatorService.OpenMapFile(filePath);
        if (!file)
        {
            m_Log.Message("[MapBuilderService] ERROR: Could not open map file.");
            return;
        }

        TagGroupService reader(m_TagReferenceService);

        const TagCounts counts{ this->LoadTags(file, reader, false) };

        m_Log.Message("[MapBuilderService] INFO: Raw built."
            " Bipd loaded: {} | Bloc loaded: {} | Coll loaded: {} |"
            " Ctrl loaded: {} | Eqip loaded: {} | Hlmt loaded: {} |"
            " Jpt! loaded: {} | Lbsp loaded: {} | Mach loaded: {} |"
            " Mode loaded: {} | Phmo loaded: {} | Play loaded: {} |"
            " Proj loaded: {} | Sbsp loaded: {} | Scen loaded: {} |"
            " Scnr loaded: {} | Sddt loaded: {} | Sldt loaded: {} |"
            " Vehi loaded: {} | Weap loaded: {} | Zone loaded: {}.",
            counts[0], counts[1], counts[2], counts[3], counts[4], counts[5],
            counts[6], counts[7], counts[8], counts[9], counts[10], counts[11],
            counts[12], counts[13], counts[14], counts[15], counts[16], counts[17],
            counts[18], counts[19], counts[20]);

        m_Log.Message("[MapBuilderService] INFO: Load completed.");
    }

    auto MapBuilderService::LoadTextureTags() -> void
    {
        std::ifstream file{ m_FileLocatorService.OpenMapFile(m_FileStore.GetMapFilePath()) };
        if (!file)
        {
            m_Log.Message("[MapBuilderService] ERROR: Could not open map file.");
            return;
        }

        m_TagCatalog.Bitm.Cleanup();
        m_TagCatalog.Rmsh.Cleanup();

        TagGroupService reader(m_TagReferenceService);
        const TagCounts counts{ this->LoadTags(file, reader, true) };

        m_Log.Message("[MapBuilderService] INFO: Textures built. Bitm loaded: {} | Rmsh loaded: {}.", counts[0], counts[1]);
    }

    auto MapBuilderService::LoadTags(std::ifstream& file, TagGroupService& reader, bool textures) -> TagCounts
    {
        const std::int32_t tagCount = (std::int32_t)m_TagIndexStore.GetTagsSize();

        TagCounts counts{};

        for (std::int32_t i = 0; i < tagCount; ++i)
        {
            const TagTable::TagTableEntry& entry = m_TagIndexStore.GetTag(i);
            if (entry.TagGroupIndex < 0) continue;

            const std::uint32_t magic = m_TagIndexStore.GetGroupMagic(entry.TagGroupIndex);
            if (IsTextureGroup(magic) != textures) continue;

            const std::string tagName = m_TagIndexStore.GetTagName(i);

            if (tagName.empty() && magic != k_Play) continue;

            std::size_t slot{};
            m_TagCatalog.ForEach([&]<typename TStore>(TStore& store) {
                using TObject = typename std::remove_cvref_t<decltype(std::declval<TStore&>().All())>::mapped_type;
                using Descriptor = Blam::Map::Reader::System::GroupDescriptor<TObject>;

                // The slots count only the groups of this load, in the order of the catalog.
                if (IsTextureGroup(Descriptor::Magic) != textures) return;

                if (magic == Descriptor::Magic && !store.Contains(tagName))
                {
                    const std::int64_t offset = m_TagReferenceService.GetTagOffset(i);

                    if (offset >= 0)
                    {
                        auto object = std::make_unique<TObject>(
                            reader.Read<TObject>(file, offset, tagName));

                        std::string key = tagName;
                        if constexpr (Descriptor::Magic == k_Play) key = "__play__";
                        if constexpr (Descriptor::Magic == k_Zone) key = "__zone__";

                        store.Add(key, std::move(*object));
                        ++counts[slot];
                    }
                }

                ++slot;
            });
        }

        m_TagCatalog.Freeze();

        return counts;
    }

    auto MapBuilderService::Cleanup() -> void
    {
        m_TagCatalog.Cleanup();

        m_Log.Message("[MapBuilderService] INFO: Cleanup completed.");
    }
}