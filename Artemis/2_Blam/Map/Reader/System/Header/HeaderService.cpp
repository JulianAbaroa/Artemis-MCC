module Blam.Map.Reader.System;
import :Header;

namespace
{
    namespace Sections = Blam::Map::Reader::Type::Offset::Header::Sections;
    namespace OffsetMasks = Blam::Map::Reader::Type::Offset::Header::OffsetMasks;
    namespace Offset = Blam::Map::Reader::Type::Offset;
    using Blam::Map::Reader::Type::Structure::Header::HeaderSection;

    using Blam::Map::Reader::Type::Offset::Header::k_VirtualBaseAddress;
    using Blam::Map::Reader::Type::Offset::Header::k_FileTableCount;
    using Blam::Map::Reader::Type::Offset::Header::k_StringTableCount;
}

namespace Blam::Map::Reader::System
{
    auto HeaderService::Read(std::ifstream& file) -> std::optional<HeaderInfo>
    {
        HeaderInfo headerInfo{};

        auto readBytes = [&file](void* dest, std::streamsize bytes) -> bool
        {
            file.read(reinterpret_cast<char*>(dest), bytes);
            return file.gcount() == bytes;
        };

        file.seekg(k_VirtualBaseAddress, std::ios::beg);
        if (!readBytes(&headerInfo.VirtualBaseAddress, sizeof(headerInfo.VirtualBaseAddress)))
        {
            return std::nullopt;
        }

        std::uint64_t indexHeaderAddress{};
        if (!readBytes(&indexHeaderAddress, sizeof(indexHeaderAddress)))
        {
            return std::nullopt;
        }

        file.seekg(k_FileTableCount, std::ios::beg);
        if (!readBytes(&headerInfo.FileTableCount, sizeof(headerInfo.FileTableCount)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.FileTableOffset, sizeof(headerInfo.FileTableOffset)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.FileTableSize, sizeof(headerInfo.FileTableSize)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.FileIndexTableOffset, sizeof(headerInfo.FileIndexTableOffset)))
        {
            return std::nullopt;
        }

        // The string id fields follow each other from k_StringTableCount (DA-nueva-1).
        file.seekg(k_StringTableCount, std::ios::beg);
        if (!readBytes(&headerInfo.StringIdCount, sizeof(headerInfo.StringIdCount)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.StringIdDataOffset, sizeof(headerInfo.StringIdDataOffset)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.StringIdDataSize, sizeof(headerInfo.StringIdDataSize)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.StringIdIndexTableOffset, sizeof(headerInfo.StringIdIndexTableOffset)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.StringIdNamespaceCount, sizeof(headerInfo.StringIdNamespaceCount)))
        {
            return std::nullopt;
        }

        if (!readBytes(&headerInfo.StringIdNamespaceTableOffset, sizeof(headerInfo.StringIdNamespaceTableOffset)))
        {
            return std::nullopt;
        }

        constexpr std::size_t masksCount = OffsetMasks::k_Count;
        std::uint32_t offsetMasks[masksCount]{};
        file.seekg(OffsetMasks::k_Base, std::ios::beg);
        if (!readBytes(offsetMasks, sizeof(offsetMasks)))
        {
            return std::nullopt;
        }

        headerInfo.DebugOffsetMask = offsetMasks[0];
        headerInfo.ResourceOffsetMask = offsetMasks[1];
        headerInfo.TagOffsetMask = offsetMasks[2];

        constexpr std::size_t sectionsCount = Sections::k_Count;
        HeaderSection sections[sectionsCount]{};
        file.seekg(Sections::k_Base, std::ios::beg);
        if (!readBytes(sections, sizeof(sections)))
        {
            return std::nullopt;
        }

        headerInfo.DebugVirtualAddress = sections[0].VirtualAddress;
        headerInfo.ResourceVirtualAddress = sections[1].VirtualAddress;
        headerInfo.TagVirtualAddress = sections[2].VirtualAddress;

        headerInfo.TagSectionFileOffset =
            static_cast<std::int64_t>(headerInfo.TagVirtualAddress) +
            static_cast<std::int32_t>(headerInfo.TagOffsetMask);

        m_FormulaService.Initialize(headerInfo);

        headerInfo.IndexHeaderFileOffset = m_FormulaService.
            ToFileOffset(static_cast<std::int64_t>(indexHeaderAddress));

        return headerInfo;
    }
}