"""The drawings of Tools/forge_trace.py, with maps of materials and a box made by hand."""
import json, os, sys

import pytest

np = pytest.importorskip("numpy")
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import forge_sheets, forge_trace

NOTHING = np.zeros((0, 2))
DARK, LIGHT, ACCENT = (forge_trace.ROLES[r] for r in ("dark", "light", "accent"))


def area(points):
    return sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(points, points[1:] + points[:1])) / 2


def write_box(folder, top, size=(1.0, 1.0, 0.5)):
    """A box of a dark material. Its top is made of rectangles: param top: [(material, x0, y0, x1, y1)], from -1 to 1."""
    vertices, triangles = [], []

    def quad(corners, material):
        first = len(vertices)
        vertices.extend([*c, 0, 0] for c in corners)
        triangles.extend([[first, first + 2, first + 1, material], [first, first + 3, first + 2, material]])

    for name, normal in forge_sheets.AXES.items():
        right, down = forge_sheets.basis(normal)
        for material, x0, y0, x1, y1 in top if name == "top" else [(0, -1, -1, 1, 1)]:
            quad([(np.array(normal) + right * u + down * v) * size for u, v in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))], material)
    materials = [{"shader": f"a\\{s}", "constants": [], "textures": []} for s in ("body", "glass", "plate", "seam")]
    data = {"tag": "test\\box", "model": "m", "map": "x.map", "materials": materials, "meshes": [{"region": "r", "permutation": "p", "vertices": vertices, "triangles": triangles}]}
    (folder / "box.json").write_text(json.dumps(data))
    return data


ROLES = {"shaders": {"body": "dark", "glass": "accent", "plate": "panel", "seam": "light"}, "faces": {}, "extra": {}}


def test_components_split_what_only_touches_by_a_corner():
    pieces, names = forge_trace.components(np.array([[1, 0, 0], [0, 1, 1], [0, 0, 1]]))
    assert len(names) == 4 and pieces[0, 0] != pieces[1, 1] and pieces[1, 1] == pieces[2, 2] and pieces[1, 0] == pieces[2, 1]
    assert [names[pieces[0, 0]], names[pieces[0, 1]]] == [1, 0]


def test_clean_gives_a_thin_line_to_its_neighbour_and_keeps_a_piece():
    labels = np.zeros((200, 200), int)
    labels[:, 100:103] = LIGHT
    labels[20:80, 20:80] = ACCENT
    out = forge_trace.clean(labels)
    assert (out[20:80, 20:80] == ACCENT).all() and (out[:, 100:103] == DARK).all()


def test_outlines_cover_everything_once():
    labels = np.zeros((120, 200), int)
    labels[:, 120:] = LIGHT
    labels[30:90, 20:80] = ACCENT
    shapes = {label: (outline, holes) for label, outline, holes in forge_trace.outlines(labels, NOTHING)}
    assert set(shapes) == {DARK, LIGHT, ACCENT}
    assert sorted(shapes[ACCENT][0]) == [(20, 30), (20, 90), (80, 30), (80, 90)]
    assert [sorted(h) for h in shapes[DARK][1]] == [sorted(shapes[ACCENT][0])]
    total = sum(abs(area(outline)) - sum(abs(area(h)) for h in holes) for outline, holes in shapes.values())
    assert total == pytest.approx(120 * 200)


def test_a_corner_goes_to_the_vertex_of_the_model():
    labels = np.zeros((100, 100), int)
    labels[:, 50:] = LIGHT
    shapes = forge_trace.outlines(labels, np.array([[51.5, 0], [51.5, 100.0]]))
    assert {x for _, outline, _ in shapes for x, _ in outline} == {0, 51.5, 100}


def test_align_keeps_the_ends():
    assert forge_trace.align([0, 1, 50, 51, 99, 100], 2) == {0: 0, 1: 0, 50: 50.5, 51: 50.5, 99: 100, 100: 100}


def test_a_box_gives_its_drawing(tmp_path):
    top = [(0, -1, -1, 1, -0.6), (1, -1, -0.6, 1, 0.6), (0, -1, 0.6, 1, 1)]
    block, _ = forge_trace.trace(write_box(tmp_path, top), "box", ROLES)
    assert block["box"] == [[-1, -1, -0.5], [1, 1, 0.5]] and len(block["faces"]) == 6
    drawing = {side: shapes for side, _, shapes in block["faces"]}
    assert [s["color"] for s in drawing["top"]] == ["dark", "accent"]
    assert np.allclose(sorted(drawing["top"][1]["points"]), [[0, 20], [0, 80], [100, 20], [100, 80]], atol=0.3)
    assert drawing["front"] == [{"color": "dark", "points": [[0, 0], [100, 0], [100, 100], [0, 100]]}]


def test_a_panel_is_light_and_darkens_the_light_piece_that_touches_it(tmp_path):
    top = [(2, -1, -1, 0, 1), (3, 0, -1, 0.4, 1), (0, 0.4, -1, 0.7, 1), (3, 0.7, -1, 1, 1)]
    _, maps = forge_trace.trace(write_box(tmp_path, top), "box", ROLES)
    row = maps["top"][maps["top"].shape[0] // 2]
    assert [row[int(len(row) * x)] for x in (0.25, 0.6, 0.77, 0.92)] == [LIGHT, DARK, DARK, LIGHT]


def test_the_pieces_of_a_narrow_side_keep_away_from_its_long_border(tmp_path):
    """Two pieces that reach the long border make a continuous line between blocks side by side."""
    labels = np.zeros((40, 400), int)
    labels[:, 100:300] = LIGHT
    drawing = forge_trace.drawing_of(labels, NOTHING, (2.0, 0.2))
    ys = [y for _, y in drawing[1]["points"]]
    assert (min(ys), max(ys)) == (18, 82)
    assert forge_trace.drawing_of(labels, NOTHING, (2.0, 0.5))[1]["points"][0][1] in (0, 100)


def test_an_unknown_material_stops_and_is_named(tmp_path):
    data = write_box(tmp_path, [(0, -1, -1, 1, 1)])
    with pytest.raises(SystemExit, match="box.*no role.*body"):
        forge_trace.trace(data, "box", {**ROLES, "shaders": {}})


def test_equal_sides_share_the_drawing(tmp_path, capsys):
    write_box(tmp_path, [(0, -1, -1, 0, 1), (1, 0, -1, 1, 1)])
    catalog = tmp_path / "catalog"
    catalog.mkdir()
    (catalog / "roles.json").write_text(json.dumps(ROLES))
    assert forge_trace.main([str(tmp_path), str(catalog)]) == 0
    assert sorted(f.name for f in (catalog / "faces").iterdir()) == ["box.bottom.json", "box.top.json"]
    assert len(json.loads((catalog / "blocks" / "box.json").read_text())["faces"]) == 6
