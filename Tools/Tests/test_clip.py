"""
test_clip.py
Tests of Tools/clip.py: the bones it joins, the sides of each view and the image it writes. The poses come from the C++ (AnimationPlayerTests), here one is made by hand.
"""
import os
import struct
import sys
import zlib

import numpy

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import clip  # noqa: E402


def make_pose(count=3, loop=True):
    names = ["b_pedestal", "b_pelvis", "b_spine1", "b_head", "b_l_upperarm", "b_l_upperarm_fixup", "b_l_forearm", "b_r_upperarm"]
    parents = [-1, 0, 1, 2, 2, 4, 5, 2]
    nodes = [[0, 0, 0], [0, 0, 0.38], [0, 0, 0.5], [0, 0, 0.6], [0, 0.08, 0.54], [0, 0.1, 0.5], [0, 0.13, 0.45], [0, -0.08, 0.54]]
    frame = {"nodes": nodes, "look": [1, 0, 0]}
    return {"names": names, "parents": parents, "deform": [1, 2, 3, 4, 6, 7], "rest": frame, "frames": [frame] * count, "loop": loop, "duration": count / clip.FPS}


def test_a_bone_comes_from_the_nearest_node_a_clip_moves():
    bones = dict(clip.Bones(make_pose()))
    assert bones == {2: 1, 4: 2, 6: 4, 7: 2}


def test_the_left_of_the_body_is_on_the_right_from_the_front_and_forward_is_down_from_above():
    assert clip.Project((0, 1, 0), "front")[0] > 0
    assert clip.Project((1, 0, 0), "side")[0] > 0
    assert clip.Project((1, 0, 0), "top")[1] < 0


def test_each_side_has_its_color():
    pose = make_pose()
    panel = clip.Panel(clip.Follow(pose)[0], pose, clip.Bones(pose), "front", clip.PANEL)
    left, right = numpy.split(panel, 2, axis=1)
    assert (right == numpy.array(clip.LEFT)).all(axis=2).any() and not (left == numpy.array(clip.LEFT)).all(axis=2).any()
    assert (left == numpy.array(clip.RIGHT)).all(axis=2).any()


def test_the_image_has_a_column_per_moment_and_can_be_read(tmp_path):
    sheet = clip.Sheet(make_pose(count=30), 4)
    assert sheet.shape == (clip.PANEL[1] * len(clip.VIEWS), clip.PANEL[0] * 4, 3)
    path = tmp_path / "sheet.png"
    clip.WritePng(path, sheet)
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    assert struct.unpack(">II", data[16:24]) == (sheet.shape[1], sheet.shape[0])
    start = data.index(b"IDAT")
    length = struct.unpack(">I", data[start - 4:start])[0]
    assert len(zlib.decompress(data[start + 4:start + 4 + length])) == sheet.shape[0] * (sheet.shape[1] * 3 + 1)


def test_the_last_moment_of_a_clip_without_loop_is_its_end():
    assert clip.Sheet(make_pose(count=2, loop=False), 8).shape[1] == clip.PANEL[0] * 2


def test_the_camera_follows_a_clip_that_travels_and_not_one_that_sways():
    pose = make_pose()
    for travel, seen in ((0.05, 0.05), (0.6, 0.0)):
        nodes = [[x + travel, y, z] for x, y, z in pose["rest"]["nodes"]]
        moved = clip.Follow(dict(pose, frames=[pose["rest"], dict(pose["rest"], nodes=nodes)]))
        assert abs(moved[1][0]["nodes"][1][0] - seen) < 1e-9
        assert abs(moved[1][1][0] - (travel - seen)) < 1e-9


def test_a_hand_near_is_drawn_alone_and_stays_in_the_middle():
    names = ["b_pelvis", "b_r_forearm", "b_r_hand", "b_r_index1", "b_r_index2", "b_head"]
    first = {"nodes": [[0, 0, 0.4], [0, -0.1, 0.5], [0.1, -0.1, 0.5], [0.14, -0.1, 0.5], [0.16, -0.1, 0.5], [0, 0, 0.6]], "look": [1, 0, 0]}
    second = dict(first, nodes=[[x + 0.3, y, z] for x, y, z in first["nodes"]])
    pose = {"names": names, "parents": [-1, 0, 1, 2, 3, 0], "deform": [0, 1, 2, 3, 4, 5], "rest": first, "frames": [first, second], "loop": True, "duration": 2 / clip.FPS}
    frames, bones = clip.Near(pose, "right")
    assert sorted(bones) == [(2, 1), (3, 2), (4, 3)]
    for frame, gone in frames:
        numpy.testing.assert_allclose(frame["nodes"][2], (0, 0, clip.MIDDLE_HEIGHT), atol=1e-9)
        assert not gone.any()
