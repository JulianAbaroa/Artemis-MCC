export module Bridge.Codec.Match.System;

import Blam.Layout.MatchFile.Type;
import Bridge.Codec.Match.Type;
import Bridge.Codec.Tick.Type;
import std;

// What a .gmatch keeps of each Tick. Copies and quantizes, never computes. Pure: the caller owns the memory.
export namespace Bridge::Codec::Match::System
{
    // Gives the rows of the tick and moves the memory to it.
    // param droppedBefore: Ticks Artemis lost right before this one.
    // return: The sample, in the first tick and then in the first one of every k_MatchSampleEveryTicks ticks, the new events of the log and the
    // attacker slots that changed.
    // note: A tick that repeats or goes back gives nothing, and neither do the ones after it until the match passes the last tick recorded.
    // note: An attacker slot that empties (the shield starts to recharge) gives no row.
    auto Advance(const Bridge::Codec::Tick::Type::Tick& tick, std::uint64_t droppedBefore, Type::MatchMemory& memory) -> Type::MatchRows;

    // The rows of the last tick could not be kept: it counts as a tick Artemis lost.
    auto DropLast(Type::MatchMemory& memory) -> void;

    // Fills the teams and the players of the META block.
    auto FillRoster(const Type::MatchMemory& memory, Blam::Layout::MatchFile::Type::MatchMeta& meta) -> void;

    // return: The END block of a recording that stops here.
    // param isAtEnd: The match reached its end, so the recording is complete if it has the start and no jumps.
    auto MakeEnd(const Type::MatchMemory& memory, std::string_view reason, bool isAtEnd) -> Blam::Layout::MatchFile::Type::MatchEnd;
}