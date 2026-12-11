export module Engine.Render.DrawCapture.System:TheaterGhosts;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // P6 of the theater (Diseno/27): the palettes of the ghosts from the recorded poses in place of the matrices of the target. Pure.

    // return: The owners of a recipe: each object of the set whose model was read, in the order of the set, with its handle, its definition tag and a copy of its
    // model. An object without a model is left out (its draws are not in the recipe either).
    auto MakeRecipeOwners(std::span<const Engine::Render::DrawCapture::Type::SetObject> objects) -> std::vector<Engine::Render::DrawCapture::Type::RecipeOwner>;

    // return: The index of the owner of a handle, or none.
    auto FindRecipeOwner(std::span<const Engine::Render::DrawCapture::Type::RecipeOwner> owners, std::uint32_t handle) -> std::optional<std::size_t>;

    // return: The index of the first object of the ghost with that definition tag and that many nodes that is not marked used, or none. A tag of 0 matches nothing.
    auto FindGhostObject(const Engine::Render::DrawCapture::Type::GhostPose& ghost, std::uint32_t definitionTag, std::size_t nodeCount, std::span<const std::uint8_t> used)
        -> std::optional<std::size_t>;

    // Fills the table with the skins of every ghost for every owner: the object of the ghost with the definition and the node count of the owner, through the inverses
    // of its model. Each object of a ghost serves one owner at most, the first one in the order of the owners (two owners of the same definition take two objects).
    // A cell with no such object, or a model that is not read, is left empty.
    auto BuildGhostSkins(std::span<const Engine::Render::DrawCapture::Type::GhostPose> ghosts, std::span<const Engine::Render::DrawCapture::Type::RecipeOwner> owners,
        Engine::Render::DrawCapture::Type::GhostSkinTable& table) -> void;

    // return: The skins of a ghost for an owner, or null when its cell is empty or out of the table.
    auto FindGhostSkins(const Engine::Render::DrawCapture::Type::GhostSkinTable& table, std::size_t ghost, std::size_t owner)
        -> const std::vector<Engine::Render::DrawCapture::Type::SkinMatrix>*;

    // Team color: the pixel cb0 of a spartan holds its team color at k_TeamColorOffsets. Pure.

    // return: The color of a team from k_TeamColors, or none for a team that was not measured.
    auto FindTeamRgb(std::uint8_t team) -> std::optional<std::array<float, 3>>;

    // return: The offsets of k_TeamColorOffsets whose float3 is one of the colors of k_TeamColors (each within k_TeamColorTolerance), as bits, and the team of the
    // first one. Bytes larger than k_MaxTeamConstantBytes, or a float3 that does not fit, hold none.
    auto FindTeamColor(std::span<const std::byte> bytes) -> Engine::Render::DrawCapture::Type::TeamColorMatch;

    // return: Whether a ghost of that team needs a recolored copy of the cb0: the cb0 holds the color (some slots), the team of the ghost was measured and it is not
    // the team the cb0 already shows.
    auto NeedsTeamColor(std::uint8_t slots, std::uint8_t constantsTeam, std::uint8_t ghostTeam) -> bool;

    // Copies the bytes into the output and writes the color of the team at each offset of the slots. False (output untouched) when the team was not measured, the
    // output is smaller than the bytes or no slot fits in them.
    auto PatchTeamColor(std::span<const std::byte> bytes, std::uint8_t slots, std::uint8_t team, std::span<std::byte> output) -> bool;

    // Fills the order with the indices of the ghosts, grouped by team (stable: the ghosts of one team keep their order), so a batch of instances shares one color.
    auto OrderGhostsByTeam(std::span<const Engine::Render::DrawCapture::Type::GhostPose> ghosts, std::vector<std::uint32_t>& order) -> void;

    // return: How many entries of the list from the index on name ghosts of the same team as the one at the index (0 when the index is past the end).
    auto CountTeamRun(std::span<const Engine::Render::DrawCapture::Type::GhostPose> ghosts, std::span<const std::uint32_t> list, std::size_t from) -> std::size_t;
}