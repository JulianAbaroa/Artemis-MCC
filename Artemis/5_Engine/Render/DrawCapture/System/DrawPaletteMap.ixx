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

    // Walks the target and its children and grandchildren (k_MaxSetDepth levels, at most k_MaxSetObjects objects in all, each handle once) and asks readLinks for
    // each one it takes, in the order of a depth first walk: the object, then each child with its own children.
    // return: How many objects were taken. An object readLinks could not read is not taken and its children are not walked.
    auto CollectSetObjects(std::uint32_t root, const Engine::Render::DrawCapture::Type::ReadLinksFunction& readLinks) -> std::size_t;

    // Computes the skins of the object from its mirror matrices and, when the mirror has both frames of the slot, from those too. IsSkinned is false when its model
    // is not read or has other nodes than the mirror, HasSlot when the frames do not have as many matrices as the model has nodes.
    auto ComputeObjectSkins(Engine::Render::DrawCapture::Type::SetObject& object) -> void;

    // return: Where the entry of a palette (48 bytes at entry * 48) is on the segment between two skins: t of its projection onto the segment taken over the 12
    // floats and clamped to [0, 1], and the distance to that point (the Euclidean one of the translation, the largest of the 9 rotation elements). A segment
    // of zero length is its first end.
    auto MeasureEntry(std::span<const std::byte> palette, std::size_t entry, const Engine::Render::DrawCapture::Type::SkinMatrix& first,
        const Engine::Render::DrawCapture::Type::SkinMatrix& second) -> Engine::Render::DrawCapture::Type::EntryMeasure;

    // return: Whether a list of that many matrices can match a palette of that many bytes: it covers more than half of it (a short list would match the first
    // entries of a bigger palette of another part of the same model).
    auto IsListCovered(std::size_t matrices, std::size_t byteWidth) -> bool;

    // return: The list a palette written by the engine matches among the objects of the set, or none. A palette of k whole matrices (its size / 48) matches a list
    // of c <= k matrices that covers it (IsListCovered) when, for every j < c, entry j is within tolerance of the segment of node list[j] of the object. The
    // tolerance is k_MatchTranslation and k_MatchRotation when the object has a slot and the wider k_MirrorMatch* ones against the skin of the mirror when it does
    // not. The list with the most matrices wins, a tie the one with the smaller error over all the objects. An object that is not skinned is not tried.
    // note: Without a match, IsShortRejected says that a list left out for covering too little would have matched.
    auto MatchPaletteSet(std::span<const Engine::Render::DrawCapture::Type::SetObject> objects, std::span<const std::byte> palette)
        -> Engine::Render::DrawCapture::Type::PaletteMatch;

    // return: The node, over all the skinned objects, whose segment is the closest to a palette entry (48 bytes). Node -1 when the entry or the objects are empty.
    auto FindNearestSkin(std::span<const Engine::Render::DrawCapture::Type::SetObject> objects, std::span<const std::byte> entry)
        -> Engine::Render::DrawCapture::Type::NearestSkin;

    // Writes into output the palette of the clone from the skins: the first c matrices are the skins of the nodes of the list with the translation moved by
    // offset, the bytes after them are copied from the shadow as they are (the padding).
    // return: False, with nothing written, when the list does not fit the shadow, the output, or the skins.
    auto BuildMirrorPalette(std::span<const Engine::Render::DrawCapture::Type::SkinMatrix> skins, const Engine::Render::DrawCapture::Type::PaletteList& list,
        const Common::Math::Type::Vec3& offset, std::span<const std::byte> shadow, std::span<std::byte> output) -> bool;

    // Counts a match in the frame: its size in the histogram (a size past k_MatchBins different ones is not told apart), its errors, its object and whether it was
    // measured without a slot.
    auto RecordMatch(Engine::Render::DrawCapture::Type::CloneFrameCounts& counts, const Engine::Render::DrawCapture::Type::PaletteMatch& match) -> void;

    // return: What the panel shows of a model. mirrorNodes is the number of matrices of the target in the mirror.
    auto SummarizeMode(const Engine::Render::DrawCapture::Type::ModeLayout& mode, std::uint32_t mirrorNodes) -> Engine::Render::DrawCapture::Type::ModeSummary;

    auto DescribeModeStatus(Engine::Render::DrawCapture::Type::ModeStatus status) -> std::string_view;

    auto DescribePaletteSource(Engine::Render::DrawCapture::Type::PaletteSource source) -> std::string_view;

    auto DescribeTargetReadPoint(Engine::Render::DrawCapture::Type::TargetReadPoint point) -> std::string_view;

    // return: The text of the RE-G2c file: the model, the matrices and inverses of the mirror and the skins, and every write near the target of the frame with the
    // list it matched and, for each entry, the closest node of all of them, marked where it is not the one of the list.
    auto FormatPaletteDump(const Engine::Render::DrawCapture::Type::PaletteDump& dump) -> std::string;
}