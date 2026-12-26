"""The .gmatch reader (Tools/gmatch.py). sample.gmatch is written by the C++ writer (DISABLED_MatchFileShared.Write) and MatchFileTests reads it with
the same values expected here, so the two readers cannot drift apart."""
import os, struct
import numpy as np
import pytest
import gmatch

SHARED = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gmatch", "sample.gmatch")


def Bytes():
    with open(SHARED, "rb") as handle:
        return handle.read()


def Plain(row):
    """A row as plain values, its arrays as lists."""
    return tuple(value.tolist() if isinstance(value, np.ndarray) else value for value in row.tolist())


def Offsets(data):
    """Where each block starts, and the end of the file."""
    offsets = [8]
    while offsets[-1] + 16 <= len(data):
        offsets.append(offsets[-1] + 16 + struct.unpack_from("<I", data, offsets[-1] + 12)[0])
    return offsets


def test_the_shared_file_reads_as_the_cpp_reader_reads_it():
    match = gmatch.Read(SHARED)
    assert match.CutReason == ""

    meta = match.Meta
    assert (meta["schema"], meta["tick_rate"], meta["sample_every"], meta["source"]) == ("gmatch/1", 60, 6, "test")
    assert (meta["map"], meta["map_variant"], meta["game_type"], meta["film"], meta["missing"]) == (
        "forge_halo", 'Desert Bus: "Displace"', "CTF", "", ["film"])
    assert meta["teams"] == [{"id": 0, "name": "Red"}, {"id": 1, "name": "Blue"}]
    assert meta["players"] == [
        {"slot": 0, "handle": 0xEC700000, "gamertag": "Uno", "xuid": "2533274800000001", "first_tick": 3, "last_tick": 27},
        {"slot": 1, "handle": 0xEC710001, "gamertag": "D\u00f3s", "xuid": "18446744073709551615", "first_tick": 15, "last_tick": 27}]

    assert match.Samples["Tick"].tolist() == [3, 9, 15, 21, 27]
    assert match.Samples["PlayerCount"].tolist() == [1, 1, 2, 2, 2]
    assert match.Samples["RoundTicksRemaining"].tolist() == [7200, 7194, 7188, 7182, 7176]
    assert set(match.Samples["Phase"].tolist()) == {2} and set(match.Samples["Round"].tolist()) == {1}
    assert match.Samples["Score"].tolist() == [[-1, 3]] * 5

    for index in range(5):
        first = match.PlayersOf(index)[0]
        assert Plain(first) == (0, 0, 3, 1, 1000, 850, 0, 65535, [1.5 + index, -2.0, 3.25], [32767, 0, -32767], 0, 0xE5D00010, gmatch.NO_HANDLE)
        flag, = match.FlagsOf(index)
        carrier = 0 if index >= 3 else gmatch.NO_SLOT
        assert Plain(flag) == (1, int(index >= 3), 0, 0, carrier, [0, 0, 0], [5.0 + index, 6.0, 7.0], [5.0, 6.0, 7.5], 0)
    assert [int(match.PlayersOf(index)[1]["Connection"]) for index in (2, 3, 4)] == [113, 113, 2]
    second = match.PlayersOf(4)[1]
    assert Plain(second) == (1, 1, 7, 2, 3000, 1000, 0, 2, [10.0, 20.0, 34.0], [0, 0, 0], 0, 0xE5D10011, 0xE6000020)

    assert [Plain(row) for row in match.Events] == [(16, 0x780000, 0, 0, 1, 0, 0xE5D10011, [0.0] * 3, 0.0), (20, 0, 16, 0, 255, 0, 0xFFFFFFFF, [0.0] * 3, 0.0)]
    assert [Plain(row) for row in match.Damage] == [(14, 0xE5D10011, 0, [0, 0, 0], 0.25, 1.0, 45.0, 70.0)]
    assert match.End == {"complete": True, "reason": "film_end", "first_tick": 0, "last_tick": 27, "samples": 5, "events": 2, "damage": 1,
                         "dropped_ticks": 3, "drops": [[9, 1], [24, 2]], "jumped_ticks": 0, "jumps": []}


def test_a_file_cut_at_any_byte_keeps_its_complete_blocks():
    data = Bytes()
    offsets = Offsets(data)
    samplesAfter = [0, 0, 0, 0, 2, 4, 5, 5]
    assert len(offsets) == len(samplesAfter)
    for size in range(8, len(data)):
        match = gmatch.Parse(data[:size])
        complete = int(np.searchsorted(offsets, size, side="right")) - 1
        assert (match.CutReason == "") == (offsets[complete] == size), size
        assert len(match.Samples) == samplesAfter[complete], size
        assert match.End is None, size


def test_unknown_kinds_are_skipped():
    data = Bytes()
    at = Offsets(data)[1]
    mixed = data[:at] + b"GMAT" + struct.pack("<III", 6, 1000, 5) + b"abcde" + data[at:]
    match = gmatch.Parse(mixed)
    assert match.CutReason == "" and len(match.Samples) == 5 and match.End["complete"]


@pytest.mark.parametrize("byte", [0, 11, 16])
def test_a_corrupt_block_keeps_what_came_before(byte):
    data = bytearray(Bytes())
    data[Offsets(data)[4] + byte] = 0x7F
    match = gmatch.Parse(bytes(data))
    assert match.CutReason and len(match.Samples) == 2 and match.End is None


def test_what_is_not_a_match_file_is_refused():
    for data in (b"", b"GMT", b"GPOS\x01\0\0\0", b"GMTH\x02\0\0\0"):
        with pytest.raises(gmatch.MatchError):
            gmatch.Parse(data)


def test_show(capsys, tmp_path):
    assert gmatch.Main(["show", SHARED]) == 0
    text = capsys.readouterr().out
    assert "complete (film_end)" in text and "3 dropped ticks, 1 before 9, 2 before 24" in text
    assert gmatch.Main(["show", SHARED, "--tick", "26"]) == 0
    assert "tick 21" in capsys.readouterr().out
    assert gmatch.Main(["show", str(tmp_path / "none.gmatch")]) == 2


def Block(kind, raw, declared=None):
    from compression import zstd
    data = zstd.compress(raw)
    return gmatch.BLOCK_MARKER + struct.pack("<III", kind, len(raw) if declared is None else declared, len(data)) + data


@pytest.mark.parametrize("block", [Block(gmatch.META, b"[1]"), Block(gmatch.END, b"[" * 200000), Block(gmatch.META, b"{" + b" " * 5000 + b"}", 10)])
def test_a_block_that_is_not_what_it_says_is_corrupt(block):
    match = gmatch.Parse(gmatch.FILE_MAGIC + struct.pack("<I", 1) + block)
    assert "corrupt" in match.CutReason
    assert match.Meta is None and match.End is None
