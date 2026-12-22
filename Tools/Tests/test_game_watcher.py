"""
test_game_watcher.py
Decisions of the game watcher (Tools/game_watcher_lib.ps1, O.1): which MCC is its own, the settings it uses and whether another
watcher owns the MCC folder. One PowerShell runs all the scripts, with fake folders and fake process objects: no watcher and no
MCC is started, and the MCC-Win64-Shipping.exe of a fake folder is an empty text file.
"""
import json
import os
import queue
import re
import shutil
import subprocess
import threading
from datetime import datetime, timedelta, timezone

import pytest

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIB = os.path.join(TOOLS, "game_watcher_lib.ps1")
WATCHER = os.path.join(TOOLS, "game_watcher.ps1")
POWERSHELL = shutil.which("powershell")

pytestmark = pytest.mark.skipif(POWERSHELL is None, reason="needs Windows PowerShell")


def Quote(text):
    return "'" + str(text).replace("'", "''") + "'"


# Reads the path of a script per line and runs it with & (its own scope, so its stubs die with it); "##" marks the answer line.
SERVER = """$ErrorActionPreference = 'Stop'
while ($null -ne ($path = [Console]::In.ReadLine()))
{
    try { $line = @(& $path)[-1] }
    catch { $line = @{ error = $_.Exception.Message } | ConvertTo-Json -Compress }
    [Console]::Out.WriteLine('##' + $line)
    [Console]::Out.Flush()
}
"""


class Shell:
    def __init__(self):
        self.process = None
        self.folder = None
        self.count = 0

    def Start(self):
        server = self.folder / "server.ps1"
        server.write_text(SERVER, encoding="utf-8-sig")
        self.process = subprocess.Popen([POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(server)],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.lines = queue.Queue()
        threading.Thread(target=self.Read, args=(self.process.stdout, self.lines), daemon=True).start()

    @staticmethod
    def Read(stream, lines):
        for line in stream:
            if line.startswith("##"):
                lines.put(line[2:])
        lines.put(None)

    def Ask(self, script, timeout):
        if self.process is None:
            self.Start()
        self.process.stdin.write(str(script) + "\n")
        self.process.stdin.flush()
        try:
            line = self.lines.get(timeout=timeout)
        except queue.Empty:
            line = None
        if line is None:
            self.Stop()
            pytest.fail(f"PowerShell gave no answer in {timeout} s: {script}")
        return json.loads(line)

    def Stop(self):
        if self.process is not None:
            self.process.kill()
            self.process.wait()
            self.process = None


SHELL = Shell()


@pytest.fixture(scope="module", autouse=True)
def shell(tmp_path_factory):
    SHELL.folder = tmp_path_factory.mktemp("shell")
    yield SHELL
    SHELL.Stop()


def Run(tmp_path, body, timeout=60):
    """Runs body with the lib loaded; returns what it leaves in $result, or {"error": message} if it throws."""
    SHELL.count += 1
    script = tmp_path / f"run{SHELL.count}.ps1"
    script.write_text("$ErrorActionPreference = 'Stop'\n"
                      f". {Quote(LIB)}\n"
                      "$result = $null\n" + body + "\n"
                      "@{ result = $result } | ConvertTo-Json -Compress -Depth 5\n", encoding="utf-8-sig")
    out = SHELL.Ask(script, timeout)
    return out["result"] if "result" in out else out


def FakeMcc(folder):
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "MCC-Win64-Shipping.exe").write_text("not a program", encoding="ascii")
    return str(folder)


def Processes(*pairs):
    items = ["[pscustomobject]@{{ Id = {}; Path = {} }}".format(pid, "$null" if path is None else Quote(path)) for pid, path in pairs]
    return "@(" + ", ".join(items) + ")"


def Select(tmp_path, processes, *dirs):
    body = f"$processes = {processes}\n$result = @(" + ", ".join(
        f"(Select-Mcc $processes {Quote(d)})" for d in dirs) + ")"
    return Run(tmp_path, body)


def Exe(folder):
    return str(folder) + "\\MCC-Win64-Shipping.exe"


def Picked(selection):
    return selection["Process"]["Id"] if selection["Process"] else None


@pytest.mark.parametrize("order", [(0, 1), (1, 0)])
def test_each_config_picks_its_own_process(tmp_path, order):
    first, second = tmp_path / "one", tmp_path / "two"
    pairs = [(11, Exe(first)), (22, Exe(second))]
    a, b = Select(tmp_path, Processes(*(pairs[i] for i in order)), first, second)
    assert (Picked(a), a["Others"], a["Unknown"]) == (11, [22], [])
    assert (Picked(b), b["Others"], b["Unknown"]) == (22, [11], [])


def test_only_the_other_one_running_is_nothing(tmp_path):
    selection, = Select(tmp_path, Processes((22, Exe(tmp_path / "two"))), tmp_path / "one")
    assert (Picked(selection), selection["Others"]) == (None, [22])


def test_no_process_at_all(tmp_path):
    selection, = Select(tmp_path, "@()", tmp_path / "one")
    assert (Picked(selection), selection["Others"], selection["Unknown"]) == (None, [], [])


def test_case_trailing_slash_and_forward_slashes_name_the_same_folder(tmp_path):
    folder = tmp_path / "Steam" / "Win64"
    spellings = [str(folder).upper(), str(folder) + "\\", str(folder).replace("\\", "/") + "/"]
    assert [Picked(s) for s in Select(tmp_path, Processes((11, Exe(folder))), *spellings)] == [11, 11, 11]


def test_a_folder_is_not_taken_by_its_text_prefix(tmp_path):
    selection, = Select(tmp_path, Processes((20, Exe(tmp_path / "MCC20"))), tmp_path / "MCC2")
    assert (Picked(selection), selection["Others"]) == (None, [20])


def test_a_process_without_path_is_nobodys_and_is_reported(tmp_path):
    selection, = Select(tmp_path, Processes((33, None)), tmp_path / "one")
    assert (Picked(selection), selection["Unknown"], selection["Others"]) == (None, [33], [])


def Resolve(tmp_path, config, is_worktree, steam_dir=None):
    path = tmp_path / "config.json"
    if config is not None:
        path.write_text(config if isinstance(config, str) else json.dumps(config), encoding="utf-8")
    steam = "$null" if steam_dir is None else Quote(steam_dir)
    return Run(tmp_path, f"$result = Resolve-Config (Read-Config {Quote(path)}) ${str(is_worktree).lower()} {steam}")


def test_without_config_a_main_checkout_uses_steam_as_it_is(tmp_path):
    # The default of Steam is not checked for the exe.
    assert Resolve(tmp_path, None, False, "C:\\Steam\\Win64") == {
        "mccDir": "C:\\Steam\\Win64", "launchMode": "steam", "launchUrl": None}


@pytest.mark.parametrize("config", [None, {"launchMode": "exe"}, "mcc", "mcc steam"])
def test_a_worktree_needs_its_mcc_dir_and_exe_mode(tmp_path, config):
    if config == "mcc":
        config = {"mccDir": FakeMcc(tmp_path / "two")}
    elif config == "mcc steam":
        config = {"mccDir": FakeMcc(tmp_path / "two"), "launchMode": "steam"}
    error = Resolve(tmp_path, config, True, str(tmp_path / "two"))["error"]
    assert '{"mccDir": "...\\\\MCC\\\\Binaries\\\\Win64", "launchMode": "exe"}' in error


def test_the_config_wins_over_steam_in_exe_mode(tmp_path):
    folder = FakeMcc(tmp_path / "two").replace("\\", "/")
    config = {"mccDir": folder, "launchMode": "exe", "launchUrl": "steam://x"}
    assert Resolve(tmp_path, config, True, "C:\\Steam\\Win64") == config


def test_steam_mode_only_goes_with_the_folder_of_steam(tmp_path):
    steam, copy = FakeMcc(tmp_path / "steam"), FakeMcc(tmp_path / "two")
    assert "launchMode exe" in Resolve(tmp_path, {"mccDir": copy}, False, steam)["error"]
    assert Resolve(tmp_path, {"mccDir": steam.upper() + "\\"}, False, steam)["launchMode"] == "steam"
    assert Resolve(tmp_path, {"mccDir": copy}, False, None)["mccDir"] == copy
    assert Resolve(tmp_path, {"mccDir": copy, "launchUrl": "steam://rungameid/1"}, False, steam)["mccDir"] == copy


def test_the_steam_search_skips_missing_drives_and_leftover_folders(tmp_path):
    inside = os.path.join("steamapps", "common", "Halo The Master Chief Collection", "MCC", "Binaries", "Win64")
    steam, moved = tmp_path / "steam", tmp_path / "moved"
    (steam / inside).mkdir(parents=True)
    good = FakeMcc(moved / inside)
    libraries = "".join('"path" "{}"\n'.format(str(p).replace("\\", "\\\\")) for p in ("Q:\\none", steam, moved))
    (steam / "steamapps" / "libraryfolders.vdf").write_text(libraries, encoding="utf-8")
    body = (Functions("Find-SteamMccDir") + "$processName = 'MCC-Win64-Shipping'\n"
            f"function Get-ItemProperty {{ [pscustomobject]@{{ SteamPath = {Quote(steam)} }} }}\n$result = Find-SteamMccDir")
    assert Run(tmp_path, body) == good


@pytest.mark.parametrize("folder", ["empty", "missing", "Q:\\none"])
def test_an_mcc_dir_without_the_exe_is_an_error(tmp_path, folder):
    (tmp_path / "empty").mkdir()
    path = folder if ":" in folder else str(tmp_path / folder)
    assert "has no MCC-Win64-Shipping.exe" in Resolve(tmp_path, {"mccDir": path, "launchMode": "exe"}, False)["error"]


def test_no_mcc_dir_anywhere_is_an_error(tmp_path):
    assert "not found" in Resolve(tmp_path, None, False)["error"]


def test_an_unknown_launch_mode_is_an_error(tmp_path):
    assert "launchMode" in Resolve(tmp_path, {"launchMode": "direct"}, False)["error"]


@pytest.mark.parametrize("config", ['{"mccDir": "C:\\MCC2"', "", "[1, 2]"])
def test_a_config_that_does_not_parse_is_an_error(tmp_path, config):
    assert "config.json" in Resolve(tmp_path, config, False)["error"]


def Owner(tmp_path, bench, beat_age=None, state=None):
    """Test-Owner of the build\\game 'mine' when the bench file holds bench; 'other' gets a watcher.json."""
    other = tmp_path / "other"
    other.mkdir(exist_ok=True)
    if beat_age is not None:
        beat = datetime.now(timezone.utc).astimezone() - timedelta(seconds=beat_age)
        state = json.dumps({"heartbeat": beat.isoformat()})
    if state is not None:
        (other / "watcher.json").write_text(state, encoding="utf-8-sig")
    return Run(tmp_path, f"$result = Test-Owner {Quote(bench)} {Quote(tmp_path / 'mine')}")


def test_a_fresh_heartbeat_of_another_watcher_takes_the_folder(tmp_path):
    other = str(tmp_path / "other")
    # A negative age keeps the beat fresh however long PowerShell takes to start.
    assert Owner(tmp_path, other + "\r\n", beat_age=-30) == other


def test_an_old_heartbeat_leaves_the_folder_free(tmp_path):
    assert Owner(tmp_path, str(tmp_path / "other"), beat_age=60) is None


@pytest.mark.parametrize("state", [None, "{", "{}", ""])
def test_a_missing_or_broken_watcher_file_is_free(tmp_path, state):
    assert Owner(tmp_path, str(tmp_path / "other"), state=state) is None


def test_no_bench_text_or_our_own_folder_is_free(tmp_path):
    (tmp_path / "mine").mkdir()
    (tmp_path / "mine" / "watcher.json").write_text(json.dumps({"heartbeat": "2999-01-01T00:00:00+00:00"}), encoding="utf-8")
    assert Owner(tmp_path, "") is None
    assert Owner(tmp_path, str(tmp_path / "mine").upper() + "\\") is None


def Functions(*names):
    """PowerShell that defines the named functions of the watcher without running it."""
    return (f"$ast = [System.Management.Automation.Language.Parser]::ParseFile({Quote(WATCHER)}, [ref]$null, [ref]$null)\n"
            "$defined = $ast.FindAll({ param($node) $node -is [System.Management.Automation.Language.FunctionDefinitionAst] }, $true)\n"
            f"foreach ($f in $defined) {{ if ($f.Name -in {', '.join(Quote(n) for n in names)}) {{ Invoke-Expression $f.Extent.Text }} }}\n")


def test_a_hung_script_fails_and_the_next_one_runs(tmp_path):
    with pytest.raises(pytest.fail.Exception, match="no answer"):
        Run(tmp_path, "Start-Sleep -Seconds 60", timeout=1)
    assert Run(tmp_path, "$result = 1") == 1


@pytest.mark.parametrize("started_offset, taken", [(0, True), (3600, False), (-3600, False)])
def test_the_watcher_process_decides_whatever_the_heartbeat(tmp_path, started_offset, taken):
    other = tmp_path / "other"
    other.mkdir()
    # Old heartbeat when the process is the named one (a busy watcher), fresh when it is another one (a reused id).
    beat = "'2000-01-01T00:00:00+00:00'" if taken else "(Get-Date).ToString('o')"
    body = ("$me = [System.Diagnostics.Process]::GetCurrentProcess()\n"
            f"@{{ heartbeat = {beat}; watcherPid = $PID; watcherStarted = $me.StartTime.AddSeconds({started_offset}).ToString('o') }} |\n"
            f"    ConvertTo-Json | Set-Content -Path {Quote(other / 'watcher.json')} -Encoding UTF8\n"
            f"$result = Test-Owner {Quote(other)} {Quote(tmp_path / 'mine')}")
    assert Run(tmp_path, body) == (str(other) if taken else None)


def test_a_dead_watcher_process_leaves_the_folder_free_with_a_fresh_heartbeat(tmp_path):
    state = json.dumps({"heartbeat": "2999-01-01T00:00:00+00:00", "watcherPid": 999999, "watcherStarted": "2999-01-01T00:00:00+00:00"})
    assert Owner(tmp_path, str(tmp_path / "other"), state=state) is None


@pytest.mark.parametrize("age, taken", [(-30, True), (60, False)])
def test_assert_free_reads_the_bench_file_of_the_mcc_folder(tmp_path, age, taken):
    folder, other = tmp_path / "mcc", tmp_path / "other"
    folder.mkdir()
    other.mkdir()
    beat = datetime.now(timezone.utc).astimezone() - timedelta(seconds=age)
    (other / "watcher.json").write_text(json.dumps({"heartbeat": beat.isoformat()}), encoding="utf-8-sig")
    (folder / "artemis_bench.txt").write_text(str(other), encoding="utf-8")
    result = Run(tmp_path, Functions("Assert-Free") +
                 f"$mccDir = {Quote(folder)}\n$game = {Quote(tmp_path / 'mine')}\nAssert-Free\n$result = 'free'")
    if taken:
        assert str(other) in result["error"]
    else:
        assert result == "free"


def FakeProcesses(*pairs):
    """Stubs of Get-Process, Get-CimInstance, Stop-Process and Start-Sleep; $calls records what is done to the processes."""
    items = "".join(f"$p = [pscustomobject]@{{ Id = {pid}; Path = {'$null' if path is None else Quote(path)}; StartTime = $null }}\n"
                    "$p | Add-Member ScriptMethod CloseMainWindow { $calls.Add('close ' + $this.Id); $true }\n"
                    "$p | Add-Member ScriptMethod WaitForExit { $true }\n$fakes += $p\n" for pid, path in pairs)
    return ("$calls = New-Object System.Collections.ArrayList\n$fakes = @()\n" + items +
            "function Get-Process { param($Name, $ErrorAction) $fakes }\n"
            "function Get-CimInstance { param($ClassName, $Filter, $ErrorAction) }\n"
            "function Stop-Process { param($Id, [switch]$Force) $calls.Add('stop ' + $Id) }\n"
            "function Start-Sleep { param($Milliseconds) }\n$processName = 'fake'\n")


def test_stop_mcc_leaves_the_others_and_the_unknown_alone(tmp_path):
    body = (FakeProcesses((1, Exe(tmp_path / "two")), (2, None)) + Functions("Get-Mcc", "Stop-Mcc") +
            f"$mccDir = {Quote(tmp_path / 'one')}\n$answer = Stop-Mcc\n$result = @{{ answer = $answer; calls = @($calls) }}")
    assert Run(tmp_path, body) == {"answer": "not running", "calls": []}


def test_an_mcc_stays_ours_when_its_path_stops_being_readable(tmp_path):
    body = (FakeProcesses((1, Exe(tmp_path / "one"))) + Functions("Get-Mcc", "Stop-Mcc") +
            f"$mccDir = {Quote(tmp_path / 'one')}\n$null = Get-Mcc\n$fakes[0].Path = $null\n"
            "$seen = Get-Mcc\n$answer = Stop-Mcc\n"
            "$result = @{ seen = $seen.Process.Id; unknown = @($seen.Unknown); answer = $answer; calls = @($calls) }")
    assert Run(tmp_path, body) == {"seen": 1, "unknown": [], "answer": "closed", "calls": ["close 1"]}


@pytest.mark.parametrize("remembered, now, ours", [("10", "10", True), ("10", "11", False), ("10", "$null", True),
                                                   ("$null", "11", True)])
def test_a_remembered_id_with_another_start_time_is_another_process(tmp_path, remembered, now, ours):
    body = (f"$found = Select-Mcc @([pscustomobject]@{{ Id = 5; Path = $null; StartTime = {now} }}) 'C:\\x' "
            f"([pscustomobject]@{{ Id = 5; StartTime = {remembered} }})\n"
            "$result = @{ ours = [bool]$found.Process; kept = [bool]$found.Identity; unknown = @($found.Unknown) }")
    assert Run(tmp_path, body) == {"ours": ours, "kept": ours, "unknown": [] if ours else [5]}


def test_the_unknown_note_never_throws(tmp_path):
    body = Functions("Get-UnknownNote") + "function Get-Mcc { throw 'boom' }\n$result = Get-UnknownNote"
    assert Run(tmp_path, body) == ""


@pytest.mark.parametrize("was, process, killed, crash", [
    ("$true", "$null", "$false", True), ("$true", "1", "$false", False), ("$true", "$null", "$true", False),
    ("$false", "$null", "$false", False)])
def test_a_crash_is_an_mcc_that_left_without_a_kill(tmp_path, was, process, killed, crash):
    assert Run(tmp_path, f"$result = Test-Crash {was} {process} {killed}") is crash


def Checkout(tmp_path, git_is_file):
    """PowerShell with Get-Config and Get-RequestConfig of the watcher over a fake checkout; returns it and its build\\game."""
    root, game = tmp_path / "root", tmp_path / "root" / "game"
    game.mkdir(parents=True)
    if git_is_file:
        (root / ".git").write_text("gitdir: elsewhere", encoding="ascii")
    else:
        (root / ".git").mkdir()
    steam = FakeMcc(tmp_path / "steam")
    return (Functions("Get-Config", "Get-RequestConfig") + f"$root = {Quote(root)}\n$game = {Quote(game)}\n"
            f"function Find-SteamMccDir {{ {Quote(steam)} }}\n"), game


@pytest.mark.parametrize("git_is_file", [False, True])
def test_get_config_tells_a_worktree_by_its_git_file(tmp_path, git_is_file):
    body, _ = Checkout(tmp_path, git_is_file)
    result = Run(tmp_path, body + "$result = (Get-Config).mccDir")
    if git_is_file:
        assert "git worktree" in result["error"]
    else:
        assert result == str(tmp_path / "steam")


def test_a_request_is_refused_when_the_mcc_dir_changed(tmp_path):
    body, game = Checkout(tmp_path, True)
    two = FakeMcc(tmp_path / "two")
    (game / "config.json").write_text(json.dumps({"mccDir": two, "launchMode": "exe"}), encoding="utf-8")
    body += "$result = (Get-RequestConfig).mccDir"
    assert Run(tmp_path, f"$mccDir = {Quote(two)}\n" + body) == two
    assert "restart the game watcher" in Run(tmp_path, f"$mccDir = {Quote(tmp_path / 'one')}\n" + body)["error"]


def test_get_mcc_asks_wmi_for_a_missing_path_and_returns_the_process(tmp_path):
    mine = tmp_path / "one"
    body = (Functions("Get-Mcc") +
            "function Get-Process { param($Name, $ErrorAction) "
            "[pscustomobject]@{ Id = 1; Path = $null; Tag = 'wmi' }; [pscustomobject]@{ Id = 2; Path = $null } }\n"
            "function Get-CimInstance { param($ClassName, $Filter, $ErrorAction) "
            f"if ($Filter -eq 'ProcessId=1') {{ [pscustomobject]@{{ ExecutablePath = {Quote(Exe(mine))} }} }} }}\n"
            f"$processName = 'fake'\n$mccDir = {Quote(mine)}\n"
            "$found = Get-Mcc\n$result = @{ tag = $found.Process.Tag; unknown = $found.Unknown }")
    assert Run(tmp_path, body) == {"tag": "wmi", "unknown": [2]}


def test_both_scripts_parse(tmp_path):
    body = "\n".join(
        f"$errors = $null\n$null = [System.Management.Automation.Language.Parser]::ParseFile({Quote(p)}, [ref]$null, [ref]$errors)\n"
        "if ($errors) { throw ($errors | Out-String) }" for p in (LIB, WATCHER))
    assert Run(tmp_path, body + "\n$result = 'ok'") == "ok"


def test_get_mcc_is_the_only_search_by_process_name():
    with open(WATCHER, encoding="utf-8") as file:
        text = file.read()
    search = re.findall(r"Get-Process\b.*\$processName", text)
    body = re.search(r"^function Get-Mcc\n\{\n.*?^\}", text, re.M | re.S).group(0)
    assert len(search) == 1 and search[0] in body
    assert text.count("Get-Process") == 1


def test_the_owner_is_checked_before_a_request_closes_or_touches_mcc():
    with open(WATCHER, encoding="utf-8") as file:
        text = file.read()
    gate = "if ($req.kind -in 'deploy', 'launch', 'kill') { Assert-Free }"
    assert 0 < text.index(gate) < text.index("switch ($req.kind)")


def test_watcher_json_names_the_watcher_process():
    with open(WATCHER, encoding="utf-8") as file:
        text = file.read()
    assert "watcherPid = $PID; watcherStarted = $watcherStarted" in text
