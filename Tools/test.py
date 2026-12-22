"""
test.py
Builds a test project through the build watcher (Tools/build_watcher.bat, open on the Windows side), runs its exe with GoogleTest
JSON output and prints a compact summary: how many passed, failed (file:line and message) and were skipped (reason).

    python Tools/test.py                              Release|x64 build + run of Artemis/7_Tests/Tests/Artemis.Tests.
    python Tools/test.py --config Debug|x64           Other configuration.
    python Tools/test.py --project PATH --exe PATH    Another test project and its exe (paths relative to the repo).
    python Tools/test.py --filter "Suite.*"           Passed to the exe as --gtest_filter.
    python Tools/test.py --disabled --filter "DISABLED_Suite.*"   Also runs the DISABLED_ tests (--gtest_also_run_disabled_tests).
    python Tools/test.py --wait ID                    Keep waiting for a build that outlived --timeout (the id is printed).
    python Tools/test.py --python                     pytest of Tools/Tests (DA0173) in the shell where this runs, no watcher. Not
                                                      combined with --project/--exe/--config. Needs pytest: pip install --user pytest.

    -n N   cap on lines printed (default 40; 0 = no cap)

Exit code: 0 every test passed (skipped ones do not count), 1 a test failed, 2 the project did not compile (or the exe did not
run, or ran no test, or its exit code disagrees with the JSON), 3 the watcher is not running, 4 a LiveChat message arrived (the build keeps going, resume with --wait), 5 still building.
With --python: 0 every test passed, 1 a test failed, 2 anything else (pytest missing, collection error, usage error).
"""
import argparse, importlib.util, json, os, re, subprocess, sys, time, uuid
import build, livechat

DEFAULT_PROJECT = "Artemis/7_Tests/Tests/Artemis.Tests.vcxproj"
DEFAULT_CONFIG = "Release|x64"
PYTHON_TESTS = "Tools/Tests"
DEFAULT_EXE = "build/{platform}/{configuration}/Artemis.Tests.exe"
RESULTS = "build/watch/tests.json"
RUN_LOG = "run.log"


def ReadText(name):
    try:
        with open(os.path.join(build.WATCH, name), encoding="utf-8-sig", errors="replace") as handle:
            return handle.read()
    except OSError:
        return ""


def SkipReasons(log):
    """Reason of each skipped test, from the run log: the text between 'file(line): Skipped' and '[  SKIPPED ] Suite.Test'."""
    reasons = {}
    log = log.replace("\r", "")
    for match in re.finditer(r"^(?P<where>[^\n]*?(?:\(\d+\)|:\d+)): Skipped[ \t]*\n(?P<reason>(?s:.*?))\n?\[  SKIPPED \] (?P<name>[\w./]+)", log, re.M):
        reasons[match.group("name")] = " ".join(match.group("reason").split())
    return reasons


def Evaluate(data, runExitCode, reasons=None, filter=None):
    """Pure verdict of a GoogleTest JSON (already parsed) and the exe exit code -> (exit code, lines to print).
    0 every test passed or was skipped, 1 a test failed, 2 the run cannot be trusted (no testsuites, no case, exit code without failure)."""
    reasons = reasons or {}
    suites = data.get("testsuites") if isinstance(data, dict) else None
    if not isinstance(suites, list):
        return 2, ["malformed " + RESULTS + ": no testsuites."]
    passed, failed, skipped = 0, [], []
    for suite in suites:
        for case in suite.get("testsuite", []):
            name = f"{suite.get('name')}.{case.get('name')}"
            if case.get("failures"):
                failed.append((name, case["failures"]))
            elif case.get("result") == "SKIPPED" or case.get("status") == "NOTRUN":
                skipped.append((name, reasons.get(name, "")))
            else:
                passed += 1
    if passed + len(failed) + len(skipped) == 0:
        return 2, ["no test ran" + (": the filter matched no test." if filter else ".")]
    lines = [f"Tests: {passed} passed, {len(failed)} failed, {len(skipped)} skipped ({data.get('time', '?')})."]
    for name, failures in failed:
        for failure in failures:
            text = failure.get("failure", "").replace("\r", "")
            first, _, rest = text.partition("\n")
            lines.append(f"  FAILED {name}: {build.Relative(first)}: {' '.join(rest.split())[:200]}")
    for name, reason in skipped:
        lines.append(f"  SKIPPED {name}: {reason or '(no reason in the run log)'}")
    if runExitCode != 0 and not failed:
        lines.insert(1, f"the exe exited with {runExitCode} but the JSON lists no failure.")
        return 2, lines
    return (1 if failed else 0), lines


def Summarize(args, started, runExitCode=0):
    try:
        mtime = os.path.getmtime(os.path.join(build.ROOT, RESULTS))
        with open(os.path.join(build.ROOT, RESULTS), encoding="utf-8-sig") as handle:
            data = json.load(handle)
    except (OSError, ValueError):
        print("The exe ran but wrote no readable " + RESULTS + ". Last lines of the run log:")
        for line in [l for l in ReadText(RUN_LOG).splitlines() if l.strip()][-10:]:
            print("    " + line[:200])
        return 2
    if mtime < started - 2:
        print(f"{RESULTS} is older than this run: the exe did not write it.")
        return 2
    code, lines = Evaluate(data, runExitCode, SkipReasons(ReadText(RUN_LOG)), args.filter)
    for line in lines[:args.n] if args.n else lines:
        print(line)
    if args.n and len(lines) > args.n:
        print(f"... {len(lines) - args.n} more lines (-n 0 for all)")
    return code


def RunPython(args):
    """pytest over Tools/Tests from the root of the project, with the python that runs this script (no build watcher)."""
    if importlib.util.find_spec("pytest") is None:
        print("pytest is not installed for " + sys.executable + ": pip install --user pytest")
        return 2
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
    done = subprocess.run([sys.executable, "-m", "pytest", PYTHON_TESTS, "-q", "-p", "no:cacheprovider"], cwd=build.ROOT, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    lines = done.stdout.splitlines()
    for line in lines[-args.n:] if args.n else lines:
        print(line)
    return done.returncode if done.returncode in (0, 1) else 2


def Wait(id, timeout):
    start = time.time()
    while time.time() - start < timeout:
        result = build.ReadJson("result.json")
        if result and result.get("id") == id:
            return result
        if time.time() - start > 12:
            status = build.ReadJson("status.json")
            if not status or status.get("id") != id:
                print("The build watcher did not pick up the request: ask the user to open Tools\\build_watcher.bat.")
                print(f"The request stays queued: once it is open, run python Tools/test.py --wait {id}")
                sys.exit(3)
        livechat.Interrupt(f"python Tools/test.py --wait {id}")
        time.sleep(2)
    print(f"Still building after {timeout} s. Run: python Tools/test.py --wait {id}")
    sys.exit(5)


def Finish(result, args, started):
    if result.get("exitCode") != 0:
        build.Report(result, args)
        print("The test project did not compile.")
        return 2
    if "runExitCode" not in result:
        print("The build is ok but the watcher did not run the exe (is it an old watcher? close and reopen build_watcher.bat).")
        return 2
    code = Summarize(args, started, result["runExitCode"])
    print(f"(build {result.get('seconds')} s, run {result.get('runSeconds')} s, exe exit code {result.get('runExitCode')})")
    return code


def Main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--python", action="store_true", help="run the pytest tests of Tools/Tests instead of the C++ ones")
    parser.add_argument("--config", default=DEFAULT_CONFIG)
    parser.add_argument("--project", default=DEFAULT_PROJECT)
    parser.add_argument("--exe")
    parser.add_argument("--filter")
    parser.add_argument("--disabled", action="store_true", help="also run the DISABLED_ tests (--gtest_also_run_disabled_tests)")
    parser.add_argument("--wait")
    parser.add_argument("--timeout", type=int, default=170)
    parser.add_argument("-n", type=int, default=40)
    args = parser.parse_args()
    args.warnings = False
    if args.python:
        if args.exe or args.project != DEFAULT_PROJECT or args.config != DEFAULT_CONFIG:
            parser.error("--python is not combined with --project, --exe or --config")
        return RunPython(args)
    os.makedirs(build.WATCH, exist_ok=True)
    started = time.time()

    if args.wait:
        return Finish(Wait(args.wait, args.timeout), args, started - args.timeout)
    configuration, _, platform = args.config.partition("|")
    platform = platform or "x64"
    exe = args.exe or DEFAULT_EXE.format(platform=platform, configuration=configuration)
    runArguments = ["--gtest_output=json:" + RESULTS]
    if args.filter:
        runArguments.append("--gtest_filter=" + args.filter)
    if args.disabled:
        runArguments.append("--gtest_also_run_disabled_tests")
    id = time.strftime("%Y%m%d-%H%M%S-") + uuid.uuid4().hex[:6]
    request = {"id": id, "configuration": configuration, "platform": platform, "target": "Build",
               "project": args.project.replace("\\", "/"), "run": {"exe": exe.replace("\\", "/"), "args": runArguments}}
    with open(os.path.join(build.WATCH, "request.json"), "w", encoding="utf-8") as handle:
        json.dump(request, handle)
    return Finish(Wait(id, args.timeout), args, started)


if __name__ == "__main__":
    sys.exit(Main())
