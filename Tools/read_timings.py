"""Reads the ghost measurements of an Artemis log and prints one row per measured step.

Everything a measurement needs is written to the log by the mod, so nothing is typed by hand:
  - EntryInjectionService, while 'Log timings' is on, writes once per second the CPU times per frame ('Timings per frame', with
    the ghosts, the objects the engine prepared and the palettes built from nodes, how far from the camera they are and the time of the call of
    Present and of Artemis at Present, to split the frame), the GPU times and work of each pass of the ghosts ('GPU of the ghosts')
    and the switches of the ghosts each time they change ('Ghost settings').
  - The Theater 'Performance test' > 'Measure' goes through a list of ghost counts and marks each step in the log
    ('Measurement started', 'Measurement step N of M measured from here', 'Measurement step N of M ends'), and before the end of a step how many
    times the theater made the ghosts in it and how long each make took (a part of Artemis at Present).

With marks, the lines of each measured step are averaged (weighted by their frames) and shown with the label, the settings and
the distances. Without marks (copies changed by hand), consecutive lines with the same ghost count form a run; the first line of
a run is left out, runs shorter than --min-lines too, and the longest run of each count is kept (--all lists every run).

Each step also prints what the ghosts were made of (GR8, 'Log timings' on): from the last window of the step, the summary per definition and pass
('Ghost parts in this window'), and the 40 parts with most objects per frame ('Ghost part:' lines) averaged over the windows of the step. A part is one draw of
the engine (start/count/base index) of a definition in a pass, with the material number it has in its definition, its size in wu (0 when unknown, the own LOD
only knows the parts it simplified), the rows of palette it reads, the objects drawn per frame, the triangles of each and the levels of the own LOD it was
drawn at (L0 is the mesh of the engine). Use --parts N for another number of parts (0 prints none).
With 'Log timings' on, the check of the exact box of each part (GR9a C, 'Ghost part boxes in this window') is also summed over the windows of each step: parts with and
without box, vertices skinned on the CPU and the ones outside their box (must be 0), the worst distance outside and the mean slack (volume of the vertices over the
volume of the box, 1 is a tight box).
With the culling of the parts on the GPU (GR9b, 'GPU culling of ghost parts in this window') the members tested and what became of them (no box, out of the view, behind the
depth, visible), the jobs with a box, the batches drawn indirect and the time on the GPU and on the CPU are summed over the windows of each step.

  python Tools/read_timings.py <Artemis.txt> [--min-lines 3] [--all] [--parts 40]
"""

import argparse
import re
import sys
from dataclasses import dataclass, field

CPU = re.compile(
    r"Timings per frame over (?P<frames>\d+) frames: frame (?P<frame>[\d.]+) ms, (?P<ghosts>\d+) ghosts with (?P<built>\d+) objects built"
    r"(?: and (?P<dropped>\d+) far parts left out)?(?:, (?P<reused>\d+) far objects reused)?(?:, (?P<unseen>\d+) out of view left unbuilt)?(?:, (?P<occluded>\d+) behind the depth)?, datums (?P<datums>[\d.]+) ms, "
    r"engine preparation (?P<engine>[\d.]+) ms, draw (?P<draw>[\d.]+) ms in (?P<renders>\d+) model renders"
    r"(?:, (?P<calls>\d+) objects prepared by the engine, (?P<nodes>[\d.]+) palettes built from nodes in (?P<nodems>[\d.]+) ms)?"
    r"(?:, ghosts from the camera nearest (?P<nearest>[\d.]+) median (?P<median>[\d.]+) farthest (?P<farthest>[\d.]+) wu)?"
    r"(?:, Present (?P<present>[\d.]+) ms, Artemis at Present (?P<artemis>[\d.]+) ms)?"
)
PASS = r"(?P<{0}>[\d.]+) ms (?P<{0}_v>\d+) vertices (?P<{0}_t>\d+) triangles (?P<{0}_vs>\d+) vs (?P<{0}_ps>\d+) ps"
GPU = re.compile(
    r"GPU of the ghosts per frame over (?P<frames>\d+) frames \((?P<discarded>\d+) discarded\): frame (?P<gpu>[\d.]+) ms, "
    + ", ".join(f"{name} {PASS.format(name)}" for name in ("albedo", "color"))
    + r"(?:; prepare over (?P<prepframes>\d+) frames \(palettes (?P<palettes>[^)]*)\): palette copy (?P<copy>[\d.]+) ms, "
    r"(?:skin (?P<skin>[\d.]+) ms over (?P<skinframes>\d+) frames, )?rows (?P<rows>[\d.]+) ms)?"
)
GPU_NONE = re.compile(r"GPU of the ghosts: no frame answered in this window \((?P<discarded>\d+) discarded(?P<thread>, not on the thread of Present)?\)")
GROUPS = re.compile(r"Instanced ghosts in this window: (?P<groups>\d+) groups drawn as one \((?P<levels>G\d+ \d+(?:, G\d+ \d+)*)\)")
LOD_DRAWS = re.compile(r"Own LOD of the ghosts in this window: .*?instanced draws drawn simplified at level (?P<levels>\d+ \d+(?:, \d+ \d+)*)")
LEVEL = re.compile(r"G?(?P<level>\d+) (?P<count>\d+)")
PARTS = re.compile(r"Ghost parts in this window over (?P<frames>\d+) frames: (?P<parts>\d+) parts, (?P<objects>[\d.]+) objects drawn per frame(?P<dropped>, [^;]*)?; per definition and pass: (?P<groups>.*?)\.?\s*$")
PART = re.compile(r"Ghost part: definition (?P<tag>[0-9A-F]{8}) (?P<pass>\w+) draw (?P<start>\d+)/(?P<count>\d+)/(?P<base>-?\d+) material (?P<material>\d+) scale (?P<scale>[\d.]+) "
                  r"rows (?P<rows>\d+): (?P<objects>[\d.]+) objects per frame, (?P<triangles>[\d.]+) triangles per object, levels (?P<levels>.*?)\.?\s*$")
CULLING = re.compile(r"GPU culling of ghost parts in this window: (?P<tested>\d+) members tested in (?P<dispatches>\d+) dispatches read back \((?P<skipped>\d+) not read\), "
                     r"(?P<nobox>\d+) with no box, (?P<outside>\d+) out of the view, (?P<behind>\d+) behind the depth, (?P<visible>\d+) visible; (?P<frames>\d+) frames, "
                     r"(?P<jobs>[\d.]+) jobs per frame of which (?P<boxed>[\d.]+) with a box, (?P<indirect>\d+) batches drawn indirect \((?P<patched>\d+) with the arguments written again "
                     r"by the cpu\); gpu (?P<gpu>[\d.]+) ms per frame over (?P<gpuframes>\d+) frames \(inside the albedo pass(?:: test (?P<test>[\d.]+), compact (?P<compact>[\d.]+), "
                     r"rows after it (?P<rows>[\d.]+))?\), cpu (?P<cpu>[\d.]+) ms per frame")
BOXES = re.compile(r"Ghost part boxes in this window: (?P<with>\d+) parts with box, (?P<without>\d+) without box \((?P<reasons>[^)]*)\), (?P<checked>\d+) checked with "
                   r"(?P<members>\d+) objects, (?P<vertices>\d+) vertices checked, (?P<outside>\d+) outside \(beyond [\d.]+ wu\), worst distance outside (?P<worst>[\d.]+) wu, "
                   r"(?:mean slack (?P<slack>[\d.]+)|mean slack none)(?P<rest>[^;]*?)(?P<notes>; .*?)?\.?\s*$")
PART_LEVEL = re.compile(r"L(?P<level>\d+) (?P<count>[\d.]+)")
SETTINGS = re.compile(r"Ghost settings: (?P<settings>.*)\.\s*$")
STARTED = re.compile(r"Measurement started: label '(?P<label>[^']*)', ghost counts (?P<counts>[\d ]+), (?P<runs>\d+) runs, copy spacing (?P<spacing>[\d.]+) wu")
MEASURED = re.compile(r"Measurement step (?P<step>\d+) of (?P<steps>\d+) measured from here: (?P<made>\d+) ghosts made, label '(?P<label>[^']*)'")
MAKES = re.compile(r"Measurement step \d+ of \d+: the theater made the ghosts (?P<makes>\d+) times in (?P<frames>\d+) frames, (?P<make>[\d.]+) ms each(?P<apart>, on a thread of its own)?")
ENDS = re.compile(r"Measurement step \d+ of \d+ ends\.|Measurement (?:finished|stopped)")

CPU_FIELDS = ("frame", "datums", "engine", "draw", "built", "dropped", "reused", "unseen", "occluded", "renders", "calls", "nodes", "nodems", "nearest", "median", "farthest", "present",
              "artemis")
PASSES = ("albedo", "color")
GPU_FIELDS = ("gpu",) + tuple(f"{name}{suffix}" for name in PASSES for suffix in ("", "_v", "_t"))


def weighted(lines: list, names: tuple) -> dict:
    frames = sum(int(line["frames"]) for line in lines)
    if frames == 0:
        return {}
    return {name: sum(float(line[name] or 0) * int(line["frames"]) for line in lines) / frames for name in names}


def levels(text: str) -> dict:
    """The counts of a list of levels of the own LOD ('G0 3, G1 4' or '1 5, 2 6'), by level."""
    return {int(match["level"]): int(match["count"]) for match in LEVEL.finditer(text)}


def average_levels(lines: list) -> dict:
    """The count of each level averaged over the lines (a level a line lacks counts 0 there), in the order of the levels."""
    found = sorted({level for line in lines for level in line})
    return {level: sum(line.get(level, 0) for line in lines) / len(lines) for level in found}


@dataclass
class Step:
    ghosts: int
    first_time: str
    label: str = ""
    step: str = ""
    spacing: str = ""
    settings: str = ""
    cpu: list = field(default_factory=list)
    gpu: list = field(default_factory=list)
    gpu_empty: int = 0
    gpu_note: str = ""
    groups: list = field(default_factory=list)
    lod_draws: list = field(default_factory=list)
    makes: dict = field(default_factory=dict)
    # One entry per window with parts: {"summary": the line's groups, "dropped": text, "parts": [the 'Ghost part:' lines of the window]}.
    part_windows: list = field(default_factory=list)
    # One entry per window with the check of the boxes (GR9a C): the groups of BOXES with the numbers as numbers.
    box_windows: list = field(default_factory=list)
    # One entry per window with the culling of the parts on the GPU (GR9b): the groups of CULLING with the numbers as numbers.
    cull_windows: list = field(default_factory=list)

    def ghost_count(self) -> int:
        if not self.cpu:
            return self.ghosts
        return round(sum(int(line["ghosts"]) for line in self.cpu) / len(self.cpu))


def read_log(path: str) -> tuple:
    """Returns (measured steps, runs without marks)."""
    measured, runs = [], []
    settings, label, spacing = "", "", ""
    current = None
    with open(path, encoding="utf-8", errors="replace") as log:
        for text in log:
            time = text[11:19]
            if match := SETTINGS.search(text):
                settings = match["settings"]
                if current:
                    current.settings = settings
                continue
            if match := STARTED.search(text):
                label, spacing, current = match["label"], match["spacing"], None
                continue
            if match := MEASURED.search(text):
                current = Step(ghosts=int(match["made"]), first_time=time, label=match["label"] or label, step=f"{match['step']}/{match['steps']}",
                               spacing=spacing, settings=settings)
                measured.append(current)
                continue
            if match := MAKES.search(text):
                if current:
                    current.makes = {name: float(match[name]) for name in ("makes", "frames", "make")}
                    current.makes["apart"] = match["apart"] is not None
                continue
            if ENDS.search(text):
                current = None
                continue
            if match := CPU.search(text):
                line = match.groupdict()
                if current:
                    current.cpu.append(line)
                    continue
                ghosts = int(line["ghosts"])
                if not runs or runs[-1].ghosts != ghosts:
                    runs.append(Step(ghosts=ghosts, first_time=time, settings=settings))
                runs[-1].cpu.append(line)
                continue
            target = current if current else (runs[-1] if runs else None)
            if target is None:
                continue
            if match := PARTS.search(text):
                target.part_windows.append({"frames": int(match["frames"]), "parts": int(match["parts"]), "objects": float(match["objects"]), "groups": match["groups"],
                                            "dropped": (match["dropped"] or "").lstrip(", "), "lines": []})
            elif match := CULLING.search(text):
                target.cull_windows.append({key: (None if value is None else float(value) if key in ("jobs", "boxed", "gpu", "cpu", "test", "compact", "rows") else int(value))
                                            for key, value in match.groupdict().items()})
            elif match := BOXES.search(text):
                target.box_windows.append({"with": int(match["with"]), "without": int(match["without"]), "reasons": match["reasons"], "checked": int(match["checked"]),
                                           "members": int(match["members"]), "vertices": int(match["vertices"]), "outside": int(match["outside"]),
                                           "worst": float(match["worst"]), "slack": float(match["slack"]) if match["slack"] else None, "notes": (match["notes"] or "").lstrip("; ")})
            elif match := PART.search(text):
                if target.part_windows:
                    target.part_windows[-1]["lines"].append(match.groupdict())
            elif match := GROUPS.search(text):
                target.groups.append(levels(match["levels"]))
            elif match := LOD_DRAWS.search(text):
                target.lod_draws.append(levels(match["levels"]))
            elif match := GPU.search(text):
                target.gpu.append(match.groupdict())
            elif match := GPU_NONE.search(text):
                target.gpu_empty += 1
                if match["thread"]:
                    target.gpu_note = "not on the thread of Present"
    return measured, runs


def print_steps(steps: list, show_step: bool, parts: int = 40) -> None:
    header = f"{'label':>8} {'step':>5} " if show_step else ""
    print(header + f"{'ghosts':>6} {'from':>8} {'lines':>5} {'fps':>5} {'frame':>6} {'draw':>6} {'engine':>6} {'datums':>6} {'built':>6} {'far':>5} "
          f"{'reused':>6} {'unseen':>6} {'behind':>6} {'engcall':>7} {'nodes':>6} {'node ms':>7} {'cpu us/g':>8} {'period':>6} {'albedo':>6} {'color':>6} {'pass us/g':>9} {'tri/g':>7} {'ns/tri':>6} "
          f"{'near':>6} {'median':>6} {'far wu':>6}")
    for step in steps:
        cpu = weighted(step.cpu, CPU_FIELDS)
        gpu = weighted(step.gpu, GPU_FIELDS)
        ghosts = max(step.ghost_count(), 1)
        row = f"{step.label[:8]:>8} {step.step:>5} " if show_step else ""
        if cpu:
            cpu_ms = cpu["draw"] + cpu["engine"] + cpu["datums"] + cpu["nodems"]
            row += (f"{step.ghost_count():>6} {step.first_time:>8} {len(step.cpu):>5} {1000.0 / max(cpu['frame'], 0.001):>5.1f} {cpu['frame']:>6.1f} "
                    f"{cpu['draw']:>6.1f} {cpu['engine']:>6.2f} {cpu['datums']:>6.2f} {cpu['built']:>6.0f} {cpu['dropped']:>5.0f} {cpu['reused']:>6.0f} {cpu['unseen']:>6.0f} {cpu['occluded']:>6.0f} "
                    f"{cpu['calls']:>7.0f} {cpu['nodes']:>6.0f} {cpu['nodems']:>7.2f} "
                    f"{cpu_ms * 1000.0 / ghosts:>8.1f} ")
        else:
            row += f"{step.ghost_count():>6} {step.first_time:>8} {0:>5} " + " " * 100
        if gpu:
            triangles = sum(gpu[f"{name}_t"] for name in PASSES)
            passes_ms = sum(gpu[name] for name in PASSES)
            row += (f"{gpu['gpu']:>6.2f} {gpu['albedo']:>6.2f} {gpu['color']:>6.2f} "
                    f"{passes_ms * 1000.0 / ghosts:>9.1f} {triangles / ghosts:>7.0f} {passes_ms * 1e6 / max(triangles, 1):>6.3f} ")
        else:
            row += f"{'-':>6} {'-':>6} {'-':>6} {'-':>9} {'-':>7} {'-':>6} "
        if cpu and step.cpu[0]["median"] is not None:
            row += f"{cpu['nearest']:>6.1f} {cpu['median']:>6.1f} {cpu['farthest']:>6.1f}"
        print(row.rstrip())
    print()
    print("Times in ms per frame. period: GPU time between two frame starts (the frame period, not the work of the ghosts). albedo /"
          " color: GPU time of the ghosts in each pass. unseen: objects out of the view left unbuilt (behind: the ones of them behind the depth). cpu us/g and pass us/g: microseconds per ghost. tri/g: triangles per ghost in"
          " all the passes. ns/tri: GPU nanoseconds per triangle of the passes. near/median/far: distance of the ghosts to the camera in wu.")

    settings = []
    for step in steps:
        if step.settings and step.settings not in settings:
            settings.append(step.settings)
    for text in settings:
        print(f"Settings: {text}.")
    for step in steps:
        if step.gpu_empty or step.gpu_note:
            where = f"{step.label} {step.step}".strip() or f"{step.ghosts} ghosts"
            print(f"GPU without answer in {step.gpu_empty} lines of {where}{', ' + step.gpu_note if step.gpu_note else ''}.")
    for step in steps:
        if not step.groups and not step.lod_draws:
            continue
        where = f"{step.label} {step.step}".strip() or f"{step.ghosts} ghosts"
        text = []
        if step.groups:
            text.append("groups per window " + " ".join(f"G{level} {count:.1f}" for level, count in average_levels(step.groups).items()))
        if step.lod_draws:
            text.append("instanced draws simplified per window " + " ".join(f"L{level} {count:.0f}" for level, count in average_levels(step.lod_draws).items()))
        print(f"Instancing of {where}: " + ", ".join(text) + ".")
    for step in steps:
        if step.cpu:
            print_split(step)
    for step in steps:
        print_parts(step, parts)
        print_boxes(step)
        print_culling(step)
    for step in steps:
        if step.gpu:
            where = f"{step.label} {step.step}".strip() or f"{step.ghosts} ghosts"
            gpu = weighted(step.gpu, GPU_FIELDS)
            print(f"Per pass of {where}: " + ", ".join(f"{name} {gpu[name + '_v']:.0f} vertices {gpu[name + '_t']:.0f} triangles" for name in PASSES) + ".")
            print_prepare(step, where)


def print_prepare(step: Step, where: str) -> None:
    """The preparation of the rows on the GPU (GR9b F) of a step, inside the albedo pass: the copy of the palettes, their build from the nodes (GR9b G) and the rows, weighted by the frames of each window."""
    lines = [line for line in step.gpu if line.get("prepframes") and int(line["prepframes"]) > 0]
    if not lines:
        return
    frames = sum(int(line["prepframes"]) for line in lines)
    mean = lambda key: sum(float(line[key]) * int(line["prepframes"]) for line in lines) / frames
    kinds = sorted({line["palettes"] for line in lines})
    # The build from the nodes is averaged over the same frames (0 in a window without it), and the frames that had it are counted.
    skin = sum(float(line.get("skin") or 0.0) * int(line["prepframes"]) for line in lines) / frames
    skinframes = sum(int(line.get("skinframes") or 0) for line in lines)
    built = f", palettes built from nodes {skin:.3f} ms ({skinframes} frames)" if skinframes > 0 else ""
    print(f"Preparation of {where} inside the albedo pass ({frames} frames, palettes {' and '.join(kinds)}): palette copy {mean('copy'):.3f} ms{built}, rows {mean('rows'):.3f} ms per frame.")


def average_parts(windows: list) -> list:
    """The parts of the windows of a step, one row per part (definition, pass, draw, material), sorted by objects per frame, most first.

    Objects per frame and the objects of each level are averaged over all the windows (a window without the part counts 0 there), triangles per object are
    weighted by the objects, the size and the rows are the largest seen.
    """
    rows = {}
    for window in windows:
        for line in window["lines"]:
            key = (line["tag"], line["pass"], int(line["start"]), int(line["count"]), int(line["base"]), int(line["material"]))
            row = rows.setdefault(key, {"objects": 0.0, "triangles": 0.0, "scale": 0.0, "rows": 0, "levels": {}})
            objects = float(line["objects"])
            row["objects"] += objects
            row["triangles"] += objects * float(line["triangles"])
            row["scale"] = max(row["scale"], float(line["scale"]))
            row["rows"] = max(row["rows"], int(line["rows"]))
            for level in PART_LEVEL.finditer(line["levels"]):
                row["levels"][int(level["level"])] = row["levels"].get(int(level["level"]), 0.0) + float(level["count"])
    result = []
    for key, row in rows.items():
        count = len(windows)
        result.append({"key": key, "objects": row["objects"] / count, "triangles": row["triangles"] / row["objects"] if row["objects"] else 0.0, "scale": row["scale"],
                       "rows": row["rows"], "levels": {level: value / count for level, value in sorted(row["levels"].items())}})
    result.sort(key=lambda row: (-row["objects"], row["key"]))
    return result


def print_parts(step: Step, top: int) -> None:
    """The summary of the last window of the step with parts and its top parts averaged over its windows."""
    if not step.part_windows or top <= 0:
        return
    where = f"{step.label} {step.step}".strip() or f"{step.ghosts} ghosts"
    last = step.part_windows[-1]
    print(f"Parts of {where} (last window of {len(step.part_windows)}, {last['frames']} frames): {last['parts']} parts, {last['objects']:.1f} objects drawn per frame"
          f"{', ' + last['dropped'] if last['dropped'] else ''}; per definition and pass: {last['groups']}.")
    print(f"  Top {top} parts of {where} averaged over {len(step.part_windows)} windows:")
    print(f"  {'definition':>10} {'pass':>6} {'start/count/base':>18} {'mat':>3} {'scale':>7} {'rows':>4} {'objects/frame':>13} {'tri/object':>10}  levels (objects per frame)")
    for row in average_parts(step.part_windows)[:top]:
        tag, pass_name, start, count, base, material = row["key"]
        levels_text = ", ".join(f"L{level} {value:.1f}" for level, value in row["levels"].items())
        print(f"  {tag:>10} {pass_name:>6} {f'{start}/{count}/{base}':>18} {material:>3} {row['scale']:>7.3f} {row['rows']:>4} {row['objects']:>13.1f} {row['triangles']:>10.0f}  {levels_text}")


def print_culling(step: Step) -> None:
    """The culling of the parts on the GPU (GR9b) of a step: the members tested and their verdicts summed over its windows, the means of the times per frame."""
    if not step.cull_windows:
        return
    where = f"{step.label} {step.step}".strip() or f"{step.ghosts} ghosts"
    windows = step.cull_windows
    total = lambda key: sum(window[key] for window in windows)
    tested = total("tested")
    share = lambda key: f"{100.0 * total(key) / tested:.1f}%" if tested else "0%"
    print(f"GPU culling of {where} ({len(windows)} windows): {tested} members tested, no box {share('nobox')}, out of the view {share('outside')}, behind the depth {share('behind')}, "
          f"visible {share('visible')}; {total('indirect')} batches drawn indirect ({total('patched')} patched by the cpu), {total('skipped')} readbacks lost; "
          f"mean per frame: {sum(w['gpu'] for w in windows) / len(windows):.3f} ms on the gpu (inside the albedo pass), {sum(w['cpu'] for w in windows) / len(windows):.3f} ms on the cpu, "
          f"{sum(w['jobs'] for w in windows) / len(windows):.1f} jobs of which {sum(w['boxed'] for w in windows) / len(windows):.1f} with a box.")
    split = [window for window in windows if window.get("test") is not None]
    if split:
        mean = lambda key: sum(window[key] for window in split) / len(split)
        print(f"  gpu split ({len(split)} windows): test {mean('test'):.3f} ms, compact {mean('compact'):.3f} ms, rows after it {mean('rows'):.3f} ms per frame.")


def print_boxes(step: Step) -> None:
    """The check of the boxes of the parts (GR9a C) of a step: the numbers of its windows summed (the last window gives the parts and the reasons)."""
    if not step.box_windows:
        return
    where = f"{step.label} {step.step}".strip() or f"{step.ghosts} ghosts"
    last = step.box_windows[-1]
    slacks = [window["slack"] for window in step.box_windows if window["slack"] is not None]
    vertices = sum(window["vertices"] for window in step.box_windows)
    outside = sum(window["outside"] for window in step.box_windows)
    worst = max(window["worst"] for window in step.box_windows)
    print(f"Part boxes of {where} ({len(step.box_windows)} windows): last window {last['with']} parts with box, {last['without']} without ({last['reasons']}); "
          f"{vertices} vertices checked in the step, {outside} outside, worst distance outside {worst:.6f} wu, "
          f"mean slack {sum(slacks) / len(slacks):.3f}" if slacks else f"Part boxes of {where} ({len(step.box_windows)} windows): no slack")
    if last["notes"]:
        print(f"  last window: {last['notes']}")


def print_split(step: Step) -> None:
    """Splits the CPU frame of a step: the ghosts, the call of Present (the wait for the GPU or the vertical sync), Artemis at Present and the rest (the game).

    A frame held by the GPU spends its spare time in Present. Logs without the Present times give only the ghosts and the rest.
    """
    cpu = weighted(step.cpu, CPU_FIELDS)
    where = f"{step.label} {step.step}".strip() or f"{step.ghosts} ghosts"
    ghosts_ms = cpu["draw"] + cpu["engine"] + cpu["datums"] + cpu["nodems"]
    rest = cpu["frame"] - ghosts_ms
    if step.cpu[0]["present"] is None:
        print(f"Frame of {where}: {cpu['frame']:.1f} ms = ghosts {ghosts_ms:.1f} + rest {rest:.1f} (game, Present and Artemis at Present together).")
        return
    game = rest - cpu["present"] - cpu["artemis"]
    made, apart = "", ""
    if step.makes and step.makes["frames"] > 0:
        each = f"{step.makes['make']:.2f} ms each in {step.makes['makes']:.0f} of {step.makes['frames']:.0f} frames"
        if step.makes.get("apart"):
            # A maker on a thread of its own is not in the frame: it is shown after it.
            apart = f" The theater made the ghosts on a thread of its own, {each}."
        else:
            # The time of the makes spread over the frames of the step, as Artemis at Present is.
            per_frame = step.makes["make"] * step.makes["makes"] / step.makes["frames"]
            made = f" (the theater made the ghosts in {per_frame:.1f} ms of it, {each})"
    print(f"Frame of {where}: {cpu['frame']:.1f} ms = ghosts {ghosts_ms:.1f} + Present {cpu['present']:.1f} + Artemis at Present {cpu['artemis']:.1f}{made} + game {game:.1f}.{apart}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--min-lines", type=int, default=3, help="lines a run without marks needs after its first one (default 3)")
    parser.add_argument("--all", action="store_true", help="every run without marks, not only the longest of each ghost count")
    parser.add_argument("--parts", type=int, default=40, help="parts of the ghosts listed for each step (default 40, 0 none)")
    args = parser.parse_args()

    measured, runs = read_log(args.log)
    if measured:
        print_steps(measured, show_step=True, parts=args.parts)
        return 0

    runs = [run for run in runs if len(run.cpu) - 1 >= args.min_lines]
    for run in runs:
        run.cpu = run.cpu[1:]
    if not args.all:
        longest = {}
        for run in runs:
            if run.ghosts not in longest or len(run.cpu) > len(longest[run.ghosts].cpu):
                longest[run.ghosts] = run
        runs = sorted(longest.values(), key=lambda run: run.ghosts)
    if not runs:
        print("No measurement and no run of 'Timings per frame' lines long enough (Theater > Performance test > Measure, or 'Log timings').")
        return 1

    print_steps(runs, show_step=False, parts=args.parts)
    return 0


if __name__ == "__main__":
    sys.exit(main())
