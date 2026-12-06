module;

#include <d3d11.h>

module Engine.Render.System;
import :OverlayProbe;
import std;

namespace
{
    using Engine::Render::Type::ChangedMap;
    using Engine::Render::Type::DepthMap;
    using Engine::Render::Type::DepthSplit;
    using Engine::Render::Type::TexelDiff;
    using Engine::Render::Type::TexelLayout;

    using Engine::Render::Type::k_ColorTexelLayout;

    constexpr std::uint8_t k_MaskGray{ 64 };
    constexpr std::uint8_t k_ChangedWhite{ 255 };

    // The headers of a BMP file with an 8 bit palette.
    constexpr std::uint32_t k_FileHeaderBytes{ 14 };
    constexpr std::uint32_t k_InfoHeaderBytes{ 40 };
    constexpr std::uint32_t k_PaletteEntries{ 256 };
    constexpr std::uint32_t k_PaletteBytes{ k_PaletteEntries * 4 };
    constexpr std::uint32_t k_PixelsPerMeter{ 2835 };

    auto AppendU16(std::vector<std::uint8_t>& out, std::uint16_t value) -> void
    {
        out.push_back(static_cast<std::uint8_t>(value & 0xFF));
        out.push_back(static_cast<std::uint8_t>(value >> 8));
    }

    auto AppendU32(std::vector<std::uint8_t>& out, std::uint32_t value) -> void
    {
        for (std::uint32_t shift{ 0 }; shift < 32; shift += 8) out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFF));
    }

    // return: Whether the map has texels of its size.
    auto IsWholeMap(const ChangedMap& map) -> bool
    {
        return map.Width != 0 && map.Height != 0 && map.Texels.size() == static_cast<std::size_t>(map.Width) * map.Height;
    }

    auto IsSameSize(const ChangedMap& map, const DepthMap& depth) -> bool
    {
        return depth.Width == map.Width && depth.Height == map.Height && depth.Values.size() == map.Texels.size();
    }
}

namespace Engine::Render::System
{
    auto OverlayProbe::ColorTexelBytes(std::uint32_t format) -> std::uint32_t
    {
        switch (format)
        {
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
            return k_ColorTexelLayout.TexelBytes;

        default:
            return 0;
        }
    }

    auto OverlayProbe::DepthTexelBytes(std::uint32_t format) -> std::uint32_t
    {
        switch (format)
        {
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
            return 8;

        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
            return 4;

        default:
            return 0;
        }
    }

    auto OverlayProbe::CompareTexels(const std::uint8_t* before, std::uint32_t beforePitch, const std::uint8_t* after, std::uint32_t afterPitch,
        std::uint32_t width, std::uint32_t height, const TexelLayout& layout, ChangedMap* changedMap) -> std::optional<TexelDiff>
    {
        const std::uint64_t rowBytes{ static_cast<std::uint64_t>(width) * layout.TexelBytes };

        if (before == nullptr || after == nullptr || width == 0 || height == 0 || layout.TexelBytes == 0 || layout.CompareBytes == 0 ||
            layout.CompareBytes > layout.TexelBytes || beforePitch < rowBytes || afterPitch < rowBytes)
        {
            return std::nullopt;
        }

        if (changedMap != nullptr)
        {
            changedMap->Width = width;
            changedMap->Height = height;
            changedMap->Texels.assign(static_cast<std::size_t>(width) * height, 0);
        }

        TexelDiff diff{};

        for (std::uint32_t y{ 0 }; y < height; ++y)
        {
            const std::uint8_t* beforeRow{ before + static_cast<std::size_t>(y) * beforePitch };
            const std::uint8_t* afterRow{ after + static_cast<std::size_t>(y) * afterPitch };

            for (std::uint32_t x{ 0 }; x < width; ++x)
            {
                const std::size_t offset{ static_cast<std::size_t>(x) * layout.TexelBytes };

                if (std::memcmp(beforeRow + offset, afterRow + offset, layout.CompareBytes) == 0) continue;

                if (diff.Changed == 0)
                {
                    diff.X0 = diff.X1 = x;
                    diff.Y0 = diff.Y1 = y;
                }
                else
                {
                    diff.X0 = (std::min)(diff.X0, x);
                    diff.X1 = (std::max)(diff.X1, x);
                    diff.Y0 = (std::min)(diff.Y0, y);
                    diff.Y1 = (std::max)(diff.Y1, y);
                }

                ++diff.Changed;
                if (changedMap != nullptr) changedMap->Texels[static_cast<std::size_t>(y) * width + x] = 1;
            }
        }

        return diff;
    }

    auto OverlayProbe::Stats(const ChangedMap& map) -> TexelDiff
    {
        TexelDiff diff{};
        if (!IsWholeMap(map)) return diff;

        for (std::uint32_t y{ 0 }; y < map.Height; ++y)
        {
            for (std::uint32_t x{ 0 }; x < map.Width; ++x)
            {
                if (map.Texels[static_cast<std::size_t>(y) * map.Width + x] == 0) continue;

                if (diff.Changed == 0)
                {
                    diff.X0 = diff.X1 = x;
                    diff.Y0 = diff.Y1 = y;
                }
                else
                {
                    diff.X0 = (std::min)(diff.X0, x);
                    diff.X1 = (std::max)(diff.X1, x);
                    diff.Y0 = (std::min)(diff.Y0, y);
                    diff.Y1 = (std::max)(diff.Y1, y);
                }

                ++diff.Changed;
            }
        }

        return diff;
    }

    auto OverlayProbe::Intersect(const ChangedMap& a, const ChangedMap& b) -> std::optional<ChangedMap>
    {
        if (!IsWholeMap(a) || !IsWholeMap(b) || a.Width != b.Width || a.Height != b.Height) return std::nullopt;

        ChangedMap both{ .Width = a.Width, .Height = a.Height, .Texels = std::vector<std::uint8_t>(a.Texels.size(), 0) };

        for (std::size_t i{ 0 }; i < a.Texels.size(); ++i)
        {
            if (a.Texels[i] != 0 && b.Texels[i] != 0) both.Texels[i] = 1;
        }

        return both;
    }

    auto OverlayProbe::ExtractDepth(const std::uint8_t* data, std::size_t size, std::uint32_t width, std::uint32_t height, std::uint32_t texelBytes)
        -> std::optional<DepthMap>
    {
        const std::size_t texels{ static_cast<std::size_t>(width) * height };

        if (data == nullptr || width == 0 || height == 0 || texelBytes < sizeof(float) || size < texels * texelBytes) return std::nullopt;

        DepthMap depth{ .Width = width, .Height = height, .Values = std::vector<float>(texels, 0.0f) };

        for (std::size_t i{ 0 }; i < texels; ++i) std::memcpy(&depth.Values[i], data + i * texelBytes, sizeof(float));

        return depth;
    }

    auto OverlayProbe::SplitByDepth(const ChangedMap& map, const DepthMap& game) -> std::optional<DepthSplit>
    {
        if (!IsWholeMap(map) || !IsSameSize(map, game)) return std::nullopt;

        DepthSplit split{};

        for (std::size_t i{ 0 }; i < map.Texels.size(); ++i)
        {
            if (map.Texels[i] == 0) continue;

            const float depth{ game.Values[i] };

            if (depth == 0.0f)
            {
                ++split.Zero;
                continue;
            }

            if (split.NonZero == 0)
            {
                split.Min = split.Max = depth;
            }
            else
            {
                split.Min = (std::min)(split.Min, depth);
                split.Max = (std::max)(split.Max, depth);
            }

            ++split.NonZero;
        }

        return split;
    }

    auto OverlayProbe::CountInFront(const ChangedMap& map, const DepthMap& overlay, const DepthMap& game) -> std::optional<std::uint32_t>
    {
        if (!IsWholeMap(map) || !IsSameSize(map, game) || !IsSameSize(map, overlay)) return std::nullopt;

        std::uint32_t inFront{ 0 };

        for (std::size_t i{ 0 }; i < map.Texels.size(); ++i)
        {
            if (map.Texels[i] != 0 && overlay.Values[i] > game.Values[i]) ++inFront;
        }

        return inFront;
    }

    auto OverlayProbe::MakeMaskImage(const ChangedMap& mask) -> std::vector<std::uint8_t>
    {
        if (!IsWholeMap(mask)) return {};

        std::vector<std::uint8_t> pixels(mask.Texels.size(), 0);

        for (std::size_t i{ 0 }; i < pixels.size(); ++i)
        {
            if (mask.Texels[i] != 0) pixels[i] = k_ChangedWhite;
        }

        return pixels;
    }

    auto OverlayProbe::MakePassImage(const ChangedMap& mask, const ChangedMap& changedInMask) -> std::vector<std::uint8_t>
    {
        if (!IsWholeMap(mask) || !IsWholeMap(changedInMask) || mask.Width != changedInMask.Width || mask.Height != changedInMask.Height) return {};

        std::vector<std::uint8_t> pixels(mask.Texels.size(), 0);

        for (std::size_t i{ 0 }; i < pixels.size(); ++i)
        {
            if (changedInMask.Texels[i] != 0) pixels[i] = k_ChangedWhite;
            else if (mask.Texels[i] != 0) pixels[i] = k_MaskGray;
        }

        return pixels;
    }

    auto OverlayProbe::BuildBmp8(std::uint32_t width, std::uint32_t height, const std::vector<std::uint8_t>& pixels) -> std::vector<std::uint8_t>
    {
        if (width == 0 || height == 0 || pixels.size() != static_cast<std::size_t>(width) * height) return {};

        const std::uint32_t rowBytes{ (width + 3) & ~3u };
        const std::uint32_t imageBytes{ rowBytes * height };
        const std::uint32_t offset{ k_FileHeaderBytes + k_InfoHeaderBytes + k_PaletteBytes };

        std::vector<std::uint8_t> file{};
        file.reserve(static_cast<std::size_t>(offset) + imageBytes);

        file.push_back('B');
        file.push_back('M');
        AppendU32(file, offset + imageBytes);
        AppendU32(file, 0);
        AppendU32(file, offset);

        AppendU32(file, k_InfoHeaderBytes);
        AppendU32(file, width);
        AppendU32(file, height);
        AppendU16(file, 1);
        AppendU16(file, 8);
        AppendU32(file, 0);
        AppendU32(file, imageBytes);
        AppendU32(file, k_PixelsPerMeter);
        AppendU32(file, k_PixelsPerMeter);
        AppendU32(file, k_PaletteEntries);
        AppendU32(file, k_PaletteEntries);

        for (std::uint32_t i{ 0 }; i < k_PaletteEntries; ++i)
        {
            file.push_back(static_cast<std::uint8_t>(i));
            file.push_back(static_cast<std::uint8_t>(i));
            file.push_back(static_cast<std::uint8_t>(i));
            file.push_back(0);
        }

        for (std::uint32_t row{ 0 }; row < height; ++row)
        {
            const std::uint8_t* source{ pixels.data() + static_cast<std::size_t>(height - 1 - row) * width };
            file.insert(file.end(), source, source + width);
            file.insert(file.end(), rowBytes - width, std::uint8_t{ 0 });
        }

        return file;
    }

    auto OverlayProbe::ComparisonName(std::uint32_t func) -> std::string
    {
        switch (func)
        {
        case D3D11_COMPARISON_NEVER: return "NEVER";
        case D3D11_COMPARISON_LESS: return "LESS";
        case D3D11_COMPARISON_EQUAL: return "EQUAL";
        case D3D11_COMPARISON_LESS_EQUAL: return "LESS_EQUAL";
        case D3D11_COMPARISON_GREATER: return "GREATER";
        case D3D11_COMPARISON_NOT_EQUAL: return "NOT_EQUAL";
        case D3D11_COMPARISON_GREATER_EQUAL: return "GREATER_EQUAL";
        case D3D11_COMPARISON_ALWAYS: return "ALWAYS";
        default: return std::to_string(func);
        }
    }

    auto OverlayProbe::BlendName(std::uint32_t blend) -> std::string
    {
        switch (blend)
        {
        case D3D11_BLEND_ZERO: return "ZERO";
        case D3D11_BLEND_ONE: return "ONE";
        case D3D11_BLEND_SRC_COLOR: return "SRC_COLOR";
        case D3D11_BLEND_INV_SRC_COLOR: return "INV_SRC_COLOR";
        case D3D11_BLEND_SRC_ALPHA: return "SRC_ALPHA";
        case D3D11_BLEND_INV_SRC_ALPHA: return "INV_SRC_ALPHA";
        case D3D11_BLEND_DEST_ALPHA: return "DEST_ALPHA";
        case D3D11_BLEND_INV_DEST_ALPHA: return "INV_DEST_ALPHA";
        case D3D11_BLEND_DEST_COLOR: return "DEST_COLOR";
        case D3D11_BLEND_INV_DEST_COLOR: return "INV_DEST_COLOR";
        case D3D11_BLEND_SRC_ALPHA_SAT: return "SRC_ALPHA_SAT";
        case D3D11_BLEND_BLEND_FACTOR: return "BLEND_FACTOR";
        case D3D11_BLEND_INV_BLEND_FACTOR: return "INV_BLEND_FACTOR";
        default: return std::to_string(blend);
        }
    }

    auto OverlayProbe::BlendOpName(std::uint32_t op) -> std::string
    {
        switch (op)
        {
        case D3D11_BLEND_OP_ADD: return "ADD";
        case D3D11_BLEND_OP_SUBTRACT: return "SUBTRACT";
        case D3D11_BLEND_OP_REV_SUBTRACT: return "REV_SUBTRACT";
        case D3D11_BLEND_OP_MIN: return "MIN";
        case D3D11_BLEND_OP_MAX: return "MAX";
        default: return std::to_string(op);
        }
    }

    auto OverlayProbe::DescribeBox(const TexelDiff& diff) -> std::string
    {
        if (diff.Changed == 0) return "none";

        return std::format("{},{}..{},{}", diff.X0, diff.Y0, diff.X1, diff.Y1);
    }
}