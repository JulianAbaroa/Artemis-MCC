"""
test_game_watcher.py
Decisions of the game watcher (Tools/game_watcher_lib.ps1, O.1): which MCC is its own, the settings it uses and whether another
watcher owns the MCC folder. One PowerShell runs all the scripts, with fake folders and fake process objects: no watcher and no
MCC is started, and the MCC-Win64-Shipping.exe of a fake folder is an empty text file.
"""
import contextlib
import json
import os
import queue
import re
import shutil
import stat
import subprocess
import sys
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
$kept = @{ LOCALAPPDATA = $env:LOCALAPPDATA; ARTEMIS_MCC_PID = $env:ARTEMIS_MCC_PID; USERPROFILE = $env:USERPROFILE }
while ($null -ne ($path = [Console]::In.ReadLine()))
{
    foreach ($name in $kept.Keys) { [Environment]::SetEnvironmentVariable($name, $kept[$name]) }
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
        "mccDir": "C:\\Steam\\Win64", "launchMode": "steam", "launchUrl": None, "localAppData": None, "python": None}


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
    assert Resolve(tmp_path, config, True, "C:\\Steam\\Win64") == dict(config, localAppData=None, python=None)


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
        Run(tmp_path, "Start-Sleep -Seconds 60", timeout=0.5)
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


def ResolveLocal(tmp_path, local, mode="exe"):
    """Resolve-Config of an instance with that localAppData; the folder of the user is tmp_path\\real."""
    path = tmp_path / "config.json"
    path.write_text(json.dumps({"mccDir": FakeMcc(tmp_path / "two"), "launchMode": mode, "localAppData": local,
                                "python": "no such python"}), encoding="utf-8")
    return Run(tmp_path, f"$result = Resolve-Config (Read-Config {Quote(path)}) $false $null {Quote(tmp_path / 'real')}")


def test_local_app_data_of_an_instance_is_accepted_and_a_bad_python_does_not_block(tmp_path):
    result = ResolveLocal(tmp_path, str(tmp_path / "local").replace("\\", "/"))
    assert (result["localAppData"], result["python"]) == (str(tmp_path / "local"), "no such python")


@pytest.mark.parametrize("local, mode, error", [
    ("local", "exe", "not an absolute path"), ("\\local", "exe", "not an absolute path"), ("C:local", "exe", "not an absolute path"),
    ("{real}", "exe", "folder of the user"), ("{REAL}\\", "exe", "folder of the user"), ("{real}\\x\\..", "exe", "folder of the user"),
    ("{real}/Artemis", "exe", "folder of the user"), ("{real}\\Artemis\\sub", "exe", "folder of the user"),
    ("{real}2", "steam", "needs launchMode exe")])
def test_a_bad_local_app_data_is_an_error(tmp_path, local, mode, error):
    real = str(tmp_path / "real")
    assert error in ResolveLocal(tmp_path, local.replace("{real}", real).replace("{REAL}", real.upper()), mode)["error"]


@pytest.mark.parametrize("path", ["python.exe", "{tmp}\\missing\\python.exe", "{tmp}\\other.exe", "{tmp}"])
def test_python_of_the_config_must_be_an_existing_python_exe(tmp_path, path):
    (tmp_path / "other.exe").write_text("", encoding="ascii")
    body = (Functions("Start-Python") + "function Get-Venv { throw 'the venv was used' }\n"
            f"Start-Python $null ([pscustomobject]@{{ python = {Quote(path.replace('{tmp}', str(tmp_path)))} }})")
    assert "not the absolute path of an existing python.exe" in Run(tmp_path, body)["error"]


def test_the_environment_is_put_back_also_when_the_action_throws(tmp_path):
    body = ("$env:ARTEMIS_T_SET = 'before'\n$env:ARTEMIS_T_REMOVED = 'kept'\n"
            "$variables = @{ ARTEMIS_T_SET = 'inside'; ARTEMIS_T_REMOVED = $null; ARTEMIS_T_NEW = 'new' }\n"
            "$seen = Invoke-WithEnvironment $variables { \"$env:ARTEMIS_T_SET $env:ARTEMIS_T_NEW $(Test-Path env:ARTEMIS_T_REMOVED)\" }\n"
            "try { Invoke-WithEnvironment $variables { throw 'boom' } } catch { $thrown = $_.Exception.Message }\n"
            "$result = @($seen, $thrown, $env:ARTEMIS_T_SET, $env:ARTEMIS_T_REMOVED, (Test-Path env:ARTEMIS_T_NEW))")
    assert Run(tmp_path, body) == ["inside new False", "boom", "before", "kept", False]


def test_a_child_started_like_mcc_sees_the_variables(tmp_path):
    # The form of Start-Mcc (ShellExecute, no redirection) with cmd in place of the game; hidden so that no window flashes.
    out = tmp_path / "seen.txt"
    body = ("Invoke-WithEnvironment @{ LOCALAPPDATA = 'X:\\instance' } { Start-Process -FilePath 'cmd.exe' "
            f"-ArgumentList '/c echo %LOCALAPPDATA%>\"{out}\"' -WorkingDirectory {Quote(tmp_path)} -WindowStyle Hidden -Wait }}\n"
            "$result = $env:LOCALAPPDATA")
    assert Run(tmp_path, body) != "X:\\instance"
    assert out.read_text().strip() == "X:\\instance"


def Instance(tmp_path, local=True):
    """PowerShell with the environment of a user whose LOCALAPPDATA is tmp_path\\real and the $config of an instance."""
    local_app_data = Quote(tmp_path / "local") if local else "$null"
    return (f"$env:LOCALAPPDATA = {Quote(tmp_path / 'real')}\n"
            f"$config = [pscustomobject]@{{ localAppData = {local_app_data}; python = {Quote(sys.executable)}; launchMode = 'exe' }}\n")


def StartingPython(tmp_path, mcc, local=True):
    """PowerShell that can call Start-Python on tmp_path\\root, with an MCC of that pid ($null: not running)."""
    root = tmp_path / "root"
    root.mkdir()
    (tmp_path / "game").mkdir()
    (root / "probe.py").write_text("import os\nprint(os.environ.get('LOCALAPPDATA'))\nprint(os.environ.get('ARTEMIS_MCC_PID'))\n",
                                   encoding="ascii")
    process = "$null" if mcc is None else f"[pscustomobject]@{{ Id = {mcc} }}"
    return (Instance(tmp_path, local) + Functions("Start-Python", "Write-Json") +
            f"function Get-Mcc {{ [pscustomobject]@{{ Process = {process} }} }}\n"
            f"$root = {Quote(root)}\n$game = {Quote(tmp_path / 'game')}\n$script:pythonRuns = @{{}}\n"
            "$env:ARTEMIS_MCC_PID = '999'\n$req = [pscustomobject]@{ id = 'r'; script = 'probe.py'; args = @() }\n")


@pytest.mark.parametrize("mcc, local", [(4321, True), (None, False)])
def test_a_script_gets_the_instance_and_the_pid_of_its_mcc(tmp_path, mcc, local):
    body = (StartingPython(tmp_path, mcc, local) + "$null = Start-Python $req $config\n$script:pythonRuns['r'].WaitForExit()\n"
            "$result = @($env:LOCALAPPDATA, $env:ARTEMIS_MCC_PID)")
    assert Run(tmp_path, body) == [str(tmp_path / "real"), "999"]
    seen = (tmp_path / "game" / "python" / "r.out").read_text().split("\n")
    assert seen[:2] == [str(tmp_path / ("local" if local else "real")), str(mcc or 0)]


def test_the_environment_is_put_back_when_a_script_does_not_start(tmp_path):
    body = (StartingPython(tmp_path, 4321) + "function Start-Process { throw \"no start $env:ARTEMIS_MCC_PID\" }\n"
            "try { Start-Python $req $config } catch { $thrown = $_.Exception.Message }\n"
            "$result = @($thrown, $env:LOCALAPPDATA, $env:ARTEMIS_MCC_PID)")
    assert Run(tmp_path, body) == ["no start 4321", str(tmp_path / "real"), "999"]


@pytest.mark.parametrize("fails", [False, True])
def test_only_the_start_of_mcc_sees_the_instance_folder(tmp_path, fails):
    folder = tmp_path / "mcc"
    folder.mkdir()
    (folder / "wtsapi32.dll").write_text("", encoding="ascii")
    body = (Instance(tmp_path) + Functions("Start-Mcc", "Write-BenchFile") + "function Get-Mcc { [pscustomobject]@{} }\n"
            "$seen = New-Object System.Collections.ArrayList\n"
            "function Start-Process { param($FilePath, $WorkingDirectory) $null = $seen.Add($env:LOCALAPPDATA)\n"
            + ("throw 'no start' }\n" if fails else "}\n") +
            f"$mccDir = {Quote(folder)}\n$game = 'g'\n$processName = 'fake'\n$appId = '1'\n"
            "try { $answer = Start-Mcc $config } catch { $answer = $_.Exception.Message }\n"
            "$result = @($answer, $seen[0], $env:LOCALAPPDATA)")
    assert Run(tmp_path, body) == ["no start" if fails else "started exe", str(tmp_path / "local"), str(tmp_path / "real")]


def Tree(folder):
    return {str(p.relative_to(folder)): p.read_bytes() if p.is_file() else None for p in folder.rglob("*")}


def Files(folder, *names):
    folder.mkdir(parents=True, exist_ok=True)
    for name in names:
        (folder / name).write_text("user " + name, encoding="ascii")
    return folder


def Deploying(tmp_path):
    """The user's Artemis with configs and presets, a compiled preset, and PowerShell that does what deploy does to the storage."""
    Files(tmp_path / "real" / "Artemis" / "MatchConfigs", "a.json", "b.json")
    Files(tmp_path / "real" / "Artemis" / "MatchConfigs" / "sub", "c.json")
    Files(tmp_path / "real" / "Artemis" / "Presets", "stale.txt")
    Files(tmp_path / "game" / "presets", "new.txt")
    return (Instance(tmp_path) + Functions("Sync-Presets", "Sync-Clips") + f"$game = {Quote(tmp_path / 'game')}\n"
            "Initialize-ArtemisFolder $config $env:LOCALAPPDATA\n$result = Sync-Presets $config")


def test_an_instance_writes_and_deletes_only_in_its_own_folder(tmp_path):
    body = Deploying(tmp_path)
    own = tmp_path / "local" / "Artemis"
    Files(own / "Presets", "old.txt")
    before = Tree(tmp_path / "real")
    assert Run(tmp_path, body) == "1 preset files copied"
    assert Tree(tmp_path / "real") == before
    assert sorted(Tree(own)) == ["MatchConfigs", "MatchConfigs\\a.json", "MatchConfigs\\b.json", "Presets", "Presets\\new.txt"]


def test_match_configs_are_copied_once_and_never_overwritten(tmp_path):
    body = Deploying(tmp_path)
    own = tmp_path / "local" / "Artemis"
    # What an interrupted copy left is replaced.
    Files(own / "MatchConfigs.copying", "half.json")
    Run(tmp_path, body)
    assert sorted(os.listdir(own)) == ["MatchConfigs", "Presets"]
    assert sorted(os.listdir(own / "MatchConfigs")) == ["a.json", "b.json"]
    (own / "MatchConfigs" / "a.json").write_text("instance", encoding="ascii")
    (own / "MatchConfigs" / "b.json").unlink()
    Run(tmp_path, body)
    assert Tree(own / "MatchConfigs") == {"a.json": b"instance"}


def test_clips_are_copied_again_until_the_user_edits_them(tmp_path):
    root = tmp_path / "repo"
    clips = Files(root / "Data" / "Animations", "idle.gclip", "wave.gclip")
    Files(root / "Data" / "Skeletons", "spartan_reach.json")
    body = Instance(tmp_path) + Functions("Sync-Clips") + f"$root = {Quote(root)}\n$result = Sync-Clips $config"
    own = tmp_path / "local" / "Artemis" / "Animator"
    assert Run(tmp_path, body) == "3 clip files copied"
    assert (own / "Clips" / "idle.gclip").read_bytes() == (clips / "idle.gclip").read_bytes()
    assert (own / "Skeletons" / "spartan_reach.json").exists()
    assert Run(tmp_path, body) == "0 clip files copied"

    # A new version goes over the copy nobody touched, never over the one the user edited, not even the time after.
    (own / "Clips" / "idle.gclip").write_text("mine", encoding="ascii")
    (own / "Clips" / "own.gclip").write_text("only here", encoding="ascii")
    for name in ("idle.gclip", "wave.gclip"):
        (clips / name).write_text("version 2", encoding="ascii")
    assert Run(tmp_path, body) == "1 clip files copied, kept as edited: idle.gclip"
    assert Run(tmp_path, body) == "0 clip files copied, kept as edited: idle.gclip"
    assert (own / "Clips" / "idle.gclip").read_text(encoding="ascii") == "mine"
    assert (own / "Clips" / "own.gclip").read_text(encoding="ascii") == "only here"
    assert (own / "Clips" / "wave.gclip").read_text(encoding="ascii") == "version 2"

    # Without the record nothing is known to be unedited.
    (own / "deployed.json").write_text("{ broken", encoding="ascii")
    (clips / "wave.gclip").write_text("version 3", encoding="ascii")
    assert Run(tmp_path, body) == "0 clip files copied, kept as edited: idle.gclip, wave.gclip"


@contextlib.contextmanager
def Junction(tmp_path, link, target):
    """A junction inside tmp_path, removed as a link (never through it)."""
    assert str(link).startswith(str(tmp_path)) and str(target).startswith(str(tmp_path))
    link.parent.mkdir(parents=True, exist_ok=True)
    Run(tmp_path, f"$null = New-Item -ItemType Junction -Path {Quote(link)} -Target {Quote(target)}")
    try:
        yield link
    finally:
        os.rmdir(link)


@pytest.mark.parametrize("link, target", [
    ("Artemis", "."), ("Artemis\\Presets", "Presets"), ("Artemis\\MatchConfigs", "MatchConfigs"), ("Artemis\\Poses", "."),
    ("Artemis\\MatchConfigs.copying", ".")])
def test_a_junction_to_the_folder_of_the_user_is_refused(tmp_path, link, target):
    body = Deploying(tmp_path)
    before = Tree(tmp_path / "real")
    with Junction(tmp_path, tmp_path / "local" / link, tmp_path / "real" / "Artemis" / target):
        assert "junction" in Run(tmp_path, body)["error"]
        assert Tree(tmp_path / "real") == before


@pytest.mark.parametrize("local", ["link", "link\\inner", "link\\not\\yet"])
def test_a_junction_on_the_way_to_local_app_data_is_an_error(tmp_path, local):
    (tmp_path / "real" / "inner").mkdir(parents=True)
    with Junction(tmp_path, tmp_path / "link", tmp_path / "real"):
        assert "is a junction" in ResolveLocal(tmp_path, str(tmp_path / local))["error"]


@pytest.mark.parametrize("local", ["\\\\?\\{real}", "\\\\.\\{real}", "\\\\localhost\\c$\\instance", "//localhost/c$/instance"])
def test_local_app_data_starts_with_a_drive_letter(tmp_path, local):
    assert "drive letter" in ResolveLocal(tmp_path, local.replace("{real}", str(tmp_path / "real")))["error"]


@pytest.mark.parametrize("key", ["mccDir", "localAppData"])
@pytest.mark.parametrize("value", ["", "  ", None, 5])
def test_a_path_key_that_holds_no_text_is_an_error(tmp_path, key, value):
    error = Resolve(tmp_path, {"launchMode": "exe", key: value}, False, FakeMcc(tmp_path / "steam"))["error"]
    assert f"{key} of build\\game\\config.json is empty or not a text" in error


@pytest.mark.parametrize("call", ["Sync-Presets $null", "Sync-Clips $null", "Get-ArtemisFolder $null $env:LOCALAPPDATA"])
def test_without_settings_nothing_falls_back_to_the_folder_of_the_user(tmp_path, call):
    body = Deploying(tmp_path).split("Initialize-ArtemisFolder")[0] + call
    before = Tree(tmp_path / "real")
    assert "no settings" in Run(tmp_path, body)["error"]
    assert Tree(tmp_path / "real") == before


def test_read_only_files_do_not_block_the_copy_of_the_match_configs(tmp_path):
    body = Deploying(tmp_path)
    own = tmp_path / "local" / "Artemis"
    Files(own / "MatchConfigs.copying", "a.json")
    os.chmod(own / "MatchConfigs.copying" / "a.json", stat.S_IREAD)
    source = tmp_path / "real" / "Artemis" / "MatchConfigs" / "a.json"
    os.chmod(source, stat.S_IREAD)
    try:
        assert Run(tmp_path, body) == "1 preset files copied"
        assert os.access(own / "MatchConfigs" / "a.json", os.W_OK)
    finally:
        os.chmod(source, stat.S_IWRITE)


@pytest.mark.parametrize("before, now", [("{tmp}\\a", "{tmp}\\b"), (None, "{tmp}\\b"), ("{tmp}\\a", None)])
def test_a_request_is_refused_when_local_app_data_changed(tmp_path, before, now):
    body, game = Checkout(tmp_path, True)
    two = FakeMcc(tmp_path / "two")
    config = {"mccDir": two, "launchMode": "exe"}
    if now:
        config["localAppData"] = now.replace("{tmp}", str(tmp_path))
    (game / "config.json").write_text(json.dumps(config), encoding="utf-8")
    started = "$null" if before is None else Quote(before.replace("{tmp}", str(tmp_path)))
    body = f"$mccDir = {Quote(two)}\n$localAppData = {started}\n" + body + "$result = (Get-RequestConfig).mccDir"
    assert "localAppData of build\\game\\config.json changed" in Run(tmp_path, body)["error"]


def test_the_loop_passes_the_settings_of_the_request_to_what_uses_them():
    with open(WATCHER, encoding="utf-8") as file:
        text = file.read()
    loop = text[text.index("while ($true)"):]
    calls = re.findall(r"\b(Sync-Presets|Sync-Clips|Start-Python|Start-Mcc)\b([^)\n}]*)", loop)
    assert {name for name, _ in calls} == {"Sync-Presets", "Sync-Clips", "Start-Python", "Start-Mcc"}
    assert all("$config" in arguments for _, arguments in calls), calls
    assert "$localAppData = $config.localAppData" in text[:text.index("while ($true)")]


def test_the_instance_folder_is_prepared_before_a_request_uses_it():
    with open(WATCHER, encoding="utf-8") as file:
        text = file.read()
    step = "if ($req.kind -in 'deploy', 'launch', 'python') { Initialize-ArtemisFolder $config $env:LOCALAPPDATA }"
    assert 0 < text.index("Assert-Free }") < text.index(step) < text.index("switch ($req.kind)")
    assert "Join-Path $env:LOCALAPPDATA 'Artemis" not in text


def Crashing(tmp_path, local, *others):
    """Save-Crash of a watcher whose user folders are under tmp_path, with a crash log in the user's and in the instance's."""
    for folder, owner in ((tmp_path / "real", "user"), (tmp_path / "local", "instance")):
        logs = folder / "MCC" / "Saved" / "Logs"
        logs.mkdir(parents=True)
        (logs / "MCC.log").write_text(owner, encoding="ascii")
        (logs / f"{owner}.log").write_text(owner, encoding="ascii")
    (tmp_path / "game").mkdir()
    (tmp_path / "one").mkdir()
    # C:\CrashDumps is the one place that is not under a variable.
    return (FakeProcesses(*others) + Functions("Get-Mcc", "Save-Crash", "Write-Json") +
            "function Test-Path { param($Path) $Path -ne 'C:\\CrashDumps' -and (Microsoft.PowerShell.Management\\Test-Path $Path) }\n"
            f"$env:LOCALAPPDATA = {Quote(tmp_path / 'real')}\n$env:USERPROFILE = {Quote(tmp_path / 'user')}\n"
            f"$game = {Quote(tmp_path / 'game')}\n$mccDir = {Quote(tmp_path / 'one')}\n"
            f"$localAppData = {Quote(tmp_path / 'local') if local else '$null'}\n"
            "$script:launchedAt = (Get-Date).AddMinutes(-5)\n$script:crashes = 0\nSave-Crash\n$result = $script:crashes")


def Saved(tmp_path):
    """The folder Save-Crash wrote and its files.json, with the copied paths relative to tmp_path."""
    folder, = (tmp_path / "game" / "crashes").iterdir()
    files = json.loads((folder / "files.json").read_text(encoding="utf-8-sig"))
    return folder, files["shared"], sorted(os.path.relpath(p, tmp_path) for p in files["copied"])


@pytest.mark.parametrize("others, shared", [((), False), (((7, "{tmp}\\two"),), True), (((8, None),), True)])
def test_a_crash_says_whether_another_mcc_was_running(tmp_path, others, shared):
    others = [(pid, None if path is None else Exe(path.replace("{tmp}", str(tmp_path)))) for pid, path in others]
    assert Run(tmp_path, Crashing(tmp_path, False, *others)) == 1
    _, said, copied = Saved(tmp_path)
    assert said is shared
    assert copied == ["real\\MCC\\Saved\\Logs\\MCC.log", "real\\MCC\\Saved\\Logs\\user.log"]


def test_a_crash_of_an_instance_also_copies_its_own_folders(tmp_path):
    assert Run(tmp_path, Crashing(tmp_path, True)) == 1
    folder, _, copied = Saved(tmp_path)
    assert copied == ["local\\MCC\\Saved\\Logs\\MCC.log", "local\\MCC\\Saved\\Logs\\instance.log",
                      "real\\MCC\\Saved\\Logs\\MCC.log", "real\\MCC\\Saved\\Logs\\user.log"]
    assert (folder / "MCC.log").read_text() == "instance"
