"""
test_select_region.py
Which MCC a script opens (O.1): select_region and the mapping check of discover. No MCC: discover and region_exists are replaced, except
in the tests that make a real mapping with a tagname of their own.
"""
import importlib
import json
import mmap
import os
import sys

import pytest

from tdump_writer import Repo

AGENT = os.path.join(Repo(), "Agent")


@pytest.fixture
def bridge(monkeypatch):
    """artemis.bridge imported with the real kernel32, without ARTEMIS_MCC_PID."""
    monkeypatch.syspath_prepend(AGENT)
    monkeypatch.delenv("ARTEMIS_MCC_PID", raising=False)
    for name in [n for n in sys.modules if n == "artemis" or n.startswith("artemis.")]:
        monkeypatch.delitem(sys.modules, name)
    yield importlib.import_module("artemis.bridge")
    for name in [n for n in sys.modules if n == "artemis" or n.startswith("artemis.")]:
        sys.modules.pop(name, None)


def Regions(monkeypatch, bridge, discovered, mapped=None):
    """discover() lists the pids 'discovered'; the mappings that exist are 'mapped' (default the same)."""
    monkeypatch.setattr(bridge, "discover", lambda: [{"pid": pid} for pid in discovered])
    existing = set(discovered if mapped is None else mapped)
    monkeypatch.setattr(bridge, "region_exists", lambda pid: pid in existing)


def test_a_given_pid_needs_its_mapping_and_no_discovery_file(monkeypatch, bridge):
    Regions(monkeypatch, bridge, [], mapped=[10])
    assert bridge.select_region(10) == 10
    with pytest.raises(bridge.BridgeError, match=r"pid 11 \(from --pid\)"):
        bridge.select_region(11)


def test_without_a_pid_the_only_region(monkeypatch, bridge):
    Regions(monkeypatch, bridge, [10])
    assert bridge.select_region() == 10


def test_without_a_pid_and_no_region(monkeypatch, bridge):
    Regions(monkeypatch, bridge, [])
    with pytest.raises(bridge.BridgeError, match=r"no open region \(is MCC running with Artemis\?\)"):
        bridge.select_region()


def test_without_a_pid_several_regions_are_an_error_that_lists_them(monkeypatch, bridge):
    Regions(monkeypatch, bridge, [10, 20])
    with pytest.raises(bridge.BridgeError, match=r"pids 10, 20\): use --pid"):
        bridge.select_region()


def test_the_variable_chooses_and_the_argument_wins(monkeypatch, bridge):
    Regions(monkeypatch, bridge, [10, 20])
    monkeypatch.setenv("ARTEMIS_MCC_PID", "20")
    assert bridge.select_region() == 20
    assert bridge.select_region(10) == 10


def test_a_bad_variable_is_an_error(monkeypatch, bridge):
    Regions(monkeypatch, bridge, [10])
    monkeypatch.setenv("ARTEMIS_MCC_PID", "30")
    with pytest.raises(bridge.BridgeError, match=r"pid 30 \(from ARTEMIS_MCC_PID\)"):
        bridge.select_region()
    monkeypatch.setenv("ARTEMIS_MCC_PID", "0")
    with pytest.raises(bridge.BridgeError, match="MCC of the game watcher is not running"):
        bridge.select_region()
    monkeypatch.setenv("ARTEMIS_MCC_PID", "mcc")
    with pytest.raises(bridge.BridgeError, match="ARTEMIS_MCC_PID is not a number"):
        bridge.select_region()


def test_a_region_counts_only_while_its_mapping_exists(monkeypatch, tmp_path, bridge):
    """A real mapping under a prefix of this test; the discovery file names this process, which is alive."""
    monkeypatch.setattr(bridge.L, "REGION_PREFIX", f"ArtemisTestSelectRegion_{os.getpid()}_")
    monkeypatch.setenv("LOCALAPPDATA", str(tmp_path))
    pid = os.getpid()
    folder = tmp_path / "Artemis" / bridge.L.DISCOVERY_FOLDER
    folder.mkdir(parents=True)
    (folder / f"{pid}.json").write_text(json.dumps({"pid": pid}), encoding="utf-8")

    assert not bridge.region_exists(pid)
    assert bridge.discover() == []
    # Asking did not create it.
    assert not bridge.region_exists(pid)

    mapping = mmap.mmap(-1, 4096, tagname=bridge.L.REGION_PREFIX + str(pid))
    try:
        assert bridge.discover() == [{"pid": pid}]
        assert bridge.select_region() == pid
    finally:
        mapping.close()
    assert not bridge.region_exists(pid)
