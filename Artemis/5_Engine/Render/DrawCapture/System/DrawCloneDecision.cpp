module;

#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :CloneDecision;

import Common.Math.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::CloneDecision;
    using Engine::Render::DrawCapture::Type::CloneFrameCounts;
    using Engine::Render::DrawCapture::Type::CloneInput;
    using Engine::Render::DrawCapture::Type::CloneState;
    using Engine::Render::DrawCapture::Type::DrawCloneStatus;
    using Engine::Render::DrawCapture::Type::GhostPlacement;
    using Engine::Render::DrawCapture::Type::LateMeasure;
    using Engine::Render::DrawCapture::Type::MatchAverage;
    using Engine::Render::DrawCapture::Type::MatchTally;
    using Engine::Render::DrawCapture::Type::PaletteDraw;
    using Engine::Render::DrawCapture::Type::PaletteMark;
    using Engine::Render::DrawCapture::Type::PaletteShadow;
    using Engine::Render::DrawCapture::Type::PaletteShadows;
    using Engine::Render::DrawCapture::Type::PassAverage;
    using Engine::Render::DrawCapture::Type::ReadTrace;
    using Engine::Render::DrawCapture::Type::WriteKind;

    using Engine::Render::DrawCapture::Type::k_ConstantBytes;
    using Engine::Render::DrawCapture::Type::k_MaxCloneDraws;
    using Engine::Render::DrawCapture::Type::k_MaxClones;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteBuffers;
    using Engine::Render::DrawCapture::Type::k_MaxSetObjects;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteStride;

    // Byte offsets of the translation inside a float3x4 (floats 3, 7 and 11).
    constexpr std::array<std::size_t, 3> k_TranslationOffsets{ 12, 28, 44 };

    auto LoadFloat(std::span<const std::byte> bytes, std::size_t offset) -> float
    {
        float value{};
        std::memcpy(&value, bytes.data() + offset, sizeof(float));
        return value;
    }

    auto Average(std::uint64_t sum, std::size_t frames) -> float
    {
        return static_cast<float>(static_cast<double>(sum) / static_cast<double>(frames));
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto IsPaletteCandidate(std::uint32_t bindFlags, std::uint32_t byteWidth) -> bool
    {
        return (bindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 && byteWidth >= k_PaletteStride && byteWidth % k_ConstantBytes == 0 && byteWidth <= k_MaxPaletteBytes;
    }

    auto ReadPaletteTranslation(std::span<const std::byte> matrix) -> Vec3
    {
        if (matrix.size() < k_PaletteStride) return Vec3{};
        return Vec3{ .X = LoadFloat(matrix, k_TranslationOffsets[0]), .Y = LoadFloat(matrix, k_TranslationOffsets[1]), .Z = LoadFloat(matrix, k_TranslationOffsets[2]) };
    }

    auto IsNearPoint(const Vec3& point, const Vec3& reference, float radius) -> bool
    {
        const float dx{ point.X - reference.X };
        const float dy{ point.Y - reference.Y };
        const float dz{ point.Z - reference.Z };
        return dx * dx + dy * dy + dz * dz <= radius * radius;
    }

    auto IsNearAnyPoint(const Vec3& point, std::span<const Vec3> references, float radius) -> bool
    {
        return std::ranges::any_of(references, [&](const Vec3& reference) { return IsNearPoint(point, reference, radius); });
    }

    auto MeasureLateRead(const ReadTrace& present, const ReadTrace& late) -> LateMeasure
    {
        LateMeasure measure{};
        if (!present.IsRead || !late.IsRead) return measure;

        const float dx{ late.Node0[0] - present.Node0[0] };
        const float dy{ late.Node0[1] - present.Node0[1] };
        const float dz{ late.Node0[2] - present.Node0[2] };
        measure.Distance = std::sqrt((dx * dx) + (dy * dy) + (dz * dz));
        measure.IsTableChanged = present.Table != 0 && late.Table != 0 && present.Table != late.Table;
        measure.IsStateChanged = present.Table != 0 && late.Table != 0 && (present.State[0] != late.State[0] || present.State[1] != late.State[1]);
        return measure;
    }

    auto RecordLateRead(CloneFrameCounts& counts, const LateMeasure& measure) -> void
    {
        ++counts.LateReads;
        counts.LateDistanceSum += measure.Distance;
        counts.LateDistanceMax = (std::max)(counts.LateDistanceMax, measure.Distance);
        if (measure.IsTableChanged) ++counts.TableChanged;
        if (measure.IsStateChanged) ++counts.StateChanged;
    }

    auto RecordLateFailed(CloneFrameCounts& counts) -> void
    {
        ++counts.LateFailed;
    }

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

    auto TranslatePalette(std::span<const std::byte> palette, const Vec3& offset, std::span<std::byte> output) -> bool
    {
        if (palette.size() < k_PaletteStride || output.size() < palette.size()) return false;

        std::memcpy(output.data(), palette.data(), palette.size());

        const std::array<float, 3> delta{ offset.X, offset.Y, offset.Z };
        for (std::size_t matrix{ 0 }; matrix + k_PaletteStride <= palette.size(); matrix += k_PaletteStride)
        {
            for (std::size_t axis{ 0 }; axis < k_TranslationOffsets.size(); ++axis)
            {
                const std::size_t at{ matrix + k_TranslationOffsets[axis] };
                const float moved{ LoadFloat(palette, at) + delta[axis] };
                std::memcpy(output.data() + at, &moved, sizeof(float));
            }
        }
        return true;
    }

    auto ClassifyMapWrite(std::uint32_t subresource, D3D11_MAP mapType, bool isSucceeded) -> WriteKind
    {
        if (!isSucceeded) return WriteKind::Ignore;
        if (subresource == 0 && mapType == D3D11_MAP_WRITE_DISCARD) return WriteKind::Track;
        return WriteKind::Unknown;
    }

    auto ClassifyUpdate(std::uint32_t subresource, const D3D11_BOX* box, std::uint32_t byteWidth) -> WriteKind
    {
        if (subresource != 0) return WriteKind::Unknown;
        if (box == nullptr) return WriteKind::Track;

        const bool isWhole{ box->left == 0 && box->right == byteWidth && box->top == 0 && box->bottom == 1 && box->front == 0 && box->back == 1 };
        return isWhole ? WriteKind::Track : WriteKind::Unknown;
    }

    auto FindPaletteShadow(PaletteShadows& shadows, const void* buffer) -> PaletteShadow*
    {
        const auto found{ std::ranges::find_if(shadows, [buffer](const PaletteShadow& shadow) { return shadow.Buffer == buffer; }) };
        return found == shadows.end() ? nullptr : &*found;
    }

    auto AddPaletteShadow(PaletteShadows& shadows, ID3D11Buffer* buffer, std::uint32_t byteWidth) -> PaletteShadow*
    {
        if (shadows.size() >= k_MaxPaletteBuffers) return nullptr;

        PaletteShadow& shadow{ shadows.emplace_back() };
        shadow.Buffer = buffer;
        shadow.ByteWidth = byteWidth;
        shadow.Bytes.assign(byteWidth, std::byte{ 0 });
        return &shadow;
    }

    auto MarkPaletteWrite(PaletteShadow& shadow, PaletteMark mark, std::uint64_t serial) -> void
    {
        shadow.Mark = mark;
        shadow.WriteSerial = serial;
    }

    auto DecidePaletteDraw(const PaletteShadow& shadow, std::uint64_t serial) -> PaletteDraw
    {
        if (shadow.Mark != PaletteMark::Near) return PaletteDraw::None;
        return shadow.WriteSerial == serial ? PaletteDraw::Clone : PaletteDraw::StaleNear;
    }

    auto ClearPaletteMarks(PaletteShadows& shadows) -> void
    {
        for (PaletteShadow& shadow : shadows)
        {
            shadow.Mark = PaletteMark::None;
            shadow.WriteSerial = 0;
            shadow.Mapped = nullptr;
        }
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

    auto DecideCloneState(const CloneInput& input) -> CloneDecision
    {
        if (!input.IsEnabled) return CloneDecision{ .State = input.OffReason };
        if (!input.HasSource)
        {
            if (input.HadSource) return CloneDecision{ .State = CloneState::SourceLost, .IsTurnedOff = true };
            return CloneDecision{ .State = CloneState::NoSource };
        }

        if (!input.IsRead) return CloneDecision{ .State = CloneState::NoReading };
        if (input.IsCaptureRunning) return CloneDecision{ .State = CloneState::Paused };
        return CloneDecision{ .State = CloneState::Running };
    }

    auto TallyPass(CloneFrameCounts& counts, std::int32_t mark) -> void
    {
        for (auto& tally : counts.Passes)
        {
            if (tally.Count != 0 && tally.Mark == mark)
            {
                ++tally.Count;
                return;
            }
        }

        for (auto& tally : counts.Passes)
        {
            if (tally.Count == 0)
            {
                tally.Mark = mark;
                tally.Count = 1;
                return;
            }
        }
    }

    auto SummarizeCloneFrames(const std::vector<CloneFrameCounts>& frames, CloneState state) -> DrawCloneStatus
    {
        DrawCloneStatus status{ .State = state };
        if (frames.empty()) return status;

        std::uint64_t writesNear{ 0 };
        std::uint64_t writesFar{ 0 };
        std::uint64_t unknown{ 0 };
        std::uint64_t cloned{ 0 };
        std::uint64_t emitted{ 0 };
        std::uint64_t stale{ 0 };
        std::uint64_t nonIndexed{ 0 };
        std::uint64_t skipped{ 0 };
        std::uint64_t matched{ 0 };
        std::uint64_t unmatched{ 0 };
        std::uint64_t fallback{ 0 };
        std::uint64_t noList{ 0 };
        std::uint64_t withoutSlot{ 0 };
        std::uint64_t shortRejected{ 0 };
        std::uint64_t lateReads{ 0 };
        std::array<std::uint64_t, k_MaxSetObjects> objectMatched{};
        double sumTranslation{ 0.0 };
        double sumRotation{ 0.0 };
        double lateDistance{ 0.0 };
        double identify{ 0.0 };
        std::map<std::uint32_t, std::uint64_t> sizes{};
        double microseconds{ 0.0 };
        double present{ 0.0 };
        std::map<std::int32_t, std::uint64_t> passes{};

        for (const CloneFrameCounts& frame : frames)
        {
            writesNear += frame.WritesNear;
            writesFar += frame.WritesFar;
            unknown += frame.WritesUnknown;
            cloned += frame.Cloned;
            emitted += frame.Emitted;
            stale += frame.StaleNear;
            nonIndexed += frame.NonIndexedNear;
            skipped += frame.SkippedByCap;
            matched += frame.MatchedWrites;
            unmatched += frame.UnmatchedWrites;
            fallback += frame.FallbackWrites;
            noList += frame.NoListDraws;
            withoutSlot += frame.MatchedWithoutSlot;
            shortRejected += frame.ShortListRejected;
            for (std::size_t object{ 0 }; object < objectMatched.size(); ++object) objectMatched[object] += frame.ObjectMatched[object];
            if (frame.LateReads != 0) ++status.LateFrames;
            if (frame.LateFailed != 0) ++status.LateFailedFrames;
            if (frame.TableChanged != 0) ++status.TableChangedFrames;
            if (frame.StateChanged != 0) ++status.StateChangedFrames;
            lateReads += frame.LateReads;
            lateDistance += frame.LateDistanceSum;
            status.LateDistanceMax = (std::max)(status.LateDistanceMax, frame.LateDistanceMax);
            sumTranslation += frame.SumTranslationError;
            sumRotation += frame.SumRotationError;
            identify += frame.IdentifyMicroseconds;
            status.MaxTranslationError = (std::max)(status.MaxTranslationError, frame.MaxTranslationError);
            status.MaxRotationError = (std::max)(status.MaxRotationError, frame.MaxRotationError);
            for (const MatchTally& tally : frame.Matched)
            {
                if (tally.Times != 0) sizes[tally.Count] += tally.Times;
            }
            microseconds += frame.CloneMicroseconds;
            present += frame.PresentMilliseconds;
            for (const auto& tally : frame.Passes)
            {
                if (tally.Count != 0) passes[tally.Mark] += tally.Count;
            }
        }

        const std::size_t count{ frames.size() };
        status.KnownBuffers = frames.back().KnownBuffers;
        status.WritesNear = Average(writesNear, count);
        status.WritesFar = Average(writesFar, count);
        status.WritesUnknown = Average(unknown, count);
        status.Cloned = Average(cloned, count);
        status.Emitted = Average(emitted, count);
        status.StaleNear = Average(stale, count);
        status.NonIndexedNear = Average(nonIndexed, count);
        status.SkippedByCap = Average(skipped, count);
        status.CloneMicroseconds = static_cast<float>(microseconds / static_cast<double>(count));
        status.MicrosecondsPerClone = emitted == 0 ? 0.0f : static_cast<float>(microseconds / static_cast<double>(emitted));
        status.PresentMilliseconds = static_cast<float>(present / static_cast<double>(count));
        for (const auto& [mark, draws] : passes) status.Passes.push_back(PassAverage{ .Mark = mark, .Draws = Average(draws, count) });

        status.MatchedWrites = Average(matched, count);
        status.UnmatchedWrites = Average(unmatched, count);
        status.FallbackWrites = Average(fallback, count);
        status.NoListDraws = Average(noList, count);
        status.MatchedWithoutSlot = Average(withoutSlot, count);
        status.ShortListRejected = Average(shortRejected, count);
        for (std::size_t object{ 0 }; object < objectMatched.size(); ++object) status.ObjectWrites[object] = Average(objectMatched[object], count);
        status.LateDistanceMean = lateReads == 0 ? 0.0f : static_cast<float>(lateDistance / static_cast<double>(lateReads));
        status.MeanTranslationError = matched == 0 ? 0.0f : static_cast<float>(sumTranslation / static_cast<double>(matched));
        status.MeanRotationError = matched == 0 ? 0.0f : static_cast<float>(sumRotation / static_cast<double>(matched));
        status.IdentifyMicroseconds = static_cast<float>(identify / static_cast<double>(count));
        status.IdentifyMicrosecondsPerWrite = matched + unmatched == 0 ? 0.0f : static_cast<float>(identify / static_cast<double>(matched + unmatched));
        for (const auto& [size, times] : sizes) status.Matches.push_back(MatchAverage{ .Count = size, .Times = Average(times, count) });
        std::ranges::stable_sort(status.Matches, [](const MatchAverage& first, const MatchAverage& second) { return first.Times > second.Times; });
        return status;
    }

    auto DescribeCloneState(CloneState state) -> std::string_view
    {
        switch (state)
        {
        case CloneState::Off: return "off";
        case CloneState::NoSource: return "no source (follow a player)";
        case CloneState::NoReading: return "the source node is not read in the mirror";
        case CloneState::Paused: return "paused (a draw capture is running)";
        case CloneState::Running: return "running";
        case CloneState::SourceLost: return "off: the source is gone";
        case CloneState::Failed: return "off: failed (see the log)";
        }
        return "unknown";
    }
}