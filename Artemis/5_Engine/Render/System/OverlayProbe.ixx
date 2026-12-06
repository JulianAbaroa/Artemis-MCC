module;

#include <d3d11.h>

export module Engine.Render.System:OverlayProbe;

import Engine.Render.Type;
import std;

export namespace Engine::Render::System
{
    // Q110 probe (temporary): the pure part of the probe of the passes that draw after the opaque color pass. It compares copies, counts texels and
    // builds the images. It touches no D3D11 object and no file.
    class OverlayProbe
    {
    private:
        using ChangedMap = Engine::Render::Type::ChangedMap;
        using DepthMap = Engine::Render::Type::DepthMap;
        using DepthSplit = Engine::Render::Type::DepthSplit;
        using TexelDiff = Engine::Render::Type::TexelDiff;
        using TexelLayout = Engine::Render::Type::TexelLayout;

    public:
        // return: The bytes of a texel of a color format the probe compares, 0 for any other.
        static auto ColorTexelBytes(std::uint32_t format) -> std::uint32_t;

        // return: The bytes of a texel of a depth format whose first 4 bytes are the float depth (8 for R32G8X24, 4 for R32), 0 for any other.
        static auto DepthTexelBytes(std::uint32_t format) -> std::uint32_t;

        // Compares two copies of the same size texel by texel, the first CompareBytes of each.
        // param changedMap: When not null, gets a byte per texel, 1 where it changed.
        // return: The count and the box of the changed texels, or nothing when a pointer is null, a size is 0, the layout is not valid or a pitch is
        // smaller than a row.
        static auto CompareTexels(const std::uint8_t* before, std::uint32_t beforePitch, const std::uint8_t* after, std::uint32_t afterPitch,
            std::uint32_t width, std::uint32_t height, const TexelLayout& layout, ChangedMap* changedMap) -> std::optional<TexelDiff>;

        // return: The count and the box of the texels of the map that are 1.
        static auto Stats(const ChangedMap& map) -> TexelDiff;

        // return: The texels that are 1 in both maps, or nothing when the sizes differ or a map is empty.
        static auto Intersect(const ChangedMap& a, const ChangedMap& b) -> std::optional<ChangedMap>;

        // Reads the float depth of each texel of rows without padding.
        // return: The depth map, or nothing when texelBytes is less than 4, a size is 0 or the data is shorter than the texture.
        static auto ExtractDepth(const std::uint8_t* data, std::size_t size, std::uint32_t width, std::uint32_t height, std::uint32_t texelBytes)
            -> std::optional<DepthMap>;

        // return: How many texels of the map have game depth 0 (far or cleared) and how many do not, and the range of those that do not. Nothing
        // when the sizes differ or the map is empty.
        static auto SplitByDepth(const ChangedMap& map, const DepthMap& game) -> std::optional<DepthSplit>;

        // return: How many texels of the map have an overlay depth greater than the game depth (reversed Z: nearer), which a pass that tests the depth
        // against the game could overwrite. Nothing when the sizes differ or the map is empty.
        static auto CountInFront(const ChangedMap& map, const DepthMap& overlay, const DepthMap& game) -> std::optional<std::uint32_t>;

        // return: One byte per texel, 255 where the mask is 1 and 0 where not. Empty when the mask is empty.
        static auto MakeMaskImage(const ChangedMap& mask) -> std::vector<std::uint8_t>;

        // return: One byte per texel: 255 where the pass changed a texel of the mask, 64 for the rest of the mask and 0 for the rest. Empty when the
        // sizes differ or the mask is empty.
        static auto MakePassImage(const ChangedMap& mask, const ChangedMap& changedInMask) -> std::vector<std::uint8_t>;

        // Builds the file of an 8 bit image with a gray palette, rows from the bottom to the top, each padded to 4 bytes.
        // param pixels: width * height bytes, the top row first.
        // return: The bytes of the file, empty when a size is 0 or the pixels are not width * height.
        static auto BuildBmp8(std::uint32_t width, std::uint32_t height, const std::vector<std::uint8_t>& pixels) -> std::vector<std::uint8_t>;

        // Names of the D3D11 enums as the log prints them, or the number for a value without a name.
        static auto ComparisonName(std::uint32_t func) -> std::string;
        static auto BlendName(std::uint32_t blend) -> std::string;
        static auto BlendOpName(std::uint32_t op) -> std::string;

        // return: "x0,y0..x1,y1", or "none" when no texel changed.
        static auto DescribeBox(const TexelDiff& diff) -> std::string;
    };
}