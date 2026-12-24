export module Bridge.Codec.Dump.Type;

import Contract.Bridge.Type;
import std;

export namespace Bridge::Codec::Dump::Type
{
    // Version of the .tdump format (DA0151). Raised when the file header, the record header or the order of the blocks changes.
    // note: 2 adds the Objectives and Stands blocks at the end of each record. 3 adds the Weapons and Projectiles blocks after them.
    // 4 adds the Explosives block and 5 the Lifts block (DA0261). A reader of an older version reads those files without the blocks they do not have.
    // 6 adds the possession of the user to BridgeTickHeader (PossessedPlayer and PossessedInput, DA0365): a schema change only, the blocks and their order
    // are those of 5. 7 adds the Views block after the Lifts (ViewCount rows, DA0369) and the rest of the layout of F4: the position and the amount of the events and
    // RequestViewMode of the client control. A reader of version 6 or older reads those files without Views.
    inline constexpr std::uint32_t k_TickDumpVersion{ 7 };

    // First bytes of a .tdump file.
    inline constexpr std::array<char, 8> k_TickDumpMagic{ 'A', 'T', 'D', 'U', 'M', 'P', '\0', '\0' };

    // Marker of each tick record.
    inline constexpr std::array<char, 4> k_TickRecordMarker{ 'T', 'I', 'C', 'K' };

    // Marker of the footer, written when the recording stops.
    inline constexpr std::array<char, 4> k_TickDumpEndMarker{ 'T', 'E', 'N', 'D' };

    // TickRecordHeader::Flags: the Tick had a Match (GameTick is valid).
    inline constexpr std::uint16_t k_TickRecordHasMatch{ 1 };

    // TickRecordHeader::Flags: events left the window of the BridgeTick before they were written (some are missing).
    inline constexpr std::uint16_t k_TickRecordEventsLost{ 2 };

    // TickRecordHeader::Flags: the record carries every live entity, not the changes since the previous record.
    inline constexpr std::uint16_t k_TickRecordKeyframe{ 4 };

    // TickRecordHeader::Flags: ElapsedMicroseconds was measured. An older file, or a replay that does not measure, has it off and 0 there.
    inline constexpr std::uint16_t k_TickRecordTimeMeasured{ 8 };

    // TickRecordHeader::Flags: the events are the ones of a client (EventLog::IsPartial): a gap in EngineSequence is not a loss.
    inline constexpr std::uint16_t k_TickRecordEventsPartial{ 16 };

    // Start of a .tdump file, followed by LayoutJsonSize bytes of k_BridgeLayoutJson.
    struct TickDumpFileHeader
    {
        std::array<char, 8> Magic{};
        std::uint32_t Version{};
        // Size of this header, so a reader can skip fields it does not know.
        std::uint32_t HeaderSize{};
        std::uint64_t LayoutHash{};
        std::uint32_t LayoutVersion{};
        std::uint32_t LayoutJsonSize{};
        std::uint32_t RecordHeaderSize{};
        std::uint32_t Reserved{};
        std::array<char, 64> MapName{};
        std::array<char, 32> StartTime{};
        // What was recorded: "manual", a film or a scenario (DA0151 sec. 5).
        std::array<char, 64> Source{};
    };

    static_assert(sizeof(TickDumpFileHeader) == 200);

    // Start of one tick record, followed by BridgeTickHeader, BridgeMatch, Players[PlayerCount], Entities[ChangedEntityCount],
    // u32 RemovedHandles[RemovedEntityCount], Events[NewEventCount], Objectives[ObjectiveCount], Stands[StandCount], Weapons[WeaponCount], Projectiles[ProjectileCount], Explosives[ExplosiveCount], Lifts[LiftCount] and Views[ViewCount], with the sizes
    // of the layout of the file. The counts are in BridgeTickHeader. A file whose layout has no such fields has no such blocks.
    // note: Entities are a delta, because almost every row repeats from one tick to the next (98.9% measured in Forge World): the
    // rows that are new or differ from the previous record, and the handles of the previous record that are gone. A keyframe
    // carries every live row and no removed handle. BridgeTickHeader::EntityCount is the full live count either way.
    struct TickRecordHeader
    {
        std::array<char, 4> Marker{};
        // Match GameTick of the Tick, 0 without a Match.
        std::uint32_t GameTick{};
        // Ticks the AI thread dropped right before this one.
        std::uint32_t DroppedBefore{};
        // Events of this Tick not written by an earlier record.
        std::uint16_t NewEventCount{};
        std::uint16_t Flags{};
        std::uint16_t ChangedEntityCount{};
        std::uint16_t RemovedEntityCount{};
        // Real time since the previous record (the first: since the start of the recording), saturated to 32 bits.
        // note: Only valid with k_TickRecordTimeMeasured. It was the reserved field, always 0, so older files read as not measured.
        std::uint32_t ElapsedMicroseconds{};
    };

    static_assert(sizeof(TickRecordHeader) == 24);

    // End of a complete .tdump file. A file without it was cut (crash or closed game).
    struct TickDumpFooter
    {
        std::array<char, 4> Marker{};
        std::uint32_t Reserved{};
        std::uint64_t RecordedTicks{};
        std::uint64_t DroppedTicks{};
        // Times the AI thread waited because the queue was full.
        std::uint64_t QueueWaits{};
        // Records with k_TickRecordEventsLost.
        std::uint64_t EventLosses{};
    };

    static_assert(sizeof(TickDumpFooter) == 40);

    // Records between two keyframes: 10 s of game. A reader rebuilds a tick from the keyframe before it.
    inline constexpr std::uint32_t k_KeyframeInterval{ 600 };

    // What the writer of the .tdump keeps between records.
    struct TickDumpWriterState
    {
        // Entity rows of the previous record, sorted by handle, the base of the next delta.
        std::vector<Contract::Bridge::Type::BridgeEntity> PreviousEntities{};
        // Records written since the last keyframe.
        std::uint32_t RecordsSinceKeyframe{};
        // Sequence of the newest event already written, to write each event once.
        std::uint32_t LastEventSequence{};
    };

    // What the writer tells about one record.
    struct TickDumpWriteResult
    {
        std::uint64_t Bytes{};
        // Events left the window of the BridgeTick before they were written (k_TickRecordEventsLost).
        bool IsEventsLost{};
    };

    // Counters of the footer.
    struct TickDumpCounters
    {
        std::uint64_t RecordedTicks{};
        std::uint64_t DroppedTicks{};
        std::uint64_t QueueWaits{};
        std::uint64_t EventLosses{};
    };
}