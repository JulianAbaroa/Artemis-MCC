module Blam.Runtime.Theater.System;

import Common.Engine.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.System;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Index::IndexFile;
    using Blam::Runtime::Theater::Type::Run::PlayOptions;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunInstant;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunSelection;
    using Blam::Runtime::Theater::Type::Run::RunScope;

    using Blam::Runtime::Theater::Type::Run::PlayDirection;
    using Blam::Runtime::Theater::Type::Run::RunBlocksNeeded;
    using Blam::Runtime::Theater::Type::Run::RunPart;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using Blam::Runtime::Theater::Type::Run::RunSpan;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::Pose::Type::k_PositionStepsPerUnit;
    using Blam::Runtime::Theater::Type::Index::k_IndexColumns;
    using Blam::Runtime::Theater::Type::Index::k_IndexMagic;
    using Blam::Runtime::Theater::Type::Index::k_IndexMapColumn;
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

    // Bytes the heap adds to each allocation (header and rounding to 16), for WindowBytes and BlockBytes.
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

    // Appends to kept the objects of the agent in a frame: those its player owns (not World), the object its biped is attached to (a vehicle whose owner
    // is another player in it), and the World objects attached to one of them (the flag it carries).
    // param handles, parents: Scratch, cleared here: a frame has few objects, so they are searched in a line and nothing is allocated by frame.
    auto RunObjects(std::span<const PoseBlockObject> objects, std::uint32_t player, std::vector<std::uint32_t>& handles,
        std::vector<std::uint32_t>& parents, std::vector<const PoseBlockObject*>& kept) -> void
    {
        handles.clear();
        parents.clear();
        for (const PoseBlockObject& object : objects)
        {
            if (object.Role == PoseRole::World || object.OwnerPlayer != player) continue;

            kept.push_back(&object);
            handles.push_back(object.Handle);
            if (object.Role == PoseRole::Biped && object.ParentHandle != k_NoHandle) parents.push_back(object.ParentHandle);
        }

        for (const PoseBlockObject& object : objects)
        {
            if (std::ranges::find(handles, object.Handle) != handles.end()) continue;

            const bool isParent{ object.Role == PoseRole::Parent && std::ranges::find(parents, object.Handle) != parents.end() };
            const bool isCarried{ object.Role == PoseRole::World && object.ParentHandle != k_NoHandle &&
                std::ranges::find(handles, object.ParentHandle) != handles.end() };
            if (isParent || isCarried) kept.push_back(&object);
        }
    }

    // Appends to kept the objects of a player of a film in a frame: those it owns. A vehicle (Parent) is given to each one that rides it, so it is not of them.
    auto FilmPlayerObjects(std::span<const PoseBlockObject> objects, std::uint32_t player, std::vector<const PoseBlockObject*>& kept) -> void
    {
        for (const PoseBlockObject& object : objects)
        {
            const bool isOwn{ object.Role == PoseRole::Biped || object.Role == PoseRole::Child };
            if (isOwn && object.OwnerPlayer == player) kept.push_back(&object);
        }
    }

    // Appends to kept the objects of a frame of a film that are of no player, each once.
    // param handles: Scratch, cleared here.
    auto FilmWorldObjects(std::span<const PoseBlockObject> objects, std::vector<std::uint32_t>& handles, std::vector<const PoseBlockObject*>& kept) -> void
    {
        handles.clear();
        for (const PoseBlockObject& object : objects)
        {
            const bool isLoose{ object.Role == PoseRole::World || object.Role == PoseRole::Parent };
            if (!isLoose || std::ranges::find(handles, object.Handle) != handles.end()) continue;

            handles.push_back(object.Handle);
            kept.push_back(&object);
        }
    }

    // return: Whether the game did not draw the object: it was hidden, or an object it hangs from was (the weapon a soldier put away to drive).
    auto IsHidden(std::span<const PoseBlockObject> objects, const PoseBlockObject& object) -> bool
    {
        const PoseBlockObject* link{ &object };
        // note: A chain as long as the frame has a loop in it.
        for (std::size_t step{ 0 }; step < objects.size(); ++step)
        {
            if (link->IsHidden) return true;
            if (link->ParentHandle == k_NoHandle) return false;

            const auto parent{ std::ranges::find(objects, link->ParentHandle, &PoseBlockObject::Handle) };
            if (parent == objects.end()) return false;
            link = &*parent;
        }

        return false;
    }

    // Puts the objects of each frame of a block in the order of how many of its frames have them, the most first. The engine keeps things of a ghost by its place in the
    // list, its light above all, so a grenade that is there for a moment goes last and moves no other.
    auto OrderByPresence(std::span<const PoseBlockObject*> objects, std::span<const std::pair<std::uint32_t, std::size_t>> frames) -> void
    {
        std::unordered_map<std::uint32_t, std::size_t> presence{};
        for (const PoseBlockObject* object : objects) ++presence[object->Handle];

        std::size_t offset{ 0 };
        for (const std::size_t count : frames | std::views::values)
        {
            std::ranges::stable_sort(objects.subspan(offset, count), std::ranges::greater{}, [&presence](const PoseBlockObject* object) { return presence.at(object->Handle); });
            offset += count;
        }
    }

    // ------------------------------------------------------------------------------------------------------------------------------------------
    // Play

    auto ScaleOf(const PoseBlockObject& object, std::size_t node) -> float
    {
        return object.Scales.empty() ? 1.0f : object.Scales[node];
    }

    auto PositionOf(const PoseBlockObject& object, std::size_t node, std::size_t axis) -> double
    {
        return static_cast<double>(object.Positions[node][axis]) / k_PositionStepsPerUnit;
    }

    // Writes into nodes the matrices of the object as its sample has them.
    auto Held(const PoseBlockObject& object, std::vector<BoneMatrix>& nodes) -> void
    {
        nodes.resize(object.Positions.size());
        for (std::size_t node{ 0 }; node < nodes.size(); ++node)
        {
            BoneMatrix& matrix{ nodes[node] };
            matrix.Scale = ScaleOf(object, node);
            matrix.Rotation = Blam::Layout::Pose::System::DequantizeRotation(object.Rotations[node]);
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                matrix.Translation[axis] = Blam::Layout::Pose::System::DequantizePosition(object.Positions[node][axis]);
            }
        }
    }

    // Writes into nodes the matrices of the object between two samples.
    auto Blended(const PoseBlockObject& a, const PoseBlockObject& b, double fraction, std::vector<BoneMatrix>& nodes) -> void
    {
        nodes.resize(a.Positions.size());
        for (std::size_t node{ 0 }; node < nodes.size(); ++node)
        {
            BoneMatrix& matrix{ nodes[node] };
            matrix.Scale = static_cast<float>(std::lerp(static_cast<double>(ScaleOf(a, node)), static_cast<double>(ScaleOf(b, node)), fraction));
            const std::array<double, 4> from{ Blam::Layout::Pose::System::DequantizeQuaternion(a.Rotations[node]) };
            const std::array<double, 4> to{ Blam::Layout::Pose::System::DequantizeQuaternion(b.Rotations[node]) };
            matrix.Rotation = Common::Math::System::RotationOfQuaternion(Common::Math::System::Slerp(from, to, fraction));
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                matrix.Translation[axis] = static_cast<float>(std::lerp(PositionOf(a, node, axis), PositionOf(b, node, axis), fraction));
            }
        }
    }

    // return: The distance the root of an object moved between two samples, in world units.
    auto RootStep(const PoseBlockObject& a, const PoseBlockObject& b) -> double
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

    // return: Whether a sample points into the objects of a part. A sample with no objects points nowhere.
    auto PointsInto(const RunSample& sample, const RunPart& part) -> bool
    {
        if (sample.Objects.empty()) return false;

        const std::less<const PoseBlockObject* const*> isBefore{};
        const PoseBlockObject* const* const first{ part.Objects.data() };
        return !isBefore(sample.Objects.data(), first) && isBefore(sample.Objects.data(), first + part.Objects.size());
    }

    // Sets the ticks a window answers: those of its blocks, the first block of the run reaching back to 0 and the last one on without end, and blocks
    // that follow each other joined (a pose between the last frame of one and the first of the next blends the two).
    auto Cover(RunRecording& window, std::span<const PoseReaderState> files) -> void
    {
        const RunLocation& run{ window.Location };
        window.Covered.clear();
        std::optional<std::size_t> previous{};
        for (const RunBlock& block : window.Blocks)
        {
            const std::size_t position{ PositionIn(run, block) };
            const PoseBlockInfo* info{ InfoOf(files, block) };
            if (info == nullptr) continue;

            const std::uint64_t first{ position == 0 ? 0 : info->FirstTick };
            const std::uint64_t last{ position + 1 == run.Blocks.size() ? (std::uint64_t{ 1 } << 32) : info->LastTick };
            if (previous && *previous + 1 == position && !window.Covered.empty())
            {
                window.Covered.back().Last = last;
            }
            else
            {
                window.Covered.push_back(RunSpan{ .First = first, .Last = last });
            }
            previous = position;
        }
    }

    auto IsCovered(const std::vector<RunSpan>& spans, double tick) -> bool
    {
        return std::ranges::any_of(spans, [tick](const RunSpan& span)
            {
                return static_cast<double>(span.First) <= tick && tick < static_cast<double>(span.Last);
            });
    }

    auto HoldSample(RunInstant& instant, const RunSample& sample) -> void
    {
        instant.Phase = RunPhase::Playing;
        instant.Sample = &sample;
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

        const std::vector<std::string_view> columns{ lines.size() < 2 ? std::vector<std::string_view>{} : Split(lines[1], '\t') };
        const bool hasMap{ columns.size() == k_IndexColumns.size() + 1 && columns.back() == k_IndexMapColumn };
        if ((columns.size() != k_IndexColumns.size() && !hasMap) || !std::ranges::equal(k_IndexColumns, columns | std::views::take(k_IndexColumns.size())))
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
            if (hasMap && fields.size() > k_IndexColumns.size()) entry->MapVariantName = std::string{ fields[k_IndexColumns.size()] };
            file.Entries.push_back(std::move(*entry));
        }

        return file;
    }

    auto LocateRun(std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, const Type::Index::IndexEntry& entry)
        -> Type::Run::RunLocation
    {
        // note: The map of the index goes before the one of the blocks: the first block may end in the round before, played on another map variant.
        RunLocation run{ .Entry = entry, .MapVariantName = entry.MapVariantName };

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

    auto DistributeBlock(std::shared_ptr<const Blam::Layout::Pose::Type::PoseBlock> block, const Type::Run::RunBlock& where,
        std::span<const Type::Run::RunLocation* const> runs) -> std::vector<Type::Run::RunShare>
    {
        std::vector<RunShare> shares(runs.size());
        for (RunShare& share : shares) share.Block = where;

        if (!block->Reason.empty())
        {
            for (RunShare& share : shares) share.Error = std::format("block {} of file {}: {}", where.Block, where.File, block->Reason);
            return shares;
        }

        // Scratch of the runs, one after another: the objects of a run, the tick and the count of each of its frames, and those of RunObjects.
        std::vector<const PoseBlockObject*> objects{};
        std::vector<std::pair<std::uint32_t, std::size_t>> frames{};
        std::vector<std::uint32_t> handles{};
        std::vector<std::uint32_t> parents{};
        for (std::size_t index{ 0 }; index < runs.size(); ++index)
        {
            const RunLocation& run{ *runs[index] };
            RunShare& share{ shares[index] };
            const std::uint64_t margin{ (std::max)(run.SampleEveryTicks, 1u) };
            const std::uint64_t first{ run.Entry.TickStart >= margin ? run.Entry.TickStart - margin : 0 };
            const std::uint64_t last{ run.Entry.TickEnd + margin };

            objects.clear();
            frames.clear();
            for (const auto& frame : block->Frames)
            {
                if (frame.MatchId != run.Entry.MatchId || frame.GameTick < first || frame.GameTick > last) continue;

                const std::size_t before{ objects.size() };
                switch (run.Scope)
                {
                case RunScope::FilmPlayer: FilmPlayerObjects(frame.Objects, run.Entry.Player, objects); break;
                case RunScope::FilmWorld: FilmWorldObjects(frame.Objects, handles, objects); break;
                case RunScope::Agent:
                default: RunObjects(frame.Objects, run.Entry.Player, handles, parents, objects); break;
                }

                if (std::ranges::any_of(frame.Objects, &PoseBlockObject::IsHidden))
                {
                    const auto first{ objects.begin() + static_cast<std::ptrdiff_t>(before) };
                    objects.erase(std::remove_if(first, objects.end(), [&frame](const PoseBlockObject* object) { return IsHidden(frame.Objects, *object); }), objects.end());
                }
                frames.emplace_back(frame.GameTick, objects.size() - before);
            }
            if (run.Scope == RunScope::FilmWorld) OrderByPresence(objects, frames);

            // The samples point into the list of the part, so it is whole before the first one is made.
            const std::shared_ptr<RunPart> part{ std::make_shared<RunPart>() };
            part->Poses = block;
            part->Objects.assign(objects.begin(), objects.end());

            share.Samples.reserve(frames.size());
            const std::span<const PoseBlockObject* const> all{ part->Objects };
            std::size_t offset{ 0 };
            for (const auto& [tick, count] : frames)
            {
                share.Samples.push_back(RunSample{ .GameTick = tick, .Objects = all.subspan(offset, count) });
                offset += count;
            }
            share.Part = part;
        }

        return shares;
    }

    auto ExtendWindow(Type::Run::RunRecording& window, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, Type::Run::RunShare share) -> void
    {
        const RunLocation& run{ window.Location };
        const std::size_t position{ PositionIn(run, share.Block) };
        if (position >= run.Blocks.size() || std::ranges::find(window.Blocks, share.Block) != window.Blocks.end()) return;

        const auto next{ std::ranges::find_if(window.Blocks, [&](const RunBlock& block) { return PositionIn(run, block) > position; }) };
        const std::ptrdiff_t place{ next - window.Blocks.begin() };
        window.Blocks.insert(next, share.Block);
        window.Parts.insert(window.Parts.begin() + place, std::move(share.Part));

        if (!share.Error.empty())
        {
            if (std::ranges::find(window.Errors, share.Error) == window.Errors.end()) window.Errors.push_back(std::move(share.Error));
        }
        else
        {
            // Blocks are in tick order, but two of them (or a clock that went back) can repeat a tick: the first one read stays.
            std::ranges::stable_sort(share.Samples, {}, &RunSample::GameTick);
            const std::ptrdiff_t middle{ static_cast<std::ptrdiff_t>(window.Samples.size()) };
            window.Samples.insert(window.Samples.end(), share.Samples.begin(), share.Samples.end());
            std::ranges::inplace_merge(window.Samples.begin(), window.Samples.begin() + middle, window.Samples.end(), {}, &RunSample::GameTick);
            const auto repeated{ std::ranges::unique(window.Samples, {}, &RunSample::GameTick) };
            window.Samples.erase(repeated.begin(), repeated.end());
        }

        Cover(window, files);
    }

    auto TrimWindow(Type::Run::RunRecording& window, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files,
        std::span<const Type::Run::RunBlock> keep) -> void
    {
        const std::vector<RunBlock> held{ window.Blocks };
        bool isDropped{ false };
        for (const RunBlock& block : held)
        {
            if (std::ranges::find(keep, block) != keep.end()) continue;

            const std::ptrdiff_t place{ std::ranges::find(window.Blocks, block) - window.Blocks.begin() };
            const RunPart* part{ window.Parts[place].get() };
            const PoseBlockInfo* info{ InfoOf(files, block) };
            // A sample of the dropped part out of the ticks of its block goes too: it would be left pointing at freed memory.
            std::erase_if(window.Samples, [info, part](const RunSample& sample)
                {
                    const bool isOfTheTicks{ info != nullptr && sample.GameTick >= info->FirstTick && sample.GameTick <= info->LastTick };
                    return isOfTheTicks || (part != nullptr && PointsInto(sample, *part));
                });
            window.Parts.erase(window.Parts.begin() + place);
            window.Blocks.erase(window.Blocks.begin() + place);
            isDropped = true;
        }

        if (!isDropped) return;

        // A run that is over lets its list go. One that plays keeps the room, which the next block fills again.
        if (window.Samples.empty()) window.Samples = std::vector<RunSample>{};
        Cover(window, files);
    }

    auto NeededBlocks(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, double seconds,
        Type::Run::PlayDirection direction, double leadSeconds, std::size_t mostAhead) -> Type::Run::RunBlocksNeeded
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
        std::size_t next{ current + 1 };
        const bool isBetween{ tick >= static_cast<double>(info.LastTick) };
        if (isBetween)
        {
            if (next < known.size()) needed.Required.push_back(*known[next++].first);
            if (direction != PlayDirection::Forward || mostAhead <= 1) return needed;
        }

        const double middle{ (static_cast<double>(info.FirstTick) + static_cast<double>(info.LastTick)) / 2.0 };
        const double lead{ std::isfinite(leadSeconds) ? (std::max)(leadSeconds, 0.0) * static_cast<double>(k_TicksPerSecond) : 0.0 };
        const bool isNearEnd{ tick >= middle || tick + lead >= static_cast<double>(info.LastTick) };
        const bool isNearStart{ tick < middle || tick - lead <= static_cast<double>(info.FirstTick) };
        if (direction == PlayDirection::Forward && isNearEnd)
        {
            for (; next < known.size() && needed.Prefetch.size() < mostAhead; ++next)
            {
                const bool isNext{ next == current + 1 };
                if (!isNext && static_cast<double>(known[next].second->FirstTick) > tick + lead) break;

                needed.Prefetch.push_back(*known[next].first);
            }
        }
        if (direction == PlayDirection::Backward && isNearStart && current > 0)
        {
            needed.Prefetch.push_back(*known[current - 1].first);
        }

        return needed;
    }

    auto WindowBytes(const Type::Run::RunRecording& recording) -> std::uint64_t
    {
        std::uint64_t bytes{ AllocationBytes(recording.Samples) };
        for (const auto& part : recording.Parts)
        {
            if (part != nullptr) bytes += AllocationBytes(part->Objects);
        }

        return bytes;
    }

    auto BlockBytes(const Blam::Layout::Pose::Type::PoseBlock& block) -> std::uint64_t
    {
        std::uint64_t bytes{ AllocationBytes(block.Frames) + AllocationBytes(block.Objects) + AllocationBytes(block.Positions) +
            AllocationBytes(block.Rotations) + AllocationBytes(block.Scales) + AllocationBytes(block.Appearances) };
        for (const auto& appearance : block.Appearances)
        {
            bytes += sizeof(*appearance) + k_HeapBytesPerAllocation + AllocationBytes(appearance->Value.Colors) + AllocationBytes(appearance->Value.Regions);
        }

        return bytes;
    }

    auto EstimateWindowBytes(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::uint64_t
    {
        std::vector<double> bytes{};
        for (const RunBlock& block : run.Blocks)
        {
            const PoseBlockInfo* info{ InfoOf(files, block) };
            if (info == nullptr) continue;

            // The whole block, however little of it is of the run: the run keeps it alive.
            bytes.push_back(static_cast<double>(info->RawBytes) * k_DecodedBytesPerRawByte);
        }

        double largest{};
        for (std::size_t index{ 0 }; index < bytes.size(); ++index)
        {
            largest = (std::max)(largest, bytes[index] + (index + 1 < bytes.size() ? bytes[index + 1] : 0.0));
        }

        return static_cast<std::uint64_t>(std::ceil(largest));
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

    auto InstantAt(const Type::Run::RunRecording& recording, double seconds, const Type::Run::PlayOptions& options) -> Type::Run::RunInstant
    {
        const IndexEntry& entry{ recording.Location.Entry };
        const double elapsed{ std::isfinite(seconds) ? (std::max)(seconds, 0.0) : 0.0 };
        RunInstant instant{ .GameTick = static_cast<double>(entry.TickStart) + (elapsed * static_cast<double>(k_TicksPerSecond)), .Scope = recording.Location.Scope };
        if (entry.TickEnd < entry.TickStart || instant.GameTick > static_cast<double>(entry.TickEnd))
        {
            instant.Phase = RunPhase::Ended;
            return instant;
        }

        if (recording.IsWindow && !IsCovered(recording.Covered, instant.GameTick))
        {
            instant.Phase = RunPhase::Pending;
            return instant;
        }

        const std::vector<RunSample>& samples{ recording.Samples };
        const auto later{ std::ranges::upper_bound(samples, instant.GameTick, {}, [](const RunSample& sample)
            {
                return static_cast<double>(sample.GameTick);
            }) };
        const double maxGap{ static_cast<double>(options.MaxGapTicks) };

        // Before the first sample (the recorder starts within a sample of the run): the first one is held.
        if (later == samples.begin())
        {
            if (later != samples.end() && static_cast<double>(later->GameTick) - instant.GameTick <= maxGap) HoldSample(instant, *later);
            return instant;
        }

        const RunSample& a{ *std::prev(later) };
        const double sinceA{ instant.GameTick - static_cast<double>(a.GameTick) };
        const bool isHole{ later == samples.end() || static_cast<double>(later->GameTick - a.GameTick) > maxGap };
        if (isHole)
        {
            if (sinceA <= maxGap) HoldSample(instant, a);
            return instant;
        }

        const RunSample& b{ *later };
        const double gap{ static_cast<double>(b.GameTick - a.GameTick) };
        const double fraction{ sinceA / gap };
        const double maxStep{ static_cast<double>(options.TeleportStepPerTick) * gap };

        instant.Phase = RunPhase::Playing;
        instant.Sample = &a;
        instant.Next = &b;
        instant.Fraction = fraction;
        instant.MaxStep = maxStep;
        return instant;
    }

    auto PoseNodes(const Type::Run::RunInstant& instant, std::size_t object, std::vector<BoneMatrix>& nodes) -> bool
    {
        const PoseBlockObject& from{ *instant.Sample->Objects[object] };
        if (instant.Next != nullptr)
        {
            // The first object of the later sample with the same handle counts.
            const std::span<const PoseBlockObject* const> next{ instant.Next->Objects };
            const auto found{ std::ranges::find_if(next, [&](const PoseBlockObject* other) { return other->Handle == from.Handle; }) };
            const bool isBlended{ found != next.end() && (*found)->Positions.size() == from.Positions.size() && !from.Positions.empty() &&
                (*found)->Rotations.size() == from.Rotations.size() && RootStep(from, **found) <= instant.MaxStep };
            if (isBlended)
            {
                Blended(from, **found, instant.Fraction, nodes);
                return true;
            }
        }

        Held(from, nodes);
        return false;
    }

    auto PoseAt(const Type::Run::RunRecording& recording, double seconds, const Type::Run::PlayOptions& options) -> Type::Run::RunPose
    {
        const RunInstant instant{ InstantAt(recording, seconds, options) };
        RunPose pose{ .Phase = instant.Phase, .GameTick = instant.GameTick };
        if (instant.Sample == nullptr) return pose;

        pose.Objects.reserve(instant.Sample->Objects.size());
        for (std::size_t index{ 0 }; index < instant.Sample->Objects.size(); ++index)
        {
            const PoseBlockObject& object{ *instant.Sample->Objects[index] };
            PoseObject made{ .Handle = object.Handle, .OwnerPlayer = object.OwnerPlayer, .ParentHandle = object.ParentHandle, .Role = object.Role,
                .Part = object.Part, .Team = object.Team, .DefinitionIndex = object.DefinitionIndex };
            if (PoseNodes(instant, index, made.Nodes)) ++pose.Blended;
            else ++pose.Held;
            pose.Objects.push_back(std::move(made));
        }

        return pose;
    }
}