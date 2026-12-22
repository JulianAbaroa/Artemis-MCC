"""variant_layout.py MV.1 (DA0390, Diseno/26): the real layout of the Forge variants M.1, B1-B6 and C1-C7, read offline from the map variant of
each recorded match config (<LOCALAPPDATA>/Artemis/MatchConfigs/Map <code>.bin, +0x1D308, MapVariant.txt sec. 3). No MCC needed. Run it on Windows:

    python Tools/game.py py Agent/scripts/variant_layout.py [CODE ...] [options]
    (game.py takes --help and --wait itself: for this text write  game.py py Agent/scripts/variant_layout.py -- --help)

    CODE ...            variants to read (M.1 B1 ... B6 C1 ... C7; default: every one that is recorded)
    --dir PATH          folder of the .bin configs (default: the MatchConfigs folder of Artemis)
    --size T/V=LxWxH    size of a block in wu by type and variant (hex type, variant +0x2E; /V omitted = variant 0; L along its forward
                        axis, W along its right axis, H along its up axis), for example --size 0x4b/3=2x4x1. The table (SIZES) has the
                        blocks the variants use, measured from the render model of forge_halo (DISABLED_ForgePalette.Dump, RMP.1);
                        another block is listed as 'size unknown' and drawn as a point.
    --img auto|png|svg|none   top view per variant in Ignore/Referencia/Diseno/26_img/<code>.png|svg (auto: png when matplotlib is
                        installed, svg otherwise; svg is always written when png is not possible)
    --outdir PATH       folder of the images
    --tdump FILE [--config CODE]   check the sizes: radius of each block of the Tick (last record of the .tdump of a match of that
                        config, e.g. mv1_variantes.json) against the radius of the size table (BoundingRadius = half diagonal)
    --raw               also print every placement (type, team, position, axes)
    --no-paste          do not print the block for Diseno/26 sec. 4

What the map variant gives (the Tick has no tag names and no collision boxes: entities carry Kind / Group / Subtype, BoundingRadius, origin and
axes, so a placement is its quota +0x02 and the variant of that quota +0x2E, not a name; the palette lives in the scenario, not in the
variant; build/bench/coll/forge_palette.txt of DISABLED_ForgePalette.Dump lists them for forge_halo):
    0x3e flag stand (team 0 = R, 1 = A; shape +0x30: radius, 0, top, bottom), 0x36 / 0x37 spawn points, 0x46 platforms (variant 25
    ff_plat_5x5_flat 5x5x0.2, variant 6 ff_plat_1x4 4x1x1), 0x4b banks and ramps (variant 6 ff_ramp_2x2 2x2x1, C5).
Frame of the tables: x right, y up, origin at the lower left corner of the box of the ground blocks (Diseno/26 sec. 0, same axes as the
world); z above the top of the ground blocks.
"""
import argparse
import math
import os
import struct
import sys
from dataclasses import dataclass, field

PLACEMENTS_AT = 0x14FC
ENTRY = 0x4C
MAX_PLACEMENTS = 0x28B
STAND = 0x3E
SPAWNS = (0x36, 0x37)
RAMPS = 0x4B         # banks and ramps: a part of this type is a ramp whatever its box
# (type, variant) -> (along forward, along right, along up) in wu: the position bounds of the render model of the variant's object in forge_halo
# (DISABLED_ForgePalette.Dump, RMP.1). Only the blocks the variants use.
SIZES = {(0x46, 25): (5.0, 5.0, 0.2), (0x46, 6): (4.016, 1.018, 1.018), (0x4B, 6): (2.0, 2.0, 1.0)}
TEAMS = {0: "R", 1: "A", 8: "N"}
ALIGN = 0.2          # an axis with |z| below this is horizontal, above 0.98 vertical
SNAP = 1.5           # degrees: a footprint this close to the world axes is axis aligned
ZTOL = 0.06          # blocks of one level have their z range within this
GAP = 0.15           # blocks closer than this are one piece (the user places by hand: 0.01-0.1 of jitter)
SLAB = 0.5           # a block no thicker than this in z is a floor slab
OUTSIDE = 1.0        # a stand or spawn this far outside the ground box is not part of the variant
EDGE = 0.3           # a wall whose center line is this close to the border of the area is the border


@dataclass
class Placement:
    index: int
    type: int
    pos: tuple
    forward: tuple
    up: tuple
    shape: tuple
    kind: int
    team: int
    flags: int
    variant: int = 0     # +0x2E: the variant of the quota (MapVariant.txt sec. 3)

    @property
    def key(self):
        return (self.type, self.variant)


def ParsePlacements(mv):
    """The placements in use of a map variant (bytes, 0xD9BC), in index order."""
    out = []
    for i in range(MAX_PLACEMENTS):
        o = PLACEMENTS_AT + i * ENTRY
        e = mv[o:o + ENTRY]
        if len(e) < ENTRY:
            break
        if not e[0] & 1:
            continue
        out.append(Placement(i, struct.unpack_from("<H", e, 2)[0], struct.unpack_from("<3f", e, 8), struct.unpack_from("<3f", e, 0x14),
                             struct.unpack_from("<3f", e, 0x20), struct.unpack_from("<4f", e, 0x30), e[0x40], e[0x47], e[0x46],
                             struct.unpack_from("<H", e, 0x2E)[0]))
    return out


def Cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def Unit(a):
    n = math.sqrt(sum(x * x for x in a)) or 1.0
    return tuple(x / n for x in a)


@dataclass
class Box:
    """An oriented box: center, three unit axes (forward, right, up) and the half size along each."""
    index: int
    type: int
    center: tuple
    axes: tuple
    half: tuple

    def Corners(self):
        out = []
        for sf in (-1, 1):
            for sr in (-1, 1):
                for su in (-1, 1):
                    out.append(tuple(self.center[k] + sf * self.half[0] * self.axes[0][k] + sr * self.half[1] * self.axes[1][k]
                                     + su * self.half[2] * self.axes[2][k] for k in range(3)))
        return out


def BoxOf(p, size):
    f, u = Unit(p.forward), Unit(p.up)
    return Box(p.index, p.type, tuple(p.pos), (f, Unit(Cross(f, u)), u), tuple(s / 2 for s in size))


def Rotate(x, y, degrees):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    return x * c - y * s, x * s + y * c


@dataclass
class Part:
    """A block or a run of blocks of one level, as a rectangle in the frame turned `theta` degrees (tilted: a hull in the world frame)."""
    type: int
    theta: float
    lo: tuple
    hi: tuple
    zmin: float
    zmax: float
    tiles: int = 1
    tilt: bool = False
    hull: list = field(default_factory=list)
    indices: list = field(default_factory=list)

    def Poly(self):
        """Footprint corners in the world frame."""
        if self.tilt:
            return self.hull
        return [Rotate(x, y, self.theta) for x, y in ((self.lo[0], self.lo[1]), (self.hi[0], self.lo[1]), (self.hi[0], self.hi[1]), (self.lo[0], self.hi[1]))]

    def Center(self):
        xs, ys = [p[0] for p in self.Poly()], [p[1] for p in self.Poly()]
        return (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2

    def Size(self):
        """(long side, short side) of the footprint and the angle of the long side in [0, 180) degrees (0 = along +x)."""
        if self.tilt:
            xs, ys = [p[0] for p in self.hull], [p[1] for p in self.hull]
            a, b = max(xs) - min(xs), max(ys) - min(ys)
            return (max(a, b), min(a, b), 0.0 if a >= b else 90.0)
        a, b = self.hi[0] - self.lo[0], self.hi[1] - self.lo[1]
        return (max(a, b), min(a, b), (self.theta if a >= b else self.theta + 90.0) % 180.0)


def Hull(points):
    pts = sorted(set((round(x, 6), round(y, 6)) for x, y in points))
    if len(pts) < 3:
        return pts

    def Half(seq):
        out = []
        for p in seq:
            while len(out) >= 2 and (out[-1][0] - out[-2][0]) * (p[1] - out[-2][1]) - (out[-1][1] - out[-2][1]) * (p[0] - out[-2][0]) <= 0:
                out.pop()
            out.append(p)
        return out
    lower, upper = Half(pts), Half(reversed(pts))
    return lower[:-1] + upper[:-1]


def AngleGap90(a, b):
    d = abs(a - b) % 90.0
    return min(d, 90.0 - d)


def PartOf(box):
    """The Part of one block and the angle (mod 90) of its footprint; None angle = tilted."""
    corners = box.Corners()
    zs = [c[2] for c in corners]
    horizontal = [a for a in box.axes if abs(a[2]) < ALIGN]
    vertical = [a for a in box.axes if abs(a[2]) > 0.98]
    if len(horizontal) == 2 and len(vertical) == 1:
        theta = math.degrees(math.atan2(horizontal[0][1], horizontal[0][0])) % 90.0
        if min(theta, 90.0 - theta) < SNAP:
            theta = 0.0
        part = Part(box.type, theta, (0, 0), (0, 0), min(zs), max(zs), indices=[box.index])
        return part, corners
    hull = Hull([(c[0], c[1]) for c in corners])
    return Part(box.type, 0.0, (0, 0), (0, 0), min(zs), max(zs), tilt=True, hull=hull, indices=[box.index]), corners


def Parts(boxes):
    """One Part per box, with the footprint in the frame of its angle class (angles within SNAP degrees share one)."""
    refs, out = [], []
    for box in boxes:
        part, corners = PartOf(box)
        if not part.tilt:
            ref = next((r for r in refs if AngleGap90(r, part.theta) <= SNAP), None)
            if ref is None:
                ref = part.theta
                refs.append(ref)
            part.theta = ref
            pts = [Rotate(c[0], c[1], -ref) for c in corners]
            part.lo = (min(p[0] for p in pts), min(p[1] for p in pts))
            part.hi = (max(p[0] for p in pts), max(p[1] for p in pts))
        out.append(part)
    return out


def CanMerge(a, b):
    if a.tilt or b.tilt or a.type != b.type or AngleGap90(a.theta, b.theta) > 0.01:
        return False
    if abs(a.zmin - b.zmin) > ZTOL or abs(a.zmax - b.zmax) > ZTOL:
        return False
    gap = [max(a.lo[k], b.lo[k]) - min(a.hi[k], b.hi[k]) for k in (0, 1)]
    if max(gap) > GAP:
        return False
    same = [abs(a.lo[k] - b.lo[k]) <= GAP and abs(a.hi[k] - b.hi[k]) <= GAP for k in (0, 1)]
    return same[0] or same[1]


def Merge(parts):
    """Joins the blocks that touch and share one side (a row of floor tiles, a wall made of pieces) until nothing more joins."""
    parts = list(parts)
    changed = True
    while changed:
        changed = False
        for i in range(len(parts)):
            for j in range(i + 1, len(parts)):
                a, b = parts[i], parts[j]
                if CanMerge(a, b):
                    parts[i] = Part(a.type, a.theta, (min(a.lo[0], b.lo[0]), min(a.lo[1], b.lo[1])), (max(a.hi[0], b.hi[0]), max(a.hi[1], b.hi[1])),
                                    min(a.zmin, b.zmin), max(a.zmax, b.zmax), a.tiles + b.tiles, indices=a.indices + b.indices)
                    del parts[j]
                    changed = True
                    break
            if changed:
                break
    return parts


@dataclass
class Thing:
    """A stand, a spawn or a block of an unknown size, with its position."""
    index: int
    type: int
    team: int
    pos: tuple
    forward: tuple
    shape: tuple
    inside: bool = True


@dataclass
class Layout:
    code: str
    ground_top: float = 0.0
    area_lo: tuple = (0.0, 0.0)
    area_hi: tuple = (0.0, 0.0)
    parts: list = field(default_factory=list)       # (kind, Part, border)
    stands: list = field(default_factory=list)
    spawns: list = field(default_factory=list)
    unknown: list = field(default_factory=list)
    outside: list = field(default_factory=list)


def Classify(part, ground_top, lo, hi):
    zspan = part.zmax - part.zmin
    long_side, short_side, angle = part.Size()
    if part.type == RAMPS:
        return "rampa", False
    if part.tilt:
        return "inclinado", False
    if zspan <= SLAB:
        return ("piso" if part.zmax - ground_top <= GAP else "plataforma"), False
    kind = "muro" if short_side <= SLAB else "columna"
    cx, cy = part.Center()
    near = [abs(cx - lo[0]), abs(cx - hi[0]), abs(cy - lo[1]), abs(cy - hi[1])]
    border = kind == "muro" and ((angle % 180 < 1 or angle % 180 > 179) and min(near[2], near[3]) <= EDGE or abs(angle - 90) < 1 and min(near[0], near[1]) <= EDGE)
    return kind, border


def LayoutOf(code, placements, sizes=None):
    """Everything the tables and the images need, from the placements of one variant (pure: no files, no MCC)."""
    sizes = SIZES if sizes is None else sizes
    lay = Layout(code)
    boxes = [BoxOf(p, sizes[p.key]) for p in placements if p.key in sizes and p.type != STAND and p.type not in SPAWNS]
    parts = Merge(Parts(boxes))
    slabs = [p for p in parts if not p.tilt and p.zmax - p.zmin <= SLAB]
    stand_z = [p.pos[2] for p in placements if p.type == STAND]
    if slabs:
        lay.ground_top = min(p.zmax for p in slabs)
        ground = [p for p in slabs if p.zmax - lay.ground_top <= GAP]
        xs = [q[0] for p in ground for q in p.Poly()]
        ys = [q[1] for p in ground for q in p.Poly()]
    else:
        lay.ground_top = min(stand_z) if stand_z else 0.0
        pts = [q for p in parts for q in p.Poly()] or [(p.pos[0], p.pos[1]) for p in placements]
        xs, ys = [q[0] for q in pts], [q[1] for q in pts]
    lay.area_lo, lay.area_hi = (min(xs), min(ys)), (max(xs), max(ys))
    for p in parts:
        kind, border = Classify(p, lay.ground_top, lay.area_lo, lay.area_hi)
        lay.parts.append((kind, p, border))
    for p in placements:
        if p.key in sizes and p.type != STAND and p.type not in SPAWNS:
            continue
        inside = (lay.area_lo[0] - OUTSIDE <= p.pos[0] <= lay.area_hi[0] + OUTSIDE and lay.area_lo[1] - OUTSIDE <= p.pos[1] <= lay.area_hi[1] + OUTSIDE)
        thing = Thing(p.index, p.type, p.team, tuple(p.pos), tuple(p.forward), tuple(p.shape), inside)
        if not inside:
            lay.outside.append(thing)
        elif p.type == STAND:
            lay.stands.append(thing)
        elif p.type in SPAWNS:
            lay.spawns.append(thing)
        else:
            lay.unknown.append(thing)
    return lay


def Dist(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1]), math.dist(a, b)


def Facing(spawn, target):
    """Angle in degrees between where the spawn looks (forward, in the plane) and the direction to the target: 0 = looks at it."""
    dx, dy = target[0] - spawn.pos[0], target[1] - spawn.pos[1]
    fx, fy = spawn.forward[0], spawn.forward[1]
    if math.hypot(dx, dy) < 1e-6 or math.hypot(fx, fy) < 1e-6:
        return float("nan")
    return math.degrees(math.acos(max(-1.0, min(1.0, (dx * fx + dy * fy) / (math.hypot(dx, dy) * math.hypot(fx, fy))))))


def StandOf(lay, team):
    return next((s for s in lay.stands if s.team == team), None)


def Frame(lay, p):
    return p[0] - lay.area_lo[0], p[1] - lay.area_lo[1]


def Height(lay, z):
    """z over the top of the ground blocks (noise below 5 mm is 0)."""
    h = z - lay.ground_top
    return 0.0 if abs(h) < 0.005 else h


def Lines(lay, raw=None):
    """The ASCII table of a variant."""
    w, h = lay.area_hi[0] - lay.area_lo[0], lay.area_hi[1] - lay.area_lo[1]
    out = [f"=== {lay.code}: area {w:.2f} x {h:.2f} wu, ground top z {lay.ground_top:.3f}, corner (world) ({lay.area_lo[0]:.2f}, {lay.area_lo[1]:.2f}) ==="]
    r, a = StandOf(lay, 0), StandOf(lay, 1)
    for name, s in (("R", r), ("A", a)):
        if s is None:
            out.append(f"stand {name}: missing")
        else:
            fx, fy = Frame(lay, s.pos)
            out.append(f"stand {name}: ({fx:.2f}, {fy:.2f}) height {Height(lay, s.pos[2]):.2f} world ({s.pos[0]:.2f}, {s.pos[1]:.2f}, {s.pos[2]:.2f}) index {s.index} shape radius {s.shape[0]:.2f}")
    if r and a:
        xy, d3 = Dist(r.pos, a.pos)
        out.append(f"distance R-A: {xy:.2f} wu (3D {d3:.2f})")
    for s in sorted(lay.spawns, key=lambda t: (t.team, t.type)):
        own, rival = StandOf(lay, s.team), StandOf(lay, 1 - s.team) if s.team in (0, 1) else None
        fx, fy = Frame(lay, s.pos)
        text = f"spawn {TEAMS.get(s.team, s.team)} type {s.type:#x}: ({fx:.2f}, {fy:.2f}) h {Height(lay, s.pos[2]):.2f}"
        if own:
            xy, d3 = Dist(s.pos, own.pos)
            text += f" | to its stand {xy:.2f} (3D {d3:.2f})"
        if rival:
            text += f" | to the rival stand {Dist(s.pos, rival.pos)[0]:.2f} | looks {Facing(s, rival.pos):.0f} deg off the rival"
        out.append(text)
    out.append("objects (kind, center, size long x short x height over the floor, base over the floor, orientation, pieces):")
    count = {}
    for kind, p, border in sorted(lay.parts, key=lambda t: (t[0], t[1].Center())):
        long_side, short_side, angle = p.Size()
        cx, cy = Frame(lay, p.Center())
        label = kind + (" (borde)" if border else "")
        count[label] = count.get(label, 0) + 1
        orient = "E-W" if angle % 180 < 1 or angle % 180 > 179 else "N-S" if abs(angle - 90) < 1 else f"{angle:.0f} deg"
        out.append(f"  {label:18} ({cx:6.2f}, {cy:6.2f})  {long_side:5.2f} x {short_side:4.2f} x {Height(lay, p.zmax):5.2f}  base {Height(lay, p.zmin):5.2f}  {orient:7} x{p.tiles}")
    for t in lay.unknown:
        fx, fy = Frame(lay, t.pos)
        out.append(f"  tipo {t.type:#x} (size unknown, use --size)  ({fx:6.2f}, {fy:6.2f}) z {Height(lay, t.pos[2]):5.2f} team {t.team}")
    if lay.outside:
        out.append("outside the area (leftovers of the base variant, not playable): " + ", ".join(
            f"{t.type:#x}/{TEAMS.get(t.team, t.team)} at world ({t.pos[0]:.1f}, {t.pos[1]:.1f})" for t in lay.outside))
    out.append("summary: " + (", ".join(f"{n} {k}" for k, n in sorted(count.items())) or "nothing") + (f", {len(lay.unknown)} of unknown size" if lay.unknown else ""))
    if raw:
        out.append("raw placements:")
        for p in raw:
            out.append(f"  {p.index:3} type {p.type:#04x} team {p.team} pos ({p.pos[0]:.3f}, {p.pos[1]:.3f}, {p.pos[2]:.3f}) fwd ({p.forward[0]:.2f}, {p.forward[1]:.2f}, {p.forward[2]:.2f}) up ({p.up[0]:.2f}, {p.up[1]:.2f}, {p.up[2]:.2f}) kind {p.kind} variant {p.variant}")
    return out


def Slant(part):
    """' @45deg' for a piece that is not along x or y."""
    angle = part.Size()[2] % 90.0
    return "" if min(angle, 90.0 - angle) < 1.0 else f" @{part.Size()[2]:.0f}deg"


def PasteLine(lay):
    """One line per variant for Diseno/26 sec. 4."""
    w, h = lay.area_hi[0] - lay.area_lo[0], lay.area_hi[1] - lay.area_lo[1]
    r, a = StandOf(lay, 0), StandOf(lay, 1)
    text = f"    {lay.code}: area {w:.1f}x{h:.1f}"
    if r and a:
        (rx, ry), (ax, ay) = Frame(lay, r.pos), Frame(lay, a.pos)
        text += f", R ({rx:.1f}, {ry:.1f}) A ({ax:.1f}, {ay:.1f}) h {Height(lay, r.pos[2]):.1f}/{Height(lay, a.pos[2]):.1f}, R-A {Dist(r.pos, a.pos)[0]:.1f} wu"
        spawns = [s for s in lay.spawns if s.type == SPAWNS[0]]
        if spawns:
            text += ", spawn-stand " + "/".join(f"{Dist(s.pos, StandOf(lay, s.team).pos)[0]:.1f}" for s in sorted(spawns, key=lambda t: t.team) if StandOf(lay, s.team))
    inner = [(k, p) for k, p, b in lay.parts if k in ("muro", "columna", "inclinado", "rampa", "plataforma") and not [1 for kk, pp, bb in lay.parts if pp is p and bb]]
    if inner:
        text += "; " + ", ".join(f"{k} {p.Size()[0]:.1f}x{p.Size()[1]:.1f}x{Height(lay, p.zmax):.1f}{Slant(p)} at ({Frame(lay, p.Center())[0]:.1f}, {Frame(lay, p.Center())[1]:.1f})" for k, p in inner[:12])
        text += f" (+{len(inner) - 12} more)" if len(inner) > 12 else ""
    tall = [Height(lay, p.zmax) for k, p, b in lay.parts if k in ("muro", "columna")]
    if tall:
        text += f"; wall height over the floor {min(tall):.2f}..{max(tall):.2f}"
    return text


def Shapes(lay):
    """Drawing primitives in the frame of the tables: ('poly', pts, fill, stroke), ('circle', x, y, r, fill), ('arrow', x, y, dx, dy, color),
    ('text', x, y, string)."""
    out = []
    colors = {"piso": "#e4e4e4", "plataforma": "#b8c9e0", "muro": "#444444", "columna": "#664422", "inclinado": "#cc8844", "rampa": "#cc8844"}
    order = {"piso": 0, "plataforma": 1, "inclinado": 2, "rampa": 2, "muro": 3, "columna": 3}
    for kind, p, border in sorted(lay.parts, key=lambda t: order.get(t[0], 4)):
        out.append(("poly", [Frame(lay, q) for q in p.Poly()], colors.get(kind, "#999999"), "#888888"))
    for t in lay.unknown:
        out.append(("circle", *Frame(lay, t.pos), 0.4, "#cc8844"))
    for s in lay.stands:
        out.append(("circle", *Frame(lay, s.pos), max(s.shape[0], 0.5), "#d03030" if s.team == 0 else "#2050d0" if s.team == 1 else "#808080"))
    for s in lay.spawns:
        x, y = Frame(lay, s.pos)
        n = math.hypot(s.forward[0], s.forward[1]) or 1.0
        out.append(("arrow", x, y, 0.8 * s.forward[0] / n, 0.8 * s.forward[1] / n, "#d03030" if s.team == 0 else "#2050d0"))
    w, h = lay.area_hi[0] - lay.area_lo[0], lay.area_hi[1] - lay.area_lo[1]
    out.append(("text", 0.0, h + 0.6, f"{lay.code}  {w:.1f} x {h:.1f} wu"))
    return out


def ExtentOf(lay):
    xs, ys = [0.0, lay.area_hi[0] - lay.area_lo[0]], [0.0, lay.area_hi[1] - lay.area_lo[1]]
    for s in Shapes(lay):
        if s[0] == "poly":
            xs += [q[0] for q in s[1]]
            ys += [q[1] for q in s[1]]
    return min(xs) - 1.5, min(ys) - 1.5, max(xs) + 1.5, max(ys) + 2.0


def Svg(lay):
    x0, y0, x1, y1 = ExtentOf(lay)
    k = min(20.0, 700.0 / max(x1 - x0, y1 - y0))
    X, Y = (lambda x: (x - x0) * k), (lambda y: (y1 - y) * k)
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{(x1 - x0) * k:.0f}" height="{(y1 - y0) * k:.0f}" font-family="monospace" font-size="13">',
           '<rect width="100%" height="100%" fill="white"/>']
    for s in Shapes(lay):
        if s[0] == "poly":
            out.append(f'<polygon points="{" ".join(f"{X(q[0]):.1f},{Y(q[1]):.1f}" for q in s[1])}" fill="{s[2]}" stroke="{s[3]}" stroke-width="0.8"/>')
        elif s[0] == "circle":
            out.append(f'<circle cx="{X(s[1]):.1f}" cy="{Y(s[2]):.1f}" r="{s[3] * k:.1f}" fill="{s[4]}" fill-opacity="0.8"/>')
        elif s[0] == "arrow":
            out.append(f'<line x1="{X(s[1]):.1f}" y1="{Y(s[2]):.1f}" x2="{X(s[1] + s[3]):.1f}" y2="{Y(s[2] + s[4]):.1f}" stroke="{s[5]}" stroke-width="2"/>')
            out.append(f'<circle cx="{X(s[1]):.1f}" cy="{Y(s[2]):.1f}" r="2.5" fill="{s[5]}"/>')
        else:
            out.append(f'<text x="{X(s[1]):.1f}" y="{Y(s[2]):.1f}">{s[3]}</text>')
    out.append("</svg>")
    return "\n".join(out)


def Png(lay, path):
    """Writes the PNG with matplotlib; False when it is not installed."""
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        from matplotlib.patches import Circle, Polygon
    except ImportError:
        return False
    x0, y0, x1, y1 = ExtentOf(lay)
    fig, ax = plt.subplots(figsize=((x1 - x0) / 4 + 0.5, (y1 - y0) / 4 + 0.5), dpi=100)
    for s in Shapes(lay):
        if s[0] == "poly":
            ax.add_patch(Polygon(s[1], closed=True, facecolor=s[2], edgecolor=s[3], linewidth=0.6))
        elif s[0] == "circle":
            ax.add_patch(Circle((s[1], s[2]), s[3], facecolor=s[4], alpha=0.8))
        elif s[0] == "arrow":
            ax.annotate("", xy=(s[1] + s[3], s[2] + s[4]), xytext=(s[1], s[2]), arrowprops={"arrowstyle": "->", "color": s[5]})
        else:
            ax.text(s[1], s[2], s[3], fontsize=9)
    ax.set_xlim(x0, x1)
    ax.set_ylim(y0, y1)
    ax.set_aspect("equal")
    ax.grid(True, linewidth=0.3)
    fig.savefig(path, bbox_inches="tight")
    plt.close(fig)
    return True


def RadiusCheck(placements, sizes, entities):
    """Compares the BoundingRadius of the Tick with the half diagonal of the size table. `entities` = [(origin, radius)]. Returns
    {(type, variant): (blocks matched, expected radius or None, min measured, max measured)}."""
    found = {}
    for p in placements:
        if p.type == STAND or p.type in SPAWNS:
            continue
        near = [r for o, r in entities if math.dist(o, p.pos) < 0.05]
        if near:
            found.setdefault(p.key, []).append(near[0])
    out = {}
    for t, rs in found.items():
        expected = math.sqrt(sum((s / 2) ** 2 for s in sizes[t])) if t in sizes else None
        out[t] = (len(rs), expected, min(rs), max(rs))
    return out


def ParseSize(text):
    """'0x4b/6=2x2x1' -> ((0x4b, 6), (2.0, 2.0, 1.0)); without /V the variant is 0."""
    key, _, value = text.partition("=")
    dims = tuple(float(v) for v in value.lower().split("x"))
    if len(dims) != 3:
        raise ValueError(f"--size {text}: expected TYPE=LxWxH")
    kind, _, variant = key.partition("/")
    return (int(kind, 0), int(variant or "0", 0)), dims


def LoadMv(path):
    from mvar_poke import CFG_MV, CFG_SIZE, MV_SIZE   # Windows only (ctypes): not needed by the tests
    data = open(path, "rb").read()
    if len(data) != CFG_SIZE:
        raise ValueError(f"{path}: {len(data)} bytes, a config has {CFG_SIZE:#x}")
    return data[CFG_MV:CFG_MV + MV_SIZE]


CODES = ["M.1"] + [f"B{i}" for i in range(1, 7)] + [f"C{i}" for i in range(1, 8)]


def Main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("codes", nargs="*")
    parser.add_argument("--dir", default=None)
    parser.add_argument("--size", action="append", default=[])
    parser.add_argument("--img", choices=["auto", "png", "svg", "none"], default="auto")
    parser.add_argument("--outdir", default=None)
    parser.add_argument("--tdump", default=None)
    parser.add_argument("--config", default=None)
    parser.add_argument("--raw", action="store_true")
    parser.add_argument("--no-paste", action="store_true")
    args = parser.parse_args(argv)
    try:
        sizes = dict(SIZES)
        sizes.update(ParseSize(s) for s in args.size)
    except ValueError as error:
        print(f"usage: {error}")
        return 2
    folder = args.dir or os.path.join(os.environ.get("LOCALAPPDATA", ""), "Artemis", "MatchConfigs")
    outdir = args.outdir or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Ignore", "Referencia", "Diseno", "26_img")
    codes = args.codes or CODES
    paste, missing = [], []
    for code in codes:
        path = os.path.join(folder, f"Map {code}.bin")
        if not os.path.exists(path):
            missing.append(code)
            continue
        placements = ParsePlacements(LoadMv(path))
        lay = LayoutOf(code, placements, sizes)
        print("\n".join(Lines(lay, placements if args.raw else None)))
        paste.append(PasteLine(lay))
        if args.tdump and (args.config or code) == code:
            Radii(args.tdump, placements, sizes)
        if args.img != "none":
            os.makedirs(outdir, exist_ok=True)
            base = os.path.join(outdir, code)
            if args.img in ("auto", "png") and Png(lay, base + ".png"):
                print(f"image {os.path.normpath(base)}.png")
            elif args.img == "png":
                print("matplotlib is not installed: no png")
            else:
                open(base + ".svg", "w", encoding="ascii").write(Svg(lay))
                print(f"image {os.path.normpath(base)}.svg")
    if missing:
        print(f"not recorded (no config 'Map <code>'): {', '.join(missing)}")
    if paste and not args.no_paste:
        print("\n--- for Diseno/26 sec. 4 (measured with variant_layout.py) ---")
        print("\n".join(paste))
    return 0 if paste else 1


def Radii(tdump, placements, sizes):
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Tools"))
    import tickdump
    dump = tickdump.Dump(tickdump.ResolvePath(tdump))
    ents = dump.records[-1].entities
    pairs = [(tuple(float(v) for v in e["WorldOrigin"]), float(e["BoundingRadius"])) for e in ents]
    for t, (n, expected, lo, hi) in sorted(RadiusCheck(placements, sizes, pairs).items()):
        verdict = "no size in the table" if expected is None else ("OK" if abs(lo - expected) < 0.05 and abs(hi - expected) < 0.05 else "DIFFERS")
        print(f"tick radius of type {t[0]:#x}/{t[1]}: {n} blocks, measured {lo:.3f}..{hi:.3f}, table {'-' if expected is None else f'{expected:.3f}'}: {verdict}")


if __name__ == "__main__":
    sys.exit(Main())
