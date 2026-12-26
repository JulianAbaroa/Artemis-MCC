export module Blam.Layout.MatchFile.System;

import Blam.Layout.MatchFile.Type;
import std;

// The .gmatch format: what the report and the video of a match need, 10 samples per second instead of a whole Tick per tick.
export namespace Blam::Layout::MatchFile::System
{
    // Writes the header of the file and starts the state.
    // return: Bytes written.
    auto WriteFileHeader(std::ostream& stream, Type::MatchWriterState& state, const Type::MatchWriterOptions& options = {}) -> std::uint64_t;

    // Writes a META block now. It can be called again when the players change: the last one counts.
    // return: Bytes written.
    auto WriteMeta(std::ostream& stream, const Type::MatchWriterState& state, const Type::MatchMeta& meta) -> std::uint64_t;

    // Adds a sample, and flushes when the state holds the samples of a block.
    // return: Bytes written, 0 while everything stays in the state.
    // note: The players and the flags over 255 are left out.
    auto WriteSample(std::ostream& stream, Type::MatchWriterState& state, const Type::MatchSample& sample) -> std::uint64_t;

    // Adds an event or a change of an attacker slot. They reach the file with the next flush.
    auto AddEvent(Type::MatchWriterState& state, const Type::MatchEventRow& event) -> void;
    auto AddDamage(Type::MatchWriterState& state, const Type::MatchDamageRow& damage) -> void;

    // Writes the blocks being built: the events, the damage and the samples.
    // note: The samples go last, so a file cut between them has every event of the samples it has.
    // return: Bytes written.
    auto Flush(std::ostream& stream, Type::MatchWriterState& state) -> std::uint64_t;

    // Flushes and writes the END block with the counts of the state. The state is closed.
    // return: Bytes written.
    auto WriteEnd(std::ostream& stream, Type::MatchWriterState& state, Type::MatchEnd end) -> std::uint64_t;

    // Reads a whole file. The kinds of block it does not know are skipped and a file without END is read up to its last complete block.
    // note: Never throws on bad data.
    auto ReadMatch(std::istream& stream) -> Type::MatchReading;
}