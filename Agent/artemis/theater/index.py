"""
index.py
The index of a run for the theater (DA0430): which episodes of metrics.jsonl ("episode" rows) lie in which ticks of which match of which
Artemis process, and how each agent fared in them. The player of the poses (.gpose) reads it to find the episode of a tick. Pure: text in,
text out, no numpy, no game.

Format .gidx, version 1. ASCII, one line per (episode, agent), fields separated by one TAB, lines ended by LF, no blank lines.
  line 1   #gidx<TAB>1<TAB><run name>
  line 2   episode<TAB>update<TAB>pid<TAB>match_id<TAB>tick_start<TAB>tick_end<TAB>player<TAB>return<TAB>took<TAB>captured<TAB>terminated
  line 3+  one line per agent of each episode, in the order of the rows and of the agents in them:
    episode     decimal, the 1-based count of finished episodes of the run (the "episode" field of the row)
    update      decimal, the update of the training in which the episode finished
    pid         decimal, the process id of the Artemis (Bridge) that played it: the key of its .gpose
    match_id    decimal, the match of the episode (the one it started in, also when another match cut it)
    tick_start  decimal, GameTick of the first tick of the episode
    tick_end    decimal, GameTick of the last tick the episode saw (tick_end >= tick_start unless the clock went back)
    player      0x%08X, the handle of the agent (its player id in the poses)
    return      decimal with 4 decimals, the sum of the rewards of the agent in the episode
    took        0 or 1, the agent took a flag in the episode
    captured    0 or 1, the agent captured a flag in the episode
    terminated  0 or 1, the episode ended by RoundEnd / GameOver (0: cut by the time limit or by another match)
    map         the map variant the episode was played on (the "map" field of the row, or --artemis-log). Empty when nobody knows it. Optional: the
                files written before it have neither the field nor its name in line 2
Episodes of old runs, without pid or match_id, have no line; they are counted as skipped. A reader must refuse a first line that is not
#gidx with version 1 and a second line that is not the columns above, and may ignore anything after the last column of a line.
CLI: python -m artemis.theater.index <run dir> [--out <file>] [--artemis-log <Artemis.txt>]  (default <run dir>/<name of the dir>.gidx)
--artemis-log: for a run whose rows have no "map": the map of an episode is the last map variant the log says was written before it began.
"""
import argparse
import bisect
import json
import os
import re
import sys
import time

VERSION = 1
COLUMNS = ["episode", "update", "pid", "match_id", "tick_start", "tick_end", "player", "return", "took", "captured", "terminated"]
MAP_COLUMN = "map"
_WRITTEN = re.compile(r'^\ufeff?(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d) .*Map variant "([^"]+)" written')
_KEYS = ("pid", "match_id", "tick_start", "tick_end")


def EpisodeLines(row):
    """row: an "episode" row of metrics.jsonl. return: its lines (one per agent), or None if it has no pid, match_id or ticks (old run)."""
    if any(row.get(key) is None for key in _KEYS):
        return None
    lines = []
    name = " ".join(str(row.get("map") or "").split())
    for handle, agent in row.get("agents", {}).items():
        lines.append("\t".join([str(int(row["episode"])), str(int(row["update"])), str(int(row["pid"])), str(int(row["match_id"])),
                                str(int(row["tick_start"])), str(int(row["tick_end"])), "0x%08X" % int(handle),
                                "%.4f" % float(agent["return"]), str(int(bool(agent.get("took")))),
                                str(int(bool(agent.get("captured")))), str(int(bool(row.get("terminated")))), name]))
    return lines


def BuildIndex(rows, name):
    """rows: the rows of a metrics.jsonl (any kind). return: (text of the .gidx, episodes written, episodes skipped)."""
    lines = ["#gidx\t%d\t%s" % (VERSION, name), "\t".join(COLUMNS + [MAP_COLUMN])]
    episodes = skipped = 0
    for row in rows:
        if row.get("kind") != "episode":
            continue
        episode = EpisodeLines(row)
        if episode is None:
            skipped += 1
            continue
        episodes += 1
        lines += episode
    return "\n".join(lines) + "\n", episodes, skipped


def ParseIndex(text):
    """text: a .gidx. return: (run name, [dict by column]). The player is the int of the hex, the bools are bool, the return a float.
    Raises ValueError on a header or a line that is not the format."""
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    first = lines[0].split("\t") if lines else []
    if len(first) != 3 or first[0] != "#gidx" or first[1] != str(VERSION):
        raise ValueError("not a .gidx of version %d: %r" % (VERSION, lines[0] if lines else ""))
    columns = lines[1].split("\t") if len(lines) > 1 else []
    has_map = columns == COLUMNS + [MAP_COLUMN]
    if columns != COLUMNS and not has_map:
        raise ValueError("the second line of a .gidx must be the columns: " + "\t".join(COLUMNS))
    entries = []
    for number, line in enumerate(lines[2:], start=3):
        fields = line.split("\t")
        if len(fields) < len(COLUMNS):
            raise ValueError("line %d has %d fields, %d expected" % (number, len(fields), len(COLUMNS)))
        entry = {column: int(fields[i]) for i, column in enumerate(COLUMNS) if column not in ("player", "return", "took", "captured", "terminated")}
        entry["player"] = int(fields[6], 16)
        entry["return"] = float(fields[7])
        for i in (8, 9, 10):
            entry[COLUMNS[i]] = fields[i] == "1"
        entry[MAP_COLUMN] = fields[len(COLUMNS)] if has_map and len(fields) > len(COLUMNS) else ""
        entries.append(entry)
    return first[2], entries


def ReadRows(path):
    """The rows of a metrics.jsonl; a line that is not JSON (a write cut by a crash) is ignored."""
    rows = []
    with open(path, encoding="utf-8") as stream:
        for line in stream:
            try:
                rows.append(json.loads(line))
            except ValueError:
                continue
    return rows


def WrittenMaps(text):
    """text: an Artemis.txt. return: [(unix time, map variant)] of the ones written, in order. The log has the local time of the PC, so this runs on it."""
    found = (_WRITTEN.match(line) for line in text.splitlines())
    return [(time.mktime(time.strptime(match[1], "%Y-%m-%d %H:%M:%S")), match[2]) for match in found if match]


def FillMaps(rows, written):
    """Gives each episode row without "map" the last map variant written before it began. The log has whole seconds and a round begins after its write, so
    half a second of margin is enough. return: the rows filled."""
    times, filled = [when for when, _ in written], 0
    for row in rows:
        if row.get("kind") != "episode" or row.get("map"):
            continue
        last = bisect.bisect_right(times, row["time"] - row["seconds"] + 0.5) - 1
        if last >= 0:
            row["map"] = written[last][1]
            filled += 1
    return filled


def WriteIndex(run_dir, out=None, artemis_log=None):
    """Indexes <run_dir>/metrics.jsonl into out (default <run_dir>/<name of the dir>.gidx). return: (path, episodes, lines, skipped)."""
    run_dir = os.path.abspath(run_dir)
    name = os.path.basename(run_dir)
    rows = ReadRows(os.path.join(run_dir, "metrics.jsonl"))
    if artemis_log:
        with open(artemis_log, encoding="utf-8", errors="replace") as stream:
            FillMaps(rows, WrittenMaps(stream.read()))
    text, episodes, skipped = BuildIndex(rows, name)
    path = out or os.path.join(run_dir, name + ".gidx")
    with open(path, "w", encoding="ascii", newline="\n") as stream:
        stream.write(text)
    return path, episodes, text.count("\n") - 2, skipped


def IndexAfterTraining(run_dir):
    """The .gidx of a run that just ended, so the theater finds its episodes without running this module by hand. return: the line for the log of
    the training (never raises: a run without metrics.jsonl or a file that cannot be written only says why)."""
    if not os.path.isfile(os.path.join(run_dir, "metrics.jsonl")):
        return "index: no metrics.jsonl, no .gidx written"
    try:
        path, episodes, lines, skipped = WriteIndex(run_dir)
    except (OSError, ValueError) as error:
        return "WARN index: %s" % error
    return "index: %s: %d episodes, %d lines, %d skipped (no pid or match_id)" % (path, episodes, lines, skipped)


def main(argv=None):
    parser = argparse.ArgumentParser(prog="python -m artemis.theater.index", description="Index of the episodes of a run (.gidx).")
    parser.add_argument("run", help="run directory (holds metrics.jsonl)")
    parser.add_argument("--out", help="output file (default <run>/<name>.gidx)")
    parser.add_argument("--artemis-log", help="Artemis.txt of the run, for the maps of rows that do not say them")
    args = parser.parse_args(argv)
    if not os.path.exists(os.path.join(args.run, "metrics.jsonl")):
        print("no metrics.jsonl in " + args.run, file=sys.stderr)
        return 1
    path, episodes, lines, skipped = WriteIndex(args.run, args.out, args.artemis_log)
    print("%s: %d episodes, %d lines, %d skipped (no pid or match_id)" % (path, episodes, lines, skipped))
    return 0


if __name__ == "__main__":
    sys.exit(main())
