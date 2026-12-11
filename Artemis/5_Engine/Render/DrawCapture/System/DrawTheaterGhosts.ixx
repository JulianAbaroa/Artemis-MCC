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
}