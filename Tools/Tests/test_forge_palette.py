"""The colors of Tools/forge_palette.py, with materials made by hand."""
import json, os, sys

import pytest

np = pytest.importorskip("numpy")
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import forge_palette, forge_sheets
from forge_palette import to_hex, to_linear, to_oklab


def lab_of(color):
    return to_oklab(to_linear([int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)]))


def material(shader, constants=(), file=None, error=None):
    texture = {"bitmap": f"t\\{file}", "index": 0, "width": 8, "height": 8, "format": 14, "transform": None, **({"error": error} if error else {"file": f"{file}.rgba"})}
    return {"shader": f"s\\{shader}", "constants": [list(c) for c in constants], "textures": [texture]}


def write_block(folder, name, materials):
    """A box with one material for each of its sides, in turn."""
    vertices, triangles = [], []
    for i, normal in enumerate(forge_sheets.AXES.values()):
        right, down = forge_sheets.basis(normal)
        first = len(vertices)
        vertices.extend([*((np.array(normal) + right * u + down * v) * 0.5), 0, 0] for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1)))
        triangles.extend([[first, first + 2, first + 1, i % len(materials)], [first, first + 3, first + 2, i % len(materials)]])
    (folder / f"{name}.json").write_text(json.dumps({"tag": name, "model": "m", "map": "x.map", "materials": materials,
                                                     "meshes": [{"region": "r", "permutation": "p", "vertices": vertices, "triangles": triangles}]}))


@pytest.fixture
def folders(tmp_path):
    dump, catalog = tmp_path / "dump", tmp_path / "catalog"
    dump.mkdir(), catalog.mkdir()
    for name, value in (("grey", 120), ("other", 120)):
        np.full((8, 8, 4), value, np.uint8).tofile(dump / f"{name}.rgba")
    (catalog / "roles.json").write_text(json.dumps({"shaders": {"glass": "accent"}, "faces": {}, "extra": {}}))
    (catalog / "palette.json").write_text(json.dumps({"colors": {"dark": "#48535e", "light": "#7d8993", "accent": "#6ea3c9"}}))
    return dump, catalog


NO_TINT, DARK_TINT, LIGHT_TINT = [[1, 1, 0, 0]] * 3, [[1, 1, 0, 0]] * 2 + [[0.2, 0.2, 0.2, 1]], [[1, 1, 0, 0]] * 2 + [[0.9, 0.9, 0.9, 1]]
GLASS = [[1, 1, 0, 0]] * 7 + [[0.5, 0.7, 1, 1]]


def test_oklab_and_back():
    for color in ("#000000", "#48535e", "#6ea3c9", "#ffffff"):
        assert to_hex(lab_of(color)) == color


def test_the_scale_of_a_texture_is_not_a_tint():
    assert forge_palette.tint_of({"constants": NO_TINT})[1] is False
    assert forge_palette.tint_of({"constants": []})[1] is False
    tint, known = forge_palette.tint_of({"constants": DARK_TINT})
    assert known and tint.tolist() == [0.2, 0.2, 0.2]


def test_two_groups_split_at_the_jump():
    dark, light = forge_palette.two_groups([np.full(3, v) for v in (0.5, 0.05, 0.06, 0.45)], [1, 1, 1, 1])
    assert dark[0] == pytest.approx(0.055) and light[0] == pytest.approx(0.475)


@pytest.mark.parametrize("dark, light", [(0.0, 0.0), (1.0, 1.0), (0.01, 0.9), (0.2, 0.21)])
def test_any_pair_comes_out_inside_the_style(dark, light):
    out = forge_palette.style(np.full(3, dark), np.full(3, light), np.array([1.0, 0.0, 0.0]), 1)
    low, high, accent = (lab_of(out[r]) for r in ("dark", "light", "accent"))
    assert high[0] - low[0] >= forge_palette.MIN_CONTRAST - 0.01
    for role, lab in (("dark", low), ("light", high), ("accent", accent)):
        assert forge_palette.LIMITS[role][0] - 0.01 <= lab[0] <= forge_palette.LIMITS[role][1] + 0.01
    assert forge_palette.ACCENT_CHROMA[0] - 0.01 <= np.hypot(accent[1], accent[2]) <= forge_palette.ACCENT_CHROMA[1] + 0.01


def test_families_share_the_colors_and_no_accent_is_invented(folders, capsys):
    dump, catalog = folders
    plain = [material("a", DARK_TINT, "grey"), material("b", LIGHT_TINT, "grey")]
    write_block(dump, "one", plain)
    write_block(dump, "two", plain[::-1])
    write_block(dump, "three", [*plain, material("glass", GLASS, "other")])
    assert forge_palette.main([str(dump), str(catalog)]) == 0
    out = json.loads((catalog / "palette_auto.json").read_text())
    assert out["one"] == out["two"] and out["one"]["family"] != out["three"]["family"]
    assert "accent" not in out["one"] and lab_of(out["three"]["accent"])[2] < -0.05
    assert lab_of(out["one"]["dark"])[0] < lab_of(out["one"]["light"])[0]


def test_what_could_not_be_applied_is_told(folders, capsys):
    dump, catalog = folders
    write_block(dump, "one", [material("a", NO_TINT, "grey"), material("b", LIGHT_TINT, error="format 0x27 is not supported")])
    assert forge_palette.main([str(dump), str(catalog)]) == 0
    text = capsys.readouterr().out
    assert "one: a has no tint" in text and "one: b has no color (format 0x27 is not supported)" in text
