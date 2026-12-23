"""
test_find_pid.py
Which MCC the memory probes open (Agent/scripts/variant_poke.py, O.1): they write the memory of the game, so with several open they never guess.
No MCC: the list of processes and the opening of a process are replaced.
"""
import ast
import importlib
import os
import runpy
import sys

import pytest

from tdump_writer import Repo

SCRIPTS = os.path.join(Repo(), "Agent", "scripts")

pytestmark = pytest.mark.skipif(sys.platform != "win32", reason="the probes load kernel32")


class Opened(Exception):
    """Raised by the fake Proc with the pid it was given: nothing after it runs."""


@pytest.fixture
def probe(monkeypatch):
    """probe(name, *pids): the module, with those MCC running and a Proc that only says which pid it was asked for."""
    monkeypatch.syspath_prepend(SCRIPTS)
    # Set and then removed, so that what take_pid writes is undone too.
    monkeypatch.setenv("ARTEMIS_MCC_PID", "")
    monkeypatch.delenv("ARTEMIS_MCC_PID")

    def Load(name, *pids):
        poke, module = importlib.import_module("variant_poke"), importlib.import_module(name)
        monkeypatch.setattr(poke, "mcc_pids", lambda: list(pids))

        def Proc(pid):
            raise Opened(pid)
        monkeypatch.setattr(poke, "Proc", Proc)
        monkeypatch.setattr(module, "Proc", Proc)
        return module
    return Load


def test_mcc_pids_lists_every_mcc(monkeypatch, probe):
    poke = importlib.import_module("variant_poke")
    processes = [("explorer.exe", 5), ("MCC-Win64-Shipping.exe", 20), ("other.exe", 7), ("MCC-Win64-Shipping.exe", 10)]

    class Kernel:
        def CreateToolhelp32Snapshot(self, *_):
            self.left = iter(processes)
            return 1

        def Process32NextW(self, _, entry):
            name, pid = next(self.left, (None, None))
            if name is None:
                return 0
            entry._obj.szExeFile, entry._obj.th32ProcessID = name, pid
            return 1
        Process32FirstW = Process32NextW

        def CloseHandle(self, _):
            return 1
    monkeypatch.setattr(poke, "k32", Kernel())
    assert poke.mcc_pids() == [10, 20]


def test_the_only_mcc_needs_no_pid(probe):
    assert probe("variant_poke", 10).find_pid() == 10


def test_no_mcc(probe):
    with pytest.raises(SystemExit, match="MCC not running"):
        probe("variant_poke").find_pid()


def test_several_mcc_are_an_error_that_lists_them(probe):
    with pytest.raises(SystemExit, match=r"pids 10, 20\): use --pid"):
        probe("variant_poke", 10, 20).find_pid()


def test_the_variable_chooses_and_the_argument_wins(monkeypatch, probe):
    poke = probe("variant_poke", 10, 20)
    monkeypatch.setenv("ARTEMIS_MCC_PID", "20")
    assert poke.find_pid() == 20
    assert poke.find_pid(10) == 10
    poke.take_pid(["--pid", "10"])
    assert poke.find_pid() == 10


@pytest.mark.parametrize("pids", [(), (10,), (10, 20)])
def test_a_pid_that_is_not_a_running_mcc_never_falls_back(monkeypatch, probe, pids):
    poke = probe("variant_poke", *pids)
    with pytest.raises(SystemExit, match="pid 30 .* is not a running MCC"):
        poke.find_pid(30)
    monkeypatch.setenv("ARTEMIS_MCC_PID", "30")
    with pytest.raises(SystemExit, match="pid 30 .* is not a running MCC"):
        poke.find_pid()
    # The watcher gives 0 when its own MCC is closed: the only one open belongs to another checkout.
    monkeypatch.setenv("ARTEMIS_MCC_PID", "0")
    with pytest.raises(SystemExit, match="MCC of the game watcher is not running"):
        poke.find_pid()
    monkeypatch.setenv("ARTEMIS_MCC_PID", "mcc")
    with pytest.raises(SystemExit, match="ARTEMIS_MCC_PID is not a number"):
        poke.find_pid()


@pytest.mark.parametrize("argv", [["--pid", "20", "poke", "7FF0", "01"], ["poke", "7FF0", "--pid", "20", "01"], ["poke", "7FF0", "01", "--pid=20"]])
def test_take_pid_leaves_the_other_arguments(probe, argv):
    assert probe("variant_poke").take_pid(argv) == ["poke", "7FF0", "01"]
    assert os.environ["ARTEMIS_MCC_PID"] == "20"


def test_take_pid_without_pid_leaves_the_variable(monkeypatch, probe):
    poke = probe("variant_poke")
    assert poke.take_pid(["dump"]) == ["dump"] and "ARTEMIS_MCC_PID" not in os.environ
    monkeypatch.setenv("ARTEMIS_MCC_PID", "20")
    assert poke.take_pid(["dump"]) == ["dump"] and os.environ["ARTEMIS_MCC_PID"] == "20"


@pytest.mark.parametrize("argv", [["poke", "--pid"], ["--pid", "poke"], ["--pid="], ["--pid", "-1"]])
def test_take_pid_needs_a_number(probe, argv):
    with pytest.raises(SystemExit, match="--pid needs a number"):
        probe("variant_poke").take_pid(argv)


CALLS = [("variant_poke", lambda m: m.resolve()), ("variant_poke", lambda m: m.main(["poke", "7FF0", "01"])), ("mvar_poke", lambda m: m.resolve()),
         ("net_probe", lambda m: m.resolve()), ("pov_probe", lambda m: m.resolve()), ("pov_probe", lambda m: m.dump_bytes("10"))]


@pytest.mark.parametrize("name, call", CALLS)
def test_every_probe_opens_the_chosen_one_and_none_of_several(monkeypatch, probe, name, call):
    module = probe(name, 10, 20)
    with pytest.raises(SystemExit, match="several MCC running"):
        call(module)
    monkeypatch.setenv("ARTEMIS_MCC_PID", "10")
    with pytest.raises(Opened, match="^10$"):
        call(module)


def Tree(name):
    with open(os.path.join(SCRIPTS, name + ".py"), encoding="utf-8") as file:
        return ast.parse(file.read())


@pytest.mark.parametrize("name, argv", [("mvar_poke", ["live", "--pid", "20"]), ("net_probe", ["--pid", "20", "5"]),
                                        ("pov_probe", ["follow", "--pid=20", "5"])])
def test_a_probe_run_as_a_script_takes_pid_from_its_command_line(monkeypatch, probe, name, argv):
    probe(name, 10, 20)
    monkeypatch.setattr(sys, "argv", [name + ".py", *argv])
    with pytest.raises(Opened, match="^20$"):
        runpy.run_path(os.path.join(SCRIPTS, name + ".py"), run_name="__main__")


def test_variant_poke_takes_pid_from_its_command_line():
    # Read and not run: as a script it would use its own functions, which open the real MCC.
    start = next(n for n in Tree("variant_poke").body if isinstance(n, ast.If))
    assert [ast.unparse(n) for n in start.body] == ["main(take_pid(sys.argv[1:]))"]


def test_jump_probe_writes_the_mcc_of_its_bridge(probe):
    with pytest.raises(Opened, match="^20$"):
        probe("variant_poke", 10, 20).resolve(20)
    calls = [ast.unparse(n) for n in ast.walk(Tree("jump_probe")) if isinstance(n, ast.Call) and ast.unparse(n.func) == "vp.resolve"]
    assert calls == ["vp.resolve(bridge.pid)"]
