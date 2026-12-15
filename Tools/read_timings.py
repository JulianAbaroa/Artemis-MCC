"""Groups the 'Timings per frame' lines of the ghosts in an Artemis log into one row per ghost count.

The Theater 'Performance test' multiplies the ghosts (x1, x32, x64, x128) and EntryInjectionService logs one line per second
('Log timings' in the panel). Consecutive lines with the same ghost count form a run; the first line of a run (the change) and
runs shorter than --min-lines are left out, and the rest are averaged weighted by their frames. With several runs of one count the
longest is kept (use --all to list every run).

  python Tools/read_timings.py <Artemis.txt> [--min-lines 3] [--all]
"""

import argparse
import re
import sys
from dataclasses import dataclass, field

LINE = re.compile(
    r"Timings per frame over (?P<frames>\d+) frames: frame (?P<frame>[\d.]+) ms, (?P<ghosts>\d+) ghosts with (?P<built>\d+) objects built"
    r"(?: and (?P<dropped>\d+) far parts left out)?(?:, (?P<reused>\d+) far objects reused)?, datums (?P<datums>[\d.]+) ms, "
    r"engine preparation (?P<engine>[\d.]+) ms, draw (?P<draw>[\d.]+) ms in (?P<renders>\d+) model renders"
)
FIELDS = ("frame", "datums", "engine", "draw", "built", "dropped", "reused", "renders")


@dataclass
class Run:
    ghosts: int
    first_time: str
    lines: list = field(default_factory=list)

    def average(self) -> dict:
        frames = sum(int(line["frames"]) for line in self.lines)
        result = {"frames": frames}
        for name in FIELDS:
            result[name] = sum(float(line[name] or 0) * int(line["frames"]) for line in self.lines) / frames
        return result


def read_runs(path: str) -> list:
    runs = []
    with open(path, encoding="utf-8", errors="replace") as log:
        for text in log:
            match = LINE.search(text)
            if not match:
                continue
            ghosts = int(match["ghosts"])
            if not runs or runs[-1].ghosts != ghosts:
                runs.append(Run(ghosts=ghosts, first_time=text[11:19]))
            runs[-1].lines.append(match.groupdict())
    return runs


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--min-lines", type=int, default=3, help="lines a run needs after its first one (default 3)")
    parser.add_argument("--all", action="store_true", help="every run, not only the longest of each ghost count")
    args = parser.parse_args()

    runs = [run for run in read_runs(args.log) if len(run.lines) - 1 >= args.min_lines]
    for run in runs:
        run.lines = run.lines[1:]
    if not args.all:
        longest = {}
        for run in runs:
            if run.ghosts not in longest or len(run.lines) > len(longest[run.ghosts].lines):
                longest[run.ghosts] = run
        runs = sorted(longest.values(), key=lambda run: run.ghosts)
    if not runs:
        print("No run of 'Timings per frame' lines long enough (turn on 'Log timings' in the Theater panel).")
        return 1

    print(f"{'ghosts':>6} {'from':>8} {'lines':>5} {'fps':>5} {'frame':>6} {'draw':>6} {'engine':>6} {'datums':>6} "
          f"{'built':>6} {'far':>5} {'reused':>6} {'renders':>7} {'us/ghost':>8}")
    for run in runs:
        a = run.average()
        cpu = a["draw"] + a["engine"] + a["datums"]
        print(f"{run.ghosts:>6} {run.first_time:>8} {len(run.lines):>5} {1000.0 / a['frame']:>5.1f} {a['frame']:>6.1f} {a['draw']:>6.1f} "
              f"{a['engine']:>6.2f} {a['datums']:>6.2f} {a['built']:>6.0f} {a['dropped']:>5.0f} {a['reused']:>6.0f} {a['renders']:>7.0f} "
              f"{cpu * 1000.0 / run.ghosts:>8.1f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
