"""
test_path_field.py
The walking distance of a training map (Agent/artemis/training/path_field.py): what blocks, the way around a wall, a body pressed against a wall
(each side keeps its own distance), the stands, and the .npz round trip. Pure: no game, no Windows.
"""
import math
import os
import sys

import numpy as np
import pytest

from tdump_writer import Repo

sys.path.insert(0, os.path.join(Repo(), "Agent"))
from artemis.training import path_field  # noqa: E402

R, A = (7.5, 2.5), (2.5, 7.5)


def Wall(center, angle, length, thickness=0.2):
    """Corners of a wall of that length along the angle (degrees), centered at center."""
    u = (math.cos(math.radians(angle)), math.sin(math.radians(angle)))
    n = (-u[1], u[0])
    h, t = length / 2, thickness / 2
    return [(center[0] + a * h * u[0] + b * t * n[0], center[1] + a * h * u[1] + b * t * n[1]) for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]


def test_an_open_map_walks_almost_straight():
    field = path_field.build([], (0, 0), (10, 10), [R, A])
    walked = field.distance(1, [R])[0]
    assert math.dist(R, A) - 1e-3 <= walked <= math.dist(R, A) * 1.1


def test_a_wall_across_the_line_makes_the_way_around_it():
    field = path_field.build([Wall((5, 5), 45, 5.0)], (0, 0), (10, 10), [R, A])
    walked = field.distance(1, [R])[0]
    # Around an end of the wall: R -> (6.8, 6.8) grown by the radius -> A, not the straight 7.07.
    assert walked > math.dist(R, A) * 1.25
    assert not field.free.all() and field.free[int(R[1] / field.cell), int(R[0] / field.cell)]


@pytest.mark.parametrize("gap", [0.15, 0.25, 0.4])
def test_a_body_against_the_wall_keeps_the_distance_of_its_own_side(gap):
    field = path_field.build([Wall((5, 5), 45, 5.0)], (0, 0), (10, 10), [R, A])
    c = math.cos(math.radians(45))
    near_r, near_a = (5 + gap * c, 5 - gap * c), (5 - gap * c, 5 + gap * c)
    to_a = field.distance(1, [near_r, near_a])
    # The side of R has to go around the wall; the side of A is right there.
    assert to_a[0] > to_a[1] + 3.0


def test_a_target_closed_in_by_walls_still_gives_finite_distances():
    box = [Wall((5, 3), 0, 4.0), Wall((5, 7), 0, 4.0), Wall((3, 5), 90, 4.0), Wall((7, 5), 90, 4.0)]
    field = path_field.build(box, (0, 0), (10, 10), [(5, 5), (1, 1)])
    assert np.isfinite(field.fields).all()


def test_stand_of_matches_a_stand_within_reach_only():
    field = path_field.build([], (0, 0), (10, 10), [R, A])
    assert field.stand_of((7.0, 2.9, 0.4)) == 0 and field.stand_of(A) == 1
    assert field.stand_of((5, 5)) is None


def test_points_outside_the_grid_are_clamped():
    field = path_field.build([], (0, 0), (10, 10), [R, A])
    assert np.isfinite(field.distance(0, [(-3, -3), (14, 2)])).all()


def test_save_and_load_round_trip(tmp_path):
    field = path_field.build([Wall((5, 5), 45, 5.0)], (0, 0), (10, 10), [R, A])
    path_field.save(field, path_field.path_of("Map Test", str(tmp_path)))
    loaded = path_field.load("Map Test", str(tmp_path))
    assert loaded.cell == field.cell and (loaded.free == field.free).all()
    np.testing.assert_allclose(loaded.stands, field.stands)
    points = [R, (4.0, 6.0), (5.2, 4.8)]
    np.testing.assert_allclose(loaded.distance(1, points), field.distance(1, points), atol=0.05)
    assert path_field.load("Map None", str(tmp_path)) is None


def test_the_fields_of_the_training_maps_load():
    folder = os.path.join(Repo(), "Data", "Training", "PathFields")
    if not os.path.isdir(folder):
        pytest.skip("no path fields in this checkout")
    for name in sorted(os.listdir(folder)):
        field = path_field.load(name[:-4], folder)
        assert field.fields.shape[0] == 2 and np.isfinite(field.fields).all(), name
        # Both stands reach each other, and never shorter than the straight line.
        straight = float(np.hypot(*(field.stands[0] - field.stands[1])))
        assert field.distance(1, field.stands[:1])[0] >= straight - 0.3, name
