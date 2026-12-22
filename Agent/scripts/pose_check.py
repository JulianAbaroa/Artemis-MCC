"""
pose_check.py
Checks that the episodes of a training run have poses (GRAB.2, DA0426, DA0430): the episodes of its metrics.jsonl (or its .gidx) give
(pid, match_id, tick_start, tick_end), and the .gpose files of the poses folder give, for each pid, the blocks (match_id, first and last tick)
that its index of the footer lists. An episode "has poses" when blocks of its pid and match cover its ticks. No game, no numpy:

    python Agent/scripts/pose_check.py <run dir> [--poses <folder>] [--gidx <file>] [--json]

    run dir      holds metrics.jsonl (the .gidx of the run, <name of the dir>.gidx, is used when there is no metrics.jsonl)
    --poses      folder of the .gpose files (default %LOCALAPPDATA%\\Artemis\\Poses)
    --gidx       read this .gidx instead of the metrics.jsonl of the run dir
    --json       print the result as JSON

The reader of the .gpose is minimal: the header of the file and the index of blocks of the footer (versions 1 to 3, the blocks of 2 and 3 have the same header), or, for a file without
footer (a crash), the blocks it can walk. It decodes no frame. A tick the poses miss by up to two samples at either end of an episode, or a gap of
up to two samples inside it (a dropped sample), does not count against it. Exit code 0 when every episode has poses, 1 when one has not, 2 on
an error (no run, no .gpose).
"""
import argparse
import glob
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from artemis.theater import index  # noqa: E402

MAGIC = b"GPOS"
BLOCK_MARKER = b"GBLK"
END_MARKER = b"GEND"
FIRST_VERSION = 1
LAST_VERSION = 3

HEADER = struct.Struct("<4sIIIQI4s")                  # magic, version, header size, pid, start unix seconds, sample every, reserved
FOOTER = struct.Struct("<4sIQQ")                       # marker, block count, index offset, frame count
BLOCK_PREFIX = struct.Struct("<4sI")                   # marker, reserved
INFO_V1 = struct.Struct("<QIIIIIIII")                  # offset, compressed, raw, frames, match, map, first tick, last tick, reserved
INFO_V2 = struct.Struct("<QIIIIIIIIQ64s")              # the same, then hash and name of the map variant
MAX_BLOCK_BYTES = 64 << 20
SAMPLES_OF_SLACK = 2


def _Block(fields, version):
    offset, compressed, raw, frames, match, map_id, first, last = fields[:8]
    block = {"offset": offset, "compressed": compressed, "raw": raw, "frames": frames, "match_id": match, "map_id": map_id,
             "first_tick": first, "last_tick": last, "map_variant_hash": 0, "map_variant_name": ""}
    if version >= 2:
        block["map_variant_hash"] = fields[9]
        block["map_variant_name"] = fields[10].split(b"\0", 1)[0].decode("utf-8", errors="replace")
    return block


def ReadPoseFile(path):
    """path: a .gpose. return: {"path", "version", "pid", "sample_every", "blocks": [dict], "is_cut"}. Raises ValueError if it is not a .gpose of a
    version this reader knows."""
    with open(path, "rb") as stream:
        data = stream.read()
    if len(data) < HEADER.size:
        raise ValueError("%s: shorter than the header of a .gpose" % path)
    magic, version, header_size, pid, _start, sample_every, _reserved = HEADER.unpack_from(data, 0)
    if magic != MAGIC:
        raise ValueError("%s: not a .gpose" % path)
    if not FIRST_VERSION <= version <= LAST_VERSION:
        raise ValueError("%s: version %d, this reader reads %d to %d" % (path, version, FIRST_VERSION, LAST_VERSION))
    info = INFO_V1 if version == FIRST_VERSION else INFO_V2
    result = {"path": path, "version": version, "pid": pid, "sample_every": sample_every, "blocks": [], "is_cut": True}

    # The index of the footer, when the file has one that is whole.
    if len(data) >= header_size + FOOTER.size:
        marker, count, index_offset, _frames = FOOTER.unpack_from(data, len(data) - FOOTER.size)
        if marker == END_MARKER and header_size <= index_offset and index_offset + count * info.size + FOOTER.size == len(data):
            blocks = [_Block(info.unpack_from(data, index_offset + i * info.size), version) for i in range(count)]
            result["blocks"] = blocks
            result["is_cut"] = False
            return result

    # Without it: the blocks that are whole, from the start.
    position = header_size
    block_header = BLOCK_PREFIX.size + info.size
    while position + block_header <= len(data):
        marker, _reserved = BLOCK_PREFIX.unpack_from(data, position)
        fields = info.unpack_from(data, position + BLOCK_PREFIX.size)
        compressed = fields[1]
        if marker != BLOCK_MARKER or compressed > MAX_BLOCK_BYTES or position + block_header + compressed > len(data):
            break
        block = _Block(fields, version)
        block["offset"] = position
        result["blocks"].append(block)
        position += block_header + compressed
    return result


def _Intervals(blocks, match_id):
    """The (first, last) ticks of the blocks of a match, sorted and merged where they touch or overlap."""
    spans = sorted((b["first_tick"], b["last_tick"]) for b in blocks if b["match_id"] == match_id)
    merged = []
    for first, last in spans:
        if merged and first <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], last)
        else:
            merged.append([first, last])
    return merged


def Classify(episode, files):
    """episode: dict with pid, match_id, tick_start, tick_end. files: {pid: [file dicts of ReadPoseFile]}.
    return: "full" (the poses cover the episode, the slack of two samples at the ends and in a gap allowed), "partial" (some of its ticks have poses),
    "none" (no block of its pid and match overlaps it) or "invalid" (tick_end before tick_start)."""
    start, end = episode["tick_start"], episode["tick_end"]
    if end < start:
        return "invalid"
    blocks = []
    slack = 0
    for file in files.get(episode["pid"], []):
        blocks += file["blocks"]
        slack = max(slack, SAMPLES_OF_SLACK * max(file["sample_every"], 1))
    spans = [s for s in _Intervals(blocks, episode["match_id"]) if s[0] <= end and s[1] >= start]
    if not spans:
        return "none"
    if spans[0][0] - start > slack or end - spans[-1][1] > slack:
        return "partial"
    if any(b[0] - a[1] > slack for a, b in zip(spans, spans[1:])):
        return "partial"
    return "full"


def Check(entries, pose_files):
    """entries: the entries of a .gidx (index.ParseIndex) or rows with pid, match_id, tick_start, tick_end. pose_files: the ReadPoseFile results.
    return: {"episodes": n, "full": n, "partial": n, "none": n, "invalid": n, "without": [episodes with no poses], "files": [...], "variants": [...]}"""
    by_pid = {}
    for file in pose_files:
        by_pid.setdefault(file["pid"], []).append(file)

    seen = set()
    result = {"episodes": 0, "full": 0, "partial": 0, "none": 0, "invalid": 0, "without": []}
    for entry in entries:
        key = (entry.get("episode"), entry["pid"], entry["match_id"], entry["tick_start"], entry["tick_end"])
        if key in seen:
            continue
        seen.add(key)
        status = Classify(entry, by_pid)
        result["episodes"] += 1
        result[status] += 1
        if status in ("none", "invalid"):
            result["without"].append({"episode": entry.get("episode"), "pid": entry["pid"], "match_id": entry["match_id"],
                                      "tick_start": entry["tick_start"], "tick_end": entry["tick_end"], "status": status})
    result["files"] = [{"path": f["path"], "pid": f["pid"], "version": f["version"], "blocks": len(f["blocks"]), "is_cut": f["is_cut"],
                        "frames": sum(b["frames"] for b in f["blocks"])} for f in pose_files]
    variants = {}
    for file in pose_files:
        for block in file["blocks"]:
            variants[(file["pid"], block["match_id"], block["map_variant_name"], block["map_variant_hash"])] = True
    result["variants"] = [{"pid": p, "match_id": m, "name": n, "hash": "0x%016X" % h} for (p, m, n, h) in sorted(variants)]
    return result


def LoadEntries(run_dir, gidx=None):
    """return: the episodes of a run as dicts, from the given .gidx, from the metrics.jsonl of the run dir or from the .gidx of the dir."""
    run_dir = os.path.abspath(run_dir)
    name = os.path.basename(run_dir)
    candidate = gidx or os.path.join(run_dir, name + ".gidx")
    if gidx or not os.path.exists(os.path.join(run_dir, "metrics.jsonl")):
        with open(candidate, encoding="ascii") as stream:
            return index.ParseIndex(stream.read())[1]
    entries = []
    for row in index.ReadRows(os.path.join(run_dir, "metrics.jsonl")):
        if row.get("kind") == "episode" and all(row.get(k) is not None for k in ("pid", "match_id", "tick_start", "tick_end")):
            entries.append({"episode": int(row["episode"]), "pid": int(row["pid"]), "match_id": int(row["match_id"]),
                            "tick_start": int(row["tick_start"]), "tick_end": int(row["tick_end"])})
    return entries


def DefaultPoseFolder():
    return os.path.join(os.environ.get("LOCALAPPDATA", ""), "Artemis", "Poses")


def Format(result):
    lines = ["episodes: %d  with poses: %d (full %d, partial %d)  without: %d  invalid: %d" % (
        result["episodes"], result["full"] + result["partial"], result["full"], result["partial"], result["none"], result["invalid"])]
    for file in result["files"]:
        lines.append("  %s: pid %d, v%d, %d blocks, %d frames%s" % (os.path.basename(file["path"]), file["pid"], file["version"], file["blocks"],
                                                                    file["frames"], ", cut (no footer)" if file["is_cut"] else ""))
    for episode in result["without"]:
        lines.append("  no poses: episode %s pid %d match %d ticks %d..%d (%s)" % (
            episode["episode"], episode["pid"], episode["match_id"], episode["tick_start"], episode["tick_end"], episode["status"]))
    return "\n".join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Episodes of a run that have poses in the .gpose files.")
    parser.add_argument("run", help="run directory (metrics.jsonl or <name>.gidx)")
    parser.add_argument("--poses", help="folder of the .gpose files (default %%LOCALAPPDATA%%\\Artemis\\Poses)")
    parser.add_argument("--gidx", help="read this .gidx instead of the metrics.jsonl")
    parser.add_argument("--json", action="store_true", help="print JSON")
    args = parser.parse_args(argv)

    try:
        entries = LoadEntries(args.run, args.gidx)
    except (OSError, ValueError) as error:
        print("cannot read the episodes of %s: %s" % (args.run, error), file=sys.stderr)
        return 2

    folder = args.poses or DefaultPoseFolder()
    paths = sorted(glob.glob(os.path.join(folder, "*.gpose")))
    files = []
    for path in paths:
        try:
            files.append(ReadPoseFile(path))
        except (OSError, ValueError) as error:
            print("skipped " + str(error), file=sys.stderr)
    if not files:
        print("no .gpose in " + folder, file=sys.stderr)
        return 2

    result = Check(entries, files)
    print(json.dumps(result, indent=2) if args.json else Format(result))
    return 0 if result["none"] == 0 and result["invalid"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
