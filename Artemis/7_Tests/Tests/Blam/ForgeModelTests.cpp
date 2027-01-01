#include <gtest/gtest.h>

import Common.Log.System;
import Blam.Map.Reader.Type;
import Blam.Map.Tag.Type;
import Blam.Map.Layer;
import Tests.Support.Log;
import Tests.Support.Maps;
import std;

// Render models of the objects of Forge with their texcoords, materials and textures (STY1), read from the .map files without MCC. The two DISABLED_ tests are
// tools: run them with Tools/test.py --disabled --filter "DISABLED_ForgeMinimal.*". They take what to read from build/sty1/dump_request.txt: the .map in
// the first line, then an object per line, as the name of its tag or as the quota of the palette (0x46). Without the file: forge_halo.map and 0x46.

namespace
{
    using Common::Log::System::Log;
    using Blam::Map::Reader::Type::Bitmap::BitmapImage;
    using Blam::Map::Reader::Type::Geometry::BufferInfo;
    using Blam::Map::Reader::Type::Geometry::ModelMesh;
    using Blam::Map::Reader::Type::Structure::Tag::TagReference;
    using Blam::Map::Tag::Type::Mode::Object::ModeObject;
    using Blam::Map::Tag::Type::Zone::Object::Zone_TagResourcesObject;
    using Tests::Support::Log::CollectingSink;
    using Tests::Support::Maps::LocatedFile;
    using Tests::Support::Maps::Locate;
    using Tests::Support::Maps::MapsFolder;
    using Tests::Support::Maps::k_ForgeHalo;

    constexpr std::string_view k_Block5x5{ "objects\\levels\\forge\\ff_plat_5x5_flat\\ff_plat_5x5_flat" };
    constexpr std::string_view k_BlocksQuota{ "0x46" };

    // Part of the texcoord bounds that the vertices may leave empty at each end.
    constexpr float k_BoundsMargin{ 0.001f };

    // Twice the area, in units of the bounds, over which the three texcoords of a triangle are not one point or one line.
    constexpr float k_OpenArea{ 1e-7f };

    auto WorkFolder() -> std::filesystem::path
    {
        // This file is Artemis/7_Tests/Tests/Blam/ForgeModelTests.cpp.
        const std::filesystem::path source{ std::source_location::current().file_name() };
        return source.parent_path().parent_path().parent_path().parent_path().parent_path() / "build" / "sty1";
    }

    class LoadedMap
    {
    public:
        LoadedMap() = default;
        ~LoadedMap() = default;

        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        Blam::Map::Layer m_Map{ m_Log };

        // Tags of Bitm and Rmsh that LoadForMap read by itself.
        std::size_t m_TexturesOfLoad{};

        auto Open(const std::filesystem::path& path) -> void
        {
            for (const std::string_view shared : { "shared.map", "campaign.map" })
            {
                if (const auto other{ path.parent_path() / shared }; std::filesystem::exists(other)) m_Map.m_MapLoaderService.OpenFile(other.string());
            }
            m_Map.m_MapLoaderService.OpenFile(path.string());
            m_Map.m_MapBuilderService.LoadForMap();
            m_TexturesOfLoad = m_Map.m_TagCatalog.Bitm.All().size() + m_Map.m_TagCatalog.Rmsh.All().size();
            m_Map.m_MapBuilderService.LoadTextureTags();
        }

        auto NameOf(const TagReference& reference) const -> std::string { return m_Map.m_TagReferenceService.ResolveTagReferenceName(reference); }

        // return: Name of the render model of an object, whatever its group. Empty if no group that is read has it.
        auto ModelOf(const std::string& object) const -> std::string
        {
            std::string model{};
            const auto look = [&](const auto& store) -> void
            {
                if (const auto* const tag{ store.Get(object) }; tag != nullptr && model.empty()) model = this->NameOf(tag->Data.Model);
            };
            const auto& tags{ m_Map.m_TagCatalog };
            look(tags.Bloc);
            look(tags.Scen);
            look(tags.Mach);
            look(tags.Ctrl);
            look(tags.Eqip);

            const auto* const hlmt{ tags.Hlmt.Get(model) };
            return hlmt ? this->NameOf(hlmt->Data.RenderModel) : std::string{};
        }

        // return: The objects of a quota of the palette of Forge, counted as DISABLED_ForgePalette does.
        auto ObjectsOf(std::size_t quota) const -> std::vector<std::string>
        {
            std::size_t index{ 0 };
            for (const auto& [name, scnr] : m_Map.m_TagCatalog.Scnr.All())
            {
                for (const auto& palette : scnr.MapVariantPalettes)
                {
                    for (const auto& entry : palette.Entries)
                    {
                        if (index++ != quota) continue;
                        std::vector<std::string> objects{};
                        for (const auto& variant : entry.Variants) objects.push_back(this->NameOf(variant.Object));
                        return objects;
                    }
                }
            }
            return {};
        }
    };

    struct Request
    {
        std::filesystem::path Map{};
        std::vector<std::string> Objects{};
    };

    auto ReadRequest() -> Request
    {
        std::vector<std::string> lines{};
        std::ifstream file{ WorkFolder() / "dump_request.txt" };
        for (std::string line{}; std::getline(file, line);)
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty()) lines.push_back(line);
        }
        if (lines.empty()) lines = { std::string{ k_ForgeHalo.Name } };
        if (lines.size() == 1) lines.push_back(std::string{ k_BlocksQuota });
        return Request{ .Map = MapsFolder() / lines.front(), .Objects = { lines.begin() + 1, lines.end() } };
    }

    // return: The names of the request, with each quota turned into its objects.
    auto ExpandObjects(const LoadedMap& loaded, const std::vector<std::string>& wanted) -> std::vector<std::string>
    {
        std::vector<std::string> objects{};
        for (const std::string& name : wanted)
        {
            if (name.starts_with("0x")) objects.append_range(loaded.ObjectsOf(std::stoul(name, nullptr, 16)));
            else objects.push_back(name);
        }
        return objects;
    }

    auto Quote(std::string_view text) -> std::string
    {
        std::string out{ "\"" };
        for (const char c : text)
        {
            if (c == '\\' || c == '"') out += '\\';
            out += c;
        }
        return out + '"';
    }

    auto FileNameOf(std::string_view tagName) -> std::string
    {
        std::string out{ tagName };
        std::ranges::replace(out, '\\', '.');
        return out;
    }

    auto ShortNameOf(std::string_view tagName) -> std::string
    {
        return std::string{ tagName.substr(tagName.find_last_of('\\') + 1) };
    }

    // Writes the textures of the shader of a material as JSON, and each image once as raw red, green, blue and alpha.
    // param images: What was already read, without the pixels. Most blocks share their textures, and each one takes a page of the map.
    // note: The order of the textures is the one of the shader. Which of them carries the drawing is what the dump has to answer.
    auto MaterialJson(const LoadedMap& loaded, const TagReference& method, const std::filesystem::path& folder, std::map<std::string, BitmapImage>& images) -> std::string
    {
        const std::string shader{ loaded.NameOf(method) };
        const auto* const rmsh{ loaded.m_Map.m_TagCatalog.Rmsh.Get(shader) };
        if (rmsh == nullptr) return std::format("{{ \"shader\": {}, \"error\": \"not a rmsh of the map (group 0x{:X})\", \"textures\": [] }}", Quote(shader), method.TagGroupMagic);
        if (rmsh->Postprocess.empty()) return std::format("{{ \"shader\": {}, \"error\": \"no postprocess\", \"textures\": [] }}", Quote(shader));

        const auto& post{ rmsh->Postprocess.front() };
        std::string textures{};
        for (const auto& texture : post.Textures)
        {
            const std::string name{ loaded.NameOf(texture.BitmapReference) };
            const auto index{ static_cast<std::size_t>((std::max)(texture.BitmapIndex, std::int16_t{ 0 })) };
            const std::string file{ std::format("{}.{}.rgba", FileNameOf(name), index) };
            const auto [entry, isNew]{ images.try_emplace(file) };
            BitmapImage& image{ entry->second };
            if (isNew)
            {
                image = loaded.m_Map.m_BitmapService.ReadBitmap(name, index);
                if (image.Error.empty())
                {
                    std::ofstream output{ folder / file, std::ios::binary | std::ios::trunc };
                    output.write(reinterpret_cast<const char*>(image.Pixels.data()), static_cast<std::streamsize>(image.Pixels.size()));
                }
                image.Pixels = {};
            }

            // The constant with the scale and the offset of the texture, as the shader names it. Not checked yet.
            std::string transform{ "null" };
            if (texture.TextureTransformConstantIndex >= 0 && static_cast<std::size_t>(texture.TextureTransformConstantIndex) < post.FloatConstants.size())
            {
                const auto& c{ post.FloatConstants[static_cast<std::size_t>(texture.TextureTransformConstantIndex)] };
                transform = std::format("[{}, {}, {}, {}]", c.ConstantA, c.ConstantB, c.ConstantC, c.ConstantD);
            }
            textures += std::format("{}\n      {{ \"bitmap\": {}, \"index\": {}, \"width\": {}, \"height\": {}, \"format\": {}, \"transform\": {}, {}: {} }}",
                textures.empty() ? "" : ",", Quote(name), index, image.Width, image.Height, std::to_underlying(image.Format), transform,
                image.Error.empty() ? "\"file\"" : "\"error\"", Quote(image.Error.empty() ? file : image.Error));
        }

        std::string constants{};
        for (const auto& c : post.FloatConstants) constants += std::format("{}[{}, {}, {}, {}]", constants.empty() ? "" : ", ", c.ConstantA, c.ConstantB, c.ConstantC, c.ConstantD);
        return std::format("{{ \"shader\": {}, \"constants\": [{}], \"textures\": [{}] }}", Quote(shader), constants, textures);
    }

    auto MeshJson(const LoadedMap& loaded, const ModelMesh& part) -> std::string
    {
        std::string vertices{};
        for (const auto& v : part.Mesh.Vertices)
        {
            vertices += std::format("{}[{:.5f},{:.5f},{:.5f},{:.6f},{:.6f}]", vertices.empty() ? "" : ",", v.Position.X, v.Position.Y, v.Position.Z, v.Texcoord.X, v.Texcoord.Y);
        }
        std::string triangles{};
        for (std::size_t i{ 0 }; i < part.Mesh.Triangles.size(); ++i)
        {
            const auto& [a, b, c]{ part.Mesh.Triangles[i] };
            triangles += std::format("{}[{},{},{},{}]", triangles.empty() ? "" : ",", a, b, c, part.Mesh.Materials[i]);
        }
        return std::format("{{ \"region\": {}, \"permutation\": {},\n    \"vertices\": [{}],\n    \"triangles\": [{}] }}", Quote(loaded.m_Map.m_StringIdService.Resolve(part.Region)),
            Quote(loaded.m_Map.m_StringIdService.Resolve(part.Permutation)), vertices, triangles);
    }

    // The smallest and largest value of a pair of numbers read from every vertex.
    struct Range
    {
        std::array<float, 2> Min{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
        std::array<float, 2> Max{ std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };

        auto Add(float x, float y) -> void
        {
            Min = { (std::min)(Min[0], x), (std::min)(Min[1], y) };
            Max = { (std::max)(Max[0], x), (std::max)(Max[1], y) };
        }

        auto FillsUnit() const -> bool
        {
            return std::ranges::all_of(Min, [](float v) { return std::abs(v) < k_BoundsMargin; }) && std::ranges::all_of(Max, [](float v) { return std::abs(v - 1.0f) < k_BoundsMargin; });
        }
    };
}

class ForgeModelTests : public ::testing::Test
{
protected:
    static auto SetUpTestSuite() -> void
    {
        s_Located = Locate(k_ForgeHalo);
        if (s_Located.Path.empty()) return;
        s_Loaded = std::make_unique<LoadedMap>();
        s_Loaded->Open(s_Located.Path);
        s_Model = s_Loaded->ModelOf(std::string{ k_Block5x5 });
        s_Meshes = s_Loaded->m_Map.m_GeometryLoaderService.ReadModel(s_Model);
    }

    static auto TearDownTestSuite() -> void
    {
        s_Meshes.clear();
        s_Loaded.reset();
    }

    auto SetUp() -> void override
    {
        if (!s_Loaded) GTEST_SKIP() << s_Located.Reason;
        ASSERT_FALSE(s_Meshes.empty()) << s_Model;
    }

    static inline LocatedFile s_Located{};
    static inline std::unique_ptr<LoadedMap> s_Loaded{};
    static inline std::string s_Model{};
    static inline std::vector<ModelMesh> s_Meshes{};
};

// The game only calls LoadForMap, so it never pays for the textures.
TEST_F(ForgeModelTests, TextureTagsAreReadOnlyOnRequest)
{
    EXPECT_EQ(s_Loaded->m_TexturesOfLoad, 0u);
    EXPECT_FALSE(s_Loaded->m_Map.m_TagCatalog.Bitm.All().empty());
    EXPECT_FALSE(s_Loaded->m_Map.m_TagCatalog.Rmsh.All().empty());
    EXPECT_FALSE(s_Loaded->m_Map.m_TagCatalog.Mode.All().empty());
}

TEST_F(ForgeModelTests, EveryTriangleHasAMaterialOfTheModel)
{
    const ModeObject* const mode{ s_Loaded->m_Map.m_TagCatalog.Mode.Get(s_Model) };
    ASSERT_NE(mode, nullptr);
    for (const ModelMesh& part : s_Meshes)
    {
        EXPECT_FALSE(part.Mesh.Triangles.empty());
        ASSERT_EQ(part.Mesh.Materials.size(), part.Mesh.Triangles.size());
        for (const std::int16_t material : part.Mesh.Materials)
        {
            ASSERT_GE(material, 0);
            ASSERT_LT(static_cast<std::size_t>(material), mode->Materials.size());
        }
    }
}

// The bounds of the compression info are the box of the texcoords, so the right offset touches both ends of both axes and a wrong one does not.
TEST_F(ForgeModelTests, TexcoordsFillTheirBounds)
{
    const ModeObject* const mode{ s_Loaded->m_Map.m_TagCatalog.Mode.Get(s_Model) };
    ASSERT_NE(mode, nullptr);
    ASSERT_FALSE(mode->CompressionInfo.empty());
    const auto& x{ mode->CompressionInfo.front().TexcoordBoundsX };
    const auto& y{ mode->CompressionInfo.front().TexcoordBoundsY };
    ASSERT_GT(x.Max, x.Min);
    ASSERT_GT(y.Max, y.Min);

    Range range{};
    for (const ModelMesh& part : s_Meshes)
    {
        for (const auto& vertex : part.Mesh.Vertices) range.Add((vertex.Texcoord.X - x.Min) / (x.Max - x.Min), (vertex.Texcoord.Y - y.Min) / (y.Max - y.Min));
    }
    EXPECT_TRUE(range.FillsUnit()) << std::format("u {}..{} v {}..{}", range.Min[0], range.Max[0], range.Min[1], range.Max[1]);
}

TEST_F(ForgeModelTests, EveryTextureIsReadOrSaysWhyNot)
{
    const ModeObject* const mode{ s_Loaded->m_Map.m_TagCatalog.Mode.Get(s_Model) };
    ASSERT_NE(mode, nullptr);
    std::size_t read{};
    for (const auto& material : mode->Materials)
    {
        const auto* const rmsh{ s_Loaded->m_Map.m_TagCatalog.Rmsh.Get(s_Loaded->NameOf(material.RenderMethod)) };
        if (rmsh == nullptr || rmsh->Postprocess.empty()) continue;
        for (const auto& texture : rmsh->Postprocess.front().Textures)
        {
            const BitmapImage image{ s_Loaded->m_Map.m_BitmapService.ReadBitmap(s_Loaded->NameOf(texture.BitmapReference),
                static_cast<std::size_t>((std::max)(texture.BitmapIndex, std::int16_t{ 0 }))) };
            EXPECT_EQ(image.Pixels.size(), image.Error.empty() ? static_cast<std::size_t>(image.Width) * image.Height * 4 : 0u);
            read += image.Error.empty() ? 1 : 0;
        }
    }
    EXPECT_GT(read, 0u);
}

// The smallest image the shaders of the game share: one pixel, grey, whose value is in its name. It goes the whole way (tag, page of the map, decoding).
TEST_F(ForgeModelTests, AKnownImageHasItsColor)
{
    const BitmapImage image{ s_Loaded->m_Map.m_BitmapService.ReadBitmap("shaders\\default_bitmaps\\bitmaps\\gray_50_percent", 0) };
    EXPECT_EQ(image.Error, "");
    EXPECT_EQ(image.Width, 1);
    EXPECT_EQ(image.Height, 1);
    EXPECT_EQ(image.Pixels, (std::vector<std::uint8_t>{ 128, 128, 128, 255 }));
}

// Where the texcoord is inside a vertex. For each offset and way of storing it, the range of the two numbers over every vertex of the model: the right one goes
// exactly from 0 to 1 in both, as the positions do. The normal and the tangent do it too, but they hardly change inside a triangle of a flat block, so their
// three corners are one point: the texcoord is the one whose triangles are open. Writes build/sty1/texcoord.txt.
TEST(DISABLED_ModelTexcoord, Measure)
{
    const Request request{ ReadRequest() };
    if (!std::filesystem::exists(request.Map)) GTEST_SKIP() << request.Map.string() << " not found.";
    LoadedMap loaded{};
    loaded.Open(request.Map);
    auto& map{ loaded.m_Map };
    const auto* const zone{ map.m_TagCatalog.Zone.Get("__zone__") };
    const auto* const play{ map.m_TagCatalog.Play.Get("__play__") };
    ASSERT_TRUE(zone != nullptr && play != nullptr);

    std::filesystem::create_directories(WorkFolder());
    std::ofstream text{ WorkFolder() / "texcoord.txt", std::ios::trunc };
    std::map<std::pair<std::string_view, std::uint32_t>, std::size_t> hits{};
    std::map<std::uint32_t, std::size_t> open{};
    std::size_t triangles{};
    std::size_t models{};
    for (const std::string& object : ExpandObjects(loaded, request.Objects))
    {
        const ModeObject* const mode{ map.m_TagCatalog.Mode.Get(loaded.ModelOf(object)) };
        if (mode == nullptr || mode->CompressionInfo.empty()) { text << object << ": no model\n"; continue; }

        const Zone_TagResourcesObject* entry{ nullptr };
        const std::vector<std::uint8_t> page{ map.m_GeometryResourcePageService.Read(mode->Data.ZoneAssetDatum, &entry, zone, play) };
        std::int32_t vbCount{};
        std::int32_t ibCount{};
        std::vector<BufferInfo> vbInfo{};
        std::vector<BufferInfo> ibInfo{};
        const std::int64_t base{ map.m_GeometryResourcePageService.FixupDataBase(zone) };
        if (page.empty() || !map.m_GeometryInfoService.ReadFooter(*entry, vbCount, ibCount, base) || !map.m_GeometryInfoService.ReadBufferInfoTables(*entry, vbCount, ibCount, vbInfo, ibInfo, base))
        {
            text << object << ": no buffers\n";
            continue;
        }

        std::map<std::pair<std::string_view, std::uint32_t>, Range> ranges{};
        std::set<std::uint32_t> strides{};
        for (std::size_t meshIndex{ 0 }; meshIndex < mode->Meshes.size(); ++meshIndex)
        {
            const auto& mesh{ mode->Meshes[meshIndex] };
            const auto buffer{ static_cast<std::size_t>(mesh.VertexBufferIndex1) };
            if (mesh.VertexBufferIndex1 < 0 || buffer >= vbInfo.size() || buffer >= entry->ResourceFixups.size() || vbInfo[buffer].Aux == 0) continue;
            const auto& fixup{ entry->ResourceFixups[buffer] };
            const std::size_t start{ map.m_FormulaService.ResolveFixupOffset(fixup.Address, fixup.AddressUpperBits, fixup.AddressLocationHighBits) };
            if (start + vbInfo[buffer].DataLength > page.size()) continue;
            const std::uint32_t stride{ vbInfo[buffer].DataLength / vbInfo[buffer].Aux };
            strides.insert(stride);
            for (std::uint32_t vertex{ 0 }; vertex < vbInfo[buffer].Aux; ++vertex)
            {
                const std::uint8_t* const pointer{ page.data() + start + (static_cast<std::size_t>(vertex) * stride) };
                for (std::uint32_t offset{ 12 }; offset + 4 <= stride; offset += 4)
                {
                    std::array<std::uint16_t, 2> shorts{};
                    std::memcpy(shorts.data(), pointer + offset, sizeof(shorts));
                    ranges[{ "ushort2n", offset }].Add(static_cast<float>(shorts[0]) / 65535.0f, static_cast<float>(shorts[1]) / 65535.0f);
                    if (offset + 8 > stride) continue;
                    std::array<float, 2> floats{};
                    std::memcpy(floats.data(), pointer + offset, sizeof(floats));
                    if (std::isfinite(floats[0]) && std::isfinite(floats[1])) ranges[{ "float2", offset }].Add(floats[0], floats[1]);
                }
            }

            const auto decoded{ map.m_GeometryMeshDecoderService.ReadSkinnedMesh(page, *entry, vbInfo, ibInfo, *mode, static_cast<std::int32_t>(meshIndex)) };
            triangles += decoded.Triangles.size();
            for (const auto& triangle : decoded.Triangles)
            {
                for (std::uint32_t offset{ 12 }; offset + 4 <= stride; offset += 4)
                {
                    std::array<std::array<float, 2>, 3> corners{};
                    for (std::size_t corner{ 0 }; corner < corners.size(); ++corner)
                    {
                        std::array<std::uint16_t, 2> shorts{};
                        std::memcpy(shorts.data(), page.data() + start + (static_cast<std::size_t>(triangle[corner]) * stride) + offset, sizeof(shorts));
                        corners[corner] = { static_cast<float>(shorts[0]) / 65535.0f, static_cast<float>(shorts[1]) / 65535.0f };
                    }
                    const auto& [a, b, c]{ corners };
                    if (std::abs(((b[0] - a[0]) * (c[1] - a[1])) - ((b[1] - a[1]) * (c[0] - a[0]))) > k_OpenArea) ++open[offset];
                }
            }
        }

        ++models;
        text << object << ": strides";
        for (const std::uint32_t stride : strides) text << ' ' << stride;
        text << '\n';
        for (const auto& [key, range] : ranges)
        {
            if (range.FillsUnit()) ++hits[key];
            text << std::format("  {:8} +{:2}  x {:.4g}..{:.4g}  y {:.4g}..{:.4g}{}\n", key.first, key.second, range.Min[0], range.Max[0], range.Min[1], range.Max[1], range.FillsUnit() ? "  <-- fills 0..1" : "");
        }
    }
    for (const auto& [key, count] : hits) text << std::format("TOTAL {} +{}: fills 0..1 in {} of {} models\n", key.first, key.second, count, models);
    for (const auto& [offset, count] : open) text << std::format("TOTAL ushort2n +{}: open in {} of {} triangles\n", offset, count, triangles);
    EXPECT_FALSE(hits.empty());
}

// Everything the sheets of Tools/forge_sheets.py need of each object: its mesh with texcoords and materials, and the textures. Writes build/sty1/dump/, a JSON per
// object and the images as raw red, green, blue and alpha. Comes out of the files of the game: it never leaves build/.
TEST(DISABLED_ForgeMinimal, Dump)
{
    const Request request{ ReadRequest() };
    if (!std::filesystem::exists(request.Map)) GTEST_SKIP() << request.Map.string() << " not found.";
    LoadedMap loaded{};
    loaded.Open(request.Map);

    const std::filesystem::path folder{ WorkFolder() / "dump" };
    std::filesystem::create_directories(folder);
    std::map<std::string, BitmapImage> images{};
    std::size_t count{};
    for (const std::string& object : ExpandObjects(loaded, request.Objects))
    {
        const std::string model{ loaded.ModelOf(object) };
        const ModeObject* const mode{ loaded.m_Map.m_TagCatalog.Mode.Get(model) };
        const std::vector<ModelMesh> meshes{ loaded.m_Map.m_GeometryLoaderService.ReadModel(model) };
        EXPECT_FALSE(mode == nullptr || meshes.empty()) << object << " has no model.";
        if (mode == nullptr || meshes.empty()) continue;

        std::string materials{};
        for (const auto& material : mode->Materials) materials += (materials.empty() ? "\n    " : ",\n    ") + MaterialJson(loaded, material.RenderMethod, folder, images);
        std::string parts{};
        for (const ModelMesh& part : meshes) parts += (parts.empty() ? "\n    " : ",\n    ") + MeshJson(loaded, part);

        std::ofstream output{ folder / (ShortNameOf(object) + ".json"), std::ios::binary | std::ios::trunc };
        output << std::format("{{ \"tag\": {}, \"model\": {}, \"map\": {},\n  \"materials\": [{}],\n  \"meshes\": [{}] }}\n", Quote(object), Quote(model), Quote(request.Map.filename().string()), materials, parts);
        ++count;
    }
    EXPECT_GT(count, 0u);
}