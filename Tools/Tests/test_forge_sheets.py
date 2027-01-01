"""The sheets of Tools/forge_sheets.py with a box made by hand: each side has its own texture, with a red first corner and a green second one."""
import json, os, sys

import pytest

np = pytest.importorskip("numpy")
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import forge_sheets

HALF = (1.0, 0.75, 0.25)


def texture():
    """Grey, red at the top left and green at the top right."""
    image = np.full((64, 64, 4), 90, np.uint8)
    image[:16, :16] = (255, 0, 0, 255)
    image[:16, 48:] = (0, 255, 0, 255)
    return image


def write_dump(folder, error=False):
    vertices, triangles = [], []
    for normal in forge_sheets.AXES.values():
        right, down = forge_sheets.basis(normal)
        across, along = abs(right @ HALF), abs(down @ HALF)
        middle, first = np.array(normal) * HALF, len(vertices)
        for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)):
            vertices.append([*(middle + right * across * (2 * u - 1) + down * along * (2 * v - 1)), u, v])
        triangles += [[first, first + 2, first + 1, 0], [first, first + 3, first + 2, 0]]
    slot = {"bitmap": "b", "index": 0, "width": 64, "height": 64, "format": 14, "transform": None}
    slot.update({"error": "format 0x27 is not supported"} if error else {"file": "b.rgba"})
    texture().tofile(folder / "b.rgba")
    data = {"tag": "test\\box", "model": "m", "map": "x.map", "materials": [{"shader": "s", "constants": [], "textures": [slot]}],
            "meshes": [{"region": "r", "permutation": "p", "vertices": vertices, "triangles": triangles}]}
    (folder / "box.json").write_text(json.dumps(data))
    return data


def test_basis_is_the_one_of_the_catalog():
    for normal in [*forge_sheets.AXES.values(), (0.6, 0.0, 0.8)]:
        right, down = forge_sheets.basis(normal)
        assert np.allclose(np.cross(down, right), normal)
    right, down = forge_sheets.basis((0, 0, 1))
    assert np.allclose(right, (1, 0, 0)) and np.allclose(down, (0, -1, 0))


def test_every_side_is_drawn_to_scale_and_not_mirrored(tmp_path):
    data = write_dump(tmp_path)
    mesh = forge_sheets.load_mesh(data)
    textures, notes = forge_sheets.load_textures(data, tmp_path, 0, True)
    assert not notes
    directions = forge_sheets.sides(mesh[3], mesh[4])
    assert set(directions) == set(forge_sheets.AXES)
    for normal in directions.values():
        image, (origin, u, v), parts, height = forge_sheets.draw(mesh, normal, textures)
        assert (parts == 0).all() and np.allclose(height, 0)
        assert image.shape[:2] == (round(np.linalg.norm(v) * 200), round(np.linalg.norm(u) * 200))
        assert tuple(image[10, 10]) == (255, 0, 0) and tuple(image[10, -11]) == (0, 255, 0) and tuple(image[-11, 10]) == (90, 90, 90)
        assert np.allclose(np.array(origin) + np.array(u) / 2 + np.array(v) / 2, np.array(normal) * HALF)


def test_sides_that_share_a_drawing_are_grouped(tmp_path):
    write_dump(tmp_path)
    assert forge_sheets.main([str(tmp_path), str(tmp_path / "out")]) == 0
    groups = (tmp_path / "out" / "groups.txt").read_text().splitlines()
    assert len(groups) == 3 and all("(same)" in line for line in groups)
    block = json.loads((tmp_path / "out" / "box.json").read_text())
    assert len(block["faces"]) == 6 and block["box"] == [[-1.0, -0.75, -0.25], [1.0, 0.75, 0.25]]


def test_a_texture_that_cannot_be_read_is_told_and_not_drawn(tmp_path, capsys):
    write_dump(tmp_path, error=True)
    assert forge_sheets.main([str(tmp_path), str(tmp_path / "out")]) == 0
    assert "format 0x27 is not supported" in capsys.readouterr().out
    data = json.loads((tmp_path / "box.json").read_text())
    image = forge_sheets.draw(forge_sheets.load_mesh(data), np.array([0.0, 0.0, 1.0]), {})[0]
    assert (image == forge_sheets.MISSING).all()
