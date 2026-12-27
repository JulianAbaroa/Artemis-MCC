module DevTools.Viewer.Theater.System;
import :Library;
import :Film;
import :Pool;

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
    using Blam::Layout::Pose::Type::PosePart;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Index::IndexFile;
    using Blam::Runtime::Theater::Type::Clock::TheaterClock;
    using Blam::Runtime::Theater::Type::Run::RunFilter;
    using Blam::Runtime::Theater::Type::Run::RunInstant;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunPhase;
    using Blam::Runtime::Theater::Type::Run::RunScope;
    using Blam::Runtime::Theater::Type::Run::RunSelection;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using DevTools::Viewer::Theater::Type::FilmRuns;
    using DevTools::Viewer::Theater::Type::PaceSample;
    using DevTools::Viewer::Theater::Type::PaceSpread;
    using DevTools::Viewer::Theater::Type::TheaterPace;
    using DevTools::Viewer::Theater::Type::k_MaxCopies;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::k_RunsPerChunk;
    using DevTools::Viewer::Theater::Type::MeasurementPhase;
    using DevTools::Viewer::Theater::Type::MeasurementPoint;
    using DevTools::Viewer::Theater::Type::TheaterMeasurement;
    using DevTools::Viewer::Theater::Type::k_TickGapSeconds;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::RunsMap;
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

    // Opens the .gpose files: only the index of the blocks of each is read (the footer, or the headers of a cut file). The poses are read when the player needs them.
    // param pid: Only the files whose name does not say another process, all of them without it. The ones left out are not open.
    auto OpenPoseFiles(std::span<const std::filesystem::path> paths, std::optional<std::uint32_t> pid, TheaterSummary& summary) -> std::vector<PoseReaderState>
    {
        std::vector<PoseReaderState> states(paths.size());
        for (std::size_t i{ 0 }; i < paths.size(); ++i)
        {
            const std::optional<std::uint32_t> filePid{ DevTools::Viewer::Theater::System::PidOfFile(paths[i]) };
            if (pid && filePid && *filePid != *pid) continue;

            std::ifstream stream{ paths[i], std::ios::binary };
            if (!stream.is_open() || !Blam::Layout::Pose::System::OpenReader(stream, states[i]).empty() || !states[i].IsOpen)
            {
                ++summary.UnreadFiles;
                states[i] = PoseReaderState{};
            }
            else if (states[i].IsCut)
            {
                ++summary.CutFiles;
            }
        }

        return states;
    }

    // return: Whether the extension of the path is .gpose, in any case.
    auto IsPoseFile(const std::filesystem::path& path) -> bool
    {
        const std::string extension{ path.extension().string() };
        return extension.size() == k_GposeExtension.size() && std::ranges::equal(extension, k_GposeExtension,
            [](char left, char right) { return std::tolower(static_cast<unsigned char>(left)) == std::tolower(static_cast<unsigned char>(right)); });
    }

    auto ToRunInfo(const RunLocation& location) -> TheaterRunInfo
    {
        return TheaterRunInfo{ .Episode = location.Entry.Episode, .Update = location.Entry.Update, .Player = location.Entry.Player, .Return = location.Entry.Return,
            .Took = location.Entry.Took, .Captured = location.Entry.Captured, .Seconds = Blam::Runtime::Theater::System::RunSeconds(location),
            .MapVariantName = location.MapVariantName, .IsComplete = location.IsComplete, .IsAmbiguous = location.IsAmbiguous };
    }

    constexpr double k_BytesPerGigabyte{ 1024.0 * 1024.0 * 1024.0 };

    constexpr double k_MillisecondsPerSecond{ 1000.0 };
    // A step of the clock under this part of an even one did not move the ghosts, and one this much off an even one is seen as a jump (MeasurePace).
    constexpr double k_StillStep{ 0.05 };
    constexpr double k_UnevenStep{ 0.25 };
    constexpr double k_HighPercentile{ 0.99 };

    auto SpreadOf(std::vector<double> values) -> PaceSpread
    {
        if (values.empty()) return {};

        std::ranges::sort(values);
        const auto high{ static_cast<std::size_t>(std::ceil(k_HighPercentile * static_cast<double>(values.size()))) };
        return PaceSpread{ .Median = values[values.size() / 2], .High = values[(std::max)(high, std::size_t{ 1 }) - 1], .Worst = values.back() };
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

    auto FitRuns(std::span<const std::uint64_t> windowBytes, std::uint64_t budgetBytes) -> std::size_t
    {
        std::uint64_t total{ 0 };
        for (std::size_t index{ 0 }; index < windowBytes.size(); ++index)
        {
            if (windowBytes[index] > budgetBytes - total) return index;

            total += windowBytes[index];
        }

        return windowBytes.size();
    }

    auto LoadLibrary(const TheaterLoadRequest& request, const std::filesystem::path& defaultPoses, std::uint64_t budgetBytes) -> TheaterLibrary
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

            const bool isFilm{ IsMatchFile(std::filesystem::path{ indexPath }) };
            IndexFile index{};
            if (!isFilm)
            {
                const std::optional<std::string> text{ ReadText(std::filesystem::path{ indexPath }) };
                if (!text)
                {
                    library.Reason = std::format("the index {} cannot be read.", indexPath);
                    return library;
                }

                index = Blam::Runtime::Theater::System::ParseIndex(*text);
                if (!index.Reason.empty())
                {
                    library.Reason = std::format("the index is not a .gidx: {}", index.Reason);
                    return library;
                }
            }

            library.Summary.TrainingName = isFilm ? std::filesystem::path{ indexPath }.stem().string() : index.TrainingName;
            library.Summary.IndexLines = index.Entries.size();

            if (paths.empty())
            {
                library.Reason = std::format("the folder {} has no .gpose files.", folder.string());
                return library;
            }

            std::vector<PoseReaderState> states{ OpenPoseFiles(paths, isFilm ? PidOfFile(std::filesystem::path{ indexPath }) : std::nullopt, library.Summary) };

            RunSelection selection{};
            if (isFilm)
            {
                FilmRuns film{ LoadFilm(std::filesystem::path{ indexPath }, paths, states) };
                if (!film.Reason.empty())
                {
                    library.Reason = std::move(film.Reason);
                    return library;
                }

                const std::uint32_t mapId{ film.Runs.front().MapId };
                if (request.MapId != 0 && mapId != 0 && mapId != request.MapId)
                {
                    library.Reason = std::format("the film was played on the map {} and the match that runs is on the map {}. Choose the configuration of its map.", mapId, request.MapId);
                    return library;
                }

                library.Summary.Film = std::move(film.Film);
                selection.Runs = std::move(film.Runs);
                for (const RunLocation& run : selection.Runs) index.Entries.push_back(run.Entry);
                library.Summary.IndexLines = index.Entries.size();
            }
            else
            {
                selection = Blam::Runtime::Theater::System::SelectRuns(index.Entries, states, ToRunFilter(request));
            }

            if (!isFilm && ShouldDropGameVariant(request, selection.Runs.size(), selection.OtherMapVariant))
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

            std::vector<IndexEntry> entries{};
            std::vector<std::uint64_t> windowBytes{};
            // By the first block of the runs, what they were charged: the runs that begin in the same block play it, and the next ones, together.
            std::map<std::pair<std::size_t, std::size_t>, std::uint64_t> charged{};
            for (const RunLocation& run : selection.Runs)
            {
                entries.push_back(run.Entry);
                const std::uint64_t bytes{ Blam::Runtime::Theater::System::EstimateWindowBytes(run, states) };
                std::uint64_t& group{ charged[{ run.Blocks.front().File, run.Blocks.front().Block }] };
                windowBytes.push_back(bytes > group ? bytes - group : 0);
                group += windowBytes.back();
                library.EstimatedBytes += windowBytes.back();
            }

            if (selection.Runs.empty())
            {
                library.Reason = "no run of the index matches the filter and has poses in the folder.";
                return library;
            }

            // Nothing is swapped to disk: a load whose poses would not fit in the budget is refused, and says how many runs would.
            if (budgetBytes != 0 && library.EstimatedBytes > budgetBytes)
            {
                library.Reason = std::format("the poses of {} runs need ~{:.1f} GB, the budget is {:.1f} GB: at most {} runs.", selection.Runs.size(),
                    static_cast<double>(library.EstimatedBytes) / k_BytesPerGigabyte, static_cast<double>(budgetBytes) / k_BytesPerGigabyte,
                    FitRuns(windowBytes, budgetBytes));
                return library;
            }

            const std::vector<double> starts{ StartRuns(index.Entries, entries) };
            for (std::size_t i{ 0 }; i < selection.Runs.size(); ++i)
            {
                TheaterRunInfo info{ ToRunInfo(selection.Runs[i]) };
                info.StartSeconds = i < starts.size() ? starts[i] : 0.0;
                library.Summary.Seconds = (std::max)(library.Summary.Seconds, info.Seconds);
                library.Summary.RealSeconds = (std::max)(library.Summary.RealSeconds, info.StartSeconds + info.Seconds);
                library.Summary.Runs.push_back(std::move(info));
            }

            library.Runs = std::move(selection.Runs);
            library.Paths = paths;
            library.Files = std::move(states);
        }
        catch (const std::exception& exception)
        {
            library.Runs.clear();
            library.Reason = std::format("the load failed: {}", exception.what());
        }

        return library;
    }

    auto ListRunsMaps(std::span<const IndexEntry> index, std::span<const PoseReaderState> files) -> std::vector<RunsMap>
    {
        std::map<std::string, std::size_t, std::less<>> counts{};
        for (const IndexEntry& entry : index)
        {
            const std::string name{ entry.MapVariantName.empty() ? Blam::Runtime::Theater::System::LocateRun(files, entry).MapVariantName : entry.MapVariantName };
            if (!name.empty()) ++counts[name];
        }

        std::vector<RunsMap> maps{};
        for (const auto& [name, runs] : counts) maps.push_back(RunsMap{ .Name = name, .Runs = runs });

        // note: The map is ordered by name and the sort is stable, so a tie goes to the first name and the list does not change between reads.
        std::ranges::stable_sort(maps, std::ranges::greater{}, &RunsMap::Runs);
        return maps;
    }

    auto ReadRunsMaps(const std::filesystem::path& indexPath, const std::filesystem::path& posesFolder) -> std::vector<RunsMap>
    {
        try
        {
            if (IsMatchFile(indexPath))
            {
                const std::string name{ ReadFilmMap(indexPath) };
                return name.empty() ? std::vector<RunsMap>{} : std::vector<RunsMap>{ RunsMap{ .Name = name, .Runs = 1 } };
            }

            const std::optional<std::string> text{ ReadText(indexPath) };
            if (!text) return {};

            const IndexFile index{ Blam::Runtime::Theater::System::ParseIndex(*text) };
            if (!index.Reason.empty()) return {};

            std::vector<PoseReaderState> states{};
            if (std::ranges::any_of(index.Entries, [](const IndexEntry& entry) { return entry.MapVariantName.empty(); }))
            {
                for (const std::filesystem::path& path : ListPoseFiles(posesFolder))
                {
                    std::ifstream stream{ path, std::ios::binary };
                    PoseReaderState state{};
                    if (stream && Blam::Layout::Pose::System::OpenReader(stream, state).empty()) states.push_back(std::move(state));
                }
            }

            return ListRunsMaps(index.Entries, states);
        }
        catch (...)
        {
            // note: A path or a name that cannot be converted gives no map, as a file that cannot be read does.
            return {};
        }
    }

    auto ChooseRunsMap(std::span<const RunsMap> maps, std::string_view asked) -> std::string
    {
        if (std::ranges::find(maps, asked, &RunsMap::Name) != maps.end()) return std::string{ asked };
        return maps.empty() ? std::string{} : maps.front().Name;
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

    auto ApplyHold(const TheaterHold& hold, const TheaterControls& controls) -> TheaterControls
    {
        TheaterControls held{ controls };
        held.IsLoop = false;
        if (hold.IsRealTime) held.IsRealTime = *hold.IsRealTime;
        if (hold.Updates) held.Updates = *hold.Updates;
        if (hold.IsUnpaused) held.IsPaused = false;
        if (hold.Speed)
        {
            held.IsPaused = !(*hold.Speed > 0.0f);
            if (!held.IsPaused) held.Speed = *hold.Speed;
        }
        if (hold.IsStill) held.IsPaused = true;
        return held;
    }

    auto IsUpdateShown(const UpdateRange& range, std::uint64_t update) -> bool
    {
        return update >= range.First && (range.Last == 0 || update <= range.Last);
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

    auto ChooseGhostTeam(std::span<const PoseBlockObject* const> objects) -> std::uint8_t
    {
        for (const PoseBlockObject* object : objects)
        {
            if (object->Role == PoseRole::Biped) return object->Team;
        }

        return objects.empty() ? k_NoTeam : objects.front()->Team;
    }

    // return: The part the ghost drops by. Only a Child can be dropped, and one with no part (a recording before version 3) is a weapon in hand.
    auto GhostPartOf(const PoseBlockObject& object) -> PosePart
    {
        if (object.Role != PoseRole::Child) return PosePart::Unknown;

        return object.Part == PosePart::Unknown ? PosePart::EquippedWeapon : object.Part;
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

    auto SmoothSeconds(std::span<const double> values) -> double
    {
        if (values.empty()) return 0.0;

        std::vector<double> sorted{ values.begin(), values.end() };
        std::ranges::sort(sorted);
        const std::size_t quarter{ sorted.size() / 4 };
        const std::span<const double> middle{ std::span<const double>{ sorted }.subspan(quarter, sorted.size() - (2 * quarter)) };
        return std::accumulate(middle.begin(), middle.end(), 0.0) / static_cast<double>(middle.size());
    }

    auto MeasurePace(std::span<const PaceSample> samples, double speed) -> TheaterPace
    {
        TheaterPace pace{};
        if (samples.size() < 2) return pace;

        pace.Frames = samples.size() - 1;
        double total{ 0.0 };
        for (const PaceSample& sample : samples.subspan(1)) total += sample.Milliseconds;
        const double even{ speed * total / k_MillisecondsPerSecond / static_cast<double>(pace.Frames) };

        std::vector<double> frames{};
        std::vector<double> intervals{};
        std::vector<double> steps{};
        double sinceNew{ 0.0 };
        std::size_t made{ 0 };
        for (std::size_t index{ 1 }; index < samples.size(); ++index)
        {
            const PaceSample& sample{ samples[index] };
            const double step{ even > 0.0 ? (sample.Seconds - samples[index - 1].Seconds) / even : 0.0 };
            frames.push_back(sample.Milliseconds);
            steps.push_back(step);
            if (std::abs(step) < k_StillStep) ++pace.Still;
            else if (std::abs(step - 1.0) > k_UnevenStep) ++pace.Uneven;
            if (sample.IsPending) ++pace.Pending;

            sinceNew += sample.Milliseconds;
            if (!sample.IsNew) continue;

            // The first one does not say how long it was awaited.
            if (made++ > 0) intervals.push_back(sinceNew);
            sinceNew = 0.0;
        }

        if (total > 0.0) pace.GhostFramesPerSecond = static_cast<double>(made) * k_MillisecondsPerSecond / total;
        pace.Frame = SpreadOf(std::move(frames));
        pace.Interval = SpreadOf(std::move(intervals));
        pace.Step = SpreadOf(std::move(steps));
        return pace;
    }

    auto FillGhosts(std::span<const RunInstant> instants, std::uint32_t copies, float spacing, TheaterPool& pool, GhostFrame& frame) -> void
    {
        // Serial: the place of each ghost is the one of its run among the runs that are ghosts.
        std::vector<const RunInstant*> ghosts{};
        ghosts.reserve(instants.size());
        for (const RunInstant& instant : instants)
        {
            if (instant.Phase == RunPhase::Playing && instant.Sample != nullptr && !instant.Sample->Objects.empty()) ghosts.push_back(&instant);
        }

        frame.IsFilm = std::ranges::any_of(ghosts, [](const RunInstant* instant) { return instant->Scope != RunScope::Agent; });
        const std::size_t runs{ ghosts.size() };
        const std::vector<Vec3> offsets{ copies <= 1 || runs == 0 ? std::vector<Vec3>{ Vec3{} } : CopyOffsets(copies, spacing) };
        const std::size_t total{ copies <= 1 ? runs : (std::min)(runs * offsets.size(), k_MaxGhosts) };
        frame.Ghosts.resize(total);

        // The first copy is the runs as recorded: posed straight into the ghosts.
        const std::size_t posed{ (std::min)(runs, total) };
        pool.Run(posed, k_RunsPerChunk, [&](std::size_t first, std::size_t last) {
            for (std::size_t index{ first }; index < last; ++index)
            {
                const RunInstant& instant{ *ghosts[index] };
                const std::span<const PoseBlockObject* const> objects{ instant.Sample->Objects };
                GhostPose& ghost{ frame.Ghosts[index] };
                ghost.Objects.resize(objects.size());
                for (std::size_t place{ 0 }; place < objects.size(); ++place)
                {
                    const PoseBlockObject& object{ *objects[place] };
                    GhostObject& made{ ghost.Objects[place] };
                    made.DefinitionTag = object.DefinitionIndex;
                    Blam::Runtime::Theater::System::PoseNodes(instant, place, made.Nodes);
                    made.Team = object.Team;
                    made.IsBiped = object.Role == PoseRole::Biped;
                    made.Part = GhostPartOf(object);
                    // note: What is stuck to a player of a film (a grenade) is as rare in the match as what lies on the ground.
                    made.IsLoose = instant.Scope == RunScope::FilmWorld || (instant.Scope == RunScope::FilmPlayer && object.Role == PoseRole::Child && object.Part == PosePart::OtherChild);

                    // note: The ghosts of a training stay with the looks of the match, equal among them, so hundreds of them are still drawn as one.
                    const bool hasAppearance{ instant.Scope != RunScope::Agent && object.Appearance != nullptr };
                    made.Appearance = hasAppearance ? *object.Appearance : nullptr;
                }

                ghost.Team = ChooseGhostTeam(objects);
            }
        });

        // The other copies are made of the first one, which is whole now.
        pool.Run(total - posed, k_RunsPerChunk, [&](std::size_t first, std::size_t last) {
            for (std::size_t index{ posed + first }; index < posed + last; ++index)
            {
                const GhostPose& original{ frame.Ghosts[index % runs] };
                const Vec3& offset{ offsets[index / runs] };
                GhostPose& ghost{ frame.Ghosts[index] };
                ghost.Objects.resize(original.Objects.size());
                for (std::size_t place{ 0 }; place < original.Objects.size(); ++place)
                {
                    const GhostObject& source{ original.Objects[place] };
                    GhostObject& made{ ghost.Objects[place] };
                    made.DefinitionTag = source.DefinitionTag;
                    // note: The assignment keeps the memory the nodes already have.
                    made.Nodes = source.Nodes;
                    made.Team = source.Team;
                    made.IsBiped = source.IsBiped;
                    made.Part = source.Part;
                    made.IsLoose = source.IsLoose;
                    made.Appearance = source.Appearance;
                    for (BoneMatrix& node : made.Nodes)
                    {
                        node.Translation[0] += offset.X;
                        node.Translation[1] += offset.Y;
                        node.Translation[2] += offset.Z;
                    }
                }

                ghost.Team = original.Team;
            }
        });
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

    auto CountSteps(const TheaterMeasurement& measurement) -> std::size_t
    {
        return measurement.Speeds.empty() ? measurement.Ghosts.size() : measurement.Speeds.size();
    }

    auto MeasurementAt(const TheaterMeasurement& measurement, double seconds) -> MeasurementPoint
    {
        const double stepSeconds{ measurement.SettleSeconds + measurement.HoldSeconds };
        const std::size_t steps{ CountSteps(measurement) };
        if (steps == 0 || stepSeconds <= 0.0 || seconds >= stepSeconds * static_cast<double>(steps)) return MeasurementPoint{ .Step = steps, .Phase = MeasurementPhase::Finished };

        const double clamped{ (std::max)(seconds, 0.0) };
        const auto step{ static_cast<std::size_t>(clamped / stepSeconds) };
        const double inStep{ clamped - (stepSeconds * static_cast<double>(step)) };
        return MeasurementPoint{ .Step = step, .Phase = inStep < measurement.SettleSeconds ? MeasurementPhase::Settling : MeasurementPhase::Measuring };
    }

    auto CountPlayback(std::span<const RunInstant> instants) -> TheaterPlayback

    {
        TheaterPlayback playback{};
        for (const RunInstant& instant : instants)
        {
            switch (instant.Phase)
            {
            case RunPhase::Playing:
                ++playback.Playing;
                if (instant.Sample != nullptr) playback.Objects += static_cast<std::uint32_t>(instant.Sample->Objects.size());
                break;
            case RunPhase::Missing:
                ++playback.Missing;
                break;
            case RunPhase::Ended:
                ++playback.Ended;
                break;
            case RunPhase::Pending:
                ++playback.Pending;
                break;
            }
        }

        return playback;
    }
}