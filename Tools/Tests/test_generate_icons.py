"""
test_generate_icons.py
Tests of GenerateIcons.py (ICN.1, DA0176, DA0412): the path parser (M L H V Z, relative forms, separators), the triangulation of
every SVG of Data/Icons (the triangles cover exactly the even-odd area, none is degenerate, a hole stays empty), the rejection
of what is not supported (exit 2 with the file and the command) and --check / --out.
"""
import os
import subprocess
import sys
from fractions import Fraction

import pytest

from tdump_writer import Repo

REPO = Repo()
TRANSPILER = os.path.join(REPO, "Tools", "TagTranspiler")
ICONS = os.path.join(REPO, "Data", "Icons")
OUT = os.path.join(REPO, "Artemis", "6_DevTools", "Viewer", "Geometry", "Type", "DevTools.Viewer.Geometry.Type.ixx")
sys.path.insert(0, TRANSPILER)
import GenerateIcons as G  # noqa: E402

SVG = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="{box}"><path {attrs} d="{d}"/></svg>'
SQUARE = "M2 2 L10 2 L10 10 L2 10 Z"
NAMES = sorted(n for n in os.listdir(ICONS) if n.endswith(".svg"))


def Svg(d=SQUARE, box="0 0 24 24", attrs='fill="currentColor" fill-rule="evenodd"'):
    return SVG.format(box=box, attrs=attrs, d=d)


def Run(*args):
    return subprocess.run([sys.executable, os.path.join(TRANSPILER, "GenerateIcons.py"), *args], capture_output=True, text=True,
                          errors="replace", env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))


def Load(fileName):
    with open(os.path.join(ICONS, fileName), "r", encoding="utf-8") as f:
        return G.Build(fileName, f.read())


def TriangleArea2(icon, tri):
    a, b, c = (icon["Exact"][i] for i in tri)
    return G.Cross(a, b, c)


def InAnyTriangle(icon, p):
    for tri in icon["Indices"]:
        a, b, c = (icon["Exact"][i] for i in tri)
        if G.InTriangle(p, a, b, c, True):
            return True
    return False


def EvenOddFilled(svgPolygons, p):
    """Independent even-odd test: parity of the edge crossings of a ray over every polygon of the path together."""
    inside = False
    for poly in svgPolygons:
        for i in range(len(poly)):
            a, b = poly[i], poly[(i + 1) % len(poly)]
            if (a[1] > p[1]) != (b[1] > p[1]) and p[0] < a[0] + (p[1] - a[1]) * (b[0] - a[0]) / (b[1] - a[1]):
                inside = not inside
    return inside


# --- parser ---------------------------------------------------------------------------------------------------------------------

def Parse(d):
    return G.ParsePath("t.svg", d)


def Pts(*pairs):
    return [(Fraction(x), Fraction(y)) for x, y in pairs]


def test_absolute_lines_and_close():
    assert Parse("M 1 2 L 3 2 L 3 4 Z") == [Pts((1, 2), (3, 2), (3, 4))]


def test_horizontal_and_vertical_absolute_and_relative():
    assert Parse("M1 1 H5 V4 H1 Z") == [Pts((1, 1), (5, 1), (5, 4), (1, 4))]
    assert Parse("M1 1 h4 v3 h-4 z") == [Pts((1, 1), (5, 1), (5, 4), (1, 4))]


def test_relative_lines_and_move():
    assert Parse("m1 1 l4 0 l0 3 z m10 10 l2 0 l0 2 z") == [Pts((1, 1), (5, 1), (5, 4)), Pts((11, 11), (13, 11), (13, 13))]


def test_commas_signs_and_decimals_separate_numbers():
    assert Parse("M1,1L5,1,5,4Z") == [Pts((1, 1), (5, 1), (5, 4))]
    assert Parse("M1 1L5-1L5 .5Z") == [Pts((1, 1), (5, -1), (5, Fraction(1, 2)))]


def test_second_move_after_close_is_relative_to_the_start_of_the_first_polygon():
    assert Parse("M2 2 L4 2 L4 4 Z m1 1 l2 0 l0 2 Z")[1] == Pts((3, 3), (5, 3), (5, 5))


def test_metadata_is_ignored():
    text = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><metadata><c2pa:manifest xmlns:c2pa="urn:c2pa" stroke="x" '
            'transform="y"/></metadata><path fill-rule="evenodd" d="' + SQUARE + '"/></svg>')
    assert G.ParseSvg("t.svg", text) == [Pts((2, 2), (10, 2), (10, 10), (2, 10))]


# --- every icon of the repo -----------------------------------------------------------------------------------------------------

def test_the_repo_has_the_sixteen_icons():
    assert NAMES == ["definitions.svg", "director.svg", "enter_vehicle.svg", "grab_armor_ability.svg", "grab_objective.svg", "grab_weapon.svg",
                     "grenade.svg", "health.svg", "hijack.svg", "logs.svg", "settings.svg", "shield.svg", "simulation.svg",
                     "take_health_station.svg", "theater.svg", "viewer.svg"]


@pytest.mark.parametrize("fileName", NAMES)
def test_triangle_area_is_the_even_odd_area(fileName):
    icon = Load(fileName)
    solid = sum(abs(G.Area2(p)) * (-1) ** d for p, d in zip(icon["Polygons"], G.Classify(icon["Polygons"]))) / 2
    triangles = sum(TriangleArea2(icon, tri) for tri in icon["Indices"]) / 2
    assert abs(float(triangles - solid)) < 1e-6
    assert triangles > 0


@pytest.mark.parametrize("fileName", NAMES)
def test_triangles_match_the_even_odd_fill_on_a_grid(fileName):
    icon = Load(fileName)
    with open(os.path.join(ICONS, fileName), "r", encoding="utf-8") as f:
        svg = [G.Clean(fileName, p) for p in G.ParseSvg(fileName, f.read())]
    wrong = []
    for gx in range(1, 48):
        for gy in range(1, 48):
            x, y = Fraction(gx, 2) + Fraction(1, 97), Fraction(gy, 2) + Fraction(1, 89)
            if EvenOddFilled(svg, (x, y)) != InAnyTriangle(icon, G.ToIconSpace((x, y))):
                wrong.append((float(x), float(y)))
    assert not wrong, wrong[:5]


@pytest.mark.parametrize("fileName", NAMES)
def test_no_degenerate_triangle_and_all_are_counter_clockwise(fileName):
    icon = Load(fileName)
    assert icon["Indices"]
    for tri in icon["Indices"]:
        assert len(set(tri)) == 3
        assert all(0 <= i < len(icon["Vertices"]) for i in tri)
        assert TriangleArea2(icon, tri) > 0, tri


@pytest.mark.parametrize("fileName", NAMES)
def test_contours_cover_the_vertices_and_vertices_are_in_the_unit_square(fileName):
    icon = Load(fileName)
    assert icon["Contours"]
    assert sum(count for _, count in icon["Contours"]) == len(icon["Vertices"])
    assert all(-0.5 <= v <= 0.5 for p in icon["Vertices"] for v in p)
    depths = G.Classify(icon["Polygons"])
    for poly, depth in zip(icon["Polygons"], depths):
        assert (G.Area2(poly) > 0) == (depth % 2 == 0)


def test_the_hole_of_take_health_station_is_not_filled():
    icon = Load("take_health_station.svg")
    assert not InAnyTriangle(icon, G.ToIconSpace((Fraction(12), Fraction(12))))
    assert InAnyTriangle(icon, G.ToIconSpace((Fraction(3), Fraction(12))))


def test_a_hole_inside_a_solid_polygon_is_cut_by_bridges():
    icon = G.Build("t.svg", Svg("M2 2 L22 2 L22 22 L2 22 Z M8 8 L8 16 L16 16 L16 8 Z M18 4 L20 4 L20 6 L18 6 Z"))
    assert not InAnyTriangle(icon, G.ToIconSpace((Fraction(12), Fraction(12))))
    assert not InAnyTriangle(icon, G.ToIconSpace((Fraction(19), Fraction(5))))
    assert InAnyTriangle(icon, G.ToIconSpace((Fraction(4), Fraction(4))))
    area = sum(TriangleArea2(icon, t) for t in icon["Indices"]) / 2
    assert area == Fraction(400 - 64 - 4, 576)


def test_an_island_inside_a_hole_is_filled_again():
    icon = G.Build("t.svg", Svg("M2 2 L22 2 L22 22 L2 22 Z M5 5 L5 19 L19 19 L19 5 Z M10 10 L14 10 L14 14 L10 14 Z"))
    assert InAnyTriangle(icon, G.ToIconSpace((Fraction(12), Fraction(12))))
    assert not InAnyTriangle(icon, G.ToIconSpace((Fraction(7), Fraction(12))))


# --- rejections -------------------------------------------------------------------------------------------------------------------

@pytest.mark.parametrize("d", ["M2 2 C4 4 6 4 8 2 Z", "M2 2 L8 2 Q8 8 2 8 Z", "M2 2 A3 3 0 0 1 8 2 Z", "M2 2 L8 2 S8 8 2 8 Z",
                               "M2 2 L8 2 T2 8 Z", "M2 2 c4 4 6 4 8 2 z"])
def test_curves_are_rejected(d):
    with pytest.raises(G.IconError, match="curve"):
        G.Build("t.svg", Svg(d))


@pytest.mark.parametrize("text, word", [
    (Svg(attrs='fill-rule="evenodd" stroke="#000"'), "stroke"),
    (Svg(attrs='fill-rule="evenodd" transform="scale(2)"'), "transform"),
    (Svg(attrs='fill-rule="evenodd"', box="0 0 32 32"), "viewBox"),
    (Svg(attrs='fill-rule="evenodd"', box="2 0 24 24"), "viewBox"),
    (Svg(attrs='fill="currentColor"'), "evenodd"),
    (Svg(attrs='fill-rule="nonzero"'), "evenodd"),
    (Svg(d="M2 2 L10 2 L10 10"), "open polygon"),
    (Svg(d="M2 2 L10 2 L10 10 Z M12 12 L14 12 L14 14"), "open polygon"),
    (Svg(d="M2 2 L10 10 L10 2 L2 10 Z"), "crosses itself"),
    (Svg(d="M2 2 L10 2 L10 10 L2 10 Z M5 5 L14 5 L14 8 L5 8 Z"), "cross or touch"),
    (Svg(d="M2 2 L10 2 L10 10 L2 10 Z M10 2 L14 2 L14 6 Z"), "cross or touch"),
    (Svg(d="M2 2 L8 2 L8 2 Z"), "fewer than 3"),
    (Svg(d="M2 2 L10 2 L2 10 L10 10 L2 3 Z"), "crosses itself"),
    (Svg(d="M2 2 L6 2 L10 2 Z"), "folds back"),
    (Svg(d=""), "no polygons"),
])
def test_unsupported_files_are_rejected_with_the_file_and_the_command(text, word):
    with pytest.raises(G.IconError) as e:
        G.Build("Data/Icons/x.svg", text)
    assert word in str(e.value)
    assert str(e.value).startswith("Data/Icons/x.svg:")
    assert "python Tools/TagTranspiler/GenerateIcons.py" in str(e.value)


def test_more_than_one_path_is_rejected():
    text = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path fill-rule="evenodd" d="' + SQUARE +
            '"/><path fill-rule="evenodd" d="M14 14 L20 14 L20 20 Z"/></svg>')
    with pytest.raises(G.IconError, match="2 <path>"):
        G.Build("t.svg", text)


def test_a_shape_that_is_not_a_path_is_rejected():
    text = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><circle cx="12" cy="12" r="5"/></svg>'
    with pytest.raises(G.IconError, match="circle"):
        G.Build("t.svg", text)


def test_the_cli_exits_2_and_names_the_file(tmp_path):
    (tmp_path / "bad.svg").write_text(Svg("M2 2 C4 4 6 4 8 2 Z"), encoding="utf-8")
    result = Run("--source", str(tmp_path), "--out", str(tmp_path / "out"))
    assert result.returncode == 2, result.stdout + result.stderr
    assert "bad.svg" in result.stderr and "python Tools/TagTranspiler/GenerateIcons.py" in result.stderr
    assert not (tmp_path / "out").exists()


# --- --check and --out ----------------------------------------------------------------------------------------------------------

def test_check_is_zero_on_the_repo():
    result = Run("--check")
    assert result.returncode == 0, result.stdout + result.stderr
    assert "OK:" in result.stdout


def test_out_writes_the_same_bytes_as_the_repo_and_touches_nothing_else(tmp_path):
    before = open(OUT, "rb").read()
    result = Run("--out", str(tmp_path))
    assert result.returncode == 0, result.stdout + result.stderr
    data = (tmp_path / "DevTools.Viewer.Geometry.Type.ixx").read_bytes()
    assert data == before
    assert b"\r\n" in data and b"\n" not in data.replace(b"\r\n", b"") and not data.endswith(b"\n")
    assert open(OUT, "rb").read() == before


def test_check_reports_a_different_source_with_exit_1(tmp_path):
    (tmp_path / "only.svg").write_text(Svg(), encoding="utf-8")
    result = Run("--check", "--source", str(tmp_path))
    assert result.returncode == 1
    assert "DIFFERENT" in result.stdout


def test_the_enum_follows_the_alphabetical_order_of_the_files():
    text = open(OUT, "r", encoding="utf-8").read()
    start = text.index("enum class IconId")
    names = [line.strip().rstrip(",") for line in text[start:].split("{", 1)[1].split("};", 1)[0].split("\n") if line.strip()]
    assert names == ["Definitions", "Director", "EnterVehicle", "GrabArmorAbility", "GrabObjective", "GrabWeapon", "Grenade", "Health",
                     "Hijack", "Logs", "Settings", "Shield", "Simulation", "TakeHealthStation", "Theater", "Viewer"]
