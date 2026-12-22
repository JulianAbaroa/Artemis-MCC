"""
test_theater_index.py
The index of a run for the theater (Agent/artemis/theater/index.py, DA0430): "episode" rows of metrics.jsonl -> .gidx lines and back, the
CLI, and the fields that ppo.py writes in those rows (pid, match_id, ticks, took / captured), over a fake environment with no game.
"""
import importlib
import json
import os
import sys

import numpy as np
import pytest

from tdump_writer import Repo
from test_ctf import ctf  # noqa: F401  (fixture: artemis.env.ctf with a stand-in for the bridge)

AGENT = os.path.join(Repo(), "Agent")
if AGENT not in sys.path:
    sys.path.insert(0, AGENT)

from artemis.theater import index  # noqa: E402


def Row(episode=1, update=1, agents=None, terminated=True, **kwargs):
    row = {"kind": "episode", "time": 1.0, "update": update, "step": 10, "episode": episode, "seconds": 3.0, "terminated": terminated,
           "pid": 4242, "match_id": 7, "tick_start": 100, "tick_end": 460,
           "agents": agents or {str(0xEC700000): {"return": 1.23456, "events": {}, "took": True, "captured": False}}}
    row.update(kwargs)
    return row


def test_a_full_row_becomes_lines_and_parses_back_to_the_same_data():
    text, episodes, skipped = index.BuildIndex([{"kind": "update"}, Row()], "run_a")
    lines = text.split("\n")
    assert lines[0] == "#gidx\t1\trun_a" and lines[1].split("\t") == index.COLUMNS + ["map"] and text.endswith("\n") and text.isascii()
    assert lines[2] == "1\t1\t4242\t7\t100\t460\t0xEC700000\t1.2346\t1\t0\t1\t"
    assert (episodes, skipped) == (1, 0)
    name, entries = index.ParseIndex(text)
    assert name == "run_a"
    assert entries == [{"episode": 1, "update": 1, "pid": 4242, "match_id": 7, "tick_start": 100, "tick_end": 460, "player": 0xEC700000,
                        "return": 1.2346, "took": True, "captured": False, "terminated": True, "map": ""}]


def test_the_map_of_the_row_is_the_last_column_and_an_older_index_has_none():
    text, _, _ = index.BuildIndex([Row(map="Map C1"), Row(episode=2, map=None)], "r")
    assert [e["map"] for e in index.ParseIndex(text)[1]] == ["Map C1", ""]
    old = "#gidx\t1\tr\n" + "\t".join(index.COLUMNS) + "\n1\t1\t4242\t7\t100\t460\t0xEC700000\t1.0\t1\t0\t1\n"
    assert index.ParseIndex(old)[1][0]["map"] == ""


def test_the_artemis_log_gives_the_map_of_the_rows_that_do_not_say_it():
    log = ('2026-12-22 00:59:32 [MapVariantService] INFO: Map variant "Map B3" written into the live map variant (placements in use: 28).\n'
           "2026-12-22 00:59:40 [Other] INFO: nothing\n"
           '2026-12-22 00:59:43 [MapVariantService] INFO: Map variant "Map B1" written into the live map variant (placements in use: 19).\n')
    written = index.WrittenMaps(log)
    assert [name for _, name in written] == ["Map B3", "Map B1"] and written[1][0] - written[0][0] == 11
    start = written[0][0]
    rows = [Row(episode=n, time=start + end, seconds=seconds) for n, end, seconds in ((1, 1, 5), (2, 10, 10), (3, 20, 9))] + [Row(episode=4, time=start + 20, map="Map C1")]
    assert index.FillMaps(rows, written) == 2
    assert [row.get("map") for row in rows] == [None, "Map B3", "Map B1", "Map C1"]


def test_old_rows_without_pid_or_match_id_are_skipped_and_counted():
    old = {"kind": "episode", "update": 1, "episode": 1, "terminated": True, "agents": {"5": {"return": 0.0, "events": {}}}}
    no_ticks = Row(episode=3, tick_start=None)
    text, episodes, skipped = index.BuildIndex([old, Row(episode=2), no_ticks], "r")
    assert (episodes, skipped) == (1, 2)
    assert [e["episode"] for e in index.ParseIndex(text)[1]] == [2]


def test_several_agents_make_one_line_each_and_a_cut_episode_is_not_terminated():
    agents = {str(0xEC700000): {"return": -1.0, "took": False, "captured": False}, str(0xEC710001): {"return": 2.5, "took": True, "captured": True}}
    text, episodes, _ = index.BuildIndex([Row(agents=agents, terminated=False)], "r")
    entries = index.ParseIndex(text)[1]
    assert episodes == 1 and [e["player"] for e in entries] == [0xEC700000, 0xEC710001]
    assert [(e["took"], e["captured"], e["terminated"], e["return"]) for e in entries] == [(False, False, False, -1.0), (True, True, False, 2.5)]


def test_an_episode_cut_by_a_new_match_keeps_its_match_and_its_last_tick():
    # tick_end is the last tick of the old match: it can be past the start of the new match's clock, so no order is imposed.
    entries = index.ParseIndex(index.BuildIndex([Row(terminated=False, match_id=7, tick_start=900, tick_end=950)], "r")[0])[1]
    assert (entries[0]["match_id"], entries[0]["tick_end"], entries[0]["terminated"]) == (7, 950, False)


def test_the_parser_refuses_what_is_not_a_gidx():
    with pytest.raises(ValueError):
        index.ParseIndex("#gidx\t2\tr\n" + "\t".join(index.COLUMNS) + "\n")
    with pytest.raises(ValueError):
        index.ParseIndex("#gidx\t1\tr\nepisode\tupdate\n")
    with pytest.raises(ValueError):
        index.ParseIndex("#gidx\t1\tr\n" + "\t".join(index.COLUMNS) + "\n1\t2\n")


def test_the_cli_writes_the_default_file_or_the_given_one_and_prints_the_counts(tmp_path, capsys):
    run = tmp_path / "mi_run"
    run.mkdir()
    old = {"kind": "episode", "update": 1, "episode": 1, "terminated": True, "agents": {}}
    (run / "metrics.jsonl").write_text("\n".join(json.dumps(r) for r in [old, {"kind": "update", "update": 1}, Row(episode=2)]) + "\n{cut")
    assert index.main([str(run)]) == 0
    out = capsys.readouterr().out
    assert "1 episodes, 1 lines, 1 skipped" in out
    name, entries = index.ParseIndex((run / "mi_run.gidx").read_text())
    assert name == "mi_run" and len(entries) == 1
    other = tmp_path / "x.gidx"
    assert index.main([str(run), "--out", str(other)]) == 0 and other.exists()
    assert index.main([str(tmp_path)]) == 1


class ClockEnv:
    """Two agents; an episode of 3 steps. clock is (match_id, tick) of the last tick seen, as CtfEnv.clock. cut: the 3rd step is truncated."""

    def __init__(self, cut=False):
        self.cut, self.n, self.t = cut, 0, 0
        self.ticks = None
        self.clock = None

    def _tick(self, ticks):
        self.ticks = ticks
        self.clock = ticks

    def reset(self):
        self.n, self.t = self.n + 1, 0
        self._tick((10 + self.n, 1000 * self.n))
        return {1: np.zeros(4, np.float32), 2: np.zeros(4, np.float32)}, {}

    def step(self, actions):
        self.t += 1
        end = self.t == 3
        self._tick((self.ticks[0], self.ticks[1] + 30))
        events = {1: ["FlagTaken", "Death"] if end else [], 2: ["FlagCaptured"] if end else []}
        obs = {1: np.zeros(4, np.float32), 2: np.zeros(4, np.float32)}
        return (obs, {1: 0.5, 2: 0.25}, {1: end and not self.cut, 2: end and not self.cut},
                {1: end and self.cut, 2: end and self.cut}, {h: {"events": events[h]} for h in (1, 2)})


class PidBridge:
    pid = 31337

    def paused(self):
        import contextlib
        return contextlib.nullcontext()


@pytest.mark.parametrize("cut", [False, True])
def test_ppo_writes_pid_match_ticks_and_took_captured_in_the_episode_row(cut):
    pytest.importorskip("torch")
    ppo_module = importlib.import_module("artemis.train.ppo")
    ppo = ppo_module.Ppo(ClockEnv(cut), PidBridge(), 4, [2, 2], ppo_module.PpoConfig(steps=3, minibatch=4, hidden=8), log=lambda line: None)
    ppo.collect()
    row = ppo.episode_rows[0]
    assert (row["pid"], row["match_id"], row["tick_start"], row["tick_end"], row["terminated"]) == (31337, 11, 1000, 1090, not cut)
    assert (row["agents"]["1"]["took"], row["agents"]["1"]["captured"]) == (True, False)
    assert (row["agents"]["2"]["took"], row["agents"]["2"]["captured"]) == (False, True)
    # The row feeds the index as it is.
    entries = index.ParseIndex(index.BuildIndex([row], "r")[0])[1]
    assert [(e["pid"], e["match_id"], e["tick_start"], e["tick_end"]) for e in entries] == [(31337, 11, 1000, 1090)] * 2


def test_an_environment_with_no_clock_writes_null_fields_that_the_index_skips():
    pytest.importorskip("torch")
    ppo_module = importlib.import_module("artemis.train.ppo")
    class NoClock(ClockEnv):
        def __init__(self):
            super().__init__()
            del self.clock

        def _tick(self, ticks):
            self.ticks = ticks

    env = NoClock()
    ppo = ppo_module.Ppo(env, object(), 4, [2, 2], ppo_module.PpoConfig(steps=3, minibatch=4, hidden=8), log=lambda line: None)
    ppo.collect()
    row = ppo.episode_rows[0]
    assert row["pid"] is None and row["match_id"] is None and row["tick_end"] is None
    assert index.BuildIndex([row], "r")[1:] == (0, 1)


def test_ctf_env_exposes_the_clock_of_its_last_tick(ctf):
    env = object.__new__(ctf.CtfEnv)
    env._reference = None
    assert env.clock is None
    env._reference = (7, 450)
    assert env.clock == (7, 450) and isinstance(ctf.CtfEnv.clock, property)

def test_a_training_that_ends_writes_its_gidx_and_one_without_metrics_says_so(tmp_path):
    run = tmp_path / "run_b"
    run.mkdir()
    assert index.IndexAfterTraining(str(run)) == "index: no metrics.jsonl, no .gidx written"
    (run / "metrics.jsonl").write_text(json.dumps(Row()) + "\n", encoding="ascii")
    line = index.IndexAfterTraining(str(run))
    assert line.startswith("index: ") and line.endswith("1 episodes, 1 lines, 0 skipped (no pid or match_id)") and (run / "run_b.gidx").is_file()
