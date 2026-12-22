"""
test_jump_probe.py
Tests of the pure part of Agent/scripts/jump_probe.py (JMP.1): the jumps of a series of readings (several jumps, a floor with noise, a jump cut
by the end of the series, a landing on another surface), the statistics, the eye heights, the g estimate, the table and the line of DA0395.
"""
import os
import sys

import pytest

from conftest import Repo

sys.path.insert(0, os.path.join(Repo(), "Agent", "scripts"))
import jump_probe as jp  # noqa: E402

G = 4.17          # wu/s^2 at 100%
STEP = 2          # game ticks per decision


def Flight(height, floor=0.0, tick=0, eye=0.6, noise=0.0, crouch=0.0):
    """Readings of one jump of `height` over `floor`: 3 grounded, the flight (symmetric parabola sampled every STEP ticks), 2 grounded."""
    t_flight = 2.0 * (2.0 * height / G) ** 0.5
    out, t = [], tick
    for k in range(3):
        out.append(jp.Reading(t, floor + noise * (-1) ** k, floor + eye, True, crouch))
        t += STEP
    start, n = t, 0
    while True:
        seconds = (t - start + STEP) / jp.TICKS_PER_SECOND
        if seconds >= t_flight:
            break
        z = floor + 4.0 * height * (seconds / t_flight) * (1.0 - seconds / t_flight)
        out.append(jp.Reading(t, z, z + eye, False, crouch))
        t += STEP
    for k in range(2):
        out.append(jp.Reading(t, floor, floor + eye, True, crouch))
        t += STEP
    return out


def test_one_jump_height_floor_and_eye():
    (jump,) = jp.JumpsOf(Flight(0.95, floor=20.3))
    assert jump.valid and jump.floor == pytest.approx(20.3) and jump.height == pytest.approx(0.95, abs=0.01)
    assert jump.eye_apex == pytest.approx(0.95 + 0.6, abs=0.01)


def test_apex_error_of_the_sampling_is_below_a_millimeter_at_two_ticks():
    heights = [j.height for j in jp.JumpsOf(Flight(1.2))]
    assert abs(heights[0] - 1.2) < 0.002


def test_several_jumps_in_one_series_with_different_floors_of_each():
    series = Flight(0.9, floor=5.0) + Flight(0.5, floor=5.0, tick=1000) + Flight(1.4, floor=5.0, tick=2000)
    jumps = jp.JumpsOf(series)
    assert [round(j.height, 1) for j in jumps] == [0.9, 0.5, 1.4] and all(j.valid for j in jumps)
    stats = jp.Stats(j.height for j in jumps)
    assert stats[0] == 3 and stats[2] == pytest.approx(0.5, abs=0.01) and stats[3] == pytest.approx(1.4, abs=0.01)
    assert stats[1] == pytest.approx((0.9 + 0.5 + 1.4) / 3, abs=0.01)


def test_floor_with_noise_uses_the_median_of_the_grounded_frames():
    series = Flight(1.0, floor=10.0, noise=0.01)
    series[0].feet = 10.5            # an outlier in the oldest of the three grounded frames before the take-off: the median ignores it
    (jump,) = jp.JumpsOf(series)
    assert jump.floor == pytest.approx(10.0, abs=0.011) and jump.height == pytest.approx(1.0, abs=0.02)


def test_jump_cut_at_the_end_of_the_series_is_not_valid():
    series = Flight(1.0)
    cut = series[:series.index(next(r for r in series if not r.grounded)) + 4]    # ends 4 frames after the take-off, in the air
    (jump,) = jp.JumpsOf(cut)
    assert not jump.complete and not jump.valid and "cut" in jump.note
    assert jp.Stats(j.height for j in jp.JumpsOf(cut) if j.valid) is None
    full = jp.JumpsOf(series + cut[3:])
    assert [j.valid for j in full] == [True, False]


def test_landing_on_another_surface_is_not_valid():
    series = Flight(1.0)
    for r in series[-2:]:
        r.feet += 0.8                # lands on a ledge 0.8 above the floor
    (jump,) = jp.JumpsOf(series)
    assert jump.complete and not jump.valid


def test_series_that_starts_in_the_air_or_never_jumps_gives_nothing():
    flat = [jp.Reading(t, 3.0, 3.6, True) for t in range(0, 20, 2)]
    assert jp.JumpsOf(flat) == [] and jp.JumpsOf([]) == []
    assert [j.valid for j in jp.JumpsOf([jp.Reading(0, 1.0, 1.6, False)] + Flight(0.7))] == [True]


def test_gravity_estimate_of_a_symmetric_flight():
    (jump,) = jp.JumpsOf(Flight(1.0))
    assert jump.gravity == pytest.approx(G, rel=0.08)


def test_eye_heights_standing_and_crouched():
    series = Flight(0.5, eye=0.62) + [jp.Reading(900 + 2 * k, 0.0, 0.42, True, 1.0) for k in range(4)]
    stand, crouched = jp.EyeHeights(series)
    assert stand == pytest.approx(0.62) and crouched == pytest.approx(0.42)
    assert jp.EyeHeights([]) == (None, None)


def test_table_has_a_row_per_traits_and_a_column_per_type():
    rows = [("grav 3 (100%) jump 100%", {"stand": jp.JumpsOf(Flight(0.95)), "crouch_air": jp.JumpsOf(Flight(0.9))}),
            ("grav 2 (75%) jump 150%", {"stand": jp.JumpsOf(Flight(1.8))})]
    table = jp.Table(rows)
    assert "stand" in table[0] and "crouch_air" in table[0] and "crouch_first" not in table[0]
    assert "0.950" in table[2] and "0.900" in table[2] and "1.800" in table[3]
    assert table[3].count("-") >= 1          # no crouch_air for the second row


def test_compare_with_the_d395_probes():
    above = jp.CompareDA0395(0.78, 0.7, 0.62, 0.42)
    assert "0.120 ABOVE" in above and "crouch probe 0.50" in above and "max jump crouching 0.700" in above
    assert "below the jump" in jp.CompareDA0395(1.2, None)
    assert "no valid jumps" in jp.CompareDA0395(None, None)


def test_traits_parsing_and_label():
    assert jp.ParseTraits("2:100, 3:150,0:-1") == [(2, 100), (3, 150), (0, -1)]
    with pytest.raises(ValueError):
        jp.ParseTraits("x")
    assert jp.TraitsLabel(2, 100) == "grav 2 (75%) jump 100%" and jp.TraitsLabel(0, -1) == "grav 0 jump unch."
