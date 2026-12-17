export module DevTools.Viewer.Theater.System:Library;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import Perception.Details.Type;
import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Theater::System
{
    // The pieces of the theater of the Viewer (P6, Diseno/27) that do not need the game: what to load, the load itself and the ghosts of a frame.

    // return: The filter of SelectRuns for a request: the outcome, the best N, the updates (0 does not limit that end) and the map variant by name.
    auto ToRunFilter(const Type::TheaterLoadRequest& request) -> Blam::Runtime::Theater::Type::Run::RunFilter;

    // return: A path as typed or pasted, without the spaces around it and without one pair of double quotes around it (the Copy as path of Windows adds them).
    auto CleanPath(std::string_view text) -> std::string;

    // return: The .gpose files of a folder (not of its subfolders), sorted by name. None when the folder cannot be read.
    auto ListPoseFiles(const std::filesystem::path& folder) -> std::vector<std::filesystem::path>;

    // Reads the index of the request, opens every .gpose of the folder, chooses the runs and reads their poses.
    // param defaultPoses: The folder of the poses when the request names none.
    // return: The runs and their summary, or in Reason why none: the index cannot be read or parsed, or the folder has no .gpose. Never throws.
    auto LoadLibrary(const Type::TheaterLoadRequest& request, const std::filesystem::path& defaultPoses) -> Type::TheaterLibrary;

    // return: The map variant the runs of an index were recorded on: the name the most blocks of their matches say (a block of a process and a match of the
    // index), ties by name. Empty when no such block has a name (runs recorded before the recorder saved it).
    auto ChooseRunsMapVariant(std::span<const Blam::Runtime::Theater::Type::Index::IndexEntry> index,
        std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::string;

    // Reads the index and the blocks of every .gpose of the folder (their table, not their poses) for ChooseRunsMapVariant.
    // return: Its name, empty when the index or the files cannot be read. Never throws.
    auto ReadRunsMapVariant(const std::filesystem::path& indexPath, const std::filesystem::path& posesFolder) -> std::string;

    // return: The clock kept inside the runs: past the length it goes back to 0 with the loop on, else it stays at the length (and before 0, at the length with the
    // loop on, else at 0). A length of 0 or less gives 0.
    auto WrapClock(const Blam::Runtime::Theater::Type::Clock::TheaterClock& clock, double length, bool isLoop) -> Blam::Runtime::Theater::Type::Clock::TheaterClock;

    // return: The flag the capture of the flag of the Viewer tab takes (P8): one at home, the one whose stand is nearest to the point (the camera of the followed player), else the lowest
    // handle. A dropped one only when none is at home, k_NoHandle when every flag is carried or there is none.
    auto ChooseNearestFlag(const Perception::Details::Type::ObjectiveDetails& objectives, const std::optional<Common::Math::Type::Vec3>& near) -> std::uint32_t;

    // return: The team of a ghost: the one of its first biped, else of its first object, k_NoTeam when it has no objects.
    auto ChooseGhostTeam(std::span<const Blam::Layout::Pose::Type::PoseObject> objects) -> std::uint8_t;

    // return: The ghosts of a frame: one per run with poses now (Playing, with objects), each object with its definition tag and its node matrices, and the team
    // of the run (ChooseGhostTeam) for its color.
    auto ToGhostFrame(std::span<const Blam::Runtime::Theater::Type::Run::RunPose> poses) -> Engine::Render::DrawCapture::Type::GhostFrame;

    // Sets the sphere of the object for its occlusion (GhostObject::Center and Radius) from its nodes: the middle of the box of their places, and the farthest
    // of them from it plus k_GhostBoundPad (k_GhostSmallBoundPad with fewer than k_GhostSmallBoundNodes nodes). With no nodes the radius is 0.
    auto BoundGhostObject(Engine::Render::DrawCapture::Type::GhostObject& object) -> void;

    // return: The offsets of the copies of the test of performance, the first one 0: the cells of a square grid of the spacing around the runs as recorded,
    // nearest first (by rings, then by row and column), on the ground plane. None for 0 copies.
    auto CopyOffsets(std::uint32_t copies, float spacing) -> std::vector<Common::Math::Type::Vec3>;

    // return: The ghosts of the frame drawn that many times: the ghosts as given, then each further copy of all of them with every node moved by its offset
    // (CopyOffsets). Ghosts past k_MaxGhosts are not made.
    auto RepeatGhosts(Engine::Render::DrawCapture::Type::GhostFrame frame, std::uint32_t copies, float spacing) -> Engine::Render::DrawCapture::Type::GhostFrame;

    // Writes into frame the ghosts RepeatGhosts(ToGhostFrame(poses), copies, spacing) gives, reusing the memory frame already has (GR0 R3: a frame of the
    // GhostFrameStore spares), so the player makes 4096 ghosts each frame without allocating. Its Version is left as it was.
    auto FillGhostFrame(std::span<const Blam::Runtime::Theater::Type::Run::RunPose> poses, std::uint32_t copies, float spacing,
        Engine::Render::DrawCapture::Type::GhostFrame& frame) -> void;

    // return: The copies of the runs that make the ghost count with that many runs (the count over the runs, rounded up), between 1 and k_MaxCopies.
    auto CopiesForGhosts(std::uint32_t ghosts, std::uint32_t runs) -> std::uint32_t;

    // return: The ghost counts written in the text, separated by spaces or commas, in their order. A word that is not a number above 0 is left out.
    auto ParseGhostCounts(std::string_view text) -> std::vector<std::uint32_t>;

    // return: The step and phase of the measurement at the seconds since it started: each step settles SettleSeconds, then is measured HoldSeconds. Finished
    // (with the step past the last) once every step is over, at once when it has no step.
    auto MeasurementAt(const Type::TheaterMeasurement& measurement, double seconds) -> Type::MeasurementPoint;

    // return: How many runs play, are in a hole and ended, and the objects of the ones that play. Seconds, Length and Waiting are left at 0.

    auto CountPlayback(std::span<const Blam::Runtime::Theater::Type::Run::RunPose> poses) -> Type::TheaterPlayback;

    // Real time: the runs placed on the clock of the training, from the index alone (it has no wall clock). The game processes of a training (Pid) play side by
    // side from 0. Inside one, its matches play one after the other in the order of MatchId, each as long as from its first TickStart to its last TickEnd among
    // all the lines of the index, and a run starts at its TickStart inside its match.
    // return: When each run starts, in seconds, in the order of runs. 0 for a run whose match has no valid line in the index.
    auto StartRuns(std::span<const Blam::Runtime::Theater::Type::Index::IndexEntry> index, std::span<const Blam::Runtime::Theater::Type::Index::IndexEntry> runs)
        -> std::vector<double>;

    // return: The seconds of a run at a clock: the clock less its start in real time (none while it has not started), the clock itself otherwise.
    auto RunSecondsAt(double clock, double start, bool isRealTime) -> std::optional<double>;

    // return: Whether the game advances its ticks (D434): a tick came no longer ago than k_TickGapSeconds. False before the first tick seen.
    // param secondsSinceTick: The seconds since the count of ticks of the game last changed, none while it did not change since the theater began to look.
    auto IsGameTicking(std::optional<double> secondsSinceTick) -> bool;

    // return: How long the clock runs: until the last run ends in real time, until the longest run ends otherwise.
    auto PlaybackLength(const Type::TheaterSummary& summary, bool isRealTime) -> double;

    // return: The map variant a load filters by: the one of the game when asked for, else the one typed. Empty does not filter.
    auto ChooseMapVariant(bool isFromGame, std::string_view game, std::string_view typed) -> std::string;

    // return: The load filtered by the map variant of the game, found no run, and left some out as another map variant: it loads again with no filter.
    auto ShouldDropGameVariant(const Type::TheaterLoadRequest& request, std::size_t runs, std::size_t otherMapVariant) -> bool;
}