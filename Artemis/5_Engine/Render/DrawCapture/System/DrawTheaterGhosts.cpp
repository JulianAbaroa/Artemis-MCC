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
    using Engine::Render::DrawCapture::Type::k_MaxTeamConstantBytes;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using Engine::Render::DrawCapture::Type::k_TeamColorOffsets;
    using Engine::Render::DrawCapture::Type::k_TeamColors;
    using Engine::Render::DrawCapture::Type::k_TeamColorTolerance;
    using Engine::Render::DrawCapture::Type::TeamColorMatch;

    inline constexpr std::size_t k_Float3Bytes{ 3 * sizeof(float) };

    // return: Whether the float3 at the offset fits in the bytes.
    auto FitsFloat3(std::size_t size, std::size_t offset) -> bool
    {
        return offset <= size && size - offset >= k_Float3Bytes;
    }

    // return: The float3 at the offset (it fits).
    auto ReadFloat3(std::span<const std::byte> bytes, std::size_t offset) -> std::array<float, 3>
    {
        std::array<float, 3> value{};
        std::memcpy(value.data(), bytes.data() + offset, k_Float3Bytes);
        return value;
    }

    // return: Whether two colors are the same within the tolerance.
    auto IsSameColor(const std::array<float, 3>& left, const std::array<float, 3>& right) -> bool
    {
        for (std::size_t i{ 0 }; i < left.size(); ++i)
        {
            if (!(std::fabs(left[i] - right[i]) <= k_TeamColorTolerance)) return false;
        }

        return true;
    }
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

    auto FindTeamRgb(std::uint8_t team) -> std::optional<std::array<float, 3>>
    {
        for (const auto& color : k_TeamColors)
        {
            if (color.Team == team) return color.Rgb;
        }

        return std::nullopt;
    }

    auto FindTeamColor(std::span<const std::byte> bytes) -> TeamColorMatch
    {
        TeamColorMatch match{};
        if (bytes.size() > k_MaxTeamConstantBytes) return match;

        for (std::size_t slot{ 0 }; slot < k_TeamColorOffsets.size(); ++slot)
        {
            if (!FitsFloat3(bytes.size(), k_TeamColorOffsets[slot])) continue;

            const std::array<float, 3> value{ ReadFloat3(bytes, k_TeamColorOffsets[slot]) };
            for (const auto& color : k_TeamColors)
            {
                if (!IsSameColor(value, color.Rgb)) continue;

                match.Slots = static_cast<std::uint8_t>(match.Slots | (1u << slot));
                if (match.Team == k_NoTeam) match.Team = color.Team;
                break;
            }
        }

        return match;
    }

    auto NeedsTeamColor(std::uint8_t slots, std::uint8_t constantsTeam, std::uint8_t ghostTeam) -> bool
    {
        return slots != 0 && ghostTeam != constantsTeam && FindTeamRgb(ghostTeam).has_value();
    }

    auto PatchTeamColor(std::span<const std::byte> bytes, std::uint8_t slots, std::uint8_t team, std::span<std::byte> output) -> bool
    {
        const std::optional<std::array<float, 3>> rgb{ FindTeamRgb(team) };
        if (!rgb || output.size() < bytes.size()) return false;

        bool isAnyFit{ false };
        for (std::size_t slot{ 0 }; slot < k_TeamColorOffsets.size(); ++slot)
        {
            if ((slots & (1u << slot)) != 0 && FitsFloat3(bytes.size(), k_TeamColorOffsets[slot])) isAnyFit = true;
        }

        if (!isAnyFit) return false;

        std::memcpy(output.data(), bytes.data(), bytes.size());
        for (std::size_t slot{ 0 }; slot < k_TeamColorOffsets.size(); ++slot)
        {
            if ((slots & (1u << slot)) == 0 || !FitsFloat3(bytes.size(), k_TeamColorOffsets[slot])) continue;

            std::memcpy(output.data() + k_TeamColorOffsets[slot], rgb->data(), k_Float3Bytes);
        }

        return true;
    }

    auto OrderGhostsByTeam(std::span<const GhostPose> ghosts, std::vector<std::uint32_t>& order) -> void
    {
        order.resize(ghosts.size());
        for (std::size_t i{ 0 }; i < ghosts.size(); ++i) order[i] = static_cast<std::uint32_t>(i);

        std::ranges::stable_sort(order, {}, [ghosts](std::uint32_t ghost) { return ghosts[ghost].Team; });
    }

    auto CountTeamRun(std::span<const GhostPose> ghosts, std::span<const std::uint32_t> list, std::size_t from) -> std::size_t
    {
        if (from >= list.size()) return 0;

        const auto teamOf = [ghosts](std::uint32_t ghost) { return ghost < ghosts.size() ? ghosts[ghost].Team : k_NoTeam; };
        const std::uint8_t team{ teamOf(list[from]) };
        std::size_t count{ 1 };
        while (from + count < list.size() && teamOf(list[from + count]) == team) ++count;
        return count;
    }
}