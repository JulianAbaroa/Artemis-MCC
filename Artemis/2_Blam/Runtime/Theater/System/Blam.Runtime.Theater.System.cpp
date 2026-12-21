module Blam.Runtime.Theater.System;

import Common.Engine.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.System;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseBlockResult;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::QuantizedPoseObject;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Index::IndexFile;
    using Blam::Runtime::Theater::Type::Run::PlayOptions;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunSelection;

    using Blam::Layout::Pose::Type::PoseAppearance;
    using Blam::Runtime::Theater::Type::Run::PlayDirection;
    using Blam::Runtime::Theater::Type::Run::RunBlocksNeeded;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using Blam::Runtime::Theater::Type::Run::RunSpan;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::Pose::Type::k_PositionStepsPerUnit;
    using Blam::Runtime::Theater::Type::Index::k_IndexColumns;
    using Blam::Runtime::Theater::Type::Index::k_IndexMagic;
    using Blam::Runtime::Theater::Type::Index::k_IndexVersion;
    using Blam::Runtime::Theater::Type::Run::k_CoverSlackSamples;
    using Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte;

    // Columns of the fields of a line of the .gidx (k_IndexColumns).
    constexpr std::size_t k_EpisodeColumn{ 0 };
    constexpr std::size_t k_UpdateColumn{ 1 };
    constexpr std::size_t k_PidColumn{ 2 };
    constexpr std::size_t k_MatchColumn{ 3 };
    constexpr std::size_t k_TickStartColumn{ 4 };
    constexpr std::size_t k_TickEndColumn{ 5 };
    constexpr std::size_t k_PlayerColumn{ 6 };
    constexpr std::size_t k_ReturnColumn{ 7 };
    constexpr std::size_t k_TookColumn{ 8 };
    constexpr std::size_t k_CapturedColumn{ 9 };
    constexpr std::size_t k_TerminatedColumn{ 10 };

    // Bytes the heap adds to each allocation (header and rounding to 16), for WindowBytes.
    constexpr std::uint64_t k_HeapBytesPerAllocation{ 16 };

    // Fields of the first line: the magic, the version and the name of the training.
    constexpr std::size_t k_HeaderFields{ 3 };

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Index

    auto Split(std::string_view text, char separator) -> std::vector<std::string_view>
    {
        std::vector<std::string_view> parts{};
        std::size_t start{ 0 };
        while (true)
        {
            const std::size_t end{ text.find(separator, start) };
            if (end == std::string_view::npos)
            {
                parts.push_back(text.substr(start));
                return parts;
            }

            parts.push_back(text.substr(start, end - start));
            start = end + 1;
        }
    }

    // return: The whole field as an unsigned number of the base, nothing when it is empty, has another character or does not fit.
    template <typename Number>
    auto ParseUnsigned(std::string_view field, int base = 10) -> std::optional<Number>
    {
        if (field.empty()) return std::nullopt;

        Number value{};
        const auto [end, error]{ std::from_chars(field.data(), field.data() + field.size(), value, base) };
        if (error != std::errc{} || end != field.data() + field.size()) return std::nullopt;

        return value;
    }

    auto ParsePlayer(std::string_view field) -> std::optional<std::uint32_t>
    {
        if (field.starts_with("0x") || field.starts_with("0X")) field.remove_prefix(2);
        return ParseUnsigned<std::uint32_t>(field, 16);
    }

    auto ParseReturn(std::string_view field) -> std::optional<float>
    {
        if (field.empty()) return std::nullopt;

        float value{};
        const auto [end, error]{ std::from_chars(field.data(), field.data() + field.size(), value) };
        if (error != std::errc{} || end != field.data() + field.size() || !std::isfinite(value)) return std::nullopt;

        return value;
    }

    auto ParseFlag(std::string_view field) -> std::optional<bool>
    {
        if (field == "0") return false;
        if (field == "1") return true;

        return std::nullopt;
    }

    // return: The entry of a line, or why not.
    auto ParseEntry(const std::vector<std::string_view>& fields) -> std::expected<IndexEntry, std::string>
    {
        IndexEntry entry{};
        const auto failed{ [&](std::size_t column) -> std::unexpected<std::string>
            {
                return std::unexpected{ std::format("{} is not valid: '{}'", k_IndexColumns[column], fields[column]) };
            } };

        const auto episode{ ParseUnsigned<std::uint64_t>(fields[k_EpisodeColumn]) };
        if (!episode) return failed(k_EpisodeColumn);
        entry.Episode = *episode;

        const auto update{ ParseUnsigned<std::uint64_t>(fields[k_UpdateColumn]) };
        if (!update) return failed(k_UpdateColumn);
        entry.Update = *update;

        const std::array<std::pair<std::size_t, std::uint32_t*>, 4> numbers{ { { k_PidColumn, &entry.Pid }, { k_MatchColumn, &entry.MatchId },
            { k_TickStartColumn, &entry.TickStart }, { k_TickEndColumn, &entry.TickEnd } } };
        for (const auto& [column, target] : numbers)
        {
            const auto value{ ParseUnsigned<std::uint32_t>(fields[column]) };
            if (!value) return failed(column);
            *target = *value;
        }

        const auto player{ ParsePlayer(fields[k_PlayerColumn]) };
        if (!player) return failed(k_PlayerColumn);
        entry.Player = *player;

        const auto value{ ParseReturn(fields[k_ReturnColumn]) };
        if (!value) return failed(k_ReturnColumn);
        entry.Return = *value;

        const std::array<std::pair<std::size_t, bool*>, 3> flags{ { { k_TookColumn, &entry.Took }, { k_CapturedColumn, &entry.Captured },
            { k_TerminatedColumn, &entry.Terminated } } };
        for (const auto& [column, target] : flags)
        {
            const auto flag{ ParseFlag(fields[column]) };
            if (!flag) return failed(column);
            *target = *flag;
        }

        return entry;
    }

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Blocks

    auto MapVariantName(const PoseBlockInfo& block) -> std::string
    {
        const auto end{ std::ranges::find(block.MapVariantName, '\0') };
        return std::string{ block.MapVariantName.begin(), end };
    }

    // The ticks between two samples of a file, never 0.
    auto SamplePeriod(const PoseReaderState& file) -> std::uint64_t
    {
        return (std::max)(file.Info.SampleEveryTicks, 1u);
    }

    auto Overlaps(const PoseBlockInfo& a, const PoseBlockInfo& b) -> bool
    {
        return a.FirstTick <= b.LastTick && b.FirstTick <= a.LastTick;
    }

    auto IsKept(const IndexEntry& entry, const RunFilter& filter) -> bool
    {
        if (filter.FirstUpdate && entry.Update < *filter.FirstUpdate) return false;
        if (filter.LastUpdate && entry.Update > *filter.LastUpdate) return false;
        if (filter.Player && entry.Player != *filter.Player) return false;
        if (filter.Outcome == RunOutcome::Took && !entry.Took) return false;
        if (filter.Outcome == RunOutcome::Captured && !entry.Captured) return false;

        return true;
    }

    auto IsOtherMapVariant(const RunLocation& run, const RunFilter& filter) -> bool
    {
        if (filter.MapVariantHash != 0)
        {
            if (filter.IsUnknownKept && run.MapVariantHash == 0) return false;
            return run.MapVariantHash != filter.MapVariantHash;
        }

        if (!filter.MapVariantName.empty())
        {
            if (filter.IsUnknownKept && run.MapVariantName.empty()) return false;
            return run.MapVariantName != filter.MapVariantName;
        }

        return false;
    }

    // return: The objects of the agent in a frame: those its player owns (not World), the object its biped is attached to (a vehicle whose owner
    // is another player in it), and the World objects attached to one of them (the flag it carries).
    auto RunObjects(const std::vector<QuantizedPoseObject>& objects, std::uint32_t player) -> std::vector<const QuantizedPoseObject*>
    {
        std::vector<const QuantizedPoseObject*> kept{};
        std::unordered_set<std::uint32_t> handles{};
        std::unordered_set<std::uint32_t> parents{};
        for (const QuantizedPoseObject& object : objects)
        {
            if (object.Role == PoseRole::World || object.OwnerPlayer != player) continue;

            kept.push_back(&object);
            handles.insert(object.Handle);
            if (object.Role == PoseRole::Biped && object.ParentHandle != k_NoHandle) parents.insert(object.ParentHandle);
        }

        for (const QuantizedPoseObject& object : objects)
        {
            if (handles.contains(object.Handle)) continue;

            const bool isParent{ object.Role == PoseRole::Parent && parents.contains(object.Handle) };
            const bool isCarried{ object.Role == PoseRole::World && object.ParentHandle != k_NoHandle && handles.contains(object.ParentHandle) };
            if (isParent || isCarried) kept.push_back(&object);
        }

        return kept;
    }

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Play

    auto ScaleOf(const QuantizedPoseObject& object, std::size_t node) -> float
    {
        return object.Scales.empty() ? 1.0f : object.Scales[node];
    }

    auto PositionOf(const QuantizedPoseObject& object, std::size_t node, std::size_t axis) -> double
    {
        return static_cast<double>(object.Positions[node][axis]) / k_PositionStepsPerUnit;
    }

    auto Header(const QuantizedPoseObject& object) -> PoseObject
    {
        return PoseObject{ .Handle = object.Handle, .OwnerPlayer = object.OwnerPlayer, .ParentHandle = object.ParentHandle, .Role = object.Role,
            .Part = object.Part, .Team = object.Team, .DefinitionIndex = object.DefinitionIndex };
    }

    auto Held(const QuantizedPoseObject& object) -> PoseObject
    {
        PoseObject held{ Header(object) };
        held.Nodes.resize(object.Positions.size());
        for (std::size_t node{ 0 }; node < held.Nodes.size(); ++node)
        {
            BoneMatrix& matrix{ held.Nodes[node] };
            matrix.Scale = ScaleOf(object, node);
            matrix.Rotation = Blam::Layout::Pose::System::DequantizeRotation(object.Rotations[node]);
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                matrix.Translation[axis] = Blam::Layout::Pose::System::DequantizePosition(object.Positions[node][axis]);
            }
        }

        return held;
    }

    auto Blended(const QuantizedPoseObject& a, const QuantizedPoseObject& b, double fraction) -> PoseObject
    {
        PoseObject blended{ Header(a) };
        blended.Nodes.resize(a.Positions.size());
        for (std::size_t node{ 0 }; node < blended.Nodes.size(); ++node)
        {
            BoneMatrix& matrix{ blended.Nodes[node] };
            matrix.Scale = static_cast<float>(std::lerp(static_cast<double>(ScaleOf(a, node)), static_cast<double>(ScaleOf(b, node)), fraction));
            const std::array<double, 4> from{ Blam::Layout::Pose::System::DequantizeQuaternion(a.Rotations[node]) };
            const std::array<double, 4> to{ Blam::Layout::Pose::System::DequantizeQuaternion(b.Rotations[node]) };
            matrix.Rotation = Common::Math::System::RotationOfQuaternion(Common::Math::System::Slerp(from, to, fraction));
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                matrix.Translation[axis] = static_cast<float>(std::lerp(PositionOf(a, node, axis), PositionOf(b, node, axis), fraction));
            }
        }

        return blended;
    }

    // return: The distance the root of an object moved between two samples, in world units.
    auto RootStep(const QuantizedPoseObject& a, const QuantizedPoseObject& b) -> double
    {
        double sum{ 0.0 };
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            const double delta{ PositionOf(b, 0, axis) - PositionOf(a, 0, axis) };
            sum += delta * delta;
        }

        return std::sqrt(sum);
    }

    // return: The block of the run in the index of its file, null when the file is not among those given or has no such block.
    auto InfoOf(std::span<const PoseReaderState> files, const RunBlock& block) -> const PoseBlockInfo*
    {
        if (block.File >= files.size() || block.Block >= files[block.File].Blocks.size()) return nullptr;

        return &files[block.File].Blocks[block.Block];
    }

    // return: The position of a block in the blocks of the run, or the size when it is not there.
    auto PositionIn(const RunLocation& run, const RunBlock& block) -> std::size_t
    {
        return static_cast<std::size_t>(std::ranges::find(run.Blocks, block) - run.Blocks.begin());
    }

    // return: The bytes of a vector's allocation: its capacity and the heap overhead, nothing when it holds none.
    template <typename Element>
    auto AllocationBytes(const std::vector<Element>& vector) -> std::uint64_t
    {
        if (vector.capacity() == 0) return 0;

        return (static_cast<std::uint64_t>(vector.capacity()) * sizeof(Element)) + k_HeapBytesPerAllocation;
    }

    auto AppearanceBytes(const PoseAppearance& appearance) -> std::uint64_t
    {
        return AllocationBytes(appearance.Colors) + AllocationBytes(appearance.Regions);
    }

    auto IsCovered(const std::vector<RunSpan>& spans, double tick) -> bool
    {
        return std::ranges::any_of(spans, [tick](const RunSpan& span)
            {
                return static_cast<double>(span.First) <= tick && tick < static_cast<double>(span.Last);
            });
    }

    auto HoldSample(RunPose& pose, const RunSample& sample) -> void
    {
        pose.Phase = RunPhase::Playing;
        for (const QuantizedPoseObject& object : sample.Objects) pose.Objects.push_back(Held(object));
        pose.Held = pose.Objects.size();
    }
}

namespace Blam::Runtime::Theater::System
{
    auto ParseIndex(std::string_view text) -> Type::Index::IndexFile
    {
        IndexFile file{};
        std::vector<std::string_view> lines{ Split(text, '\n') };
        if (!lines.empty() && lines.back().empty()) lines.pop_back();
        for (std::string_view& line : lines)
        {
            if (line.ends_with('\r')) line.remove_suffix(1);
        }

        const auto refuse{ [&](std::string reason) -> IndexFile
            {
                return IndexFile{ .Reason = std::move(reason) };
            } };

        const std::vector<std::string_view> first{ lines.empty() ? std::vector<std::string_view>{} : Split(lines[0], '\t') };
        if (first.size() != k_HeaderFields || first[0] != k_IndexMagic || first[1] != std::to_string(k_IndexVersion))
        {
            return refuse(std::format("line 1: not a .gidx of version {}", k_IndexVersion));
        }
        file.TrainingName = std::string{ first[2] };

        if (lines.size() < 2 || !std::ranges::equal(Split(lines[1], '\t'), k_IndexColumns))
        {
            return refuse("line 2: not the columns of a .gidx");
        }

        for (std::size_t line{ 2 }; line < lines.size(); ++line)
        {
            const std::vector<std::string_view> fields{ Split(lines[line], '\t') };
            if (fields.size() < k_IndexColumns.size())
            {
                return refuse(std::format("line {}: {} fields, {} expected", line + 1, fields.size(), k_IndexColumns.size()));
            }

            auto entry{ ParseEntry(fields) };
            if (!entry) return refuse(std::format("line {}: {}", line + 1, entry.error()));
            file.Entries.push_back(*entry);
        }

        return file;
    }

    auto LocateRun(std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, const Type::Index::IndexEntry& entry)
        -> Type::Run::RunLocation
    {
        RunLocation run{ .Entry = entry };

        // The blocks taken so far, with their file, to find the same ticks in another file.
        std::vector<std::pair<std::size_t, const PoseBlockInfo*>> taken{};
        for (std::size_t file{ 0 }; file < files.size(); ++file)
        {
            const PoseReaderState& state{ files[file] };
            if (!state.IsOpen || state.Info.Pid != entry.Pid) continue;

            const std::uint64_t margin{ SamplePeriod(state) };
            for (std::size_t block{ 0 }; block < state.Blocks.size(); ++block)
            {
                const PoseBlockInfo& info{ state.Blocks[block] };
                if (info.MatchId != entry.MatchId || info.FrameCount == 0) continue;
                if (info.FirstTick > entry.TickEnd + margin || info.LastTick + margin < entry.TickStart) continue;

                const bool isOtherFile{ std::ranges::any_of(taken, [&](const auto& other)
                    {
                        return other.first != file && Overlaps(*other.second, info);
                    }) };
                if (isOtherFile)
                {
                    run.IsAmbiguous = true;
                    continue;
                }

                taken.emplace_back(file, &info);
                run.Blocks.push_back(RunBlock{ .File = file, .Block = block });
            }
        }

        if (run.Blocks.empty()) return run;

        const auto infoOf{ [&](const RunBlock& block) -> const PoseBlockInfo&
            {
                return files[block.File].Blocks[block.Block];
            } };
        std::ranges::stable_sort(run.Blocks, {}, [&](const RunBlock& block) { return infoOf(block).FirstTick; });

        const PoseReaderState& first{ files[run.Blocks.front().File] };
        run.MapId = infoOf(run.Blocks.front()).MapId;
        run.SampleEveryTicks = first.Info.SampleEveryTicks;
        for (const RunBlock& block : run.Blocks)
        {
            const PoseBlockInfo& info{ infoOf(block) };
            if (run.MapVariantHash == 0) run.MapVariantHash = info.MapVariantHash;
            if (run.MapVariantName.empty()) run.MapVariantName = MapVariantName(info);
        }

        // Complete when the blocks reach both ends of the run and follow one another with no hole, within the slack.
        const std::uint64_t slack{ k_CoverSlackSamples * SamplePeriod(first) };
        bool isComplete{ infoOf(run.Blocks.front()).FirstTick <= entry.TickStart + slack &&
            infoOf(run.Blocks.back()).LastTick + slack >= entry.TickEnd };
        for (std::size_t index{ 1 }; index < run.Blocks.size(); ++index)
        {
            if (infoOf(run.Blocks[index]).FirstTick > infoOf(run.Blocks[index - 1]).LastTick + slack) isComplete = false;
        }
        run.IsComplete = isComplete;

        return run;
    }

    auto SelectRuns(std::span<const Type::Index::IndexEntry> entries, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files,
        const Type::Run::RunFilter& filter) -> Type::Run::RunSelection
    {
        RunSelection selection{};
        for (const IndexEntry& entry : entries)
        {
            if (entry.TickEnd < entry.TickStart)
            {
                ++selection.Invalid;
                continue;
            }

            if (!IsKept(entry, filter))
            {
                ++selection.Filtered;
                continue;
            }

            RunLocation run{ Blam::Runtime::Theater::System::LocateRun(files, entry) };
            if (run.Blocks.empty())
            {
                ++selection.WithoutPoses;
                continue;
            }

            if (IsOtherMapVariant(run, filter))
            {
                ++selection.OtherMapVariant;
                continue;
            }

            selection.Runs.push_back(std::move(run));
        }

        if (filter.Best != 0)
        {
            std::ranges::stable_sort(selection.Runs, [](const RunLocation& a, const RunLocation& b)
                {
                    if (a.Entry.Return != b.Entry.Return) return a.Entry.Return > b.Entry.Return;
                    if (a.Entry.Episode != b.Entry.Episode) return a.Entry.Episode < b.Entry.Episode;
                    return a.Entry.Player < b.Entry.Player;
                });
            if (selection.Runs.size() > filter.Best) selection.Runs.resize(filter.Best);
        }

        return selection;
    }

    auto DistributeBlock(const Blam::Layout::Pose::Type::PoseBlockResult& block, const Type::Run::RunBlock& where,
        std::span<const Type::Run::RunLocation* const> runs) -> std::vector<Type::Run::RunShare>
    {
        std::vector<RunShare> shares(runs.size());
        for (RunShare& share : shares) share.Block = where;

        if (!block.Reason.empty())
        {
            for (RunShare& share : shares) share.Error = std::format("block {} of file {}: {}", where.Block, where.File, block.Reason);
            return shares;
        }

        for (std::size_t index{ 0 }; index < runs.size(); ++index)
        {
            const RunLocation& run{ *runs[index] };
            RunShare& share{ shares[index] };
            const std::uint64_t margin{ (std::max)(run.SampleEveryTicks, 1u) };
            const std::uint64_t first{ run.Entry.TickStart >= margin ? run.Entry.TickStart - margin : 0 };
            const std::uint64_t last{ run.Entry.TickEnd + margin };

            for (const auto& frame : block.Frames)
            {
                if (frame.MatchId != run.Entry.MatchId || frame.GameTick < first || frame.GameTick > last) continue;

                RunSample sample{ .GameTick = frame.GameTick };
                for (const QuantizedPoseObject* object : RunObjects(frame.Objects, run.Entry.Player))
                {
                    QuantizedPoseObject kept{ *object };
                    if (kept.Appearance && !share.Appearances.contains(kept.Handle))
                    {
                        share.Appearances.emplace(kept.Handle, *kept.Appearance);
                    }
                    kept.Appearance.reset();
                    sample.Objects.push_back(std::move(kept));
                }
                share.Samples.push_back(std::move(sample));
            }
        }

        return shares;
    }

    auto MakeWindow(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files,
        std::vector<Type::Run::RunShare> shares) -> Type::Run::RunRecording
    {
        RunRecording recording{ .Location = run, .IsWindow = true };

        // Shares in the order of the blocks of the run, the ones that are not of it left out.
        std::vector<std::pair<std::size_t, RunShare*>> ordered{};
        for (RunShare& share : shares)
        {
            const std::size_t position{ PositionIn(run, share.Block) };
            if (position < run.Blocks.size()) ordered.emplace_back(position, &share);
        }
        std::ranges::stable_sort(ordered, {}, &std::pair<std::size_t, RunShare*>::first);

        for (const auto& [position, share] : ordered)
        {
            if (!share->Error.empty())
            {
                recording.Errors.push_back(share->Error);
                continue;
            }

            for (RunSample& sample : share->Samples) recording.Samples.push_back(std::move(sample));
            for (auto& [handle, appearance] : share->Appearances) recording.Appearances.emplace(handle, std::move(appearance));
        }

        // Blocks are in tick order, but two of them (or a clock that went back) can repeat a tick: the first one read stays.
        std::ranges::stable_sort(recording.Samples, {}, &RunSample::GameTick);
        const auto repeated{ std::ranges::unique(recording.Samples, {}, &RunSample::GameTick) };
        recording.Samples.erase(repeated.begin(), repeated.end());

        // The ticks the blocks answer: the first block of the run reaches back to 0 and the last one on without end, and blocks that follow each
        // other join (a pose between the last frame of one and the first of the next blends the two).
        std::optional<std::size_t> previous{};
        for (const auto& [position, share] : ordered)
        {
            const PoseBlockInfo* info{ InfoOf(files, run.Blocks[position]) };
            if (info == nullptr) continue;

            const std::uint64_t first{ position == 0 ? 0 : info->FirstTick };
            const std::uint64_t last{ position + 1 == run.Blocks.size() ? (std::uint64_t{ 1 } << 32) : info->LastTick };
            if (previous && *previous + 1 == position && !recording.Covered.empty())
            {
                recording.Covered.back().Last = last;
            }
            else
            {
                recording.Covered.push_back(RunSpan{ .First = first, .Last = last });
            }
            previous = position;
        }

        return recording;
    }

    auto NeededBlocks(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, double seconds,
        Type::Run::PlayDirection direction) -> Type::Run::RunBlocksNeeded
    {
        RunBlocksNeeded needed{};
        std::vector<std::pair<const RunBlock*, const PoseBlockInfo*>> known{};
        for (const RunBlock& block : run.Blocks)
        {
            if (const PoseBlockInfo * info{ InfoOf(files, block) }; info != nullptr) known.emplace_back(&block, info);
        }
        if (known.empty()) return needed;

        const double elapsed{ std::isfinite(seconds) ? (std::max)(seconds, 0.0) : 0.0 };
        const double tick{ static_cast<double>(run.Entry.TickStart) + (elapsed * static_cast<double>(k_TicksPerSecond)) };

        std::size_t current{ 0 };
        for (std::size_t index{ 0 }; index < known.size(); ++index)
        {
            if (static_cast<double>(known[index].second->FirstTick) <= tick) current = index;
        }

        const PoseBlockInfo& info{ *known[current].second };
        needed.Required.push_back(*known[current].first);
        if (tick >= static_cast<double>(info.LastTick))
        {
            if (current + 1 < known.size()) needed.Required.push_back(*known[current + 1].first);
            return needed;
        }

        const double middle{ (static_cast<double>(info.FirstTick) + static_cast<double>(info.LastTick)) / 2.0 };
        if (direction == PlayDirection::Forward && tick >= middle && current + 1 < known.size())
        {
            needed.Prefetch.push_back(*known[current + 1].first);
        }
        if (direction == PlayDirection::Backward && tick < middle && current > 0)
        {
            needed.Prefetch.push_back(*known[current - 1].first);
        }

        return needed;
    }

    auto WindowBytes(const Type::Run::RunRecording& recording) -> std::uint64_t
    {
        std::uint64_t bytes{ AllocationBytes(recording.Samples) };
        for (const RunSample& sample : recording.Samples)
        {
            bytes += AllocationBytes(sample.Objects);
            for (const QuantizedPoseObject& object : sample.Objects)
            {
                bytes += AllocationBytes(object.Positions) + AllocationBytes(object.Rotations) + AllocationBytes(object.Scales);
            }
        }

        for (const auto& [handle, appearance] : recording.Appearances) bytes += sizeof(appearance) + AppearanceBytes(appearance);

        return bytes;
    }

    auto EstimateWindowBytes(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::uint64_t
    {
        // The bytes of each block that are of this run: its raw bytes by the part of the ticks of the block the run covers.
        std::vector<double> bytes{};
        for (const RunBlock& block : run.Blocks)
        {
            const PoseBlockInfo* info{ InfoOf(files, block) };
            if (info == nullptr) continue;

            const double period{ static_cast<double>((std::max)(files[block.File].Info.SampleEveryTicks, 1u)) };
            const double blockFirst{ static_cast<double>(info->FirstTick) };
            const double blockLast{ static_cast<double>(info->LastTick) + period };
            const double overlap{ (std::min)(blockLast, static_cast<double>(run.Entry.TickEnd) + period) -
                (std::max)(blockFirst, static_cast<double>(run.Entry.TickStart) - period) };
            const double fraction{ std::clamp(overlap / (blockLast - blockFirst), 0.0, 1.0) };
            bytes.push_back(static_cast<double>(info->RawBytes) * fraction * k_DecodedBytesPerRawByte);
        }

        double largest{};
        for (std::size_t index{ 0 }; index < bytes.size(); ++index)
        {
            largest = (std::max)(largest, bytes[index] + (index + 1 < bytes.size() ? bytes[index + 1] : 0.0));
        }

        return static_cast<std::uint64_t>(std::ceil(largest));
    }

    auto ReadRuns(std::span<const Type::Run::RunLocation> runs, std::span<std::istream* const> streams,
        std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::vector<Type::Run::RunRecording>
    {
        // The runs that use each block, by file and block: each block is read once and shared out as soon as it is read.
        std::map<std::pair<std::size_t, std::size_t>, std::vector<std::size_t>> users{};
        for (std::size_t index{ 0 }; index < runs.size(); ++index)
        {
            for (const RunBlock& block : runs[index].Blocks) users[{ block.File, block.Block }].push_back(index);
        }

        std::vector<std::vector<RunShare>> shares(runs.size());
        for (const auto& [key, runIndices] : users)
        {
            const RunBlock block{ .File = key.first, .Block = key.second };
            PoseBlockResult result{};
            if (block.File >= files.size() || block.File >= streams.size() || streams[block.File] == nullptr)
            {
                result.Reason = std::format("file {} has no stream", block.File);
            }
            else
            {
                result = Blam::Layout::Pose::System::ReadBlock(*streams[block.File], files[block.File], block.Block);
            }

            std::vector<const RunLocation*> sharing{};
            for (const std::size_t index : runIndices) sharing.push_back(&runs[index]);

            std::vector<RunShare> given{ Blam::Runtime::Theater::System::DistributeBlock(result, block, sharing) };
            for (std::size_t index{ 0 }; index < runIndices.size(); ++index) shares[runIndices[index]].push_back(std::move(given[index]));
        }

        std::vector<RunRecording> recordings{};
        recordings.reserve(runs.size());
        for (std::size_t index{ 0 }; index < runs.size(); ++index)
        {
            RunRecording recording{ Blam::Runtime::Theater::System::MakeWindow(runs[index], files, std::move(shares[index])) };
            recording.IsWindow = false;
            recording.Covered.clear();
            recordings.push_back(std::move(recording));
        }

        return recordings;
    }

    auto RunSeconds(const Type::Run::RunLocation& run) -> double
    {
        if (run.Entry.TickEnd < run.Entry.TickStart) return 0.0;

        return static_cast<double>(run.Entry.TickEnd - run.Entry.TickStart) / static_cast<double>(k_TicksPerSecond);
    }

    auto Advance(const Type::Clock::TheaterClock& clock, double realSeconds) -> Type::Clock::TheaterClock
    {
        if (clock.IsPaused || !std::isfinite(realSeconds) || !std::isfinite(clock.Speed)) return clock;

        return Blam::Runtime::Theater::System::Seek(clock, clock.Seconds + (realSeconds * clock.Speed));
    }

    auto Seek(const Type::Clock::TheaterClock& clock, double seconds) -> Type::Clock::TheaterClock
    {
        TheaterClock moved{ clock };
        moved.Seconds = std::isfinite(seconds) ? (std::max)(seconds, 0.0) : 0.0;
        return moved;
    }

    auto PoseAt(const Type::Run::RunRecording& recording, double seconds, const Type::Run::PlayOptions& options) -> Type::Run::RunPose
    {
        const IndexEntry& entry{ recording.Location.Entry };
        const double elapsed{ std::isfinite(seconds) ? (std::max)(seconds, 0.0) : 0.0 };
        RunPose pose{ .GameTick = static_cast<double>(entry.TickStart) + (elapsed * static_cast<double>(k_TicksPerSecond)) };
        if (entry.TickEnd < entry.TickStart || pose.GameTick > static_cast<double>(entry.TickEnd))
        {
            pose.Phase = RunPhase::Ended;
            return pose;
        }

        if (recording.IsWindow && !IsCovered(recording.Covered, pose.GameTick))
        {
            pose.Phase = RunPhase::Pending;
            return pose;
        }

        const std::vector<RunSample>& samples{ recording.Samples };
        const auto later{ std::ranges::upper_bound(samples, pose.GameTick, {}, [](const RunSample& sample)
            {
                return static_cast<double>(sample.GameTick);
            }) };
        const double maxGap{ static_cast<double>(options.MaxGapTicks) };

        // Before the first sample (the recorder starts within a sample of the run): the first one is held.
        if (later == samples.begin())
        {
            if (later != samples.end() && static_cast<double>(later->GameTick) - pose.GameTick <= maxGap) HoldSample(pose, *later);
            return pose;
        }

        const RunSample& a{ *std::prev(later) };
        const double sinceA{ pose.GameTick - static_cast<double>(a.GameTick) };
        const bool isHole{ later == samples.end() || static_cast<double>(later->GameTick - a.GameTick) > maxGap };
        if (isHole)
        {
            if (sinceA <= maxGap) HoldSample(pose, a);
            return pose;
        }

        const RunSample& b{ *later };
        const double gap{ static_cast<double>(b.GameTick - a.GameTick) };
        const double fraction{ sinceA / gap };
        const double maxStep{ static_cast<double>(options.TeleportStepPerTick) * gap };

        std::unordered_map<std::uint32_t, const QuantizedPoseObject*> next{};
        for (const QuantizedPoseObject& object : b.Objects) next.emplace(object.Handle, &object);

        pose.Phase = RunPhase::Playing;
        for (const QuantizedPoseObject& object : a.Objects)
        {
            const auto found{ next.find(object.Handle) };
            const bool isBlended{ found != next.end() && found->second->Positions.size() == object.Positions.size() && !object.Positions.empty() &&
                found->second->Rotations.size() == object.Rotations.size() && RootStep(object, *found->second) <= maxStep };
            if (isBlended)
            {
                pose.Objects.push_back(Blended(object, *found->second, fraction));
                ++pose.Blended;
            }
            else
            {
                pose.Objects.push_back(Held(object));
                ++pose.Held;
            }
        }

        return pose;
    }
}