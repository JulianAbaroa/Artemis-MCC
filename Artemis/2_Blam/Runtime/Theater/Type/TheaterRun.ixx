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

    // Bytes in memory of a decoded block (PoseBlock) for each of its raw bytes, for EstimateWindowBytes. Measured on 41 blocks of e0d_prueba (2.6 in the median
    // and 3.16 at most) and on films with their loose objects, which hardly move (3.35 at most). Over the upper end, so the estimate does not fall short.
    inline constexpr double k_DecodedBytesPerRawByte{ 3.5 };

    // Which objects of a frame are of a run.
    enum class RunScope : std::uint8_t
    {
        // A run of a training: what the player owns, the object its biped rides and the flags they carry. The runs of a match may share an object.
        Agent,
        // A player of a film: what it owns and nothing else. The object it rides and the flag it carries are of the World run.
        FilmPlayer,
        // Everything of a film that is of no player: the vehicles, the weapons on the ground, the crates and the flags, each once whoever has them.
        FilmWorld
    };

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
        // What the first block says: the scnr of the map, the map variant (0 and empty when unknown) and the ticks between two samples. The name is the one
        // of the index when it has it.
        std::uint32_t MapId{};
        std::uint64_t MapVariantHash{};
        std::string MapVariantName{};
        std::uint32_t SampleEveryTicks{};
        // The blocks cover the run from its first tick to its last one (within k_CoverSlackSamples samples at each end).
        bool IsComplete{};
        // Another file of the same process and match also has these ticks (a pid reused by another session): the blocks of the first file that
        // has them are kept.
        bool IsAmbiguous{};
        RunScope Scope{ RunScope::Agent };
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

    // Which way the clock of the theater moves, to know which blocks to read ahead.
    enum class PlayDirection : std::uint8_t
    {
        Forward,
        Backward
    };

    // The blocks a run needs at one instant of its clock.
    struct RunBlocksNeeded
    {
        // Without them PoseAt cannot answer: the block with the tick and, in the gap between two blocks, the one after.
        std::vector<RunBlock> Required{};
        // The one the clock is about to reach: the next past the middle of the block when moving forward, the previous before it when backward.
        std::vector<RunBlock> Prefetch{};
    };

    // The poses of a run at one sampled tick.
    struct RunSample
    {
        std::uint32_t GameTick{};
        // The objects of the run in the frame, in the block they were decoded into. It points into the Objects of a RunPart.
        std::span<const Blam::Layout::Pose::Type::PoseBlockObject* const> Objects{};
    };

    // What a run plays from a block: the block, shared with the other runs of it, and which of its objects are of the run, frame after frame.
    // note: Immutable once made and always behind a shared pointer: the samples of a run point into it.
    struct RunPart
    {
        std::shared_ptr<const Blam::Layout::Pose::Type::PoseBlock> Poses{};
        std::vector<const Blam::Layout::Pose::Type::PoseBlockObject*> Objects{};
    };

    // What one block gave to one run: its samples and what keeps them alive.
    struct RunShare
    {
        RunBlock Block{};
        // In tick order.
        std::vector<RunSample> Samples{};
        // Null when the block could not be read.
        std::shared_ptr<const RunPart> Part{};
        // Why the block could not be read, empty when it was.
        std::string Error{};
    };

    // Ticks from First up to Last, not included.
    struct RunSpan
    {
        std::uint64_t First{};
        std::uint64_t Last{};
    };

    // The poses of one run, read from its blocks.
    struct RunRecording
    {
        RunLocation Location{};
        // In tick order, one per tick, from one sample before the first tick of the run to one after its last one. A sample where the agent had no
        // live biped is kept with no objects.
        std::vector<RunSample> Samples{};
        // Why a block of the run could not be read. The samples of the other blocks are kept.
        std::vector<std::string> Errors{};
        // The recording is a window: only the blocks given to ExtendWindow, and PoseAt answers Pending outside Covered. Not a window: the samples are
        // the whole run.
        bool IsWindow{};
        // The blocks of the run a window holds, in the order of RunLocation::Blocks (a block that failed is here too: its ticks are a hole, not a wait).
        std::vector<RunBlock> Blocks{};
        // What the samples of each of Blocks point into, at the same place (null for a block that failed).
        std::vector<std::shared_ptr<const RunPart>> Parts{};
        // The ticks a window can answer: those of the blocks it holds, joined when the blocks follow each other in the run. The first block of the run
        // reaches back to tick 0 and its last one on without end.
        std::vector<RunSpan> Covered{};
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
        Ended,
        // Inside the run but the window does not hold the blocks of this instant yet: nothing to draw, and not a hole of the recording.
        Pending
    };

    // The poses of a run at one instant of its clock.
    struct RunPose
    {
        RunPhase Phase{ RunPhase::Missing };
        // The game tick of the instant, with its fraction.
        double GameTick{};
        // The objects with their node matrices in world space, without appearance.
        std::vector<Blam::Layout::Pose::Type::PoseObject> Objects{};
        // Objects blended between two samples, and objects held at the last sample (a jump, a gap, the end of the samples, or not in the next one).
        std::size_t Blended{};
        std::size_t Held{};
    };

    // One instant of a run without its poses: which samples they are made of (InstantAt), for PoseNodes to write them.
    // note: Points into the recording, valid until it changes.
    struct RunInstant
    {
        RunPhase Phase{ RunPhase::Missing };
        // The game tick of the instant, with its fraction.
        double GameTick{};
        // The sample drawn, null when there is nothing to draw.
        const RunSample* Sample{};
        // The sample it is blended with, null when it is held.
        const RunSample* Next{};
        double Fraction{};
        // The largest step of the root of an object between the two samples that is still blended.
        double MaxStep{};
        RunScope Scope{ RunScope::Agent };
    };
}