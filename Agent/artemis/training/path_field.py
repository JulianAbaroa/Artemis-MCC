"""
path_field.py
Distance along the walkable floor of a training map (DA0389 second try, 2026-12-21): the potential of the shaping on maps with obstacles. The
straight distance pushes the agent into a wall (C1, C2, C6 never got a capture without shaping, e0c_noche); the distance around the walls
gives a reward at every step that leads around them, and as a potential it keeps the best policy the same (only the speed of learning
changes).

A PathField is a grid over the area of a map (world x, y; the floor is flat, so heights only decide what blocks) with, for each flag stand, the
walking distance from every cell to that stand. Blocked cells (a wall that is neither jumped nor crouched under, grown by the radius of the
body) get the distance of the nearest free cell plus the way out, so an agent pressed against a wall still has a finite potential. Pure:
numpy and the standard library; the geometry comes from Agent/scripts/path_fields.py (Windows, the map variants of the recorded configs),
which writes one .npz per config into Data/Training/PathFields/.
"""
import heapq
import math
import os
from dataclasses import dataclass

import numpy as np

FOLDER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "Data", "Training", "PathFields")
# A target this far (wu) from every stand of the field has no path distance: the caller uses the straight one.
STAND_MATCH = 1.5
_NEIGHBORS = [(dy, dx, math.hypot(dy, dx)) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx]


@dataclass
class PathField:
    """origin: world (x, y) of the corner of cell (0, 0). cell: side in wu. stands: [K, 2] world (x, y). fields: [K, H, W] float32, the
    walking distance from the center of each cell to stand k. free: [H, W] bool, the cells a body can stand in."""
    origin: np.ndarray
    cell: float
    stands: np.ndarray
    fields: np.ndarray
    free: np.ndarray = None

    def stand_of(self, target):
        """Index of the stand within STAND_MATCH of the world point target (x, y[, z]), or None."""
        if len(self.stands) == 0:
            return None
        gaps = np.hypot(self.stands[:, 0] - target[0], self.stands[:, 1] - target[1])
        k = int(np.argmin(gaps))
        return k if gaps[k] <= STAND_MATCH else None

    def distance(self, k, points):
        """Walking distance from each world point [N, 2+] to stand k: the field at the nearest free cell to the point (its own cell when it
        is free; a body against a wall can have its center in a cell the radius blocked, and the nearest free cell is on its side of the
        wall) plus the straight gap from the point to the center of that cell. Points outside the grid are clamped to it."""
        points = np.asarray(points, dtype=np.float64)[:, :2]
        _, height, width = self.fields.shape
        col = np.clip(((points[:, 0] - self.origin[0]) / self.cell).astype(np.int64), 0, width - 1)
        row = np.clip(((points[:, 1] - self.origin[1]) / self.cell).astype(np.int64), 0, height - 1)
        if self.free is not None:
            for i in np.nonzero(~self.free[row, col])[0]:
                row[i], col[i] = self._nearest_free(points[i], row[i], col[i])
        centers = np.stack((self.origin[0] + (col + 0.5) * self.cell, self.origin[1] + (row + 0.5) * self.cell), axis=1)
        return self.fields[k, row, col].astype(np.float64) + np.linalg.norm(points - centers, axis=1)

    def _nearest_free(self, point, row, col, reach=4):
        height, width = self.free.shape
        r0, r1, c0, c1 = max(row - reach, 0), min(row + reach + 1, height), max(col - reach, 0), min(col + reach + 1, width)
        rows, cols = np.nonzero(self.free[r0:r1, c0:c1])
        if len(rows) == 0:
            return row, col
        rows, cols = rows + r0, cols + c0
        gaps = np.hypot(self.origin[0] + (cols + 0.5) * self.cell - point[0], self.origin[1] + (rows + 0.5) * self.cell - point[1])
        j = int(np.argmin(gaps))
        return rows[j], cols[j]


def _inside(px, py, poly):
    """Point in polygon (even-odd), vectorized over the points."""
    result = np.zeros(px.shape, dtype=bool)
    count = len(poly)
    for i in range(count):
        (x1, y1), (x2, y2) = poly[i], poly[(i + 1) % count]
        crosses = (y1 > py) != (y2 > py)
        with np.errstate(divide="ignore", invalid="ignore"):
            at = x1 + (py - y1) * (x2 - x1) / (y2 - y1)
        result ^= crosses & (px < at)
    return result


def _segment_gap(px, py, a, b):
    ax, ay = a
    dx, dy = b[0] - ax, b[1] - ay
    length = dx * dx + dy * dy
    t = np.zeros(px.shape) if length == 0 else np.clip(((px - ax) * dx + (py - ay) * dy) / length, 0.0, 1.0)
    return np.hypot(px - (ax + t * dx), py - (ay + t * dy))


def blocked_cells(blockers, origin, cell, shape, radius):
    """[H, W] bool: the cells whose center is inside a blocker polygon (world (x, y) corners) or within radius of its edges."""
    height, width = shape
    px = origin[0] + (np.arange(width)[None, :] + 0.5) * cell + np.zeros((height, 1))
    py = origin[1] + (np.arange(height)[:, None] + 0.5) * cell + np.zeros((1, width))
    blocked = np.zeros(shape, dtype=bool)
    for poly in blockers:
        blocked |= _inside(px, py, poly)
        for i in range(len(poly)):
            blocked |= _segment_gap(px, py, poly[i], poly[(i + 1) % len(poly)]) < radius
    return blocked


def _dijkstra(costs, seeds, passable, cell, writable=None):
    """costs: [H, W] float64 filled with inf except the seeds already set; grows them through the passable cells (8 neighbors). writable:
    [H, W] bool, the only cells whose cost may change (None = all)."""
    height, width = costs.shape
    heap = [(costs[r, c], r, c) for r, c in seeds]
    heapq.heapify(heap)
    while heap:
        d, r, c = heapq.heappop(heap)
        if d > costs[r, c]:
            continue
        for dy, dx, step in _NEIGHBORS:
            nr, nc = r + dy, c + dx
            if 0 <= nr < height and 0 <= nc < width and passable[nr, nc] and (writable is None or writable[nr, nc]):
                if dy and dx and not (passable[r, nc] and passable[nr, c]):
                    continue  # no corner cutting between two blocked cells
                nd = d + step * cell
                if nd < costs[nr, nc]:
                    costs[nr, nc] = nd
                    heapq.heappush(heap, (nd, nr, nc))
    return costs


def distance_field(blocked, origin, cell, target):
    """[H, W] float32 walking distance from each cell center to the world point target. The cell of the target is free even if blocked
    (a stand next to a wall). Blocked or unreachable cells take the distance of the nearest reached cell plus the way out."""
    height, width = blocked.shape
    col = min(max(int((target[0] - origin[0]) / cell), 0), width - 1)
    row = min(max(int((target[1] - origin[1]) / cell), 0), height - 1)
    free = ~blocked
    free[row, col] = True
    costs = np.full(blocked.shape, np.inf)
    center = (origin[0] + (col + 0.5) * cell, origin[1] + (row + 0.5) * cell)
    costs[row, col] = math.hypot(target[0] - center[0], target[1] - center[1])
    _dijkstra(costs, [(row, col)], free, cell)
    reached = np.isfinite(costs)
    if not reached.all():
        everywhere = np.ones(blocked.shape, dtype=bool)
        _dijkstra(costs, list(zip(*np.nonzero(reached))), everywhere, cell, writable=~reached)
    return costs.astype(np.float32)


def build(blockers, area_lo, area_hi, stands, cell=0.2, radius=0.3):
    """A PathField over the box area_lo..area_hi (world x, y) with one field per stand (world (x, y[, z]))."""
    origin = np.array(area_lo, dtype=np.float64)
    width = max(1, int(math.ceil((area_hi[0] - area_lo[0]) / cell)))
    height = max(1, int(math.ceil((area_hi[1] - area_lo[1]) / cell)))
    blocked = blocked_cells(blockers, origin, cell, (height, width), radius)
    fields = np.stack([distance_field(blocked, origin, cell, s) for s in stands]) if stands else np.zeros((0, height, width), np.float32)
    return PathField(origin, float(cell), np.array([s[:2] for s in stands], dtype=np.float64).reshape(-1, 2), fields, ~blocked)


def path_of(config, folder=None):
    return os.path.join(folder or FOLDER, f"{config}.npz")


def save(field, path):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    np.savez_compressed(path, origin=field.origin, cell=np.array(field.cell), stands=field.stands, fields=field.fields.astype(np.float16),
                        free=field.free if field.free is not None else np.ones(field.fields.shape[1:], dtype=bool))


def load(config, folder=None):
    """The PathField of a match config (Data/Training/PathFields/<config>.npz), or None when there is none (the straight distance stays)."""
    path = path_of(config, folder)
    if not os.path.exists(path):
        return None
    with np.load(path) as data:
        return PathField(data["origin"].astype(np.float64), float(data["cell"]), data["stands"].astype(np.float64),
                         data["fields"].astype(np.float32), data["free"].astype(bool))
