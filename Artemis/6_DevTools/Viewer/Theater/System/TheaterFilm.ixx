export module DevTools.Viewer.Theater.System:Film;

import Common.Math.Type;
import Blam.Layout.MatchFile.Type;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // The film of a match in the theater (BOT3 A2): its .gmatch says who played and when, and the .gpose of the same game has the poses. The .gmatch does not say
    // which match of the .gpose it is, so it is found by comparing where the players are in both.

    // The players of a match at a sample of its .gmatch, by the handle of the player: those alive and on foot, whose position is the root of their biped.
    struct FilmProbe
    {
        std::uint32_t Tick{ 0 };
        std::vector<std::pair<std::uint32_t, Common::Math::Type::Vec3>> Bodies{};
    };

    // Which match of which files a film is.
    struct FilmMatch
    {
        std::uint32_t Pid{ 0 };
        std::uint32_t MatchId{ 0 };
    };

    // Where the poses of a film are, or in Reason why it cannot be played.
    struct FilmRuns
    {
        std::string Reason{};
        DevTools::Viewer::Theater::Type::TheaterFilm Film{};
        // A run for each player and, last, the one of what is of nobody (RunScope).
        std::vector<Blam::Runtime::Theater::Type::Run::RunLocation> Runs{};
    };

    // return: Whether the path is the .gmatch of a film, in any case, and not the index of a training.
    auto IsMatchFile(const std::filesystem::path& path) -> bool;

    // return: The process of the game in the name of a .gmatch or a .gpose of the recorders (date_time_pid), none with another name.
    auto PidOfFile(const std::filesystem::path& path) -> std::optional<std::uint32_t>;

    // return: Up to count samples of the match spread over it, of those with a player to compare.
    auto MakeFilmProbes(const Blam::Layout::MatchFile::Type::MatchRecording& recording, std::size_t count) -> std::vector<FilmProbe>;

    // return: How many bodies of the probe are where the frame has the biped of their player.
    auto CountFilmBodies(const FilmProbe& probe, const Blam::Layout::Pose::Type::PoseBlockFrame& frame) -> std::size_t;

    // Reads a block of the poses for each probe and match.
    // param files: What OpenReader said of each of paths. A file that is not open is not looked at. Those that are not of the film are closed here.
    // return: The match of the files where the players are in most probes, none when no match has them.
    auto FindFilmMatch(std::span<const FilmProbe> probes, std::span<const std::filesystem::path> paths, std::span<Blam::Layout::Pose::Type::PoseReaderState> files)
        -> std::optional<FilmMatch>;

    // Reads the .gmatch and finds the poses of its players.
    // param files: As in FindFilmMatch.
    auto LoadFilm(const std::filesystem::path& matchFile, std::span<const std::filesystem::path> paths,
        std::span<Blam::Layout::Pose::Type::PoseReaderState> files) -> FilmRuns;

    // return: The tick of the film at a second of the clock, not past its last one.
    auto FilmTickAt(const DevTools::Viewer::Theater::Type::TheaterFilm& film, double seconds) -> std::uint32_t;

    // return: The name of the map variant a film was played on, empty when the file cannot be read or does not say it.
    auto ReadFilmMap(const std::filesystem::path& matchFile) -> std::string;
}