export module DevTools.Viewer.Theater.System:Film;

import Blam.Layout.MatchFile.Type;
import Blam.Layout.Pose.Type;
import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // The film of a match in the theater (BOT3 A2): its .gmatch says who played and when, and the .gpose of the same game has the poses. The .gmatch does not say
    // which match of the .gpose it is, so it is found by comparing where the players are in both.

    // return: Whether the path is the .gmatch of a film, in any case, and not the index of a training.
    auto IsMatchFile(const std::filesystem::path& path) -> bool;

    // return: The process of the game in the name of a .gmatch or a .gpose of the recorders (date_time_pid), none with another name.
    auto PidOfFile(const std::filesystem::path& path) -> std::optional<std::uint32_t>;

    // return: The .gmatch of a folder whose game left a .gpose in the other one, the newest first. None when a folder cannot be read. Never throws.
    // note: Reads the folders: a user action, never every frame.
    auto ListFilms(const std::filesystem::path& matchesFolder, const std::filesystem::path& posesFolder) -> std::vector<std::filesystem::path>;

    // return: Up to count samples of the match spread over it, of those with a player to compare.
    auto MakeFilmProbes(const Blam::Layout::MatchFile::Type::MatchRecording& recording, std::size_t count) -> std::vector<DevTools::Viewer::Theater::Type::FilmProbe>;

    // return: How many bodies of the probe are where the frame has the biped of their player.
    auto CountFilmBodies(const DevTools::Viewer::Theater::Type::FilmProbe& probe, const Blam::Layout::Pose::Type::PoseBlockFrame& frame) -> std::size_t;

    // Reads a block of the poses for each probe and match.
    // param files: What OpenReader said of each of paths. A file that is not open is not looked at. Those that are not of the film are closed here.
    // return: The match of the files where the players are in most probes, none when no match has them.
    auto FindFilmMatch(std::span<const DevTools::Viewer::Theater::Type::FilmProbe> probes, std::span<const std::filesystem::path> paths,
        std::span<Blam::Layout::Pose::Type::PoseReaderState> files) -> std::optional<DevTools::Viewer::Theater::Type::FilmMatch>;

    // Reads the .gmatch and finds the poses of its players.
    // param files: As in FindFilmMatch.
    auto LoadFilm(const std::filesystem::path& matchFile, std::span<const std::filesystem::path> paths,
        std::span<Blam::Layout::Pose::Type::PoseReaderState> files) -> DevTools::Viewer::Theater::Type::FilmRuns;

    // return: The tick of the film at a second of the clock, not past its last one.
    auto FilmTickAt(const DevTools::Viewer::Theater::Type::TheaterFilm& film, double seconds) -> std::uint32_t;

    // return: The second of the film a video is at, the end of the film past the one of the video, and 0 without points.
    auto FilmAt(const DevTools::Viewer::Theater::Type::SpeedPlan& plan, double video) -> double;

    // return: The second of the video that shows a second of the film: the inverse of FilmAt.
    auto VideoAt(const DevTools::Viewer::Theater::Type::SpeedPlan& plan, double film) -> double;

    // return: The name of the map variant a film was played on, empty when the file cannot be read or does not say it.
    auto ReadFilmMap(const std::filesystem::path& matchFile) -> std::string;
}