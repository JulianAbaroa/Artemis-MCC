export module Blam.Map.Reader.Type:Bitmap;

import std;

export namespace Blam::Map::Reader::Type::Bitmap
{
    // How the pixels of an image of a bitm tag are stored, with the values of the tag. Only the ones that are decoded have a name here.
    enum class BitmapFormat : std::uint16_t
    {
        A8 = 0x0,
        Y8 = 0x1,
        AY8 = 0x2,
        A8Y8 = 0x3,
        R5G6B5 = 0x6,
        X8R8G8B8 = 0xA,
        A8R8G8B8 = 0xB,
        Dxt1 = 0xE,
        Dxt3 = 0xF,
        Dxt5 = 0x10,
        Dxt5a = 0x24,
        Dxn = 0x26,
        Dxt5aMono = 0x2B
    };

    // The largest level of one image of a bitm tag.
    struct BitmapImage
    {
        std::uint32_t Width{};
        std::uint32_t Height{};
        BitmapFormat Format{};

        // Red, green, blue and alpha, a byte each, from the top row down. Empty if the image could not be read.
        std::vector<std::uint8_t> Pixels{};

        // Why there are no pixels. Empty if there are.
        std::string Error{};
    };
}