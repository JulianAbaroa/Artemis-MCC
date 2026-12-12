module Engine.Render.DrawCapture.System;
import :CloneDecision;

import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::GhostPlacement;

    using Engine::Render::DrawCapture::Type::k_ConstantBytes;
    using Engine::Render::DrawCapture::Type::k_MaxCloneDraws;
    using Engine::Render::DrawCapture::Type::k_MaxClones;
}

namespace Engine::Render::DrawCapture::System
{
    auto CloneOffset(const Vec3& offset, std::uint32_t index) -> Vec3
    {
        const float scale{ static_cast<float>(index) };
        return Vec3{ .X = offset.X * scale, .Y = offset.Y * scale, .Z = offset.Z * scale };
    }

    auto GridColumns(std::uint32_t count) -> std::uint32_t
    {
        std::uint32_t columns{ 1 };
        while (static_cast<std::uint64_t>(columns) * columns < count) ++columns;
        return columns;
    }

    auto GhostOffset(const Vec3& offset, std::uint32_t index, std::uint32_t count, GhostPlacement placement) -> Vec3
    {
        if (placement == GhostPlacement::Line) return CloneOffset(offset, index);

        const std::uint32_t columns{ GridColumns(count) };
        const float spacing{ std::hypot(offset.X, offset.Y) };
        return Vec3{ .X = spacing * static_cast<float>(index % columns), .Y = spacing * static_cast<float>(index / columns), .Z = 0.0f };
    }

    auto ClampCloneCount(std::uint32_t count) -> std::uint32_t
    {
        return std::clamp<std::uint32_t>(count, 1, k_MaxClones);
    }

    auto CountAllowedClones(std::uint32_t emitted, std::uint32_t wanted) -> std::uint32_t
    {
        if (emitted >= k_MaxCloneDraws) return 0;
        return (std::min)(wanted, k_MaxCloneDraws - emitted);
    }

    auto NeedsRangedBind(std::uint32_t firstConstant, std::uint32_t numConstants, std::uint32_t byteWidth) -> bool
    {
        return firstConstant != 0 || (numConstants != 0 && numConstants < byteWidth / k_ConstantBytes);
    }
}