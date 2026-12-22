"""
stuck.py
When a round is worth nothing more to learn from: every agent has stayed inside a small box for a while (DA0497). In the night e0c2_noche the
agents that failed C1, C2, C6 and C7 spent 73-91 % of the round pressed against a wall, and those rounds, played to the 300 s cap, were 73 % of
the night. Pure: the environment gives it the tick and the positions and cuts the round when it says so.
"""
import math
from collections import deque

# Game ticks between two kept positions (3 per game second).
SAMPLE_TICKS = 20
TICKS_PER_SECOND = 60


class StuckWatch:
    """The positions of the last `seconds` of game time of each agent. seconds 0 = off (update is always False)."""

    def __init__(self, seconds, radius):
        """radius: world units, the diagonal of the box (x, y) an agent has to leave within `seconds` not to count as stuck."""
        self.seconds, self.radius = float(seconds), float(radius)
        self._size = int(round(self.seconds * TICKS_PER_SECOND / SAMPLE_TICKS)) + 1
        self.reset()

    def reset(self):
        self._history = {}
        self._last_tick = None

    def update(self, tick, positions):
        """tick: GameTick. positions: {agent: (x, y[, z]) world, or None without a body}. return: whether EVERY agent is stuck. One that moves
        keeps the round alive for all; one without a body starts again when it respawns."""
        if self.seconds <= 0:
            return False
        for agent, position in positions.items():
            if position is None:
                self._history.pop(agent, None)
        if self._last_tick is not None and 0 <= tick - self._last_tick < SAMPLE_TICKS:
            return False
        if self._last_tick is not None and tick < self._last_tick:
            self._history = {}
        self._last_tick = tick
        for agent, position in positions.items():
            if position is not None:
                self._history.setdefault(agent, deque(maxlen=self._size)).append((float(position[0]), float(position[1])))
        return bool(positions) and all(self._is_stuck(agent) for agent in positions)

    def _is_stuck(self, agent):
        history = self._history.get(agent, ())
        if len(history) < self._size:
            return False
        xs, ys = zip(*history)
        return math.hypot(max(xs) - min(xs), max(ys) - min(ys)) < self.radius
