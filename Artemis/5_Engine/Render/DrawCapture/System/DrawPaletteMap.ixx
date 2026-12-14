export module Engine.Render.DrawCapture.System:PaletteMap;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL RE-G2c (D424, A23 sec. 6): the model layout the engine path checks a template against (its node and mesh counts). Everything here is pure except
    // ReadModeLayout, which only reads memory through the functions it is given.

    // return: The palette lists of a model: the list of node 0 alone first, then, with node maps, the map of each mesh that has one, and without them, for each
    // mesh, its rigid node alone or all the nodes. A rigid node out of range gives no list.
    auto BuildPaletteLists(const Engine::Render::DrawCapture::Type::ModeShape& shape) -> std::vector<Engine::Render::DrawCapture::Type::PaletteList>;

    // return: The indices of the lists to try, from the one with the most matrices, in the order they are, without the lists that repeat another one.
    auto OrderPaletteLists(const std::vector<Engine::Render::DrawCapture::Type::PaletteList>& lists) -> std::vector<std::uint32_t>;

    // Reads the model (mode tag) of the target from memory: flags, nodes with their inverse matrices, meshes and node maps, then builds its palette lists.
    // return: The layout with its status: Unresolved when the tag has no address, BadMode when a block does not read or its counts or nodes are out of range.
    auto ReadModeLayout(const Engine::Render::DrawCapture::Type::TargetSources& sources, std::uint32_t tag) -> Engine::Render::DrawCapture::Type::ModeLayout;

}