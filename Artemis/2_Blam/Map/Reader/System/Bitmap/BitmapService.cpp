module Blam.Map.Reader.System;
import :Bitmap;

namespace
{
    using Blam::Map::Reader::Type::Bitmap::BitmapFormat;
    using Blam::Map::Reader::Type::Bitmap::BitmapImage;

    // Values of a bitm tag.
    constexpr std::uint8_t k_FormatFlagTiled{ 1u << 3 };
    constexpr std::uint8_t k_TypeTexture2D{ 0 };

    // The compressed formats store squares of this many pixels a side.
    constexpr std::uint32_t k_BlockSide{ 4 };
    constexpr std::size_t k_BlockPixels{ 16 };
    constexpr std::size_t k_ChannelBlockBytes{ 8 };
    constexpr std::size_t k_PixelBytes{ 4 };

    // Red, green, blue and alpha.
    struct Color : std::array<std::uint8_t, k_PixelBytes> {};

    struct Block : std::array<Color, k_BlockPixels> {};

    // How a format is stored: bytes per pixel, or per block of 4 x 4 pixels.
    struct Layout
    {
        BitmapFormat Format{};
        std::string_view Name{};
        std::size_t Bytes{};
        bool IsBlock{ false };
    };

    constexpr std::array<Layout, 13> k_Layouts{ {
        { BitmapFormat::A8, "A8", 1 }, { BitmapFormat::Y8, "Y8", 1 }, { BitmapFormat::AY8, "AY8", 1 }, { BitmapFormat::A8Y8, "A8Y8", 2 },
        { BitmapFormat::R5G6B5, "R5G6B5", 2 }, { BitmapFormat::X8R8G8B8, "X8R8G8B8", 4 }, { BitmapFormat::A8R8G8B8, "A8R8G8B8", 4 },
        { BitmapFormat::Dxt1, "DXT1", 8, true }, { BitmapFormat::Dxt3, "DXT3", 16, true }, { BitmapFormat::Dxt5, "DXT5", 16, true },
        { BitmapFormat::Dxt5a, "DXT5a", 8, true }, { BitmapFormat::Dxn, "DXN", 16, true }, { BitmapFormat::Dxt5aMono, "DXT5a_mono", 8, true },
    } };

    auto LayoutOf(BitmapFormat format) -> const Layout*
    {
        const auto found{ std::ranges::find(k_Layouts, format, &Layout::Format) };
        return found == k_Layouts.end() ? nullptr : &*found;
    }

    template <typename T>
    auto ReadValue(const std::uint8_t* pointer) -> T
    {
        T value{};
        std::memcpy(&value, pointer, sizeof(value));
        return value;
    }

    // The high bits fill the low ones, so the largest value gives 255.
    auto Expand565(std::uint16_t value) -> Color
    {
        const std::uint32_t red{ (value >> 11) & 0x1Fu };
        const std::uint32_t green{ (value >> 5) & 0x3Fu };
        const std::uint32_t blue{ value & 0x1Fu };
        return { static_cast<std::uint8_t>((red << 3) | (red >> 2)), static_cast<std::uint8_t>((green << 2) | (green >> 4)),
            static_cast<std::uint8_t>((blue << 3) | (blue >> 2)), 255 };
    }

    // Two colors and two bits per pixel that mix them.
    // param hasThreeColors: The order of the colors can choose two mixed colors, or one and a transparent black. Only Dxt1 does.
    auto DecodeColors(const std::uint8_t* pointer, bool hasThreeColors, Block& out) -> void
    {
        const std::uint16_t first{ ReadValue<std::uint16_t>(pointer) };
        const std::uint16_t second{ ReadValue<std::uint16_t>(pointer + sizeof(first)) };
        const std::uint32_t indices{ ReadValue<std::uint32_t>(pointer + sizeof(first) + sizeof(second)) };

        std::array<Color, 4> colors{ Expand565(first), Expand565(second), Color{ { 0, 0, 0, 255 } }, Color{} };
        const bool isMasked{ hasThreeColors && first <= second };
        for (std::size_t channel{ 0 }; channel < 3; ++channel)
        {
            const std::uint32_t a{ colors[0][channel] };
            const std::uint32_t b{ colors[1][channel] };
            colors[2][channel] = static_cast<std::uint8_t>(isMasked ? (a + b) / 2 : ((2 * a) + b) / 3);
            if (!isMasked) colors[3][channel] = static_cast<std::uint8_t>((a + (2 * b)) / 3);
        }
        if (!isMasked) colors[3][3] = 255;

        for (std::size_t pixel{ 0 }; pixel < k_BlockPixels; ++pixel) out[pixel] = colors[(indices >> (2 * pixel)) & 3u];
    }

    // Two values and three bits per pixel that mix them.
    auto DecodeChannel(const std::uint8_t* pointer) -> std::array<std::uint8_t, k_BlockPixels>
    {
        const std::uint64_t bits{ ReadValue<std::uint64_t>(pointer) };
        const std::uint32_t first{ static_cast<std::uint32_t>(bits & 0xFFu) };
        const std::uint32_t second{ static_cast<std::uint32_t>((bits >> 8) & 0xFFu) };

        std::array<std::uint8_t, 8> values{ static_cast<std::uint8_t>(first), static_cast<std::uint8_t>(second), 0, 0, 0, 0, 0, 255 };
        const std::uint32_t steps{ first > second ? 7u : 5u };
        for (std::uint32_t step{ 1 }; step < steps; ++step) values[step + 1] = static_cast<std::uint8_t>((((steps - step) * first) + (step * second)) / steps);

        std::array<std::uint8_t, k_BlockPixels> out{};
        for (std::size_t pixel{ 0 }; pixel < k_BlockPixels; ++pixel) out[pixel] = values[(bits >> (16 + (3 * pixel))) & 7u];
        return out;
    }

    auto DecodeBlock(const std::uint8_t* pointer, BitmapFormat format) -> Block
    {
        Block out{};
        if (format == BitmapFormat::Dxt5a || format == BitmapFormat::Dxt5aMono)
        {
            const auto values{ DecodeChannel(pointer) };
            for (std::size_t pixel{ 0 }; pixel < k_BlockPixels; ++pixel) out[pixel] = { values[pixel], values[pixel], values[pixel], 255 };
            return out;
        }
        if (format == BitmapFormat::Dxn)
        {
            const auto red{ DecodeChannel(pointer) };
            const auto green{ DecodeChannel(pointer + k_ChannelBlockBytes) };
            for (std::size_t pixel{ 0 }; pixel < k_BlockPixels; ++pixel) out[pixel] = { red[pixel], green[pixel], 0, 255 };
            return out;
        }
        if (format == BitmapFormat::Dxt1)
        {
            DecodeColors(pointer, true, out);
            return out;
        }

        DecodeColors(pointer + k_ChannelBlockBytes, false, out);
        if (format == BitmapFormat::Dxt5)
        {
            const auto alpha{ DecodeChannel(pointer) };
            for (std::size_t pixel{ 0 }; pixel < k_BlockPixels; ++pixel) out[pixel][3] = alpha[pixel];
            return out;
        }

        const std::uint64_t alpha{ ReadValue<std::uint64_t>(pointer) };
        for (std::size_t pixel{ 0 }; pixel < k_BlockPixels; ++pixel) out[pixel][3] = static_cast<std::uint8_t>(((alpha >> (4 * pixel)) & 0xFu) * 17u);
        return out;
    }

    auto DecodePixel(const std::uint8_t* pointer, BitmapFormat format) -> Color
    {
        switch (format)
        {
        case BitmapFormat::A8: return { 255, 255, 255, pointer[0] };
        case BitmapFormat::Y8: return { pointer[0], pointer[0], pointer[0], 255 };
        case BitmapFormat::AY8: return { pointer[0], pointer[0], pointer[0], pointer[0] };
        case BitmapFormat::A8Y8: return { pointer[0], pointer[0], pointer[0], pointer[1] };
        case BitmapFormat::R5G6B5: return Expand565(ReadValue<std::uint16_t>(pointer));
        case BitmapFormat::X8R8G8B8: return { pointer[2], pointer[1], pointer[0], 255 };
        default: return { pointer[2], pointer[1], pointer[0], pointer[3] };
        }
    }
}

namespace Blam::Map::Reader::System
{
    auto BitmapFormatName(BitmapFormat format) -> std::string
    {
        const Layout* const layout{ LayoutOf(format) };
        return layout ? std::string{ layout->Name } : std::format("0x{:X}", std::to_underlying(format));
    }

    auto BitmapSize(std::uint32_t width, std::uint32_t height, BitmapFormat format) -> std::optional<std::size_t>
    {
        const Layout* const layout{ LayoutOf(format) };
        if (!layout) return std::nullopt;
        if (!layout->IsBlock) return static_cast<std::size_t>(width) * height * layout->Bytes;
        return static_cast<std::size_t>((width + k_BlockSide - 1) / k_BlockSide) * ((height + k_BlockSide - 1) / k_BlockSide) * layout->Bytes;
    }

    auto DecodeBitmap(std::span<const std::uint8_t> bytes, std::uint32_t width, std::uint32_t height, BitmapFormat format) -> std::vector<std::uint8_t>
    {
        const std::optional<std::size_t> size{ BitmapSize(width, height, format) };
        if (!size || *size == 0 || bytes.size() < *size) return {};

        const Layout& layout{ *LayoutOf(format) };
        std::vector<std::uint8_t> out(static_cast<std::size_t>(width) * height * k_PixelBytes);
        const auto put = [&](std::uint32_t x, std::uint32_t y, const Color& color) -> void
        {
            if (x < width && y < height) std::ranges::copy(color, out.begin() + static_cast<std::ptrdiff_t>(((static_cast<std::size_t>(y) * width) + x) * k_PixelBytes));
        };

        const std::uint8_t* pointer{ bytes.data() };
        const std::uint32_t side{ layout.IsBlock ? k_BlockSide : 1u };
        for (std::uint32_t y{ 0 }; y < height; y += side)
        {
            for (std::uint32_t x{ 0 }; x < width; x += side, pointer += layout.Bytes)
            {
                if (!layout.IsBlock)
                {
                    put(x, y, DecodePixel(pointer, format));
                    continue;
                }
                const Block block{ DecodeBlock(pointer, format) };
                for (std::uint32_t pixel{ 0 }; pixel < k_BlockPixels; ++pixel) put(x + (pixel % k_BlockSide), y + (pixel / k_BlockSide), block[pixel]);
            }
        }
        return out;
    }

    auto BitmapService::ReadBitmap(const std::string& tagName, std::size_t index) const -> BitmapImage
    {
        if (m_TagCatalog.Bitm.All().empty()) return BitmapImage{ .Error = "the texture tags are not loaded" };
        const auto* const zone{ m_TagCatalog.Zone.Get("__zone__") };
        const auto* const play{ m_TagCatalog.Play.Get("__play__") };
        const auto* const bitm{ m_TagCatalog.Bitm.Get(tagName) };
        if (!zone || !play || !bitm) return BitmapImage{ .Error = "the map has no such bitmap" };
        if (index >= bitm->BitmapData.size()) return BitmapImage{ .Error = std::format("the bitmap has {} images", bitm->BitmapData.size()) };

        const auto& data{ bitm->BitmapData[index] };
        BitmapImage image{ .Width = static_cast<std::uint32_t>((std::max)(data.Width, std::int16_t{ 0 })),
            .Height = static_cast<std::uint32_t>((std::max)(data.Height, std::int16_t{ 0 })), .Format = static_cast<BitmapFormat>(data.Format) };

        const std::optional<std::size_t> size{ BitmapSize(image.Width, image.Height, image.Format) };
        if (!size) image.Error = std::format("format {} is not supported", BitmapFormatName(image.Format));
        else if (data.Type != k_TypeTexture2D) image.Error = std::format("type {} is not a 2D texture", data.Type);
        else if ((data.FormatFlags & k_FormatFlagTiled) != 0) image.Error = std::format("{} image in tiled order", BitmapFormatName(image.Format));
        else if (index >= bitm->ResourcesNormal.size()) image.Error = std::format("no resource of its own (interleaved group {})", data.InterleavedGroupIndex);
        if (!image.Error.empty()) return image;

        const std::vector<std::uint8_t> page{ m_GeometryResourcePageService.Read(bitm->ResourcesNormal[index].ZoneAssetDatum, nullptr, zone, play) };
        image.Pixels = DecodeBitmap(page, image.Width, image.Height, image.Format);
        if (image.Pixels.empty()) image.Error = std::format("{} of {}x{} needs {} bytes, its page gives {}", BitmapFormatName(image.Format), image.Width, image.Height, *size, page.size());
        return image;
    }
}