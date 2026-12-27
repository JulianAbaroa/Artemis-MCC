module DevTools.Viewer.Theater.System;
import :Film;
import :Library;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.MatchFile.Type;
import Blam.Layout.MatchFile.System;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Math::System::IsFinite;
    using Common::Math::Type::Vec3;
    using Blam::Layout::MatchFile::Type::MatchPlayer;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchReading;
    using Blam::Layout::MatchFile::Type::MatchRecording;
    using Blam::Layout::MatchFile::Type::MatchSampleIndex;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockFrame;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunScope;
    using DevTools::Viewer::Theater::Type::FilmMatch;
    using DevTools::Viewer::Theater::Type::FilmProbe;
    using DevTools::Viewer::Theater::Type::FilmRuns;
    using DevTools::Viewer::Theater::Type::SpeedPlan;
    using DevTools::Viewer::Theater::Type::SpeedPoint;
    using DevTools::Viewer::Theater::Type::TheaterFilm;

    namespace MatchPlayerBit = Blam::Layout::MatchFile::Type::MatchPlayerBit;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::MatchFile::Type::k_MatchExtension;
    using Blam::Layout::MatchFile::Type::k_NoSlot;

    // The samples of a match that are compared with the poses.
    constexpr std::size_t k_FilmProbes{ 6 };

    // How far the root of a biped may be from the position of its player in the .gmatch, in world units: both are the same object at nearly the same tick.
    constexpr float k_FilmBodyDistance{ 3.0f };

    // The part of the players of a sample that must be in their place in a match for it to be the one of the film.
    constexpr double k_FilmBodiesFraction{ 0.75 };

    // return: What the points have in one of their numbers where the other one is that much, the first or the last of them outside, and 0 without points.
    auto Interpolate(std::span<const SpeedPoint> points, double at, double SpeedPoint::* from, double SpeedPoint::* to) -> double
    {
        if (points.empty()) return 0.0;

        const auto next{ std::ranges::upper_bound(points, at, {}, from) };
        if (next == points.begin()) return points.front().*to;
        if (next == points.end()) return points.back().*to;

        const SpeedPoint& last{ *std::prev(next) };
        return std::lerp(last.*to, (*next).*to, (at - last.*from) / ((*next).*from - last.*from));
    }

    auto ReadMatchFile(const std::filesystem::path& path) -> std::optional<MatchReading>
    {
        std::ifstream stream{ path, std::ios::binary };
        if (!stream) return std::nullopt;

        return Blam::Layout::MatchFile::System::ReadMatch(stream);
    }

    // return: Whether the position of the row is the root of its biped.
    auto IsOnFoot(const MatchPlayerRow& row) -> bool
    {
        const bool hasPlace{ row.Position.X != 0.0f || row.Position.Y != 0.0f || row.Position.Z != 0.0f };
        return (row.Bits & MatchPlayerBit::k_Living) == MatchPlayerBit::k_Living && row.Vehicle == k_NoHandle && hasPlace && IsFinite(row.Position);
    }

    // return: The frame of the block nearest to the tick, null when none is within a sample of it.
    auto FrameNear(const PoseBlock& block, std::uint32_t tick, std::uint32_t period) -> const PoseBlockFrame*
    {
        const PoseBlockFrame* nearest{ nullptr };
        std::uint32_t best{ period + 1 };
        for (const PoseBlockFrame& frame : block.Frames)
        {
            const std::uint32_t distance{ frame.GameTick > tick ? frame.GameTick - tick : tick - frame.GameTick };
            if (distance >= best) continue;

            best = distance;
            nearest = &frame;
        }

        return nearest;
    }

    // return: The probes a match of a file agrees with, none when one of them says that it is another match or the file has none of their ticks.
    auto CountFilmProbes(std::span<const FilmProbe> probes, std::istream& stream, const PoseReaderState& file, std::uint32_t matchId)
        -> std::optional<std::size_t>
    {
        const std::uint32_t period{ (std::max)(file.Info.SampleEveryTicks, 1u) };
        std::size_t agreed{ 0 };
        for (const auto& probe : probes)
        {
            const std::optional<std::size_t> index{ Blam::Layout::Pose::System::FindBlock(file, matchId, probe.Tick) };
            if (!index || file.Blocks[*index].LastTick + period < probe.Tick) continue;

            stream.clear();
            const PoseBlock block{ Blam::Layout::Pose::System::ReadPoses(stream, file, *index) };
            const PoseBlockFrame* frame{ FrameNear(block, probe.Tick, period) };
            if (frame == nullptr) continue;

            const auto bodies{ static_cast<double>(DevTools::Viewer::Theater::System::CountFilmBodies(probe, *frame)) };
            if (bodies < k_FilmBodiesFraction * static_cast<double>(probe.Bodies.size())) return std::nullopt;

            ++agreed;
        }

        return agreed == 0 ? std::nullopt : std::optional<std::size_t>{ agreed };
    }
}

namespace DevTools::Viewer::Theater::System
{
    auto IsMatchFile(const std::filesystem::path& path) -> bool
    {
        const std::wstring extension{ path.extension().wstring() };
        return std::ranges::equal(extension, k_MatchExtension,
            [](wchar_t left, char right) { return std::towlower(left) == static_cast<std::wint_t>(right); });
    }

    auto PidOfFile(const std::filesystem::path& path) -> std::optional<std::uint32_t>
    {
        const std::wstring stem{ path.stem().wstring() };
        const std::size_t last{ stem.rfind(L'_') };
        if (last == std::wstring::npos || last == 0 || stem.rfind(L'_', last - 1) == std::wstring::npos) return std::nullopt;

        std::string digits{};
        for (const wchar_t letter : stem.substr(last + 1))
        {
            if (letter < L'0' || letter > L'9') return std::nullopt;
            digits.push_back(static_cast<char>(letter));
        }

        std::uint32_t pid{ 0 };
        const auto [end, error]{ std::from_chars(digits.data(), digits.data() + digits.size(), pid) };
        if (digits.empty() || error != std::errc{} || end != digits.data() + digits.size()) return std::nullopt;

        return pid;
    }

    auto ListFilms(const std::filesystem::path& matchesFolder, const std::filesystem::path& posesFolder) -> std::vector<std::filesystem::path>
    {
        std::set<std::uint32_t> pids{};
        for (const std::filesystem::path& poses : ListPoseFiles(posesFolder))
        {
            if (const std::optional<std::uint32_t> pid{ PidOfFile(poses) }) pids.insert(*pid);
        }

        std::vector<std::filesystem::path> films{};
        std::error_code error{};
        for (std::filesystem::directory_iterator it{ matchesFolder, error }, end{}; !error && it != end; it.increment(error))
        {
            std::error_code fileError{};
            const std::optional<std::uint32_t> pid{ PidOfFile(it->path()) };
            if (it->is_regular_file(fileError) && IsMatchFile(it->path()) && pid && pids.contains(*pid)) films.push_back(it->path());
        }

        // The names start with the date and the time.
        std::ranges::sort(films, std::ranges::greater{});
        return films;
    }

    auto MakeFilmProbes(const MatchRecording& recording, std::size_t count) -> std::vector<FilmProbe>
    {
        if (!recording.Meta || count == 0) return {};

        std::array<std::uint32_t, k_NoSlot> handles{};
        handles.fill(k_NoHandle);
        for (const MatchPlayer& player : recording.Meta->Players)
        {
            if (player.Slot != k_NoSlot) handles[player.Slot] = player.Handle;
        }

        std::vector<FilmProbe> probes{};
        for (const MatchSampleIndex& sample : recording.Samples)
        {
            FilmProbe probe{ .Tick = sample.Row.Tick };
            for (const MatchPlayerRow& row : recording.PlayersOf(sample))
            {
                if (row.Slot == k_NoSlot || handles[row.Slot] == k_NoHandle || !IsOnFoot(row)) continue;
                probe.Bodies.emplace_back(handles[row.Slot], row.Position);
            }
            if (!probe.Bodies.empty()) probes.push_back(std::move(probe));
        }
        if (probes.size() <= count) return probes;

        // The middle of each of count even parts, so neither the start nor the end of the match counts more.
        std::vector<FilmProbe> chosen{};
        for (std::size_t part{ 0 }; part < count; ++part) chosen.push_back(std::move(probes[((2 * part + 1) * probes.size()) / (2 * count)]));
        return chosen;
    }

    auto CountFilmBodies(const FilmProbe& probe, const PoseBlockFrame& frame) -> std::size_t
    {
        return static_cast<std::size_t>(std::ranges::count_if(probe.Bodies, [&frame](const auto& body) {
            return std::ranges::any_of(frame.Objects, [&body](const PoseBlockObject& object) {
                if (object.Role != PoseRole::Biped || object.OwnerPlayer != body.first || object.Positions.empty()) return false;

                const std::array<std::int32_t, 3>& root{ object.Positions.front() };
                const float x{ Blam::Layout::Pose::System::DequantizePosition(root[0]) - body.second.X };
                const float y{ Blam::Layout::Pose::System::DequantizePosition(root[1]) - body.second.Y };
                const float z{ Blam::Layout::Pose::System::DequantizePosition(root[2]) - body.second.Z };
                return (x * x) + (y * y) + (z * z) <= k_FilmBodyDistance * k_FilmBodyDistance;
            });
        }));
    }

    auto FindFilmMatch(std::span<const FilmProbe> probes, std::span<const std::filesystem::path> paths, std::span<PoseReaderState> files) -> std::optional<FilmMatch>
    {
        std::optional<FilmMatch> best{};
        std::size_t bestAgreed{ 0 };
        // By file, the matches that are the film.
        std::vector<std::set<std::uint32_t>> found(files.size());
        for (std::size_t file{ 0 }; file < files.size(); ++file)
        {
            if (!files[file].IsOpen) continue;

            std::set<std::uint32_t> matches{};
            for (const PoseBlockInfo& block : files[file].Blocks) matches.insert(block.MatchId);

            std::ifstream stream{ paths[file], std::ios::binary };
            for (const std::uint32_t match : matches)
            {
                const std::optional<std::size_t> agreed{ CountFilmProbes(probes, stream, files[file], match) };
                if (!agreed) continue;

                found[file].insert(match);
                // note: The same film watched twice gives the same poses twice: the first match with all of it is taken.
                if (*agreed <= bestAgreed) continue;

                bestAgreed = *agreed;
                best = FilmMatch{ .Pid = files[file].Info.Pid, .MatchId = match };
            }
        }
        if (!best) return std::nullopt;

        // A process number is used again by another game, whose match with that number is not this film.
        for (std::size_t file{ 0 }; file < files.size(); ++file)
        {
            if (files[file].Info.Pid != best->Pid) files[file] = PoseReaderState{};
        }

        // The end of a match can be in the next file of its process, with no probe in it: its ticks are not in the files that have one, as the ones of another game are.
        const auto isOfMatch = [&best](const PoseBlockInfo& block) -> bool { return block.MatchId == best->MatchId; };
        const std::vector<PoseReaderState> known{ files.begin(), files.end() };
        for (std::size_t file{ 0 }; file < files.size(); ++file)
        {
            if (!files[file].IsOpen || found[file].contains(best->MatchId)) continue;

            const auto isKnown = [&](const PoseBlockInfo& block) -> bool
            {
                for (std::size_t other{ 0 }; other < known.size(); ++other)
                {
                    if (!known[other].IsOpen || !found[other].contains(best->MatchId)) continue;
                    if (std::ranges::any_of(known[other].Blocks, [&](const PoseBlockInfo& kept) {
                        return isOfMatch(kept) && kept.FirstTick <= block.LastTick && block.FirstTick <= kept.LastTick; })) return true;
                }
                return false;
            };
            const bool hasMatch{ std::ranges::any_of(files[file].Blocks, isOfMatch) };
            if (!hasMatch || std::ranges::any_of(files[file].Blocks, [&](const PoseBlockInfo& block) { return isOfMatch(block) && isKnown(block); }))
            {
                files[file] = PoseReaderState{};
            }
        }

        return best;
    }

    auto LoadFilm(const std::filesystem::path& matchFile, std::span<const std::filesystem::path> paths, std::span<PoseReaderState> files) -> FilmRuns
    {
        const std::optional<MatchReading> reading{ ReadMatchFile(matchFile) };
        if (!reading) return FilmRuns{ .Reason = std::format("the match {} cannot be read.", matchFile.string()) };
        if (!reading->Problem.empty()) return FilmRuns{ .Reason = std::format("the file is not a .gmatch: {}", reading->Problem) };

        const MatchRecording& recording{ reading->Recording };
        if (!recording.Meta || recording.Samples.empty()) return FilmRuns{ .Reason = "the .gmatch has no players or no samples." };

        const std::vector<FilmProbe> probes{ MakeFilmProbes(recording, k_FilmProbes) };
        if (probes.empty()) return FilmRuns{ .Reason = "nobody is on foot in the .gmatch, so its poses cannot be told." };

        const std::optional<FilmMatch> match{ FindFilmMatch(probes, paths, files) };
        if (!match) return FilmRuns{ .Reason = "no .gpose of the folder has the players of the .gmatch where it says they are. The film was recorded without its poses." };

        FilmRuns film{ .Film = TheaterFilm{ .MatchFile = matchFile, .MapVariantName = recording.Meta->MapVariant, .FirstTick = recording.Samples.front().Row.Tick,
            .LastTick = recording.Samples.back().Row.Tick } };
        const auto add{ [&](std::uint64_t slot, std::uint32_t player, RunScope scope)
        {
            const IndexEntry entry{ .Episode = slot, .Pid = match->Pid, .MatchId = match->MatchId, .TickStart = film.Film.FirstTick, .TickEnd = film.Film.LastTick,
                .Player = player, .MapVariantName = film.Film.MapVariantName };
            RunLocation run{ Blam::Runtime::Theater::System::LocateRun(files, entry) };
            run.Scope = scope;
            if (!run.Blocks.empty()) film.Runs.push_back(std::move(run));
        } };

        std::set<std::uint32_t> players{};
        for (const MatchPlayer& player : recording.Meta->Players)
        {
            if (player.Handle != k_NoHandle && players.insert(player.Handle).second) add(player.Slot, player.Handle, RunScope::FilmPlayer);
        }
        add(k_NoSlot, k_NoHandle, RunScope::FilmWorld);
        if (film.Runs.empty()) film.Reason = "the .gpose has no poses in the ticks of the .gmatch.";

        return film;
    }

    auto FilmTickAt(const TheaterFilm& film, double seconds) -> std::uint32_t
    {
        const double length{ static_cast<double>(film.LastTick - (std::min)(film.FirstTick, film.LastTick)) };
        return film.FirstTick + static_cast<std::uint32_t>(std::clamp(seconds * static_cast<double>(k_TicksPerSecond), 0.0, length));
    }

    auto FilmAt(const SpeedPlan& plan, double video) -> double
    {
        return Interpolate(plan.Points, video, &SpeedPoint::Video, &SpeedPoint::Film);
    }

    auto VideoAt(const SpeedPlan& plan, double film) -> double
    {
        return Interpolate(plan.Points, film, &SpeedPoint::Film, &SpeedPoint::Video);
    }

    auto ReadFilmMap(const std::filesystem::path& matchFile) -> std::string
    {
        const std::optional<MatchReading> reading{ ReadMatchFile(matchFile) };
        return reading && reading->Recording.Meta ? reading->Recording.Meta->MapVariant : std::string{};
    }
}