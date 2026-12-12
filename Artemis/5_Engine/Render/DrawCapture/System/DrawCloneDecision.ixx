export module Engine.Render.DrawCapture.System:CloneDecision;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // What is left of the decisions of the draw clone (RE-G2b, D423, removed on 2026-12-12, A23 sec. 12): where the ghosts of the recipe go and how many fit.

    // return: The offset of ghost number index (1 is the first) on a line: index times the offset.
    auto CloneOffset(const Common::Math::Type::Vec3& offset, std::uint32_t index) -> Common::Math::Type::Vec3;

    // return: The offset of ghost number index (1 is the first) of count ghosts (IN.1). Line is CloneOffset. Grid puts the ghosts on a square grid of
    // GridColumns(count) columns: ghost index is in column index % columns and row index / columns, each cell as far from the next as the length of the X and Y
    // of the offset, on the X and Y of the world (the Z of the offset is not used). Cell 0 is the target's.
    auto GhostOffset(const Common::Math::Type::Vec3& offset, std::uint32_t index, std::uint32_t count, Engine::Render::DrawCapture::Type::GhostPlacement placement)
        -> Common::Math::Type::Vec3;

    // return: The columns of the grid of count ghosts: ceil(sqrt(count)), at least 1.
    auto GridColumns(std::uint32_t count) -> std::uint32_t;

    // return: The number of ghosts asked, between 1 and k_MaxClones.
    auto ClampCloneCount(std::uint32_t count) -> std::uint32_t;

    // return: How many of the wanted ghosts fit in the draws that may be emitted in a frame (k_MaxCloneDraws) after the ones already emitted.
    auto CountAllowedClones(std::uint32_t emitted, std::uint32_t wanted) -> std::uint32_t;

    // return: Whether the binding of the palette must be restored with VSSetConstantBuffers1: it was bound with an offset or with fewer constants than the
    // buffer has (zero constants means the whole buffer). The binding of a whole buffer is restored with VSSetConstantBuffers.
    auto NeedsRangedBind(std::uint32_t firstConstant, std::uint32_t numConstants, std::uint32_t byteWidth) -> bool;
}