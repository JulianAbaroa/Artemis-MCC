module DevTools.Viewer.Theater.System;
import :Library;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import Perception.Details.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::FlagState;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Index::IndexFile;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunPose;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSelection;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::k_GhostBoundPad;
    using Engine::Render::DrawCapture::Type::k_GhostSmallBoundPad;
    using Engine::Render::DrawCapture::Type::k_GhostSmallBoundNodes;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::MeasurementPoint;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::k_TickGapSeconds;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterSummary;
    using Perception::Details::Type::ObjectiveDetail;
    using Perception::Details::Type::ObjectiveDetails;

    constexpr std::string_view k_GposeExtension{ ".gpose" };

    // return: The whole text of a file, or none when it cannot be read.
    auto ReadText(const std::filesystem::path& path) -> std::optional<std::string>
    {
        std::ifstream stream{ path, std::ios::binary };
        if (!stream) return std::nullopt;

        std::ostringstream text{};
        text << stream.rdbuf();
        if (stream.bad()) return std::nullopt;

        return text.str();
    }

    // return: Whether the extension of the path is .gpose, in any case.
    auto IsPoseFile(const std::filesystem::path& path) -> bool
    {
        const std::string extension{ path.extension().string() };
        return extension.size() == k_GposeExtension.size() && std::ranges::equal(extension, k_GposeExtension,
            [](char left, char right) { return std::tolower(static_cast<unsigned char>(left)) == std::tolower(static_cast<unsigned char>(right)); });
    }

    auto ToRunInfo(const RunRecording& recording) -> TheaterRunInfo
    {
        const RunLocation& location{ recording.Location };
        return TheaterRunInfo{ .Episode = location.Entry.Episode, .Update = location.Entry.Update, .Player = location.Entry.Player, .Return = location.Entry.Return,
            .Took = location.Entry.Took, .Captured = location.Entry.Captured, .Seconds = Blam::Runtime::Theater::System::RunSeconds(location),
            .MapVariantName = location.MapVariantName, .Samples = recording.Samples.size(), .IsComplete = location.IsComplete, .IsAmbiguous = location.IsAmbiguous,
            .Errors = recording.Errors.size() };
    }
}

namespace DevTools::Viewer::Theater::System
{
    // The panel never asks for more runs than the engine path can draw as ghosts.
    static_assert(k_MaxGhostRuns <= k_MaxGhosts);

    auto ToRunFilter(const TheaterLoadRequest& request) -> RunFilter
    {
        // The game knows its map variant, but older runs do not say theirs: the game keeps them.
        RunFilter filter{ .Outcome = request.Outcome, .MapVariantName = request.MapVariantName, .IsUnknownKept = request.IsMapVariantFromGame, .Best = request.Best };
        if (request.FirstUpdate != 0) filter.FirstUpdate = request.FirstUpdate;
        if (request.LastUpdate != 0) filter.LastUpdate = request.LastUpdate;
        return filter;
    }

    auto CleanPath(std::string_view text) -> std::string
    {
        const auto isSpace{ [](char letter) { return std::isspace(static_cast<unsigned char>(letter)) != 0; } };
        while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
        while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);

        if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
        {
            text.remove_prefix(1);
            text.remove_suffix(1);
        }

        return std::string{ text };
    }

    auto ListPoseFiles(const std::filesystem::path& folder) -> std::vector<std::filesystem::path>
    {
        std::vector<std::filesystem::path> files{};
        std::error_code error{};
        std::filesystem::directory_iterator iterator{ folder, error };
        if (error) return files;

        for (const std::filesystem::directory_entry& entry : iterator)
        {
            std::error_code entryError{};
            if (entry.is_regular_file(entryError) && IsPoseFile(entry.path())) files.push_back(entry.path());
        }

        std::ranges::sort(files);
        return files;
    }

    auto LoadLibrary(const TheaterLoadRequest& request, const std::filesystem::path& defaultPoses) -> TheaterLibrary
    {
        TheaterLibrary library{};
        try
        {
            const std::string indexPath{ CleanPath(request.IndexPath) };
            const std::string posesFolder{ CleanPath(request.PosesFolder) };
            const std::filesystem::path folder{ posesFolder.empty() ? defaultPoses : std::filesystem::path{ posesFolder } };
            library.Summary.IndexPath = indexPath;
            library.Summary.PosesFolder = folder.string();

            // note: The files are counted before the index is read, so a load that fails on the index still shows what the folder holds.
            const std::vector<std::filesystem::path> paths{ ListPoseFiles(folder) };
            library.Summary.PoseFiles = paths.size();

            const std::optional<std::string> text{ ReadText(std::filesystem::path{ indexPath }) };
            if (!text)
            {
                library.Reason = std::format("the index {} cannot be read.", indexPath);
                return library;
            }

            const IndexFile index{ Blam::Runtime::Theater::System::ParseIndex(*text) };
            if (!index.Reason.empty())
            {
                library.Reason = std::format("the index is not a .gidx: {}", index.Reason);
                return library;
            }

            library.Summary.TrainingName = index.TrainingName;
            library.Summary.IndexLines = index.Entries.size();

            if (paths.empty())
            {
                library.Reason = std::format("the folder {} has no .gpose files.", folder.string());
                return library;
            }

            // Each stream stays open until the poses of the runs are read: ReadRuns reads the blocks from them.
            std::vector<std::unique_ptr<std::ifstream>> streams{};
            std::vector<std::istream*> pointers{};
            std::vector<PoseReaderState> states{};
            states.resize(paths.size());
            for (std::size_t i{ 0 }; i < paths.size(); ++i)
            {
                streams.push_back(std::make_unique<std::ifstream>(paths[i], std::ios::binary));
                std::istream* stream{ streams.back()->is_open() ? streams.back().get() : nullptr };
                if (stream == nullptr || !Blam::Layout::Pose::System::OpenReader(*stream, states[i]).empty() || !states[i].IsOpen)
                {
                    ++library.Summary.UnreadFiles;
                    states[i] = PoseReaderState{};
                    stream = nullptr;
                }
                else if (states[i].IsCut)
                {
                    ++library.Summary.CutFiles;
                }

                pointers.push_back(stream);
            }

            RunSelection selection{ Blam::Runtime::Theater::System::SelectRuns(index.Entries, states, ToRunFilter(request)) };
            if (ShouldDropGameVariant(request, selection.Runs.size(), selection.OtherMapVariant))
            {
                RunFilter filter{ ToRunFilter(request) };
                filter.MapVariantName.clear();
                selection = Blam::Runtime::Theater::System::SelectRuns(index.Entries, states, filter);
                library.Summary.DroppedMapVariant = request.MapVariantName;
            }

            library.Summary.Filtered = selection.Filtered;
            library.Summary.WithoutPoses = selection.WithoutPoses;
            library.Summary.OtherMapVariant = selection.OtherMapVariant;
            library.Summary.Invalid = selection.Invalid;

            library.Recordings = Blam::Runtime::Theater::System::ReadRuns(selection.Runs, pointers, states);
            std::vector<IndexEntry> entries{};
            for (const RunRecording& recording : library.Recordings) entries.push_back(recording.Location.Entry);
            const std::vector<double> starts{ StartRuns(index.Entries, entries) };

            for (std::size_t i{ 0 }; i < library.Recordings.size(); ++i)
            {
                TheaterRunInfo info{ ToRunInfo(library.Recordings[i]) };
                info.StartSeconds = i < starts.size() ? starts[i] : 0.0;
                library.Summary.Seconds = (std::max)(library.Summary.Seconds, info.Seconds);
                library.Summary.RealSeconds = (std::max)(library.Summary.RealSeconds, info.StartSeconds + info.Seconds);
                library.Summary.Runs.push_back(std::move(info));
            }

            if (library.Recordings.empty()) library.Reason = "no run of the index matches the filter and has poses in the folder.";
        }
        catch (const std::exception& exception)
        {
            library.Recordings.clear();
            library.Reason = std::format("the load failed: {}", exception.what());
        }

        return library;
    }

    auto ChooseRunsMapVariant(std::span<const IndexEntry> index, std::span<const PoseReaderState> files) -> std::string
    {
        std::set<std::pair<std::uint32_t, std::uint32_t>> matches{};
        for (const IndexEntry& entry : index) matches.insert({ entry.Pid, entry.MatchId });

        std::map<std::string, std::size_t, std::less<>> counts{};
        for (const PoseReaderState& file : files)
        {
            if (!file.IsOpen) continue;

            for (const PoseBlockInfo& block : file.Blocks)
            {
                if (!matches.contains({ file.Info.Pid, block.MatchId })) continue;

                const auto end{ std::ranges::find(block.MapVariantName, '\0') };
                const std::string name{ block.MapVariantName.begin(), end };
                if (!name.empty()) ++counts[name];
            }
        }

        // note: The map is ordered by name, so a tie goes to the first name and the choice does not change between reads.
        std::string chosen{};
        std::size_t most{ 0 };
        for (const auto& [name, count] : counts)
        {
            if (count <= most) continue;

            chosen = name;
            most = count;
        }

        return chosen;
    }

    auto ReadRunsMapVariant(const std::filesystem::path& indexPath, const std::filesystem::path& posesFolder) -> std::string
    {
        try
        {
            const std::optional<std::string> text{ ReadText(indexPath) };
            if (!text) return {};

            const IndexFile index{ Blam::Runtime::Theater::System::ParseIndex(*text) };
            if (!index.Reason.empty()) return {};

            std::vector<PoseReaderState> states{};
            for (const std::filesystem::path& path : ListPoseFiles(posesFolder))
            {
                std::ifstream stream{ path, std::ios::binary };
                PoseReaderState state{};
                if (stream && Blam::Layout::Pose::System::OpenReader(stream, state).empty()) states.push_back(std::move(state));
            }

            return ChooseRunsMapVariant(index.Entries, states);
        }
        catch (...)
        {
            // note: A path or a name that cannot be converted gives no name, as a file that cannot be read does.
            return {};
        }
    }

    auto WrapClock(const TheaterClock& clock, double length, bool isLoop) -> TheaterClock
    {
        TheaterClock wrapped{ clock };
        if (!(length > 0.0))
        {
            wrapped.Seconds = 0.0;
            return wrapped;
        }

        if (wrapped.Seconds > length) wrapped.Seconds = isLoop ? 0.0 : length;
        else if (wrapped.Seconds < 0.0) wrapped.Seconds = isLoop ? length : 0.0;

        return wrapped;
    }

    auto StartRuns(std::span<const IndexEntry> index, std::span<const IndexEntry> runs) -> std::vector<double>
    {
        // The first and last tick of each match of each process, from every valid line of the index.
        struct MatchSpan
        {
            std::uint32_t First{ 0 };
            std::uint32_t Last{ 0 };
            double Start{ 0.0 };
        };

        std::map<std::pair<std::uint32_t, std::uint32_t>, MatchSpan> matches{};
        for (const IndexEntry& entry : index)
        {
            if (entry.TickEnd < entry.TickStart) continue;

            const auto [found, isNew]{ matches.try_emplace({ entry.Pid, entry.MatchId }, MatchSpan{ .First = entry.TickStart, .Last = entry.TickEnd }) };
            if (isNew) continue;

            found->second.First = (std::min)(found->second.First, entry.TickStart);
            found->second.Last = (std::max)(found->second.Last, entry.TickEnd);
        }

        // note: The map is ordered by process and then by match, so the matches of one process are chained in order.
        std::optional<std::uint32_t> pid{};
        double next{ 0.0 };
        for (auto& [key, span] : matches)
        {
            if (!pid || *pid != key.first) next = 0.0;

            pid = key.first;
            span.Start = next;
            next += static_cast<double>(span.Last - span.First) / static_cast<double>(k_TicksPerSecond);
        }

        std::vector<double> starts{};
        starts.reserve(runs.size());
        for (const IndexEntry& run : runs)
        {
            const auto found{ matches.find({ run.Pid, run.MatchId }) };
            if (found == matches.end() || run.TickStart < found->second.First)
            {
                starts.push_back(0.0);
                continue;
            }

            starts.push_back(found->second.Start + (static_cast<double>(run.TickStart - found->second.First) / static_cast<double>(k_TicksPerSecond)));
        }

        return starts;
    }

    auto RunSecondsAt(double clock, double start, bool isRealTime) -> std::optional<double>
    {
        if (!isRealTime) return clock;
        if (clock < start) return std::nullopt;
        return clock - start;
    }

    auto IsGameTicking(std::optional<double> secondsSinceTick) -> bool
    {
        return secondsSinceTick && *secondsSinceTick <= k_TickGapSeconds;
    }

    auto PlaybackLength(const TheaterSummary& summary, bool isRealTime) -> double
    {
        return isRealTime ? summary.RealSeconds : summary.Seconds;
    }

    auto ShouldDropGameVariant(const TheaterLoadRequest& request, std::size_t runs, std::size_t otherMapVariant) -> bool
    {
        return request.IsMapVariantFromGame && !request.MapVariantName.empty() && runs == 0 && otherMapVariant != 0;
    }

    auto ChooseMapVariant(bool isFromGame, std::string_view game, std::string_view typed) -> std::string
    {
        return std::string{ isFromGame ? game : typed };
    }

    auto ChooseNearestFlag(const ObjectiveDetails& objectives, const std::optional<Vec3>& near) -> std::uint32_t
    {
        // The distance from the point to the stand of a flag, the largest float when either is not known.
        const auto distanceOf = [&objectives, &near](const ObjectiveDetail& flag) -> float
        {
            const auto stand{ objectives.Stands.find(flag.HomeStand) };
            if (!near || stand == objectives.Stands.end()) return (std::numeric_limits<float>::max)();

            const float x{ stand->second.WorldOrigin.X - near->X };
            const float y{ stand->second.WorldOrigin.Y - near->Y };
            const float z{ stand->second.WorldOrigin.Z - near->Z };
            return std::sqrt(x * x + y * y + z * z);
        };

        // note: The map has no order, so a tie goes to the lowest handle and the choice does not change between frames.
        const auto choose = [&objectives, &distanceOf](FlagState state) -> std::uint32_t
        {
            std::uint32_t best{ k_NoHandle };
            float bestDistance{ 0.0f };
            for (const auto& [handle, flag] : objectives.Flags)
            {
                if (flag.State != state || flag.CarrierBiped != k_NoHandle) continue;

                const float distance{ distanceOf(flag) };
                if (best == k_NoHandle || distance < bestDistance || (distance == bestDistance && handle < best))
                {
                    best = handle;
                    bestDistance = distance;
                }
            }

            return best;
        };

        const std::uint32_t home{ choose(FlagState::Home) };
        return home != k_NoHandle ? home : choose(FlagState::Dropped);
    }

    auto ChooseGhostTeam(std::span<const PoseObject> objects) -> std::uint8_t
    {
        for (const PoseObject& object : objects)
        {
            if (object.Role == PoseRole::Biped) return object.Team;
        }

        return objects.empty() ? k_NoTeam : objects.front().Team;
    }

    // return: The part the ghost drops by. Only a Child can be dropped, and one with no part (a recording before version 3) is a weapon in hand.
    auto GhostPartOf(const PoseObject& object) -> PosePart
    {
        if (object.Role != PoseRole::Child) return PosePart::Unknown;

        return object.Part == PosePart::Unknown ? PosePart::EquippedWeapon : object.Part;
    }

    auto ToGhostFrame(std::span<const RunPose> poses) -> GhostFrame
    {
        GhostFrame frame{};
        for (const RunPose& pose : poses)
        {
            if (pose.Phase != RunPhase::Playing || pose.Objects.empty()) continue;

            GhostPose ghost{};
            ghost.Objects.reserve(pose.Objects.size());
            for (const PoseObject& object : pose.Objects)
            {
                ghost.Objects.push_back(GhostObject{ .DefinitionTag = object.DefinitionIndex, .Nodes = object.Nodes, .Team = object.Team,
                    .IsBiped = object.Role == PoseRole::Biped, .Part = GhostPartOf(object) });
                BoundGhostObject(ghost.Objects.back());
            }

            ghost.Team = ChooseGhostTeam(pose.Objects);

            frame.Ghosts.push_back(std::move(ghost));
        }

        return frame;
    }

    auto BoundGhostObject(GhostObject& object) -> void
    {
        if (object.Nodes.empty())
        {
            object.Center = Vec3{};
            object.Radius = 0.0f;
            return;
        }

        std::array<float, 3> low{ object.Nodes.front().Translation };
        std::array<float, 3> high{ low };
        for (const BoneMatrix& node : object.Nodes)
        {
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                low[axis] = (std::min)(low[axis], node.Translation[axis]);
                high[axis] = (std::max)(high[axis], node.Translation[axis]);
            }
        }

        const Vec3 center{ .X = (low[0] + high[0]) * 0.5f, .Y = (low[1] + high[1]) * 0.5f, .Z = (low[2] + high[2]) * 0.5f };
        float farthest{ 0.0f };
        for (const BoneMatrix& node : object.Nodes)
        {
            const float dx{ node.Translation[0] - center.X };
            const float dy{ node.Translation[1] - center.Y };
            const float dz{ node.Translation[2] - center.Z };
            farthest = (std::max)(farthest, (dx * dx) + (dy * dy) + (dz * dz));
        }

        object.Center = center;
        object.Radius = std::sqrt(farthest) + (object.Nodes.size() < k_GhostSmallBoundNodes ? k_GhostSmallBoundPad : k_GhostBoundPad);
    }

    auto CopyOffsets(std::uint32_t copies, float spacing) -> std::vector<Vec3>
    {
        // The odd side of the smallest square around the runs that holds every copy.
        auto side{ static_cast<std::int32_t>(std::ceil(std::sqrt(static_cast<double>(copies)))) };
        if (side % 2 == 0) ++side;
        const std::int32_t half{ side / 2 };

        std::vector<std::array<std::int32_t, 2>> cells{};
        cells.reserve(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
        for (std::int32_t row{ -half }; row <= half; ++row)
        {
            for (std::int32_t column{ -half }; column <= half; ++column) cells.push_back({ row, column });
        }

        std::ranges::stable_sort(cells, {}, [](const std::array<std::int32_t, 2>& cell) { return (std::max)(std::abs(cell[0]), std::abs(cell[1])); });

        std::vector<Vec3> offsets{};
        offsets.reserve(copies);
        for (std::size_t copy{ 0 }; copy < copies && copy < cells.size(); ++copy)
        {
            offsets.push_back(Vec3{ .X = static_cast<float>(cells[copy][1]) * spacing, .Y = static_cast<float>(cells[copy][0]) * spacing, .Z = 0.0f });
        }

        return offsets;
    }

    auto RepeatGhosts(GhostFrame frame, std::uint32_t copies, float spacing) -> GhostFrame
    {
        if (copies <= 1 || frame.Ghosts.empty()) return frame;

        const std::vector<Vec3> offsets{ CopyOffsets(copies, spacing) };
        const std::size_t runs{ frame.Ghosts.size() };
        frame.Ghosts.reserve((std::min)(runs * offsets.size(), k_MaxGhosts));
        for (std::size_t copy{ 1 }; copy < offsets.size(); ++copy)
        {
            const Vec3& offset{ offsets[copy] };
            for (std::size_t run{ 0 }; run < runs && frame.Ghosts.size() < k_MaxGhosts; ++run)
            {
                GhostPose ghost{ frame.Ghosts[run] };
                for (GhostObject& object : ghost.Objects)
                {
                    for (BoneMatrix& node : object.Nodes)
                    {
                        node.Translation[0] += offset.X;
                        node.Translation[1] += offset.Y;
                        node.Translation[2] += offset.Z;
                    }
                    object.Center = Vec3{ .X = object.Center.X + offset.X, .Y = object.Center.Y + offset.Y, .Z = object.Center.Z + offset.Z };
                }

                frame.Ghosts.push_back(std::move(ghost));
            }
        }

        return frame;
    }

    auto FillGhostFrame(std::span<const RunPose> poses, std::uint32_t copies, float spacing, GhostFrame& frame) -> void
    {
        const auto isGhost{ [](const RunPose& pose) { return pose.Phase == RunPhase::Playing && !pose.Objects.empty(); } };
        const auto runs{ static_cast<std::size_t>(std::ranges::count_if(poses, isGhost)) };
        const std::vector<Vec3> offsets{ copies <= 1 || runs == 0 ? std::vector<Vec3>{ Vec3{} } : CopyOffsets(copies, spacing) };
        const std::size_t total{ copies <= 1 ? runs : (std::min)(runs * offsets.size(), k_MaxGhosts) };

        frame.Ghosts.resize(total);
        std::size_t index{ 0 };
        for (std::size_t copy{ 0 }; copy < offsets.size() && index < total; ++copy)
        {
            const Vec3& offset{ offsets[copy] };
            for (const RunPose& pose : poses)
            {
                if (!isGhost(pose)) continue;
                if (index >= total) break;

                GhostPose& ghost{ frame.Ghosts[index++] };
                ghost.Objects.resize(pose.Objects.size());
                for (std::size_t objectIndex{ 0 }; objectIndex < pose.Objects.size(); ++objectIndex)
                {
                    const PoseObject& object{ pose.Objects[objectIndex] };
                    GhostObject& made{ ghost.Objects[objectIndex] };
                    made.DefinitionTag = object.DefinitionIndex;
                    // note: The assignment keeps the memory the nodes already have.
                    made.Nodes = object.Nodes;
                    made.Team = object.Team;
                    made.IsBiped = object.Role == PoseRole::Biped;
                    made.Part = GhostPartOf(object);

                    // The first copy is the runs as recorded: its nodes are not touched, as RepeatGhosts leaves them. Its sphere is measured once and moved
                    // with each further copy.
                    if (copy == 0)
                    {
                        BoundGhostObject(made);
                        continue;
                    }
                    for (BoneMatrix& node : made.Nodes)
                    {
                        node.Translation[0] += offset.X;
                        node.Translation[1] += offset.Y;
                        node.Translation[2] += offset.Z;
                    }
                    const GhostObject& first{ frame.Ghosts[index - 1 - copy * runs].Objects[objectIndex] };
                    made.Center = Vec3{ .X = first.Center.X + offset.X, .Y = first.Center.Y + offset.Y, .Z = first.Center.Z + offset.Z };
                    made.Radius = first.Radius;
                }

                ghost.Team = ChooseGhostTeam(pose.Objects);
            }
        }
    }

    auto CopiesForGhosts(std::uint32_t ghosts, std::uint32_t runs) -> std::uint32_t
    {
        if (runs == 0) return 1;
        return std::clamp((ghosts + runs - 1) / runs, std::uint32_t{ 1 }, k_MaxCopies);
    }

    auto ParseGhostCounts(std::string_view text) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> counts{};
        for (const auto word : std::views::split(text, ' '))
        {
            for (const auto part : std::views::split(std::string_view{ word.begin(), word.end() }, ','))
            {
                const std::string_view number{ part.begin(), part.end() };
                std::uint32_t value{ 0 };
                const auto [end, error]{ std::from_chars(number.data(), number.data() + number.size(), value) };
                if (number.empty() || error != std::errc{} || end != number.data() + number.size() || value == 0) continue;
                counts.push_back(value);
            }
        }

        return counts;
    }

    auto MeasurementAt(const TheaterMeasurement& measurement, double seconds) -> MeasurementPoint
    {
        const double stepSeconds{ measurement.SettleSeconds + measurement.HoldSeconds };
        const std::size_t steps{ measurement.Ghosts.size() };
        if (steps == 0 || stepSeconds <= 0.0 || seconds >= stepSeconds * static_cast<double>(steps)) return MeasurementPoint{ .Step = steps, .Phase = MeasurementPhase::Finished };

        const double clamped{ (std::max)(seconds, 0.0) };
        const auto step{ static_cast<std::size_t>(clamped / stepSeconds) };
        const double inStep{ clamped - (stepSeconds * static_cast<double>(step)) };
        return MeasurementPoint{ .Step = step, .Phase = inStep < measurement.SettleSeconds ? MeasurementPhase::Settling : MeasurementPhase::Measuring };
    }

    auto CountPlayback(std::span<const RunPose> poses) -> TheaterPlayback

    {
        TheaterPlayback playback{};
        for (const RunPose& pose : poses)
        {
            switch (pose.Phase)
            {
            case RunPhase::Playing:
                ++playback.Playing;
                playback.Objects += static_cast<std::uint32_t>(pose.Objects.size());
                break;
            case RunPhase::Missing:
                ++playback.Missing;
                break;
            case RunPhase::Ended:
                ++playback.Ended;
                break;
            }
        }

        return playback;
    }
}