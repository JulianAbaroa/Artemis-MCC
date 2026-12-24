"""
test_clip.py
Tests of Tools/clip.py: the image it writes, the contacts it says and the seat it raises. The drawing and the contacts
themselves are of the C++ (AnimationContactTests).
"""
import json
import os
import struct
import sys
import zlib

import numpy
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import clip  # noqa: E402


def make_drawing(count, views=len(clip.VIEWS), size=clip.PANEL):
    pose = {"frames": [{"time": index / clip.FPS, "nodes": [], "contacts": []} for index in range(count)], "loop": False, "duration": count / clip.FPS}
    images = numpy.zeros((count, views, size[1], size[0], 3), numpy.uint8)
    for index in range(count):
        for view in range(views):
            images[index, view] = 10 * index + view + 100
    return pose, images


def test_the_image_has_a_column_per_moment_a_row_per_view_and_can_be_read(tmp_path):
    sheet = clip.Sheet(*make_drawing(4))
    width, height = clip.PANEL
    assert sheet.shape == (height * len(clip.VIEWS), width * 4, 3)
    assert (sheet[-1, -1] == 130 + len(clip.VIEWS) - 1).all() and (sheet[height - 1, 0] == 100).all()
    path = tmp_path / "sheet.png"
    clip.WritePng(path, sheet)
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    assert struct.unpack(">II", data[16:24]) == (sheet.shape[1], sheet.shape[0])
    start = data.index(b"IDAT")
    length = struct.unpack(">I", data[start - 4:start])[0]
    assert len(zlib.decompress(data[start + 4:start + 4 + length])) == sheet.shape[0] * (sheet.shape[1] * 3 + 1)


def test_a_contact_is_said_once_per_stretch_of_time_with_its_deepest_moment():
    def frame(time, **depths):
        return {"time": time, "contacts": [{"first": "head", "second": part, "depth": depth} for part, depth in depths.items()]}

    frames = [frame(0.0, chest=0.001), frame(0.1, chest=0.004), frame(0.2, chest=0.009, hips=0.005), frame(0.3, chest=0.006), frame(0.4), frame(0.5, chest=0.004)]
    assert clip.Spans(frames, 0.0033) == [(0.1, 0.3, ("head", "chest"), 0.009, 0.2), (0.2, 0.2, ("head", "hips"), 0.005, 0.2), (0.5, 0.5, ("head", "chest"), 0.004, 0.5)]
    assert clip.Spans(frames, 0.01) == []


def seated_clip(turns, hips=(0, 0, -0.1)):
    bones = ",\n".join(f'        "{bone}": {{ "keys": [ {{ "t": 0, "r": {list(turn)} }} ] }}' for bone, turn in turns.items())
    return ('{\n    "description": "On a stool 0.20 world units high.",\n    "bones": {\n' + bones +
            '\n    },\n    "hips": { "keys": [ { "t": 0, "p": ' + str(list(hips)) + ' } ] }\n}')


def test_a_higher_seat_leaves_the_feet_at_their_height_and_flat():
    turns = {"b_pelvis": (-4, -18, 0)}
    for side, way in (("l", 1), ("r", -1)):
        turns |= {f"b_{side}_thigh": (6 * way, -44, -4 * way), f"b_{side}_calf": (-3 * way, 23, 3), f"b_{side}_foot": (7, 14, 4 * way)}
    thigh, calf = numpy.array([0, 0, -0.16]), numpy.array([-0.01, 0, -0.16])

    def leg(text, side):
        clip_read = json.loads(text)
        turn = lambda bone: clip.Turn(clip_read["bones"][bone]["keys"][0]["r"])  # noqa: E731
        upper = turn("b_pelvis") @ turn(f"b_{side}_thigh")
        lower = upper @ turn(f"b_{side}_calf")
        hip = numpy.array(clip_read["hips"]["keys"][0]["p"])
        return hip, hip + upper @ thigh + lower @ calf, lower @ turn(f"b_{side}_foot")

    text = seated_clip(turns)
    places = {f"b_{side}_{part}": leg(text, side)[index] for side in "lr" for part, index in (("thigh", 0), ("foot", 1))}
    for by in (0.03, -0.03):
        raised = clip.RaiseSeat(text, places, by)
        assert f"{0.2 + by:.2f} world units high" in raised
        for side in "lr":
            hip, ankle, foot = leg(raised, side)
            assert hip[2] == pytest.approx(-0.1 + by)
            assert ankle[2] == pytest.approx(places[f"b_{side}_foot"][2], abs=2e-4)
            assert foot == pytest.approx(leg(text, side)[2], abs=1e-3)

    with pytest.raises(ValueError):
        clip.RaiseSeat(text, places, 0.5)
