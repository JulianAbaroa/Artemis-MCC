export module Blam.Runtime.Theater.System;

import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import std;

export namespace Blam::Runtime::Theater::System
{
    // Reads a .gidx (DA0430) as Agent/artemis/theater/index.py writes it.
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

    // Shares one decoded block out to the runs that use it: for each run the samples of the block that are of its match and ticks (the episode
    // with one sample of margin at each end), and of them its objects (the biped of the player, the chain of its children, the object it is attached to
    // whoever owns it, and the flags attached to one of them). A run of a film has the objects of its RunScope instead, the ones
    // of FilmWorld that are in more frames of the block first. An object the game did not draw in a sample (hidden, or hanging from one that was) is not in it.
    // param block: The block as ReadPoses gave it, never null. Nothing of it is copied: every share keeps it alive.
    // param where: Which block of which file it is, written to every share.
    // param runs: The runs that use the block, in the order of the shares returned. Each run keeps its own objects whoever else shares the frame.
    // return: One share per run. A block that could not be read gives shares with its Error, no part and no samples.
    // note: Pure, any thread. The cost is one pass over the objects of the frames, no extra read.
    auto DistributeBlock(std::shared_ptr<const Blam::Layout::Pose::Type::PoseBlock> block, const Type::Run::RunBlock& where,
        std::span<const Type::Run::RunLocation* const> runs) -> std::vector<Type::Run::RunShare>;

    // Adds what a block gave to a window, in place (the samples merge in tick order, a repeated tick keeps the one already there).
    // note: A share of a block that is not in the run, or that the window already holds, is ignored. A share with an Error counts as loaded: its ticks
    // are a hole (Missing), not something to wait for.
    auto ExtendWindow(Type::Run::RunRecording& window, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, Type::Run::RunShare share) -> void;

    // Drops from a window every block that is not in keep, with its samples and its part (a block no other run holds is freed).
    auto TrimWindow(Type::Run::RunRecording& window, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files,
        std::span<const Type::Run::RunBlock> keep) -> void;

    // Which blocks of a run the clock needs at these seconds (t = 0 at its first tick): Required, the block with the tick and, when the tick is
    // between the last frame of it and the next block, the next one (a pose there blends the two), and Prefetch for the direction of the clock: the next
    // block past the middle of this one, the previous one before it when going backward.
    // param leadSeconds: How far ahead of the end of its block a run reads the next (the start and the previous going backward), also before the
    // middle, so a fast clock does not reach it first.
    // param mostAhead: The most blocks read ahead going forward: past the next one, those that begin within leadSeconds, in order. For a clock that crosses
    // several blocks in a frame.
    // return: Empty lists for a run without blocks. Before the first block it is the first, after the last one the last.
    auto NeededBlocks(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files, double seconds,
        Type::Run::PlayDirection direction, double leadSeconds = 0.0, std::size_t mostAhead = 1) -> Type::Run::RunBlocksNeeded;

    // return: The bytes in memory of the lists a recording has of its own (its samples and the objects of its parts), with the heap overhead of each
    // allocation. The blocks it shares are not counted (BlockBytes).
    auto WindowBytes(const Type::Run::RunRecording& recording) -> std::uint64_t;

    // return: The bytes in memory of the arrays of a decoded block, with the heap overhead of each allocation.
    auto BlockBytes(const Blam::Layout::Pose::Type::PoseBlock& block) -> std::uint64_t;

    // return: The bytes the largest window of a run can take (a whole block and its neighbour), estimated from the raw bytes of its blocks in the index
    // of the files and k_DecodedBytesPerRawByte, before reading anything. Runs that hold the same blocks share them: the caller counts those once.
    auto EstimateWindowBytes(const Type::Run::RunLocation& run, std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::uint64_t;

    // return: The length of a run in seconds of the clock, from its first tick to its last one (0 for a line whose last tick is before its first).
    auto RunSeconds(const Type::Run::RunLocation& run) -> double;

    // return: The clock moved on by realSeconds of real time at its speed. A paused clock, or a time that is not finite, leaves it as it was, and
    // it never goes before 0.
    auto Advance(const Type::Clock::TheaterClock& clock, double realSeconds) -> Type::Clock::TheaterClock;

    // return: The clock at these seconds of the episode (scrub), its speed and pause kept. Not below 0. A time that is not finite is 0.
    auto Seek(const Type::Clock::TheaterClock& clock, double seconds) -> Type::Clock::TheaterClock;

    // return: The instant of a run at these seconds of its clock (t = 0 at its first tick): the sample to draw and the one to blend it with. Between two
    // samples each object is blended. A gap of more than MaxGapTicks between samples is a hole: the earlier sample is held for MaxGapTicks, then the run
    // is Missing. After the last tick of the run it is Ended.
    // note: On a window, an instant that needs a block the window does not hold is Pending (nothing to draw, wait for it), not Missing. Allocates nothing.
    // The result points into the recording and is valid until it changes. Any thread while nobody changes the recording.
    auto InstantAt(const Type::Run::RunRecording& recording, double seconds, const Type::Run::PlayOptions& options = {}) -> Type::Run::RunInstant;

    // Writes into nodes the node matrices in world space of the object of instant.Sample, reusing the memory of nodes. Blended: its node positions in a
    // line, its rotations by slerp, its scale in a line. An object is held at the earlier sample when it is not in the later one, has another node count
    // there or its root moved more than TeleportStepPerTick per tick (a jump: it shows at its new place from the later sample on).
    // param object: Its place in instant.Sample->Objects. instant.Sample must not be null.
    // return: Whether the nodes were blended.
    auto PoseNodes(const Type::Run::RunInstant& instant, std::size_t object, std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix>& nodes) -> bool;

    // return: The poses of a run at these seconds of its clock: every object of InstantAt posed by PoseNodes, in an object of its own.
    auto PoseAt(const Type::Run::RunRecording& recording, double seconds, const Type::Run::PlayOptions& options = {}) -> Type::Run::RunPose;
}