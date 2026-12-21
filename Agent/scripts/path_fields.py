"""path_fields.py (2026-12-21, second E0c night): writes Data/Training/PathFields/Map <code>.npz, the walking distance field of each Forge
variant (artemis.training.path_field), from the map variant of its recorded match config (variant_layout.py, Windows). Run it on Windows:

    python Tools/game.py py Agent/scripts/path_fields.py [CODE ...]      (default: M.1, B1-B6, C1-C7)

What blocks: a wall or a column (variant_layout.Classify) that rises more than JUMP_CLEAR over the floor and starts less than CROUCH_GAP
over it; a lower wall is jumped (C4, the sides of the platforms of C5) and a raised one is crouched under (C7). Ramps, platforms and floor
never block (the floor is taken as flat: the field is 2-D). It prints, per variant, the blockers, the walking distance between the stands
against the straight one, and a small top view (# blocked, R and A the stands) to check it by eye.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import variant_layout as vl  # noqa: E402
from artemis.training import path_field  # noqa: E402

JUMP_CLEAR = 1.05   # wu over the floor: the apex of the feet crouch-jumping is 1.034 with the traits of the variants (Diseno/26 4c)
CROUCH_GAP = 0.5    # wu over the floor: a block that starts higher leaves room to pass crouched (the wall of C7 starts at 0.56)


def Blockers(lay):
    out, notes = [], []
    for kind, part, border in lay.parts:
        if kind not in ("muro", "columna"):
            continue
        top, bottom = part.zmax - lay.ground_top, part.zmin - lay.ground_top
        blocks = top > JUMP_CLEAR and bottom < CROUCH_GAP
        notes.append(f"  {kind}{' (borde)' if border else ''} {part.Size()[0]:.1f} x {part.Size()[1]:.1f} z {bottom:.2f}..{top:.2f} "
                     f"at ({part.Center()[0]:.1f}, {part.Center()[1]:.1f}): {'BLOCKS' if blocks else 'passable'}")
        if blocks:
            out.append([tuple(p) for p in part.Poly()])
    return out, notes


def TopView(field, stands, step=4):
    height, width = field.free.shape
    marks = {}
    for name, s in zip("RA", stands):
        marks[(int((s[1] - field.origin[1]) / field.cell) // step, int((s[0] - field.origin[0]) / field.cell) // step)] = name
    lines = []
    for r in range(height // step, -1, -1):
        row = ""
        for c in range(width // step + 1):
            block = field.free[r * step:(r + 1) * step, c * step:(c + 1) * step]
            row += marks.get((r, c), "#" if block.size and not block.all() else ".")
        lines.append("    " + row)
    return "\n".join(lines)


def Main(argv=None):
    codes = (argv if argv is not None else sys.argv[1:]) or vl.CODES
    folder = os.path.join(os.environ.get("LOCALAPPDATA", ""), "Artemis", "MatchConfigs")
    written = 0
    for code in codes:
        path = os.path.join(folder, f"Map {code}.bin")
        if not os.path.exists(path):
            print(f"{code}: no recorded config at {path}")
            continue
        lay = vl.LayoutOf(code, vl.ParsePlacements(vl.LoadMv(path)))
        stands = [s for s in sorted(lay.stands, key=lambda s: s.team) if s.team in (0, 1)]
        if len(stands) != 2:
            print(f"{code}: {len(stands)} stands of the teams 0 and 1, 2 needed: skipped")
            continue
        blockers, notes = Blockers(lay)
        field = path_field.build(blockers, lay.area_lo, lay.area_hi, [s.pos for s in stands])
        walk = float(field.distance(1, [stands[0].pos])[0])
        straight = vl.Dist(stands[0].pos, stands[1].pos)[0]
        out = path_field.path_of(f"Map {code}")
        path_field.save(field, out)
        written += 1
        print(f"=== {code}: area {lay.area_hi[0] - lay.area_lo[0]:.1f} x {lay.area_hi[1] - lay.area_lo[1]:.1f}, {len(blockers)} blockers, "
              f"R -> A walking {walk:.1f} wu (straight {straight:.1f}) -> {os.path.normpath(out)}")
        print("\n".join(notes))
        print(TopView(field, [s.pos for s in stands]))
    return 0 if written else 1


if __name__ == "__main__":
    sys.exit(Main())
