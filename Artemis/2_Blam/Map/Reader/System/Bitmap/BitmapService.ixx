export module Blam.Map.Reader.System:Bitmap;

import :Geometry.ResourcePage;

import Blam.Map.Reader.Type;
import Blam.Map.Tag.Type;
import Blam.Map.Tag.State;
import std;

export namespace Blam::Map::Reader::System
{
    // return: The name Assembly gives to the format, or its number if it is not one that is decoded.
    auto BitmapFormatName(Blam::Map::Reader::Type::Bitmap::BitmapFormat format) -> std::string;

    // return: Bytes of the largest level of an image. Nothing if the format is not one that is decoded.
    auto BitmapSize(std::uint32_t width, std::uint32_t height, Blam::Map::Reader::Type::Bitmap::BitmapFormat format) -> std::optional<std::size_t>;

    // Turns the largest level of an image, in linear order, into red, green, blue and alpha.
    // return: Four bytes per pixel. Empty if the format is not one that is decoded or there are not enough bytes.
    // note: The colors stay as stored (sRGB). A Dxn image gives its two channels in red and green, with blue at 0.
    auto DecodeBitmap(std::span<const std::uint8_t> bytes, std::uint32_t width, std::uint32_t height, Blam::Map::Reader::Type::Bitmap::BitmapFormat format)
        -> std::vector<std::uint8_t>;

    // Reads the images of the bitm tags.
    class BitmapService
    {
    private:
        using BitmapImage = Blam::Map::Reader::Type::Bitmap::BitmapImage;
        using TagCatalog = Blam::Map::Tag::State::TagCatalog;
        using GeometryResourcePageService = Blam::Map::Reader::System::GeometryResourcePageService;

    public:
        BitmapService(TagCatalog& tagCatalog, GeometryResourcePageService& geometryResourcePageService) :
            m_TagCatalog(tagCatalog), m_GeometryResourcePageService(geometryResourcePageService) {}
        ~BitmapService() = default;

        // Reads the largest level of an image that is there. An image that cannot be read well is never given: Error says why.
        // note: Needs the texture tags (MapBuilderService::LoadTextureTags), which a normal load of the map does not read.
        // param tagName: Name of the bitm tag.
        // param index: Image inside the tag.
        auto ReadBitmap(const std::string& tagName, std::size_t index) const -> BitmapImage;

    private:
        TagCatalog& m_TagCatalog;
        GeometryResourcePageService& m_GeometryResourcePageService;
    };
}