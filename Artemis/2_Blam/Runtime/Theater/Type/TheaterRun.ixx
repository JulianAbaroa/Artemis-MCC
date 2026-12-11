export module Blam.Runtime.Theater.Type:Run;

import :Index;

import Blam.Layout.Pose.Type;
import std;

export namespace Blam::Runtime::Theater::Type::Run
{
    // Largest step of the root of an object per game tick that is still blended between two samples. Past it the object jumped (teleport,
    // respawn, death, change of seat) and is held until the next sample. The same 2 wu per tick as the Viewer (k_InterpolationSnapDistance), and
    // the interpolation outliers of the GRAB.1 bench are steps of about 50 wu.
    inline constexpr float k_TeleportStepPerTick{ 2.0f };

    // Largest gap between two samples, in game ticks, that is still blended. A longer one is a hole in the recording (frames lost, a block that
    // could not be read): the last sample is held for this long and then the run is Missing until the next one. The recorder samples every
    // k_SampleEveryTicks, so 8 is four samples.
    inline constexpr std::uint32_t k_MaxGapTicks{ 8 };

    // Samples the poses of a run may begin after its first tick or end before its last one and still be complete: the recorder samples every
    // SampleEveryTicks from its own start, not from the start of the episode.
    inline constexpr std::uint32_t k_CoverSlackSamples{ 2 };

    // Which runs count by how they ended for the agent.
    enum class RunOutcome : std::uint8_t
    {
        // Every run.
        Any,
        // Runs where the agent took a flag.
        Took,
        // Runs where the agent captured a flag.
        Captured
    };

    // What SelectRuns keeps. A field left empty (or 0) does not filter.
    struct RunFilter
    {
        // The range of updates of the training, both ends included.
        std::optional<std::uint64_t> FirstUpdate{};
        std::optional<std::uint64_t> LastUpdate{};
        RunOutcome Outcome{ RunOutcome::Any };
        // Only the runs of this player handle.
        std::optional<std::uint32_t> Player{};
        // Only the runs played on this map variant: by its hash when it is not 0, else by its name when it is not empty. A run whose poses do not
        // say their map variant (the hash or the name it is filtered by) is left out by either, unless IsUnknownKept.
        std::uint64_t MapVariantHash{};
        std::string MapVariantName{};
        bool IsUnknownKept{ false };
        // Keep only the best this many runs by Return (0 = all).
        std::size_t Best{};
    };

    // A block of a .gpose: the file (its index in the list of files given) and the block in it.
    struct RunBlock
    {
        std::size_t File{};
        std::size_t Block{};

        friend auto operator==(const RunBlock&, const RunBlock&) -> bool = default;
    };

    // Where the poses of one run are.
    struct RunLocation
    {
        Index::IndexEntry Entry{};
        // The blocks that hold ticks of the run, in tick order. Empty when the files given have none.
        std::vector<RunBlock> Blocks{};
        // What the first block says: the scnr of the map, the map variant (0 and empty when unknown) and the ticks between two samples.
        std::uint32_t MapId{};
        std::uint64_t MapVariantHash{};
        std::string MapVariantName{};
        std::uint32_t SampleEveryTicks{};
        // The blocks cover the run from its first tick to its last one (within k_CoverSlackSamples samples at each end).
        bool IsComplete{};
        // Another file of the same process and match also has these ticks (a pid reused by another session): the blocks of the first file that
        // has them are kept.
        bool IsAmbiguous{};
    };

    // The runs SelectRuns chose and how many it left out and why.
    struct RunSelection
    {
        // Best first when RunFilter::Best is set, else in the order of the index.
        std::vector<RunLocation> Runs{};
        // Left out by the updates, the outcome or the player.
        std::size_t Filtered{};
        // No block of the files given holds the run.
        std::size_t WithoutPoses{};
        // Played on another map variant than the filter, or on one the poses do not say.
        std::size_t OtherMapVariant{};
        // A line whose last tick is before its first one.
        std::size_t Invalid{};
    };

    // The poses of a run at one sampled tick.
    struct RunSample
    {
        std::uint32_t GameTick{};
        // The objects of the run as the format keeps them, without appearance (it is in RunRecording::Appearances).
        std::vector<Blam::Layout::Pose::Type::QuantizedPoseObject> Objects{};
    };

    // The poses of one run, read from its blocks.
    struct RunRecording
    {
        RunLocation Location{};
        // In tick order, one per tick, from one sample before the first tick of the run to one after its last one. A sample where the agent had no
        // live biped is kept with no objects.
        std::vector<RunSample> Samples{};
        // The first appearance known of each object of the run, by handle.
        std::unordered_map<std::uint32_t, Blam::Layout::Pose::Type::PoseAppearance> Appearances{};
        // Why a block of the run could not be read. The samples of the other blocks are kept.
        std::vector<std::string> Errors{};
    };

    // How the player blends between samples.
    struct PlayOptions
    {
        float TeleportStepPerTick{ k_TeleportStepPerTick };
        std::uint32_t MaxGapTicks{ k_MaxGapTicks };
    };

    // Where the clock is in a run.
    enum class RunPhase : std::uint8_t
    {
        // Inside the run with poses to draw (Objects can still be empty when the agent had no biped then).
        Playing,
        // Inside the run with no sample near enough (a hole in the recording): nothing to draw.
        Missing,
        // After the last tick of the run: nothing to draw.
        Ended
    };

    // The poses of a run at one instant of its clock.
    struct RunPose
    {
        RunPhase Phase{ RunPhase::Missing };
        // The game tick of the instant, with its fraction.
        double GameTick{};
        // The objects with their node matrices in world space, without appearance (it is in RunRecording::Appearances).
        std::vector<Blam::Layout::Pose::Type::PoseObject> Objects{};
        // Objects blended between two samples, and objects held at the last sample (a jump, a gap, the end of the samples, or not in the next one).
        std::size_t Blended{};
        std::size_t Held{};
    };
}