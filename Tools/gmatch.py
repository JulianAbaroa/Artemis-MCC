"""
gmatch.py
Reads the .gmatch files of the match recorder (BOT1): what the report and the video of a match need, at 10 samples per second. The format
is the one of Blam.Layout.MatchFile (C++): 'GMTH' + u32 version, then blocks of 'GMAT' + u32 kind + u32 raw bytes + u32 compressed bytes +
zstd. Little endian. Kinds: 1 META (JSON, the last one counts), 2 SAMPLES, 3 EVENTS, 4 DAMAGE, 5 END (JSON). Other kinds are skipped, and a
file that was cut is good up to its last complete block.

    python Tools/gmatch.py show FILE              Summary: the match, the counts, the lost ticks and whether it is complete.
    python Tools/gmatch.py show FILE --tick T     The sample at or before the tick: players and flags.

As a module: Read(path) -> Match. Match.Samples is one array with a row per sample; Match.Players and Match.Flags hold the rows of all the
samples and Match.PlayersOf(i) / Match.FlagsOf(i) give the ones of sample i.

A slot is an entry of the player table, not a person: who comes back has another slot and the same xuid. 255 is nobody, 65535 and 0xFFFFFFFF
no data. Shield and Health are thousandths (1000 = full), Aim is in steps of 1 / 32767.

A row of Match.Damage is what one attacker has done to one biped so far: the fractions add up its hits, so the last row of a (Biped, AttackerSlot)
is the one in force. A row with both fractions at 0 says that the damage of that attacker does not count anymore (the shield recharged, or another
attacker took its place).

Needs numpy and Python 3.14 (compression.zstd), or an older Python with the zstandard package.
Exit code: 0 read, 2 cannot read the file.
"""
import argparse, dataclasses, json, os, struct, sys
import numpy as np

FILE_MAGIC, BLOCK_MARKER, VERSION = b"GMTH", b"GMAT", 1
META, SAMPLES, EVENTS, DAMAGE, END = 1, 2, 3, 4, 5
MAX_BLOCK_BYTES = 64 << 20
NO_SLOT, NO_VALUE, NO_HANDLE = 255, 65535, 0xFFFFFFFF
HAS_BODY, IS_ALIVE, IS_CROUCHING = 1, 2, 4

SAMPLE = np.dtype([("Tick", "<u4"), ("PlayerCount", "u1"), ("FlagCount", "u1"), ("Phase", "u1"), ("Round", "u1"), ("Score", "<i2", 2),
                   ("RoundTicksRemaining", "<i4")])
# Position is the world position of the biped (its feet, or its place in the seat), not the camera. It is 0, 0, 0 when there is no biped.
# Connection is the raw state of the engine, in bits: 1 connected, 2 gone (its row stays until another player takes it), 8 not in play yet. Look at the bit:
# who leaves before the first spawn is 10. Values with other bits (0, 17, 113) come for a moment and are kept.
PLAYER = np.dtype([("Slot", "u1"), ("Team", "u1"), ("Bits", "u1"), ("Connection", "u1"), ("Shield", "<u2"), ("Health", "<u2"), ("RespawnTicks", "<u2"),
                   ("Seat", "<u2"), ("Position", "<f4", 3), ("Aim", "<i2", 3), ("Pad1", "<u2"), ("Biped", "<u4"), ("Vehicle", "<u4")])
FLAG = np.dtype([("BaseTeam", "u1"), ("State", "u1"), ("AlliesInZone", "u1"), ("IsResetRunning", "u1"), ("CarrierSlot", "u1"), ("Pad", "u1", 3),
                 ("Position", "<f4", 3), ("Stand", "<f4", 3), ("ResetTicks", "<i4")])
EVENT = np.dtype([("Tick", "<u4"), ("Key", "<u4"), ("Kind", "u1"), ("CauseSlot", "u1"), ("EffectSlot", "u1"), ("Pad", "u1"), ("EffectObject", "<u4"),
                  ("Position", "<f4", 3), ("Amount", "<f4")])
DAMAGE_ROW = np.dtype([("Tick", "<u4"), ("Biped", "<u4"), ("AttackerSlot", "u1"), ("Pad", "u1", 3), ("HealthFraction", "<f4"),
                       ("ShieldFraction", "<f4"), ("MaxHealth", "<f4"), ("MaxShield", "<f4")])
assert [d.itemsize for d in (SAMPLE, PLAYER, FLAG, EVENT, DAMAGE_ROW)] == [16, 40, 36, 32, 28]


class MatchError(Exception):
    """The file is not a .gmatch this script reads."""


def Decompress(data, size):
    try:
        from compression import zstd
    except ImportError:
        import zstandard
        try:
            return zstandard.ZstdDecompressor().decompress(data, max_output_size=size)
        except zstandard.ZstdError as error:
            raise ValueError(str(error)) from None
    try:
        # One byte more than declared, so a block that is larger is seen without decompressing all of it.
        return zstd.ZstdDecompressor().decompress(data, max_length=size + 1)
    except zstd.ZstdError as error:
        raise ValueError(str(error)) from None


@dataclasses.dataclass
class Match:
    Meta: dict | None = None
    Samples: np.ndarray = dataclasses.field(default_factory=lambda: np.zeros(0, SAMPLE))
    Players: np.ndarray = dataclasses.field(default_factory=lambda: np.zeros(0, PLAYER))
    Flags: np.ndarray = dataclasses.field(default_factory=lambda: np.zeros(0, FLAG))
    Events: np.ndarray = dataclasses.field(default_factory=lambda: np.zeros(0, EVENT))
    Damage: np.ndarray = dataclasses.field(default_factory=lambda: np.zeros(0, DAMAGE_ROW))
    # None when the recording was not closed.
    End: dict | None = None
    # Why the reading stopped before the end of the file, empty when it did not.
    CutReason: str = ""

    def __post_init__(self):
        self.Index()

    def Index(self):
        """Where the players and the flags of each sample start."""
        self.FirstPlayer = np.concatenate(([0], np.cumsum(self.Samples["PlayerCount"], dtype=np.int64)))
        self.FirstFlag = np.concatenate(([0], np.cumsum(self.Samples["FlagCount"], dtype=np.int64)))

    def PlayersOf(self, index):
        return self.Players[self.FirstPlayer[index]:self.FirstPlayer[index + 1]]

    def FlagsOf(self, index):
        return self.Flags[self.FirstFlag[index]:self.FirstFlag[index + 1]]


def ParseSamples(raw):
    """Bytes of a SAMPLES block -> the bytes of its samples, its players and its flags. ValueError when a sample does not end inside it."""
    samples, players, flags = bytearray(), bytearray(), bytearray()
    offset = 0
    while offset < len(raw):
        rows = offset + SAMPLE.itemsize
        if rows > len(raw):
            raise ValueError("a sample does not end inside it")
        playersEnd = rows + raw[offset + 4] * PLAYER.itemsize
        flagsEnd = playersEnd + raw[offset + 5] * FLAG.itemsize
        if flagsEnd > len(raw):
            raise ValueError("a sample does not end inside it")
        samples += raw[offset:rows]
        players += raw[rows:playersEnd]
        flags += raw[playersEnd:flagsEnd]
        offset = flagsEnd
    return samples, players, flags


def ReadObject(raw):
    try:
        value = json.loads(raw)
    except RecursionError:
        raise ValueError("its JSON is too deep") from None
    if not isinstance(value, dict):
        raise ValueError("its JSON is not an object")
    return value


def Parse(data):
    """Bytes of a file -> Match. MatchError when it is not a .gmatch of this version."""
    if len(data) < 8 or data[:4] != FILE_MAGIC:
        raise MatchError("it is not a .gmatch file")
    version = struct.unpack_from("<I", data, 4)[0]
    if version != VERSION:
        raise MatchError(f"version {version} of the format, this script reads {VERSION}")

    match = Match()
    samples, players, flags, events, damage = (bytearray() for _ in range(5))
    offset, block = 8, 0
    while offset < len(data):
        if offset + 16 > len(data):
            match.CutReason = f"the file ends inside the header of block {block}"
            break
        kind, rawBytes, compressedBytes = struct.unpack_from("<III", data, offset + 4)
        if data[offset:offset + 4] != BLOCK_MARKER or max(rawBytes, compressedBytes) > MAX_BLOCK_BYTES:
            match.CutReason = f"block {block} has a corrupt header"
            break
        start, offset = offset + 16, offset + 16 + compressedBytes
        if offset > len(data):
            match.CutReason = f"the file ends inside block {block}"
            break
        if META <= kind <= END:
            try:
                raw = Decompress(data[start:offset], rawBytes)
                if len(raw) != rawBytes:
                    raise ValueError("it does not decompress to its size")
                if kind == META:
                    match.Meta = ReadObject(raw)
                elif kind == END:
                    match.End = ReadObject(raw)
                elif kind == SAMPLES:
                    for target, rows in zip((samples, players, flags), ParseSamples(raw)):
                        target += rows
                else:
                    if rawBytes % (EVENT if kind == EVENTS else DAMAGE_ROW).itemsize:
                        raise ValueError("it does not hold whole rows")
                    (events if kind == EVENTS else damage).extend(raw)
            except ValueError as error:
                match.CutReason = f"block {block} is corrupt: {error}"
                break
        block += 1

    match.Samples, match.Players, match.Flags = np.frombuffer(samples, SAMPLE), np.frombuffer(players, PLAYER), np.frombuffer(flags, FLAG)
    match.Events, match.Damage = np.frombuffer(events, EVENT), np.frombuffer(damage, DAMAGE_ROW)
    match.Index()
    return match


def Read(path):
    with open(path, "rb") as handle:
        return Parse(handle.read())


def Clock(ticks):
    return f"{ticks // 3600}:{ticks // 60 % 60:02}"


def Summary(match, size):
    meta, end, ticks = match.Meta or {}, match.End, match.Samples["Tick"]
    lines = [f"{meta.get('map_variant') or '?'} | {meta.get('game_type') or '?'} | map {meta.get('map') or '?'} | film {meta.get('film') or '?'}",
             f"{size / 1e6:.2f} MB, {len(ticks)} samples, {len(match.Events)} events, {len(match.Damage)} damage rows, "
             f"{len(meta.get('players', []))} slots"]
    if len(ticks):
        lines.append(f"ticks {ticks[0]} to {ticks[-1]} ({Clock(int(ticks[-1]) - int(ticks[0]))})")
    if meta.get("missing"):
        lines.append("missing: " + ", ".join(meta["missing"]))
    if end is None:
        lines.append("NOT CLOSED: there is no END block")
    else:
        lines.append(f"{'complete' if end.get('complete') else 'NOT COMPLETE'} ({end.get('reason', '?')}), last tick {end.get('last_tick')}, "
                     f"{end.get('dropped_ticks', 0)} dropped ticks" + "".join(f", {count} before {tick}" for tick, count in end.get("drops", [])[:10]))
        if end.get("jumped_ticks"):
            lines.append(f"{end['jumped_ticks']} jumped ticks" + "".join(f", {count} before {tick}" for tick, count in end.get("jumps", [])[:10]))
    if match.CutReason:
        lines.append("CUT: " + match.CutReason)
    return lines


def Sample(match, tick):
    index = int(np.searchsorted(match.Samples["Tick"], tick, side="right")) - 1
    if index < 0:
        return [f"no sample at or before tick {tick}"]
    names = {player["slot"]: player["gamertag"] for player in (match.Meta or {}).get("players", [])}
    row = match.Samples[index]
    lines = [f"tick {row['Tick']} phase {row['Phase']} round {row['Round']} score {row['Score'].tolist()} remaining {row['RoundTicksRemaining']}"]
    for player in match.PlayersOf(index):
        x, y, z = player["Position"].tolist()
        lines.append(f"  {player['Slot']:3} {names.get(int(player['Slot']), '?'):16} team {player['Team']} bits {player['Bits']} shield {player['Shield']} "
                     f"health {player['Health']} respawn {player['RespawnTicks']} seat {player['Seat']} at {x:.2f} {y:.2f} {z:.2f}")
    for flag in match.FlagsOf(index):
        x, y, z = flag["Position"].tolist()
        lines.append(f"  flag {flag['BaseTeam']} state {flag['State']} carrier {flag['CarrierSlot']} reset {flag['ResetTicks']} at {x:.2f} {y:.2f} {z:.2f}")
    return lines


def Main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    show = commands.add_parser("show")
    show.add_argument("file")
    show.add_argument("--tick", type=int)
    args = parser.parse_args(arguments)
    try:
        match = Read(args.file)
    except (OSError, MatchError) as error:
        print(f"ERROR: {error}")
        return 2
    print("\n".join(Summary(match, os.path.getsize(args.file)) if args.tick is None else Sample(match, args.tick)))
    return 0


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(Main())
