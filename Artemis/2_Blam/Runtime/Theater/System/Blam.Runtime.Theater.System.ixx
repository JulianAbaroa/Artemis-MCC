export module Blam.Runtime.Theater.System;

import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import std;

export namespace Blam::Runtime::Theater::System
{
    // Reads a .gidx (D430) as Agent/artemis/theater/index.py writes it.
    // return: The entries, or in Reason why the text is not one (the line and what is wrong) and no entries: a first line that is not #gidx of
    // k_IndexVersion, a second line that is not k_IndexColumns, a line with fewer fields or a field that is not its number (decimal, the player
    // hexadecimal with or without 0x, the flags 0 or 1). Fields after the last column are ignored, and lines may end in CR LF.
    auto ParseIndex(std::string_view text) -> Type::Index::IndexFile;

    // Finds the blocks of the .gpose files that hold the poses of one line of the index: the files of its process (Pid), the blocks of its match
    // whose ticks meet its ticks, with one sample of margin at each end.
    // param files: The states OpenReader gave, one per file. A file that is not open is skipped.
    // note: A block that has ticks another file already gave for the same pid and match (a pid reused by another session) is left out and the run
    // is IsAmbiguous.
    auto LocateRun(std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, const Type::Index::IndexEntry& entry)
        -> Type::Run::RunLocation;

    // Chooses the runs of an index to play: by the filter, then the best by Return (ties by episode, then player).
    // return: The runs with their blocks and the counts of the lines left out.
    auto SelectRuns(std::span<const Type::Index::IndexEntry> entries, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files,
        const Type::Run::RunFilter& filter) -> Type::Run::RunSelection;

    // Reads the poses of the runs from their blocks. Each block is read once even when several runs share it, and dropped as soon as it was shared out.
    // param streams: The streams of the files, in the order of files. A null stream fails its blocks.
    // return: One recording (not a window: all the samples of the run) per run, in order: the objects of the agent (its biped, the chain of its
    // children and the object it is attached to, whoever owns it) and the flags attached to one of them, by sample. A block that cannot be read is
    // in Errors and the others are kept.
    // note: For a few runs. A player that holds thousands of runs shares a block with DistributeBlock and keeps windows with MakeWindow.
    auto ReadRuns(std::span<const Type::Run::RunLocation> runs, std::span<std::istream* const> streams,
        std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::vector<Type::Run::RunRecording>;

    // Shares one decoded block out to the runs that use it: for each run the samples of the block that are of its match and ticks (the episode
    // with one sample of margin at each end), its objects as ReadRuns keeps them, and the appearances the block carries for them.
    // param block: The block as ReadBlock gave it, whole: it can be dropped after this call.
    // param where: Which block of which file it is, written to every share.
    // param runs: The runs that use the block, in the order of the shares returned. Each run keeps its own objects whoever else shares the frame.
    // return: One share per run. A block that could not be read gives shares with its Error and no samples.
    // note: Pure, any thread. The cost is one pass over the objects of the frames, no extra read.
    auto DistributeBlock(const Blam::Layout::Pose::Type::PoseBlockResult& block, const Type::Run::RunBlock& where,
        std::span<const Type::Run::RunLocation* const> runs) -> std::vector<Type::Run::RunShare>;

    // Joins what some blocks gave to a run into a window PoseAt can play.
    // param files: The states OpenReader gave, to know the ticks of each block of the run.
    // param shares: Of any blocks of the run, in any order. A share of a block that is not in run.Blocks is ignored.
    // return: The recording (IsWindow) with the samples in tick order (a repeated tick keeps the first of the earlier block), the first appearance
    // known of each object, the errors of the blocks that failed, and Covered. A block that failed counts as loaded: its ticks are a hole (Missing),
    // not something to wait for.
    auto MakeWindow(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files,
        std::vector<Type::Run::RunShare> shares) -> Type::Run::RunRecording;

    // Which blocks of a run the clock needs at these seconds (t = 0 at its first tick): Required, the block with the tick and, when the tick is
    // between the last frame of it and the next block, the next one (a pose there blends the two), and Prefetch for the direction of the clock.
    // return: Empty lists for a run without blocks. Before the first block it is the first, after the last one the last.
    auto NeededBlocks(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, double seconds,
        Type::Run::PlayDirection direction) -> Type::Run::RunBlocksNeeded;

    // return: The bytes in memory of the samples and appearances of a recording, with the heap overhead of each allocation. What a window costs.
    auto WindowBytes(const Type::Run::RunRecording& recording) -> std::uint64_t;

    // return: The bytes the largest window of a run can take (a block and its neighbour), estimated from the raw bytes of its blocks in the index
    // of the files and k_DecodedBytesPerRawByte, before reading anything.
    auto EstimateWindowBytes(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::uint64_t;

    // return: The length of a run in seconds of the clock, from its first tick to its last one (0 for a line whose last tick is before its first).
    auto RunSeconds(const Type::Run::RunLocation& run) -> double;

    // return: The clock moved on by realSeconds of real time at its speed. A paused clock, or a time that is not finite, leaves it as it was, and
    // it never goes before 0.
    auto Advance(const Type::Clock::TheaterClock& clock, double realSeconds) -> Type::Clock::TheaterClock;

    // return: The clock at these seconds of the episode (scrub), its speed and pause kept. Not below 0. A time that is not finite is 0.
    auto Seek(const Type::Clock::TheaterClock& clock, double seconds) -> Type::Clock::TheaterClock;

    // return: The poses of a run at these seconds of its clock (t = 0 at its first tick). Between two samples each object is blended: its node
    // positions in a line, its rotations by slerp, its scale in a line. An object is held at the earlier sample when it is not in the later one,
    // has another node count there or its root moved more than TeleportStepPerTick per tick (a jump: it shows at its new place from the later
    // sample on). A gap of more than MaxGapTicks between samples is a hole: the earlier sample is held for MaxGapTicks, then the run is Missing.
    // After the last tick of the run it is Ended.
    // note: On a window, an instant that needs a block the window does not hold is Pending (nothing to draw, wait for it), not Missing.
    auto PoseAt(const Type::Run::RunRecording& recording, double seconds, const Type::Run::PlayOptions& options = {}) -> Type::Run::RunPose;
}