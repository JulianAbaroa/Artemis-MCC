"""
test_game_skip.py
Tests of "game.py skip" (REC.2) and "game.py cancel" (BC.1): the file it writes for the bench (skip.txt, "<scenario id> <match number>") from a fake state.json, the
default match (the Running one), the FAIL cases, and the wait for the bench to move on. Also that the game.py of two checkouts (two
build\\game folders) do not mix, and that status names the MCC of its watcher (O.1).
"""
import importlib.util
import json
import os
import sys
from datetime import datetime, timezone

import pytest

from tdump_writer import Repo


def Load():
    spec = importlib.util.spec_from_file_location("artemis_game_skip", os.path.join(Repo(), "Tools", "game.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


game = Load()


class Bench:
    """A fake bench: state.json answers come from `states` (the last one repeats)."""

    def __init__(self, states):
        self.states = list(states)
        self.clock = 0.0

    def __call__(self):
        state = self.states.pop(0) if len(self.states) > 1 else self.states[0]
        return dict(state, _alive=state.get("_alive", True))

    def Sleep(self, seconds):
        self.clock += seconds

    def Now(self):
        return self.clock


def State(index=2, phase="Running", scenario="20261126-1-ab12"):
    return {"scenario": scenario, "matchIndex": index, "phase": phase}


def Call(monkeypatch, tmp_path, states, **kw):
    monkeypatch.setattr(game, "GAME", str(tmp_path))
    bench = Bench(states)
    monkeypatch.setattr(game, "Bench", bench)
    return game.Skip(sleep=bench.Sleep, now=bench.Now, **kw)


def Written(tmp_path):
    path = tmp_path / "skip.txt"
    return path.read_bytes().decode() if path.exists() else None


def test_skip_without_match_uses_the_running_match_and_waits_for_the_next_one(monkeypatch, tmp_path, capsys):
    code = Call(monkeypatch, tmp_path, [State(2), State(2), State(3, "Loading")])
    assert code == 0 and Written(tmp_path) == "20261126-1-ab12 2\n"
    assert not (tmp_path / "skip.txt.tmp").exists()
    assert capsys.readouterr().out.count("\n") == 1


def test_skip_ok_when_the_match_leaves_running(monkeypatch, tmp_path):
    assert Call(monkeypatch, tmp_path, [State(1), State(1, "Leaving")]) == 0
    assert Written(tmp_path) == "20261126-1-ab12 1\n"


def test_skip_fails_without_a_running_match_or_a_bench(monkeypatch, tmp_path, capsys):
    assert Call(monkeypatch, tmp_path, [State(1, "Loading")]) == 1 and Written(tmp_path) is None
    assert Call(monkeypatch, tmp_path, [{"_alive": False}]) == 1 and Written(tmp_path) is None
    assert Call(monkeypatch, tmp_path, [{"scenario": "", "matchIndex": 0, "phase": "Idle"}]) == 1
    assert "FAIL" in capsys.readouterr().out


def test_skip_match_during_loading_waits_for_running_then_for_the_leave(monkeypatch, tmp_path):
    states = [State(1, "Loading"), State(1, "Loading"), State(1, "Running"), State(1, "Running"), State(1, "Leaving")]
    assert Call(monkeypatch, tmp_path, states, match=1) == 0
    assert Written(tmp_path) == "20261126-1-ab12 1\n"


def test_skip_times_out_when_the_bench_does_not_move(monkeypatch, tmp_path, capsys):
    assert Call(monkeypatch, tmp_path, [State(1)], timeout=3.0) == 1
    assert "still Running after 3 s" in capsys.readouterr().out


def test_skip_of_a_match_already_over_writes_nothing(monkeypatch, tmp_path):
    assert Call(monkeypatch, tmp_path, [State(3)], match=2, scenario="20261126-1-ab12") == 0
    assert Written(tmp_path) is None


def test_skip_for_the_scenario_of_the_caller(monkeypatch, tmp_path):
    assert Call(monkeypatch, tmp_path, [State(1), State(2)], match=1, scenario="20261126-1-ab12") == 0
    assert Written(tmp_path) == "20261126-1-ab12 1\n"


def test_print_report_shows_a_skipped_end_without_failing():
    report = {"id": "s", "scenario": "x", "result": "ok", "seconds": 5, "message": "",
              "matches": [{"index": 1, "name": "m", "config": "c", "result": "ok", "end": "skipped", "ticks": 10}]}
    assert game.PrintReport(report) == 0


def CallCancel(monkeypatch, tmp_path, states, **kw):
    monkeypatch.setattr(game, "GAME", str(tmp_path))
    bench = Bench(states)
    monkeypatch.setattr(game, "Bench", bench)
    return game.Cancel(sleep=bench.Sleep, now=bench.Now, **kw)


def test_cancel_without_id_writes_the_scenario_of_state_and_waits_for_it_to_end(monkeypatch, tmp_path, capsys):
    code = CallCancel(monkeypatch, tmp_path, [State(2), State(2), State(2, "Leaving"), {"scenario": "", "matchIndex": 0, "phase": "Waiting"}])
    assert code == 0
    assert (tmp_path / "cancel.txt").read_bytes().decode() == "20261126-1-ab12\n"
    assert not (tmp_path / "cancel.txt.tmp").exists()
    out = capsys.readouterr().out
    assert out.count("\n") == 1 and "cancel ok" in out


def test_cancel_ok_when_another_scenario_shows(monkeypatch, tmp_path):
    assert CallCancel(monkeypatch, tmp_path, [State(1, "Loading"), State(1, scenario="20261126-2-cd34")]) == 0


def test_cancel_fails_without_a_scenario_or_a_bench(monkeypatch, tmp_path, capsys):
    assert CallCancel(monkeypatch, tmp_path, [{"scenario": "", "matchIndex": 0, "phase": "Waiting"}]) == 1
    assert CallCancel(monkeypatch, tmp_path, [{"_alive": False}]) == 1
    assert not (tmp_path / "cancel.txt").exists()
    assert "FAIL" in capsys.readouterr().out


def test_cancel_of_a_scenario_that_is_not_running_writes_nothing(monkeypatch, tmp_path, capsys):
    assert CallCancel(monkeypatch, tmp_path, [State(1)], scenario="other-id") == 0
    assert not (tmp_path / "cancel.txt").exists()
    assert "not running" in capsys.readouterr().out


def test_cancel_with_the_running_id_writes_it(monkeypatch, tmp_path):
    assert CallCancel(monkeypatch, tmp_path, [State(1), State(1, scenario="")], scenario="20261126-1-ab12") == 0
    assert (tmp_path / "cancel.txt").read_bytes().decode() == "20261126-1-ab12\n"


def test_cancel_times_out_when_the_scenario_keeps_running(monkeypatch, tmp_path, capsys):
    assert CallCancel(monkeypatch, tmp_path, [State(1)], timeout=3.0) == 1
    assert "still running after 3 s" in capsys.readouterr().out


def test_print_report_of_a_cancelled_scenario_is_one_line_and_not_a_failure(capsys):
    report = {"id": "s", "scenario": "x", "result": "ok", "seconds": 5, "message": "", "cancelled": True,
              "matches": [{"index": 1, "name": "m", "config": "c", "result": "ok", "end": "cancelled", "ticks": 10},
                          {"index": 2, "name": "n", "config": "c", "result": "ok", "end": "cancelled", "ticks": 0}]}
    assert game.PrintReport(report) == 0
    out = capsys.readouterr().out
    assert out.count("cancelled:") == 1 and "FAIL" not in out


def Checkout(folder, name, mcc_dir):
    """A build\\game with a live watcher and bench and one report, all named after the checkout."""
    now = datetime.now(timezone.utc).isoformat()
    watcher = {"heartbeat": now, "mccRunning": False}
    if mcc_dir:
        watcher["mccDir"] = mcc_dir
    (folder / "report").mkdir(parents=True)
    (folder / "watcher.json").write_text(json.dumps(watcher), encoding="utf-8-sig")
    (folder / "state.json").write_text(json.dumps({"heartbeat": now, "scenario": "running-" + name}), encoding="utf-8")
    (folder / "report" / f"report-{name}.json").write_text(json.dumps({"of": name}), encoding="utf-8")
    return folder


def test_two_checkouts_do_not_mix(monkeypatch, tmp_path, capsys):
    folders = {name: Checkout(tmp_path / name, name, f"C:\\{name}\\Win64") for name in ("one", "two")}
    scenario = tmp_path / "scenario.json"
    scenario.write_text("{}", encoding="utf-8")
    monkeypatch.setattr(game, "Compile", lambda *_: ("text", 1))
    printed = []
    monkeypatch.setattr(game, "PrintReport", lambda report: printed.append(report["of"]) or 0)
    monkeypatch.setattr(sys, "argv", ["game.py", "report"])
    queued = {}
    for name, other in (("one", "two"), ("two", "one")):
        monkeypatch.setattr(game, "GAME", str(folders[name]))
        assert game.Status() == 0
        out = capsys.readouterr().out
        assert f"mccDir: C:\\{name}\\Win64" in out and "running-" + name in out
        assert "running-" + other not in out and f"C:\\{other}" not in out
        assert game.Run(str(scenario), False, 0) == 0
        queued[name] = capsys.readouterr().out.split()[1]
        assert game.Main() == 0
    assert printed == ["one", "two"]
    for name, folder in folders.items():
        assert os.listdir(folder / "inbox") == [queued[name] + ".txt"]


def test_status_of_a_watcher_without_mcc_dir(monkeypatch, tmp_path, capsys):
    monkeypatch.setattr(game, "GAME", str(Checkout(tmp_path / "old", "old", None)))
    assert game.Status() == 0
    out = capsys.readouterr().out
    assert "watcher: ok" in out and "mccDir" not in out
