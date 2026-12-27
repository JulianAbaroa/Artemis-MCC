"""
test_pose_check.py
Agent/scripts/pose_check.py (GRAB.2, DA0426): the minimal reader of the .gpose (versions 1 to 4, with and without footer) and the count of the
episodes of a run with and without poses. The files are written here with the layout of Blam.Layout.Pose; the blocks carry no real frames
because the reader never decodes them.
"""
import json
import os
import struct
import sys

from tdump_writer import Repo

AGENT = os.path.join(Repo(), "Agent")
SCRIPTS = os.path.join(AGENT, "scripts")
for path in (AGENT, SCRIPTS):
    if path not in sys.path:
        sys.path.insert(0, path)

import pose_check  # noqa: E402


def Block(match, first, last, frames=10, name="", variant_hash=0, map_id=3006):
    return {"match": match, "first": first, "last": last, "frames": frames, "name": name, "hash": variant_hash, "map": map_id}


def WritePose(path, blocks, pid=4242, version=2, footer=True, sample_every=2, cut=0):
    """Writes a .gpose with the given blocks (dicts of Block). cut: bytes dropped from the end."""
    out = bytearray(struct.pack("<4sIIIQI4s", b"GPOS", version, 32, pid, 1_700_000_000, sample_every, b"\0" * 4))
    infos = []
    for block in blocks:
        payload = bytes(7)
        fields = [len(out), len(payload), 100, block["frames"], block["match"], block["map"], block["first"], block["last"], 0]
        if version >= 2:
            info = struct.pack("<QIIIIIIIIQ64s", *fields, block["hash"], block["name"].encode("utf-8"))
        else:
            info = struct.pack("<QIIIIIIII", *fields)
        infos.append(info)
        out += struct.pack("<4sI", b"GBLK", 0) + info + payload
    if footer:
        index_offset = len(out)
        for info in infos:
            out += info
        out += struct.pack("<4sIQQ", b"GEND", len(infos), index_offset, sum(b["frames"] for b in blocks))
    if cut:
        del out[-cut:]
    with open(path, "wb") as stream:
        stream.write(bytes(out))
    return path


def Episode(episode, start, end, match=1, pid=4242):
    return {"episode": episode, "pid": pid, "match_id": match, "tick_start": start, "tick_end": end}


def test_reads_v2_with_map_variant_and_v1_without(tmp_path):
    v2 = pose_check.ReadPoseFile(WritePose(tmp_path / "a.gpose", [Block(1, 0, 100, name="Forge Arena", variant_hash=0xABCDEF)]))
    assert v2["version"] == 2 and v2["pid"] == 4242 and v2["sample_every"] == 2 and not v2["is_cut"]
    assert v2["blocks"][0]["map_variant_name"] == "Forge Arena"
    assert v2["blocks"][0]["map_variant_hash"] == 0xABCDEF

    v1 = pose_check.ReadPoseFile(WritePose(tmp_path / "b.gpose", [Block(1, 0, 100), Block(2, 0, 50)], version=1))
    assert v1["version"] == 1 and not v1["is_cut"]
    assert [b["match_id"] for b in v1["blocks"]] == [1, 2]
    assert v1["blocks"][0]["map_variant_name"] == "" and v1["blocks"][0]["map_variant_hash"] == 0


def test_a_file_without_footer_gives_its_whole_blocks(tmp_path):
    blocks = [Block(1, 0, 100), Block(1, 102, 200), Block(2, 0, 40)]
    for version in (1, 2):
        whole = pose_check.ReadPoseFile(WritePose(tmp_path / ("w%d.gpose" % version), blocks, version=version, footer=False))
        assert whole["is_cut"] and len(whole["blocks"]) == 3
        # Cut inside the payload of the last block: that one is lost.
        cut = pose_check.ReadPoseFile(WritePose(tmp_path / ("c%d.gpose" % version), blocks, version=version, footer=False, cut=3))
        assert cut["is_cut"] and len(cut["blocks"]) == 2
        # A footer that lost its end is not trusted either.
        torn = pose_check.ReadPoseFile(WritePose(tmp_path / ("t%d.gpose" % version), blocks, version=version, footer=True, cut=5))
        assert torn["is_cut"] and len(torn["blocks"]) == 3


def test_refuses_what_is_not_a_gpose_or_another_version(tmp_path):
    (tmp_path / "x.gpose").write_bytes(b"NOPE" + bytes(60))
    (tmp_path / "short.gpose").write_bytes(b"GP")
    for name in ("x.gpose", "short.gpose"):
        try:
            pose_check.ReadPoseFile(str(tmp_path / name))
        except ValueError:
            pass
        else:
            raise AssertionError(name)
    for version in (3, 4):
        read = pose_check.ReadPoseFile(WritePose(tmp_path / ("v%d.gpose" % version), [Block(1, 0, 10, name="Arena", variant_hash=7)], version=version))
        assert read["version"] == version and read["blocks"][0]["map_variant_name"] == "Arena"
    try:
        pose_check.ReadPoseFile(WritePose(tmp_path / "v5.gpose", [Block(1, 0, 10)], version=5))
    except ValueError as error:
        assert "version 5" in str(error)
    else:
        raise AssertionError("version 5")


def test_counts_episodes_with_and_without_poses(tmp_path):
    files = [pose_check.ReadPoseFile(WritePose(tmp_path / "a.gpose", [Block(1, 0, 400), Block(2, 100, 300), Block(3, 0, 90), Block(3, 200, 300)]))]
    episodes = [
        Episode(1, 10, 390),            # inside a block of its match
        Episode(2, 100, 300, match=2),  # exactly the block
        Episode(3, 0, 400, match=1),    # the whole block
        Episode(4, 0, 300, match=3),    # a gap of 110 ticks between the blocks of the match: partial
        Episode(5, 380, 600, match=1),  # the poses end 200 ticks before: partial
        Episode(6, 10, 90, match=9),    # no block of that match
        Episode(7, 10, 90, pid=1),      # no file of that pid
        Episode(8, 50, 10),             # the clock went back
        Episode(1, 10, 390),            # a repeated line (another agent of the same episode)
    ]
    result = pose_check.Check(episodes, files)
    assert result["episodes"] == 8
    assert (result["full"], result["partial"], result["none"], result["invalid"]) == (3, 2, 2, 1)
    assert [e["episode"] for e in result["without"]] == [6, 7, 8]
    assert result["files"][0]["frames"] == 40 and result["files"][0]["blocks"] == 4


def test_the_slack_of_two_samples_does_not_count_against_an_episode(tmp_path):
    files = [pose_check.ReadPoseFile(WritePose(tmp_path / "a.gpose", [Block(1, 10, 90), Block(1, 94, 200)], sample_every=2))]
    assert pose_check.Classify(Episode(1, 8, 202), {4242: files}) == "full"
    assert pose_check.Classify(Episode(1, 5, 202), {4242: files}) == "partial"
    assert pose_check.Classify(Episode(1, 8, 207), {4242: files}) == "partial"


def test_a_run_is_read_from_its_metrics_and_the_cli_gives_the_exit_code(tmp_path, capsys):
    run = tmp_path / "run1"
    run.mkdir()
    rows = [{"kind": "episode", "episode": 1, "update": 1, "pid": 4242, "match_id": 1, "tick_start": 0, "tick_end": 100, "agents": {}},
            {"kind": "episode", "episode": 2, "update": 1, "pid": 4242, "match_id": 2, "tick_start": 0, "tick_end": 100, "agents": {}},
            {"kind": "episode", "episode": 3, "update": 1, "agents": {}},
            {"kind": "update", "update": 1}]
    (run / "metrics.jsonl").write_text("\n".join(json.dumps(r) for r in rows) + "\nnot json\n", encoding="utf-8")
    poses = tmp_path / "poses"
    poses.mkdir()

    assert pose_check.main([str(run), "--poses", str(poses)]) == 2            # no .gpose
    WritePose(poses / "20261210_100000_4242.gpose", [Block(1, 0, 100)])
    assert pose_check.main([str(run), "--poses", str(poses)]) == 1            # the episode of match 2 has none
    assert "without: 1" in capsys.readouterr().out
    WritePose(poses / "20261210_110000_4242.gpose", [Block(2, 0, 100)])
    assert pose_check.main([str(run), "--poses", str(poses), "--json"]) == 0
    assert json.loads(capsys.readouterr().out)["full"] == 2
    assert pose_check.main([str(tmp_path / "missing"), "--poses", str(poses)]) == 2


def test_a_run_with_only_a_gidx_is_read_from_it(tmp_path):
    from artemis.theater import index
    run = tmp_path / "run2"
    run.mkdir()
    row = {"kind": "episode", "episode": 1, "update": 1, "pid": 4242, "match_id": 1, "tick_start": 0, "tick_end": 100, "terminated": True,
           "agents": {str(0xEC700000): {"return": 1.0}}}
    text = index.BuildIndex([row], "run2")[0]
    (run / "run2.gidx").write_text(text, encoding="ascii", newline="\n")
    assert pose_check.LoadEntries(str(run)) == [e for e in index.ParseIndex(text)[1]]
    assert pose_check.LoadEntries(str(run))[0]["tick_end"] == 100
