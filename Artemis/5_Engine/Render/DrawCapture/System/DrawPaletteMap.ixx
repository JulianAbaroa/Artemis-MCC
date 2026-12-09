module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:PaletteMap;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL RE-G2c (D424, A23 sec. 6): the palette of the target from matrices of our own. Everything here is pure except ReadModeLayout, which only reads
    // memory through the functions it is given.

    // return: The skin of a node, the float3x4 the engine writes in cb12 for it: the product of its matrix M and the inverse matrix Inv of the node in the model
    // (real_matrix4x3: scale sA * sB, rotation RB * RA with the forward, left and up vectors as rows, translation sA * (tB * RA) + tA), written by rows as
    // (forward_i * s, left_i * s, up_i * s, position_i).
    auto ComputeSkin(const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& node, const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix& inverse)
        -> Engine::Render::DrawCapture::Type::SkinMatrix;

    // Writes the skin of every node of the mirror into output.
    // return: False, with output empty, when the mirror does not have as many matrices as the model has nodes or the model was not read.
    auto ComputeSkins(std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> matrices, const Engine::Render::DrawCapture::Type::ModeLayout& mode,
        std::vector<Engine::Render::DrawCapture::Type::SkinMatrix>& output) -> bool;

    // return: The palette lists of a model: the list of node 0 alone first, then, with node maps, the map of each mesh that has one, and without them, for each
    // mesh, its rigid node alone or all the nodes. A rigid node out of range gives no list.
    auto BuildPaletteLists(const Engine::Render::DrawCapture::Type::ModeShape& shape) -> std::vector<Engine::Render::DrawCapture::Type::PaletteList>;

    // return: The indices of the lists to try, from the one with the most matrices, in the order they are, without the lists that repeat another one.
    auto OrderPaletteLists(const std::vector<Engine::Render::DrawCapture::Type::PaletteList>& lists) -> std::vector<std::uint32_t>;

    // Reads the model (mode tag) of the target from memory: flags, nodes with their inverse matrices, meshes and node maps, then builds its palette lists.
    // return: The layout with its status: Unresolved when the tag has no address, BadMode when a block does not read or its counts or nodes are out of range.
    auto ReadModeLayout(const Engine::Render::DrawCapture::Type::TargetSources& sources, std::uint32_t tag) -> Engine::Render::DrawCapture::Type::ModeLayout;

    // return: The list a palette written by the engine matches, or none. A palette of k whole matrices (its size / 48) matches a list of c <= k matrices when,
    // for every j < c, entry j is the skin of node list[j]: translation within k_MatchTranslation and each of the 9 elements of the rotation within
    // k_MatchRotation. The list with the most matrices wins, a tie the one with the smaller error.
    auto MatchPalette(const Engine::Render::DrawCapture::Type::ModeLayout& mode, std::span<const Engine::Render::DrawCapture::Type::SkinMatrix> skins,
        std::span<const std::byte> palette) -> Engine::Render::DrawCapture::Type::PaletteMatch;

    // return: The node whose skin is the closest to a palette entry (48 bytes), over all the skins. Node -1 when the entry or the skins are empty.
    auto FindNearestSkin(std::span<const Engine::Render::DrawCapture::Type::SkinMatrix> skins, std::span<const std::byte> entry)
        -> Engine::Render::DrawCapture::Type::NearestSkin;

    // Writes into output the palette of the clone from the skins: the first c matrices are the skins of the nodes of the list with the translation moved by
    // offset, the bytes after them are copied from the shadow as they are (the padding).
    // return: False, with nothing written, when the list does not fit the shadow, the output, or the skins.
    auto BuildMirrorPalette(std::span<const Engine::Render::DrawCapture::Type::SkinMatrix> skins, const Engine::Render::DrawCapture::Type::PaletteList& list,
        const Common::Math::Type::Vec3& offset, std::span<const std::byte> shadow, std::span<std::byte> output) -> bool;

    // Counts a match in the frame: its size in the histogram (a size past k_MatchBins different ones is not told apart) and its errors.
    auto RecordMatch(Engine::Render::DrawCapture::Type::CloneFrameCounts& counts, const Engine::Render::DrawCapture::Type::PaletteMatch& match) -> void;

    // return: What the panel shows of a model. mirrorNodes is the number of matrices of the target in the mirror.
    auto SummarizeMode(const Engine::Render::DrawCapture::Type::ModeLayout& mode, std::uint32_t mirrorNodes) -> Engine::Render::DrawCapture::Type::ModeSummary;

    auto DescribeModeStatus(Engine::Render::DrawCapture::Type::ModeStatus status) -> std::string_view;

    auto DescribePaletteSource(Engine::Render::DrawCapture::Type::PaletteSource source) -> std::string_view;

    // return: The text of the RE-G2c file: the model, the matrices and inverses of the mirror and the skins, and every write near the target of the frame with the
    // list it matched and, for each entry, the closest node of all of them, marked where it is not the one of the list.
    auto FormatPaletteDump(const Engine::Render::DrawCapture::Type::PaletteDump& dump) -> std::string;
}