"""
plateau.py
When to stop a training (DA0391, Diseno/24 sec. 3): the moving average of the time per round no longer improves. Pure functions over the
"episode" rows of metrics.jsonl (kind, update, seconds), so the rule is tested on a series and on a finished run, with no game.
"""
import json

# Updates of the moving average: the rounds that finished in the last WINDOW updates (hitoa_noche had 1 to 5 rounds per update at the end,
# 4 to 10 at the start). Long enough to smooth the rounds, short next to the 200 updates of the plateau.
WINDOW = 50
# Rounds the window needs before its mean counts (fewer is noise: a single long round moves it).
MIN_ROUNDS = 5


def MovingMean(rows, window=WINDOW, min_rounds=MIN_ROUNDS):
    """rows: episode rows (dicts with update and seconds). return: {update: mean seconds of the rounds that finished in the updates
    (update - window, update]} for every update that has at least min_rounds of them."""
    by_update = {}
    for row in rows:
        # Only rounds that ended (RoundEnd / GameOver): a round cut by the time limit lasts the limit whatever the policy does, so while
        # the policy cannot finish rounds yet the series would look flat (hitoa_noche, updates 200-400: 108 of 109 rounds cut).
        if row.get("kind", "episode") == "episode" and row.get("terminated", True):
            by_update.setdefault(int(row["update"]), []).append(float(row["seconds"]))
    series = {}
    for update in range(min(by_update, default=1), max(by_update, default=0) + 1):
        seconds = [s for u in range(update - window + 1, update + 1) for s in by_update.get(u, ())]
        if len(seconds) >= min_rounds:
            series[update] = sum(seconds) / len(seconds)
    return series


def PlateauReason(rows, update, updates=200, pct=5.0, window=WINDOW, min_rounds=MIN_ROUNDS):
    """The reason to stop at `update`, or None. Stops when the best moving mean up to this update is not better than the best up to
    `updates` updates ago by more than pct percent (less time per round is better). Needs that older best to exist (the first mean
    is at least `updates` updates old), so a run is never cut before it has had `updates` updates after its first measure.
    updates = 0 turns it off."""
    if updates <= 0:
        return None
    series = {u: m for u, m in MovingMean(rows, window, min_rounds).items() if u <= update}
    old = [m for u, m in series.items() if u <= update - updates]
    if not old:
        return None
    best_old, best = min(old), min(series.values())
    gain = (best_old - best) / best_old * 100.0
    if gain > pct:
        return None
    return (f"plateau: the best moving mean of the time per round (window {window} updates) went from {best_old:.2f} s to {best:.2f} s "
            f"({gain:.1f}% <= {pct:g}%) in the last {updates} updates")


def ReadEpisodes(path):
    """The episode rows of a metrics.jsonl."""
    with open(path, encoding="ascii") as handle:
        rows = (json.loads(line) for line in handle if line.strip())
        return [row for row in rows if row.get("kind") == "episode"]
