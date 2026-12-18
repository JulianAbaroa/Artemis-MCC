module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostPartBox;

import :GhostLod;
import :GhostVertexDump;
import :GhostPartCull;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // GR9a B, C and D: the exact box of each part of a ghost, A25. The vertex shader does x = sum_i w_i * S_i * p (p the position decompressed with cb11, S_i the matrix
    // of the palette of the bone index i, rows cb12[3 i .. 3 i + 2]), so for each matrix i a part uses B_i is the box of the p of the vertices of the part with w_i above 0,
    // and the box of the part in the world is the union over i of the box of S_i applied to the eight corners of B_i: it holds every vertex for any pose (a convex
    // combination of points of the boxes). A rigid part is x = S_0 * p. The boxes are made once per part (the geometry of a draw of a definition, albedo and color
    // share it) from the vertices and indices of the range the draw uses, read from the GPU, and kept for the whole map.
    // note: The pure functions need no device. The members that read the GPU (OnDraw) are for the render thread only (immediate context of the game). They do nothing
    // until Configure turns the checks or the Viewer boxes on, so with both off they cost nothing.
    class GhostPartBoxes
    {
    private:
        using GhostBox = Engine::Render::DrawCapture::Type::GhostBox;
        using GhostBoxChecks = Engine::Render::DrawCapture::Type::GhostBoxChecks;
        using GhostBoxDraw = Engine::Render::DrawCapture::Type::GhostBoxDraw;
        using GhostBoxDrawn = Engine::Render::DrawCapture::Type::GhostBoxDrawn;
        using GhostBoxFormat = Engine::Render::DrawCapture::Type::GhostBoxFormat;
        using GhostBoxVertex = Engine::Render::DrawCapture::Type::GhostBoxVertex;
        using GhostPartBox = Engine::Render::DrawCapture::Type::GhostPartBox;
        using GhostPartBoxEntry = Engine::Render::DrawCapture::Type::GhostPartBoxEntry;
        using GhostPartBoxKey = Engine::Render::DrawCapture::Type::GhostPartBoxKey;
        using GhostPartBoxKeyHash = Engine::Render::DrawCapture::Type::GhostPartBoxKeyHash;
        using InputElement = Engine::Render::DrawCapture::Type::InputElement;
        using PartBoxRefusal = Engine::Render::DrawCapture::Type::PartBoxRefusal;
        using Vec3 = Common::Math::Type::Vec3;

    public:
        // Writes the palette rows of the draw of one object of the group (member is its index in the group) into rows (RowBytes bytes).
        using RowsFunction = std::function<void(std::size_t member, std::span<std::uint8_t> rows)>;

        // return: Where the elements of a part are, or nothing with the reason: a position of R32G32B32A32 or R32G32B32 float. A skinned part has BLENDINDICES (R8G8B8A8
        // uint) and BLENDWEIGHT (R8G8B8A8 unorm), both in slot 0 like the position, a rigid part has neither. The elements of other indices and slots (the light of the color
        // pass) are not looked at.
        static auto FindFormat(std::span<const InputElement> elements, std::uint32_t stride, PartBoxRefusal& refusal) -> std::optional<GhostBoxFormat>;

        // return: The box of a part (or why it has none) from the vertices it uses.
        // param vertices: The vertex buffer bytes from the vertex 0 of the indices on, stride bytes each.
        // param indices: The indices of the range (each a vertex of vertices), every one is a vertex used.
        // param scale: cb11[0].xyz and offset: cb11[1].xyz, the decompression of the position (p = position * scale + offset).
        // param isKeepingVertices: Keeps the used vertices in the entry (for the check in game).
        static auto Build(const GhostBoxFormat& format, std::span<const std::uint8_t> vertices, std::span<const std::uint32_t> indices, const std::array<float, 3>& scale,
            const std::array<float, 3>& offset, bool isKeepingVertices) -> GhostPartBoxEntry;

        // return: The box in the world of a part for the palette of an object (cb12 of its draw, float3x4 by rows), or nothing when the palette is too short for a matrix of
        // the part.
        static auto WorldBox(const GhostPartBox& box, std::span<const std::uint8_t> palette) -> std::optional<GhostBox>;

        // return: The vertex in the world as the vertex shader makes it (weights normalized by their sum), or nothing when the palette is too short for a matrix it uses.
        static auto Skin(const GhostBoxVertex& vertex, bool isSkinned, std::span<const std::uint8_t> palette) -> std::optional<std::array<float, 3>>;

        // Skins every kept vertex of the part with the palette and counts the ones outside its box (beyond k_BoxCheckTolerance) and the slack.
        static auto Check(const GhostPartBoxEntry& entry, std::span<const std::uint8_t> palette, GhostBoxChecks& checks) -> void;

        // return: The log line of the checks of a window ('Ghost part boxes in this window: ...', without the prefix and the final period), empty when nothing was seen.
        static auto DescribeChecks(const GhostBoxChecks& checks) -> std::string;

        // return: The words of a refusal ('layout is not known').
        static auto DescribeRefusal(Engine::Render::DrawCapture::Type::PartBoxRefusal refusal) -> std::string_view;

        // Turns the check of the boxes (Log timings) and the boxes for the Viewer on or off, and says where the eye is (the distance of the objects). Forgets the boxes
        // shown when the Viewer ones go off.
        auto Configure(bool isChecking, bool isShowing, const Vec3& eye) -> void;

        // return: Whether anything is asked of OnDraw.
        auto IsActive() const -> bool;

        // Called after an instanced draw: finds or makes the box of its part, counts it in the window, and, when asked, checks it with a few objects of the group and
        // keeps the boxes of the nearest objects for the Viewer (albedo pass only).
        auto OnDraw(ID3D11DeviceContext* context, const GhostBoxDraw& draw, const RowsFunction& rows) -> void;

        // GR9b: finds or makes the box of the part of a draw (as OnDraw does, whether or not anything is asked of it) and puts it in the table of the GPU.
        // return: Where the box is in the table (GhostPartCull), k_NoPartBox when the part has none.
        auto GetBoxOffset(ID3D11DeviceContext* context, const GhostBoxDraw& draw) -> std::uint32_t;

        // return: The table of the boxes of the GPU (see GhostPartCull::PackBox).
        auto GetTable() const -> std::span<const std::uint8_t>;

        // return: Whether the table grew since the last call. Forgets it.
        auto TakeIsTableDirty() -> bool;

        // return: What the checks saw since the last call. Forgets it (and the parts seen in the window).
        auto TakeChecks() -> GhostBoxChecks;

        // return: The boxes kept for the Viewer since the last call. Forgets them.
        auto TakeShown() -> std::vector<GhostBoxDrawn>;

        // Lets go of every box (a new device or map).
        auto Release() -> void;

    private:
        // The state of a part in the window: whether its box was checked.
        struct WindowPart
        {
            bool IsChecked{ false };
        };

        std::unordered_map<GhostPartBoxKey, GhostPartBoxEntry, GhostPartBoxKeyHash> m_Entries{};
        std::unordered_map<GhostPartBoxKey, WindowPart, GhostPartBoxKeyHash> m_Window{};
        GhostBoxChecks m_Checks{};
        std::vector<GhostBoxDrawn> m_Shown{};
        std::uint64_t m_KeptBytes{ 0 };
        std::vector<std::uint8_t> m_Table{};
        bool m_IsTableDirty{ false };
        GhostPartBoxEntry m_Capped{ .Refusal = PartBoxRefusal::Capped };
        bool m_IsChecking{ false };
        bool m_IsShowing{ false };
        Vec3 m_Eye{};
        std::uint32_t m_Random{ 0x2545F491u };

        // Scratch of OnDraw (the palette rows of one object, the members by distance).
        std::vector<std::uint8_t> m_Rows{};
        std::vector<std::pair<float, std::uint32_t>> m_Nearest{};

        // return: The box of the part read from the GPU state of the draw (just made, the engine's bindings back in place).
        auto Read(ID3D11DeviceContext* context, const GhostBoxDraw& draw, ID3D11Buffer* vertexBuffer, std::uint32_t stride, std::uint32_t vertexOffset) -> GhostPartBoxEntry;

        // return: The entry of the part of the draw, made (and its box put in the table) the first time, and its key. With the cache full, an entry with no box.
        auto Lookup(ID3D11DeviceContext* context, const GhostBoxDraw& draw, GhostPartBoxKey& key) -> GhostPartBoxEntry&;

        // return: A number from 0 to count - 1 (xorshift, no two checks pick the same objects).
        auto Pick(std::uint32_t count) -> std::uint32_t;
    };
}