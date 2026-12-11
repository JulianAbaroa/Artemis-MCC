module Engine.Render.DrawCapture.System;
import :TheaterGhosts;
import :PaletteMap;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostSkinTable;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::RecipeOwner;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::GhostPose;
}

namespace Engine::Render::DrawCapture::System
{
    auto MakeRecipeOwners(std::span<const SetObject> objects) -> std::vector<RecipeOwner>
    {
        std::vector<RecipeOwner> owners{};
        for (const SetObject& object : objects)
        {
            if (object.Mode == nullptr || object.Mode->Status != ModeStatus::Ok) continue;

            owners.push_back(RecipeOwner{ .Handle = object.Handle, .DefinitionTag = object.Mirror.DefinitionTag, .Mode = *object.Mode });
        }

        return owners;
    }

    auto FindRecipeOwner(std::span<const RecipeOwner> owners, std::uint32_t handle) -> std::optional<std::size_t>
    {
        for (std::size_t i{ 0 }; i < owners.size(); ++i)
        {
            if (owners[i].Handle == handle) return i;
        }

        return std::nullopt;
    }

    auto FindGhostObject(const GhostPose& ghost, std::uint32_t definitionTag, std::size_t nodeCount, std::span<const std::uint8_t> used) -> std::optional<std::size_t>
    {
        if (definitionTag == 0) return std::nullopt;

        for (std::size_t i{ 0 }; i < ghost.Objects.size(); ++i)
        {
            if (i < used.size() && used[i] != 0) continue;
            if (ghost.Objects[i].DefinitionTag == definitionTag && ghost.Objects[i].Nodes.size() == nodeCount) return i;
        }

        return std::nullopt;
    }

    auto BuildGhostSkins(std::span<const GhostPose> ghosts, std::span<const RecipeOwner> owners, GhostSkinTable& table) -> void
    {
        table.Ghosts = ghosts.size();
        table.Owners = owners.size();

        // note: The cells keep their vectors between frames, so the skins of the next frame reuse their memory.
        table.Cells.resize(table.Ghosts * table.Owners);
        for (auto& cell : table.Cells) cell.clear();

        std::vector<std::uint8_t> used{};
        for (std::size_t ghost{ 0 }; ghost < ghosts.size(); ++ghost)
        {
            used.assign(ghosts[ghost].Objects.size(), 0);
            for (std::size_t owner{ 0 }; owner < owners.size(); ++owner)
            {
                const RecipeOwner& recipeOwner{ owners[owner] };
                const std::optional<std::size_t> found{ FindGhostObject(ghosts[ghost], recipeOwner.DefinitionTag, recipeOwner.Mode.NodeCount, used) };
                if (!found) continue;

                std::vector<SkinMatrix>& cell{ table.Cells[ghost * table.Owners + owner] };
                if (ComputeSkins(ghosts[ghost].Objects[*found].Nodes, recipeOwner.Mode, cell)) used[*found] = 1;
            }
        }
    }

    auto FindGhostSkins(const GhostSkinTable& table, std::size_t ghost, std::size_t owner) -> const std::vector<SkinMatrix>*
    {
        if (ghost >= table.Ghosts || owner >= table.Owners) return nullptr;

        const std::vector<SkinMatrix>& cell{ table.Cells[ghost * table.Owners + owner] };
        return cell.empty() ? nullptr : &cell;
    }
}