export module Engine.Render.DrawCapture.System:PaletteMap;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL RE-G2c (DA0424, A23 sec. 6): the model layout the engine path checks a template against (its node and mesh counts). Everything here is pure except
    // ReadModeLayout, which only reads memory through the functions it is given.

    // return: The palette lists of a model: the list of node 0 alone first, then, with node maps, the map of each mesh that has one, and without them, for each
    // mesh, its rigid node alone or all the nodes. A rigid node out of range gives no list.
    auto BuildPaletteLists(const Engine::Render::DrawCapture::Type::ModeShape& shape) -> std::vector<Engine::Render::DrawCapture::Type::PaletteList>;

    // return: The indices of the lists to try, from the one with the most matrices, in the order they are, without the lists that repeat another one.
    auto OrderPaletteLists(const std::vector<Engine::Render::DrawCapture::Type::PaletteList>& lists) -> std::vector<std::uint32_t>;

    // Reads the model (mode tag) of the target from memory: flags, nodes with their inverse matrices, meshes and node maps, then builds its palette lists.
    // return: The layout with its status: Unresolved when the tag has no address, BadMode when a block does not read or its counts or nodes are out of range.
    auto ReadModeLayout(const Engine::Render::DrawCapture::Type::TargetSources& sources, std::uint32_t tag) -> Engine::Render::DrawCapture::Type::ModeLayout;

    // GR6 A: the palette of a ghost object from its nodes. Everything here is pure.

    // Composes the skin matrix of a node: the matrix of the node after its inverse (the product of the engine at 0x24F330, scale = sA * sB, R = RA * RB,
    // t = sA * RA * tB + tA) written as a float3x4 by rows: row i is (f[i] * s, l[i] * s, u[i] * s, p[i]).
    // return: The 12 floats of the matrix.
    auto ComposeSkin(const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& node, const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& inverse) -> std::array<float, 12>;

    // return: The matrices a palette holds, from its header (the end of the last range of its regions or of its instance mesh, the count at +0 with no region), or
    // 0 when the header does not say.
    auto CountPaletteMatrices(std::span<const std::uint8_t> palette) -> std::uint32_t;

    // Finds the node of each matrix of a palette the engine built for an object, from the content: a matrix is the skin matrix of the nodes it equals. The matrices
    // that equal several nodes (nodes that did not move) are told apart with the lists of the model. The header is kept as it is.
    // return: The layout, valid when every matrix gave exactly one node, or with the reason it is not.
    auto DeduceSkinLayout(std::span<const std::uint8_t> palette, std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes,
        const Engine::Render::DrawCapture::Type::ModeLayout& mode) -> Engine::Render::DrawCapture::Type::GhostSkinLayout;

    // GR6 B0: tells apart the matrices that equal several nodes with one more pose. Each matrix that is still ambiguous keeps the nodes that its matrix equals in this
    // palette too, and a matrix left with one node is resolved. After k_SkinAmbiguityChecks poses the nodes that stayed (they have the same skin matrix in every pose)
    // are equal for drawing and the first is taken. The layout becomes valid when none is left.
    // return: False when the palette does not fit the layout or a matrix equals none of its nodes in this pose, then the layout has to be deduced again.
    auto RefineSkinLayout(Engine::Render::DrawCapture::Type::GhostSkinLayout& layout, std::span<const std::uint8_t> palette,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes) -> bool;

    // return: Whether the palette is the one the layout is for: a valid layout, the same header and the same matrices.
    auto FitsSkinLayout(const Engine::Render::DrawCapture::Type::GhostSkinLayout& layout, std::span<const std::uint8_t> palette) -> bool;

    // GR7: the layouts of a definition, one per header of the palette.
    // return: The index of the first layout that has the header and the number of matrices of the palette, valid or not (k_NoSkinLayout when none has).
    auto FindSkinHeader(std::span<const Engine::Render::DrawCapture::Type::GhostSkinEntry> entries, std::span<const std::uint8_t> palette) -> std::size_t;

    // return: The index of the valid layout the palette fits (k_NoSkinLayout when none does).
    auto FindSkinLayout(std::span<const Engine::Render::DrawCapture::Type::GhostSkinEntry> entries, std::span<const std::uint8_t> palette) -> std::size_t;

    // return: One short text of the headers the layouts keep, for the log: for each, the matrices, the regions (all the (first, count) pairs when they are few, else
    // only those that differ from the first layout), its state and the groups built from it.
    auto DescribeSkinLayouts(std::span<const Engine::Render::DrawCapture::Type::GhostSkinEntry> entries) -> std::string;

    // GR6 B: the bytes of the palette of an object of an instanced group, which the engine did not prepare: the bytes of the first object of its group (lead), the
    // palette that starts at offset in them rebuilt from the nodes of this object. What is outside the palette (before and after it) is the one of the first object.
    // return: Whether it was built, false when the layout is not valid, the bytes do not hold the palette or the nodes do not fit.
    auto BuildMemberPalette(const Engine::Render::DrawCapture::Type::GhostSkinLayout& layout, std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes,
        std::span<const std::uint8_t> lead, std::size_t offset, std::vector<std::uint8_t>& output) -> bool;

    // Writes the palette of an object: the header of the layout and the skin matrix of the node of each matrix.
    // return: Whether it was written, false when the layout is not valid or the nodes or the output do not fit it.
    auto BuildPaletteFromNodes(const Engine::Render::DrawCapture::Type::GhostSkinLayout& layout, std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes,
        std::span<std::uint8_t> output) -> bool;

    // return: How the palette rebuilt from the nodes compares with the one given (no matrices when the layout does not fit).
    auto CompareSkinPalette(const Engine::Render::DrawCapture::Type::GhostSkinLayout& layout, std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes,
        std::span<const std::uint8_t> palette) -> Engine::Render::DrawCapture::Type::GhostSkinCheck;

    // Checks one object of a definition against the palette the engine built for it and adds the result to the report. The layout is armed from the first palette
    // and again when the header or the number of matrices change.
    auto CheckGhostSkin(Engine::Render::DrawCapture::Type::GhostSkinLayout& layout, const Engine::Render::DrawCapture::Type::ModeLayout& mode,
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes, std::span<const std::uint8_t> palette,
        Engine::Render::DrawCapture::Type::GhostSkinReport& report) -> void;

}