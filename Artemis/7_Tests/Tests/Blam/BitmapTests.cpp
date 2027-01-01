#include <gtest/gtest.h>

import Blam.Map.Reader.Type;
import Blam.Map.Reader.System;
import std;

// Decoding of the images of the bitm tags (STY1), with blocks written by hand.

namespace
{
    using Blam::Map::Reader::System::BitmapFormatName;
    using Blam::Map::Reader::System::BitmapSize;
    using Blam::Map::Reader::System::DecodeBitmap;
    using Blam::Map::Reader::Type::Bitmap::BitmapFormat;

    using Bytes = std::vector<std::uint8_t>;

    // return: The four channels of a pixel of an image that is `width` pixels wide.
    auto PixelOf(const Bytes& image, std::size_t width, std::size_t x, std::size_t y) -> std::array<int, 4>
    {
        const std::size_t at{ ((y * width) + x) * 4 };
        return { image.at(at), image.at(at + 1), image.at(at + 2), image.at(at + 3) };
    }

    // Red, then blue, then their two mixes in the first four pixels, and red in the rest.
    const Bytes k_ColorBlock{ 0x00, 0xF8, 0x1F, 0x00, 0b11100100, 0x00, 0x00, 0x00 };
}

TEST(BitmapTests, SizeCountsWholeBlocks)
{
    EXPECT_EQ(BitmapSize(8, 8, BitmapFormat::Dxt1), 32u);
    EXPECT_EQ(BitmapSize(5, 1, BitmapFormat::Dxt5), 32u);
    EXPECT_EQ(BitmapSize(3, 2, BitmapFormat::A8R8G8B8), 24u);
    EXPECT_FALSE(BitmapSize(4, 4, static_cast<BitmapFormat>(0x27)).has_value());
}

TEST(BitmapTests, AFormatThatIsNotDecodedIsNamedAndGivesNothing)
{
    const auto format{ static_cast<BitmapFormat>(0x27) };
    EXPECT_EQ(BitmapFormatName(format), "0x27");
    EXPECT_TRUE(DecodeBitmap(Bytes(64), 4, 4, format).empty());
}

TEST(BitmapTests, AnImageCutShortGivesNothing)
{
    EXPECT_TRUE(DecodeBitmap(Bytes(7), 4, 4, BitmapFormat::Dxt1).empty());
}

TEST(BitmapTests, Dxt1MixesItsTwoColors)
{
    const Bytes image{ DecodeBitmap(k_ColorBlock, 4, 4, BitmapFormat::Dxt1) };
    ASSERT_EQ(image.size(), 64u);
    EXPECT_EQ(PixelOf(image, 4, 0, 0), (std::array{ 255, 0, 0, 255 }));
    EXPECT_EQ(PixelOf(image, 4, 1, 0), (std::array{ 0, 0, 255, 255 }));
    EXPECT_EQ(PixelOf(image, 4, 2, 0), (std::array{ 170, 0, 85, 255 }));
    EXPECT_EQ(PixelOf(image, 4, 3, 0), (std::array{ 85, 0, 170, 255 }));
    EXPECT_EQ(PixelOf(image, 4, 3, 3), (std::array{ 255, 0, 0, 255 }));
}

TEST(BitmapTests, Dxt1WithTheColorsTheOtherWayRoundHasATransparentOne)
{
    const Bytes image{ DecodeBitmap(Bytes{ 0x1F, 0x00, 0x00, 0xF8, 0b11100100, 0x00, 0x00, 0x00 }, 4, 4, BitmapFormat::Dxt1) };
    ASSERT_EQ(image.size(), 64u);
    EXPECT_EQ(PixelOf(image, 4, 2, 0), (std::array{ 127, 0, 127, 255 }));
    EXPECT_EQ(PixelOf(image, 4, 3, 0), (std::array{ 0, 0, 0, 0 }));
}

TEST(BitmapTests, Dxt5ReadsItsAlphaBeforeTheColors)
{
    // 255 and 0, with the indices 0, 1, 2 and 7 in the first four pixels.
    Bytes block{ 0xFF, 0x00, 0x88, 0x0E, 0x00, 0x00, 0x00, 0x00 };
    block.insert(block.end(), k_ColorBlock.begin(), k_ColorBlock.end());
    const Bytes image{ DecodeBitmap(block, 4, 4, BitmapFormat::Dxt5) };
    ASSERT_EQ(image.size(), 64u);
    EXPECT_EQ(PixelOf(image, 4, 0, 0), (std::array{ 255, 0, 0, 255 }));
    EXPECT_EQ(PixelOf(image, 4, 1, 0), (std::array{ 0, 0, 255, 0 }));
    EXPECT_EQ(PixelOf(image, 4, 2, 0), (std::array{ 170, 0, 85, 218 }));
    EXPECT_EQ(PixelOf(image, 4, 3, 0), (std::array{ 85, 0, 170, 36 }));
}

TEST(BitmapTests, Dxt3HasFourBitsOfAlphaPerPixel)
{
    Bytes block{ 0xF0, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    block.insert(block.end(), k_ColorBlock.begin(), k_ColorBlock.end());
    const Bytes image{ DecodeBitmap(block, 4, 4, BitmapFormat::Dxt3) };
    ASSERT_EQ(image.size(), 64u);
    EXPECT_EQ(PixelOf(image, 4, 0, 0)[3], 0);
    EXPECT_EQ(PixelOf(image, 4, 1, 0)[3], 255);
    EXPECT_EQ(PixelOf(image, 4, 2, 0)[3], 136);
}

TEST(BitmapTests, PlainPixelsAreStoredBlueFirst)
{
    const Bytes image{ DecodeBitmap(Bytes{ 1, 2, 3, 4, 5, 6, 7, 8 }, 1, 2, BitmapFormat::A8R8G8B8) };
    ASSERT_EQ(image.size(), 8u);
    EXPECT_EQ(PixelOf(image, 1, 0, 0), (std::array{ 3, 2, 1, 4 }));
    EXPECT_EQ(PixelOf(image, 1, 0, 1), (std::array{ 7, 6, 5, 8 }));
}

TEST(BitmapTests, TheRestOfABlockOutsideTheImageIsDropped)
{
    const Bytes image{ DecodeBitmap(k_ColorBlock, 2, 1, BitmapFormat::Dxt1) };
    ASSERT_EQ(image.size(), 8u);
    EXPECT_EQ(PixelOf(image, 2, 1, 0), (std::array{ 0, 0, 255, 255 }));
}