module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:CloneDecision;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // return: Whether a buffer can hold a skinning palette (TEMPORAL RE-G2b, D423): a constant buffer of at least one matrix (48 bytes), a whole number of
    // constants (16 bytes) and at most k_MaxPaletteBytes. The engine pads its palettes to round sizes (2048 = 42 matrices + 32, 256 = 5 + 16, 64 = 1 + 16.
    // Only 3360 = 70 is exact, REG2a capture 2026-12-08 23:31).
    auto IsPaletteCandidate(std::uint32_t bindFlags, std::uint32_t byteWidth) -> bool;

    // return: The translation of a float3x4 matrix (its fourth column: floats 3, 7 and 11). Zero if fewer than 48 bytes are given.
    auto ReadPaletteTranslation(std::span<const std::byte> matrix) -> Common::Math::Type::Vec3;

    // return: Whether the point is at most radius from the reference.
    auto IsNearPoint(const Common::Math::Type::Vec3& point, const Common::Math::Type::Vec3& reference, float radius) -> bool;

    // return: Whether the point is within radius of any of the references (RE-G2c.2: node 0 of each object of the set).
    auto IsNearAnyPoint(const Common::Math::Type::Vec3& point, std::span<const Common::Math::Type::Vec3> references, float radius) -> bool;

    // return: How far node 0 of the target moved between the read of Present and the late read, and whether the object table and the render state bytes 0 and 1
    // changed. The table and the bytes only count as changed when both reads have them (a table of 0 is not a table).
    auto MeasureLateRead(const Engine::Render::DrawCapture::Type::ReadTrace& present, const Engine::Render::DrawCapture::Type::ReadTrace& late)
        -> Engine::Render::DrawCapture::Type::LateMeasure;

    // Counts the late read of a frame: done with its measure, or failed.
    auto RecordLateRead(Engine::Render::DrawCapture::Type::CloneFrameCounts& counts, const Engine::Render::DrawCapture::Type::LateMeasure& measure) -> void;
    auto RecordLateFailed(Engine::Render::DrawCapture::Type::CloneFrameCounts& counts) -> void;

    // return: The offset of clone number index (1 is the first): index times the offset.
    auto CloneOffset(const Common::Math::Type::Vec3& offset, std::uint32_t index) -> Common::Math::Type::Vec3;

    // return: The offset of ghost number index (1 is the first) of count ghosts (IN.1). Line is CloneOffset. Grid puts the ghosts on a square grid of
    // GridColumns(count) columns: ghost index is in column index % columns and row index / columns, each cell as far from the next as the length of the X and Y
    // of the offset, on the X and Y of the world (the Z of the offset is not used). Cell 0 is the target's.
    auto GhostOffset(const Common::Math::Type::Vec3& offset, std::uint32_t index, std::uint32_t count, Engine::Render::DrawCapture::Type::GhostPlacement placement)
        -> Common::Math::Type::Vec3;

    // return: The columns of the grid of count ghosts: ceil(sqrt(count)), at least 1.
    auto GridColumns(std::uint32_t count) -> std::uint32_t;

    // return: The number of clones asked, between 1 and k_MaxClones.
    auto ClampCloneCount(std::uint32_t count) -> std::uint32_t;

    // Writes into output the palette with the translation of each matrix moved by offset. Only the 12 bytes of translation of each matrix change.
    // The bytes after the last whole matrix (the padding) are copied as they are.
    // return: False, with nothing written, if the palette is smaller than one matrix or does not fit in output.
    auto TranslatePalette(std::span<const std::byte> palette, const Common::Math::Type::Vec3& offset, std::span<std::byte> output) -> bool;

    // return: What a Map of a known buffer means: Track for the subresource 0 mapped for WRITE_DISCARD that succeeded, Ignore when it failed (nothing was
    // written), else Unknown. WRITE_NO_OVERWRITE is Unknown: it writes a part of the buffer, not from its start.
    auto ClassifyMapWrite(std::uint32_t subresource, D3D11_MAP mapType, bool isSucceeded) -> Engine::Render::DrawCapture::Type::WriteKind;

    // return: What an UpdateSubresource of a known buffer means: Track for the subresource 0 with no box or the whole buffer, else Unknown.
    auto ClassifyUpdate(std::uint32_t subresource, const D3D11_BOX* box, std::uint32_t byteWidth) -> Engine::Render::DrawCapture::Type::WriteKind;

    // return: The shadow of the buffer, or null if it is not known.
    auto FindPaletteShadow(Engine::Render::DrawCapture::Type::PaletteShadows& shadows, const void* buffer) -> Engine::Render::DrawCapture::Type::PaletteShadow*;

    // Adds a buffer to the known ones, with a shadow of byteWidth bytes.
    // return: The new shadow, or null if k_MaxPaletteBuffers are known.
    auto AddPaletteShadow(Engine::Render::DrawCapture::Type::PaletteShadows& shadows, ID3D11Buffer* buffer, std::uint32_t byteWidth)
        -> Engine::Render::DrawCapture::Type::PaletteShadow*;

    // Notes a write of the buffer that happened after serial draws.
    auto MarkPaletteWrite(Engine::Render::DrawCapture::Type::PaletteShadow& shadow, Engine::Render::DrawCapture::Type::PaletteMark mark, std::uint64_t serial) -> void;

    // return: What the draw number serial does with the palette: Clone if it was written near the target after the previous draw (the write is consumed by the
    // next draw of the context, whatever it is), StaleNear if it was written near the target earlier, None otherwise.
    auto DecidePaletteDraw(const Engine::Render::DrawCapture::Type::PaletteShadow& shadow, std::uint64_t serial) -> Engine::Render::DrawCapture::Type::PaletteDraw;

    // Forgets what is known of the last write of every buffer (no write is fresh or stale near any more). For when the draws were not followed for a while.
    auto ClearPaletteMarks(Engine::Render::DrawCapture::Type::PaletteShadows& shadows) -> void;

    // return: How many of the wanted clones fit in the draws the clone may emit in a frame (k_MaxCloneDraws) after the ones already emitted.
    auto CountAllowedClones(std::uint32_t emitted, std::uint32_t wanted) -> std::uint32_t;

    // return: Whether the binding of the palette must be restored with VSSetConstantBuffers1: it was bound with an offset or with fewer constants than the
    // buffer has (zero constants means the whole buffer). The binding of a whole buffer is restored with VSSetConstantBuffers.
    auto NeedsRangedBind(std::uint32_t firstConstant, std::uint32_t numConstants, std::uint32_t byteWidth) -> bool;

    // return: The state of the clone at a frame boundary, and whether it turns itself off (the source it had is gone). A clone that is off shows its OffReason.
    auto DecideCloneState(const Engine::Render::DrawCapture::Type::CloneInput& input) -> Engine::Render::DrawCapture::Type::CloneDecision;

    // Counts one cloned draw of the pass in the frame. A pass past k_PassTallies different ones is not told apart (it is in Cloned only).
    auto TallyPass(Engine::Render::DrawCapture::Type::CloneFrameCounts& counts, std::int32_t mark) -> void;

    // return: The average of the frames, with the state and the per pass averages (only the passes with draws).
    auto SummarizeCloneFrames(const std::vector<Engine::Render::DrawCapture::Type::CloneFrameCounts>& frames, Engine::Render::DrawCapture::Type::CloneState state)
        -> Engine::Render::DrawCapture::Type::DrawCloneStatus;

    auto DescribeCloneState(Engine::Render::DrawCapture::Type::CloneState state) -> std::string_view;
}