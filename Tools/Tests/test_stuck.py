"""
test_stuck.py
The rule that cuts a round whose agents are all stuck (Agent/artemis/env/stuck.py, DA0497).
"""
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, "Agent", "artemis", "env"))

from stuck import StuckWatch  # noqa: E402


def Run(watch, seconds, place, start=0, step=5):
    """Feeds decisions every step ticks. place(second) -> positions. return: the game second of the first True, or None."""
    for tick in range(start, start + int(seconds * 60) + 1, step):
        if watch.update(tick, place((tick - start) / 60.0)):
            return (tick - start) / 60.0
    return None


def test_two_agents_that_jitter_against_a_wall_are_stuck_after_the_time():
    jitter = lambda s: {1: (10.0 + (s * 7 % 1.0), 5.0, 0.0), 2: (0.0, s * 3 % 1.0, 0.0)}
    assert Run(StuckWatch(30, 3.0), 60, jitter) == 30.0


def test_one_agent_that_moves_keeps_the_round_alive():
    assert Run(StuckWatch(30, 3.0), 120, lambda s: {1: (0.0, 0.0), 2: (s * 0.2, 0.0)}) is None


def test_the_time_counts_from_the_last_place_left():
    # It walks 10 s at 1 wu/s and stops: 3 wu before the stop is already outside the box, so it is stuck a little before 10 + 30.
    found = Run(StuckWatch(30, 3.0), 60, lambda s: {1: (min(s, 10.0), 0.0)})
    assert 37.0 <= found <= 38.0


def test_a_dead_agent_is_not_stuck_and_starts_again():
    watch = StuckWatch(30, 3.0)
    assert Run(watch, 60, lambda s: {1: (0.0, 0.0), 2: None if 20 <= s < 22 else (5.0, 5.0)}) >= 52.0


def test_off_and_no_agents_never_cut():
    assert Run(StuckWatch(0, 3.0), 60, lambda s: {1: (0.0, 0.0)}) is None
    assert Run(StuckWatch(30, 3.0), 60, lambda s: {}) is None


def test_a_reset_or_an_earlier_tick_forgets_the_history():
    watch = StuckWatch(30, 3.0)
    still = lambda s: {1: (0.0, 0.0)}
    assert Run(watch, 25, still) is None
    watch.reset()
    assert Run(watch, 25, still, start=1500) is None
    assert Run(watch, 60, still, start=100) == 30.0
