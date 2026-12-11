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

    // Reads the poses of the runs from their blocks. Each block is read once even when several runs share it.
    // param streams: The streams of the files, in the order of files. A null stream fails its blocks.
    // return: One recording per run, in order: the objects of the agent (its biped, the chain of its children and the object it is attached to,
    // whoever owns it) and the flags attached to one of them, by sample. A block that cannot be read is in Errors and the others are kept.
    auto ReadRuns(std::span<const Type::Run::RunLocation> runs, std::span<std::istream* const> streams,
        std::span<const Blam::Layout::Pose::Type::PoseReaderState> files) -> std::vector<Type::Run::RunRecording>;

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
    auto PoseAt(const Type::Run::RunRecording& recording, double seconds, const Type::Run::PlayOptions& options = {}) -> Type::Run::RunPose;
}