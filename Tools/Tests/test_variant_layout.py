"""
test_variant_layout.py
Tests of the geometry of Agent/scripts/variant_layout.py (MV.1): the placements of a map variant made by hand (the entry of MapVariant.txt sec. 3),
the box of the ground, the frame of Diseno/26 sec. 0, the distances, a box turned 90 degrees, the merge of the blocks that touch and the
classification (floor, platform, wall, border). No MCC and no config files.
"""
import math
import os
import struct
import xml.etree.ElementTree as ET

import pytest

from conftest import Repo
import sys

sys.path.insert(0, os.path.join(Repo(), "Agent", "scripts"))
import variant_layout as vl  # noqa: E402

BLOCK, STAND, SPAWN = 0x46, 0x3E, 0x36
FLAT = ((1, 0, 0), (0, 0, 1))                  # forward +x, up +z: a floor tile
WALL_X = ((0, 0, 1), (0, 1, 0))                # forward up, up +y: a vertical tile whose thin side is along y (a wall along x)
WALL_Y = ((0, 0, 1), (1, 0, 0))                # a vertical tile with its thin side along x (a wall along y)


def Mv(entries):
    """A map variant (bytes) with the entries [(type, team, pos, (forward, up), shape)] from index 0."""
    mv = bytearray(0xD9BC)
    for i, (kind, team, pos, axes, *rest) in enumerate(entries):
        o = vl.PLACEMENTS_AT + i * vl.ENTRY
        struct.pack_into("<HHI", mv, o, 1, kind, 0xFFFFFFFF)
        struct.pack_into("<3f", mv, o + 8, *pos)
        struct.pack_into("<3f", mv, o + 0x14, *axes[0])
        struct.pack_into("<3f", mv, o + 0x20, *axes[1])
        struct.pack_into("<4f", mv, o + 0x30, *(rest[0] if rest else (0, 0, 0, 0)))
        struct.pack_into("<H", mv, o + 0x2E, 25 if kind == BLOCK else 0)   # the 5x5 flat platform, as in every variant
        mv[o + 0x40] = 2 if kind == STAND else 0
        mv[o + 0x47] = team
    return bytes(mv)


def Floor(x0, y0, tiles_x, tiles_y, z=20.19):
    return [(BLOCK, 8, (x0 + 2.5 + 5 * i, y0 + 2.5 + 5 * j, z), FLAT) for i in range(tiles_x) for j in range(tiles_y)]


def Walls(x0, y0, w, h, z=22.59):
    """The four border walls of a w x h area (tiles of 5 wide, centered 0.1 outside the floor edge like the real M.1)."""
    out = []
    for i in range(int(w // 5)):
        out.append((BLOCK, 8, (x0 + 2.5 + 5 * i, y0 - 0.1, z), WALL_X))
        out.append((BLOCK, 8, (x0 + 2.5 + 5 * i, y0 + h + 0.1, z), WALL_X))
    for j in range(int(h // 5)):
        out.append((BLOCK, 8, (x0 - 0.1, y0 + 2.5 + 5 * j, z), WALL_Y))
        out.append((BLOCK, 8, (x0 + w + 0.1, y0 + 2.5 + 5 * j, z), WALL_Y))
    return out


def Variant(extra=(), x0=100.0, y0=200.0, w=10, h=10):
    stands = [(STAND, 0, (x0 + 7.5, y0 + 2.5, 20.29), FLAT, (1.03, 0, 0.54, 0.15)), (STAND, 1, (x0 + 2.5, y0 + 7.5, 20.29), FLAT, (1.03, 0, 0.54, 0.15))]
    spawns = [(SPAWN, 0, (x0 + 9.5, y0 + 0.5, 20.29), ((1, 0, 0), (0, 0, 1))), (SPAWN, 1, (x0 + 0.5, y0 + 9.5, 20.29), ((-1, 0, 0), (0, 0, 1)))]
    return vl.ParsePlacements(Mv(Floor(x0, y0, w // 5, h // 5) + Walls(x0, y0, w, h) + stands + spawns + list(extra)))


def test_parse_placements_reads_the_entry_and_skips_empty_slots():
    placements = vl.ParsePlacements(Mv([(STAND, 1, (1.5, 2.5, 3.5), ((0, 1, 0), (0, 0, 1)), (1.03, 0, 0.54, 0.15))]))
    assert len(placements) == 1
    p = placements[0]
    assert (p.index, p.type, p.team, p.kind) == (0, STAND, 1, 2)
    assert p.pos == pytest.approx((1.5, 2.5, 3.5)) and p.forward == pytest.approx((0, 1, 0)) and p.shape[0] == pytest.approx(1.03)


def test_area_is_the_box_of_the_ground_blocks_and_the_frame_starts_at_its_lower_left_corner():
    lay = vl.LayoutOf("T", Variant())
    assert lay.area_lo == pytest.approx((100.0, 200.0), abs=1e-4) and lay.area_hi == pytest.approx((110.0, 210.0), abs=1e-4)
    assert lay.ground_top == pytest.approx(20.29, abs=1e-4)
    assert vl.Frame(lay, (107.5, 202.5)) == pytest.approx((7.5, 2.5), abs=1e-4)


def test_stands_spawns_and_their_distances():
    lay = vl.LayoutOf("T", Variant())
    r, a = vl.StandOf(lay, 0), vl.StandOf(lay, 1)
    assert vl.Dist(r.pos, a.pos)[0] == pytest.approx(math.hypot(5, 5), abs=1e-4)
    spawn = next(s for s in lay.spawns if s.team == 0)
    assert vl.Dist(spawn.pos, r.pos)[0] == pytest.approx(math.hypot(2, 2), abs=1e-4)
    lines = "\n".join(vl.Lines(lay))
    assert "distance R-A: 7.07" in lines and "stand R: (7.50, 2.50)" in lines and "to its stand 2.83" in lines


def test_facing_is_zero_looking_at_the_rival_and_180_looking_away():
    lay = vl.LayoutOf("T", Variant())
    spawn_r = next(s for s in lay.spawns if s.team == 0)
    rival = vl.StandOf(lay, 1)
    # the spawn of R looks along +x from (9.5, 0.5): the rival stand is up and to the left, so it looks away from it
    assert vl.Facing(spawn_r, rival.pos) > 90
    assert vl.Facing(spawn_r, (spawn_r.pos[0] + 5, spawn_r.pos[1])) == pytest.approx(0, abs=1e-3)
    assert vl.Facing(spawn_r, (spawn_r.pos[0] - 5, spawn_r.pos[1])) == pytest.approx(180, abs=1e-3)


def test_border_walls_floor_and_height_over_the_floor():
    lay = vl.LayoutOf("T", Variant())
    kinds = sorted(k + ("/border" if b else "") for k, p, b in lay.parts)
    assert kinds == ["muro/border"] * 4 + ["piso"]
    wall = next(p for k, p, b in lay.parts if k == "muro")
    assert wall.Size()[0] == pytest.approx(10.0, abs=0.1) and wall.Size()[1] == pytest.approx(0.2, abs=0.05)
    assert vl.Height(lay, wall.zmax) == pytest.approx(4.8, abs=0.02) and vl.Height(lay, wall.zmin) == pytest.approx(-0.2, abs=0.02)


def test_inner_wall_is_not_border_and_a_platform_is_a_slab_above_the_floor():
    inner = (BLOCK, 8, (105.0, 205.0, 22.59), WALL_X)
    platform = (BLOCK, 8, (102.5, 207.5, 21.19), FLAT)       # 1.0 above the floor
    lay = vl.LayoutOf("T", Variant([inner, platform]))
    assert [k for k, p, b in lay.parts if not b and k != "piso"].count("muro") == 1
    plat = next(p for k, p, b in lay.parts if k == "plataforma")
    assert vl.Height(lay, plat.zmax) == pytest.approx(1.0, abs=0.02)
    assert lay.area_hi == pytest.approx((110.0, 210.0), abs=1e-4)


def test_things_outside_the_area_are_left_out_of_the_stands_and_spawns():
    stray = [(STAND, 2, (-13.7, -129.7, 6.4), FLAT, (1.03, 0, 0.54, 0.15)), (SPAWN, 2, (-13.6, -128.3, 6.4), FLAT)]
    lay = vl.LayoutOf("T", Variant(stray))
    assert len(lay.stands) == 2 and len(lay.spawns) == 2 and len(lay.outside) == 2
    assert "outside the area" in "\n".join(vl.Lines(lay))


def test_box_turned_90_degrees_swaps_the_sides_of_its_footprint():
    along_x = vl.BoxOf(vl.Placement(0, BLOCK, (10, 20, 0), (1, 0, 0), (0, 0, 1), (0,) * 4, 0, 8, 0), (4.0, 2.0, 0.2))
    along_y = vl.BoxOf(vl.Placement(0, BLOCK, (10, 20, 0), (0, 1, 0), (0, 0, 1), (0,) * 4, 0, 8, 0), (4.0, 2.0, 0.2))
    a, b = vl.Parts([along_x])[0], vl.Parts([along_y])[0]
    assert (a.hi[0] - a.lo[0], a.hi[1] - a.lo[1]) == pytest.approx((4.0, 2.0), abs=1e-6)
    assert (b.hi[0] - b.lo[0], b.hi[1] - b.lo[1]) == pytest.approx((2.0, 4.0), abs=1e-6)
    assert a.Size()[2] == pytest.approx(0.0) and b.Size()[2] == pytest.approx(90.0)
    assert b.Center() == pytest.approx((10.0, 20.0), abs=1e-6)


def test_blocks_that_touch_and_share_a_side_merge_even_with_hand_jitter():
    lay = vl.LayoutOf("T", [vl.Placement(0, BLOCK, (2.5, 2.5, 0.0), (1, 0, 0), (0, 0, 1), (0,) * 4, 0, 8, 0, 25),
                            vl.Placement(1, BLOCK, (7.55, 2.47, 0.02), (1, 0, 0), (0, 0, 1), (0,) * 4, 0, 8, 0, 25)])
    assert len(lay.parts) == 1 and lay.parts[0][1].tiles == 2
    assert lay.parts[0][1].Size()[0] == pytest.approx(10.05, abs=0.05)


def test_blocks_of_another_level_or_not_sharing_a_side_stay_apart():
    def P(i, x, y, z): return vl.Placement(i, BLOCK, (x, y, z), (1, 0, 0), (0, 0, 1), (0,) * 4, 0, 8, 0)
    assert len(vl.Merge(vl.Parts([vl.BoxOf(P(0, 2.5, 2.5, 0), vl.SIZES[(BLOCK, 25)]), vl.BoxOf(P(1, 7.5, 2.5, 1.0), vl.SIZES[(BLOCK, 25)])]))) == 2
    assert len(vl.Merge(vl.Parts([vl.BoxOf(P(0, 2.5, 2.5, 0), vl.SIZES[(BLOCK, 25)]), vl.BoxOf(P(1, 7.5, 5.0, 0), vl.SIZES[(BLOCK, 25)])]))) == 2
    assert len(vl.Merge(vl.Parts([vl.BoxOf(P(0, 2.5, 2.5, 0), vl.SIZES[(BLOCK, 25)]), vl.BoxOf(P(1, 20.0, 2.5, 0), vl.SIZES[(BLOCK, 25)])]))) == 2


def test_wall_at_45_degrees_merges_in_its_own_frame_and_keeps_its_angle():
    s = math.sqrt(0.5)
    tiles = [vl.Placement(i, BLOCK, (10 + 5 * s * i, 10 - 5 * s * i, 2.4), (0, 0, 1), (s, s, 0), (0,) * 4, 0, 8, 0) for i in range(3)]
    parts = vl.Merge(vl.Parts([vl.BoxOf(t, vl.SIZES[(BLOCK, 25)]) for t in tiles]))
    assert len(parts) == 1
    long_side, short_side, angle = parts[0].Size()
    assert long_side == pytest.approx(15.0, abs=0.05) and short_side == pytest.approx(0.2, abs=0.01) and angle == pytest.approx(135.0, abs=0.5)
    assert vl.Slant(parts[0]).strip() == "@135deg"


def test_unknown_type_is_listed_with_its_position_and_a_size_makes_it_a_block():
    ramp = (0x4B, 8, (103.0, 201.0, 20.8), FLAT)
    lay = vl.LayoutOf("T", Variant([ramp]))
    assert [t.type for t in lay.unknown] == [0x4B]
    lay2 = vl.LayoutOf("T", Variant([ramp]), {**vl.SIZES, (0x4B, 0): (2.0, 4.0, 0.2)})
    assert not lay2.unknown and len(lay2.parts) == len(lay.parts) + 1
    assert [kind for kind, part, _ in lay2.parts if part.type == 0x4B] == ["rampa"]


def test_paste_line_and_image():
    lay = vl.LayoutOf("M.1", Variant())
    text = vl.PasteLine(lay)
    assert text.startswith("    M.1: area 10.0x10.0, R (7.5, 2.5) A (2.5, 7.5)") and "R-A 7.1 wu" in text and "spawn-stand 2.8/2.8" in text
    root = ET.fromstring(vl.Svg(lay))
    assert root.tag.endswith("svg") and len(root.findall(".//{*}polygon")) == len(lay.parts)


def test_parse_size_and_radius_check():
    assert vl.ParseSize("0x4b=2x4x0.2") == ((0x4B, 0), (2.0, 4.0, 0.2))
    assert vl.ParseSize("0x4b/6=2x2x1") == ((0x4B, 6), (2.0, 2.0, 1.0))
    with pytest.raises(ValueError):
        vl.ParseSize("0x4b=2x4")
    placements = Variant()
    half_diagonal = math.sqrt(2.5 ** 2 + 2.5 ** 2 + 0.1 ** 2)
    entities = [((p.pos[0], p.pos[1], p.pos[2]), half_diagonal) for p in placements if p.type == BLOCK and p.forward == (1.0, 0.0, 0.0)]
    n, expected, lo, hi = vl.RadiusCheck(placements, vl.SIZES, entities)[(BLOCK, 25)]
    assert n == 4 and expected == pytest.approx(half_diagonal) and lo == hi == pytest.approx(half_diagonal)
