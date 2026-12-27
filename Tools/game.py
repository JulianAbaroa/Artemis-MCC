"""
game.py
Drives the in-game test bench (Diseno/11, DA0129) from the device shell: deploys the DLL and launches MCC through the game watcher
(Tools/game_watcher.bat, open on the Windows side), queues scenarios for Artemis (BenchService) and prints their reports in a few
lines. Every wait is capped at --timeout seconds (default 170, below the shell limit); when it runs out the command says how to
keep waiting.

    python Tools/game.py status                  Watcher, MCC and Artemis state in one line each.
    python Tools/game.py deploy [--launch]       Close MCC, copy build/x64/Release/wtsapi32.dll (+pdb) and optionally launch.
    python Tools/game.py launch | kill           Start MCC (Steam, no EAC) / close it.
                                                 deploy --launch and launch go on to the lobby (next command); --no-lobby leaves MCC at its first screen.
    python Tools/game.py lobby                   Take MCC from its first screen, its main menu or its Theater to the Reach custom games lobby, without hands (RE.LOBBY), and wait for it.
                                                 Artemis only does it for this request (build/game/lobby.txt): MCC opened by hand is never navigated.
    python Tools/game.py theater | menu          The same for the Theater of Reach and for the main menu of MCC, also from the custom games lobby. Never out of a game.
    python Tools/game.py film PATH.mov|.film     Open a film of the theater of Reach by its path, from any folder, and wait until it plays (BOT4). MCC must be in its menus, the custom games lobby too.
                                                 Artemis copies it to the films of MCC, and first keeps in the folder ArtemisFilmBackup of LOCALAPPDATA every film of yours MCC could delete. Writes build/game/film.txt.
    python Tools/game.py films PATH.mov|.film... | LIST.txt [--speed N] [--limit S]
                                                 Record the .gmatch of each film, one after the other and without hands (BOT4): opens it as "film" does, plays it at x N (0.1 to 10, default the
                                                 speed that is set), leaves it at its end and goes on with the next. LIST.txt has a path per line. A film that takes more than S seconds
                                                 (default 3600) is left. A bad film does not stop the rest. Prints how each one went: Saved with its .gmatch, Closed (MCC closed it at its
                                                 first frame), NotListed (MCC does not show it), Failed or Cancelled. Exit 0 only if all were Saved.
    python Tools/game.py films [--cancel]        Keep waiting for the films of the last request and print how they went / leave the film that is playing and open no more.
    python Tools/game.py info                    config.ini of Artemis, artemis_bench.txt next to the DLL and the recorded match configs on disk.
    python Tools/game.py wait loaded|lobby|exit  Wait until Artemis is loaded, the Reach custom games lobby is open, or MCC is gone.
    python Tools/game.py run FILE [--no-wait]    Queue a scenario (JSON, Diseno/11 sec. 9) and wait for its report.
    python Tools/game.py film_speed N            Speed of the films of the theater from now on, 0.1 to 10 (0 = the one of the theater). Not saved: ask again
                                                 after MCC restarts. It needs Artemis loaded, and waits for the scenario that is running, if any. The same key goes at the top of a scenario: "film_speed": 8.
    python Tools/game.py report [ID]             Print a report again (default: the last one).
    python Tools/game.py skip [--match N]        End the running match as if it had reached its limit (end "skipped", a clean end). Without
                                                 --match it is the Running match of state.json (FAIL if none); with it, match N (1-based) of
                                                 the current scenario, also while it loads. Writes build/game/skip.txt ("<scenario id> <N>")
                                                 and waits up to 30 s for the bench to move on.
    python Tools/game.py cancel [ID]             End the running scenario: the match in course ends as "cancelled" (a clean end) and the matches left
                                                 are not played (end "cancelled", no checks); the report is written. Without ID it is the scenario of
                                                 state.json (FAIL if none runs). Writes build/game/cancel.txt ("<scenario id>"), waits up to 60 s.
    python Tools/game.py log [-n N] [--all] [--grep RE]   Last WARNING/ERROR lines of the Artemis log (--all: every line).
    python Tools/game.py crashes                 Crashes saved by the watcher.
    python Tools/game.py export                  Compile Tools/scenarios/*.json for the bench panel of the Simulation tab.
    (deploy and run also compile Data/Presets with Tools/presets.py and have the watcher copy them to the storage folder.)
    python Tools/game.py py SCRIPT [ARGS...] [--no-wait]   Run a script of Agent/ with the Windows venv (DA0137) and print its output.
    python Tools/game.py py --id ID [--wait]     Print (or keep waiting for) the output of an earlier run.

A match of a scenario may record the TickDump (Diseno/15): "tickdump": true writes the .tdump of the match, "tickdump": "full" the .tdump
and the .sdump (any other value is an error of the scenario). The report lists them as "tickdump" and "snapshot" and prints, per match,
the records, the dropped ticks and the size of the .tdump.

When a match records the TickDump, the report runs the general invariants on its .tdump (python Tools/tickdump.py assert NAME --json, through the
python request of the watcher, because the file is in the TickDumps folder of the Windows side) and prints PASS or the failing rules under the match.
A match that fails them, or whose assert cannot run, makes the scenario FAIL with the reason tickdump-assert. An assert that is still running
(exit 2) is resumed with game.py py --id ID --wait.

Exit code: 0 ok, 1 failed (request or scenario), 2 still waiting (run the same wait again), 3 the watcher is not running,
4 a LiveChat message arrived (Tools/livechat.py; it is printed with the command that resumes the wait).
"""
import argparse, glob, json, ntpath, os, re, sys, time, uuid
from datetime import datetime, timezone
import livechat, presets

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, "build", "game")


def ReadJson(path):
    try:
        with open(path if os.path.isabs(path) else os.path.join(GAME, path), encoding="utf-8-sig") as handle:
            return json.load(handle)
    except (OSError, ValueError):
        return None


def WriteJson(name, value):
    path = os.path.join(GAME, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".tmp", "w", encoding="utf-8") as handle:
        json.dump(value, handle, indent=1)
    os.replace(path + ".tmp", path)


def Age(stamp):
    if not stamp:
        return None
    try:
        moment = datetime.fromisoformat(re.sub(r"(\.\d{6})\d+", r"\1", stamp).replace("Z", "+00:00"))
    except ValueError:
        return None
    now = datetime.now(moment.tzinfo) if moment.tzinfo else datetime.now()
    return (now - moment).total_seconds()


def Watcher():
    state = ReadJson("watcher.json")
    if not state:
        return None
    age = Age(state.get("heartbeat"))
    return state if age is not None and age < 10 else None


def NeedWatcher():
    state = Watcher()
    if not state:
        print("The game watcher is not running: ask the user to open Tools\\game_watcher.bat.")
        sys.exit(3)
    return state


def Bench():
    state = ReadJson("state.json")
    if not state:
        return None
    age = Age(state.get("heartbeat"))
    state["_alive"] = age is not None and age < 10
    return state


def Send(kind, id=None, **extra):
    """Writes a request for the watcher and waits up to 60 s for its answer. return: (ok, message), message None when it did not answer."""
    NeedWatcher()
    id = id or time.strftime("%Y%m%d-%H%M%S-", time.gmtime()) + uuid.uuid4().hex[:6]
    WriteJson("request.json", dict(id=id, kind=kind, **extra))
    start = time.time()
    while time.time() - start < 60:
        result = ReadJson("result.json")
        if result and result.get("id") == id:
            return bool(result.get("ok")), result.get("message")
        time.sleep(1)
    return False, None


def Request(kind, id=None, **extra):
    ok, message = Send(kind, id, **extra)
    if message is None and not ok:
        print(f"{kind}: no answer from the watcher in 60 s.")
        return 1
    print(f"{kind}: {'ok' if ok else 'FAILED'}: {message}")
    return 0 if ok else 1


def Status():
    watcher = Watcher()
    if not watcher:
        print("watcher: NOT RUNNING (Tools\\game_watcher.bat)")
    else:
        print(f"watcher: ok | MCC {'running pid ' + str(watcher.get('pid')) if watcher.get('mccRunning') else 'not running'}"
              f" | artemis loaded since launch: {watcher.get('artemisLoaded')} | crashes: {watcher.get('crashes')}"
              f" (last {watcher.get('lastCrash')})")
        if watcher.get("mccDir"):
            print(f"  mccDir: {watcher['mccDir']}")
    bench = Bench()
    if not bench:
        print("bench: no state.json (Artemis with BenchService not loaded yet)")
    else:
        keys = ["phase", "lobbyReady", "scenario", "match", "matchIndex", "matchCount", "tick", "engineStarts", "engineDestroys"]
        print(f"bench: {'alive' if bench['_alive'] else 'STALE'} | " + " | ".join(f"{k} {bench.get(k)}" for k in keys if k in bench))
        print(f"  last launch: {bench.get('lastLaunch') or '-'} | last leave: {bench.get('lastLeave') or '-'}")
        print(f"  configs: {', '.join(bench.get('configs') or []) or 'none'}")
    return 0 if watcher else 3


def Condition(what):
    watcher, bench = Watcher(), Bench()
    if what == "loaded":
        return bool(bench and bench["_alive"]) or bool(watcher and watcher.get("artemisLoaded"))
    if what == "lobby":
        return bool(bench and bench["_alive"] and bench.get("lobbyReady"))
    if what == "exit":
        return bool(watcher and not watcher.get("mccRunning"))
    raise SystemExit(f"unknown condition {what}")


def Wait(what, timeout):
    NeedWatcher()
    start = time.time()
    while time.time() - start < timeout:
        if Condition(what):
            print(f"wait {what}: ok after {round(time.time() - start)} s")
            return 0
        if what != "exit" and not (Watcher() or {}).get("mccRunning") and time.time() - start > 20:
            print(f"wait {what}: MCC is not running")
            return 1
        livechat.Interrupt(f"python Tools/game.py wait {what}")
        time.sleep(2)
    print(f"wait {what}: still waiting after {timeout} s (run the same command again)")
    return 2


def Ask(command, text, look, timeout, is_launched, sleep, now, file=None):
    """Asks Artemis to open something of MCC by writing <file or command>.txt ("<request id>" and then `text`) and follows it up to `timeout` s. The state.json of a
    process that ended still looks alive for a few seconds, so nothing is read from it until its heartbeat moves. The request is written ONCE: if Artemis
    stops showing it, MCC was restarted, maybe by hand, and that one must not be navigated. For the same reason it is only for the MCC that runs now (its pid
    in watcher.json), or the one that was just launched (is_launched). A wait that ends early (timeout, Ctrl+C, LiveChat) does not cancel a request Artemis
    took: it ends alone.
    look(state, id): (what state.json says, a text for it). "ready" ends well, "failed" ends badly, "working" is this request on its way, "other" another one
    that must end first, "unknown" a build that cannot do it, None nothing about this request.
    return: 0 it is open, 1 FAIL (with the reason), 2 still working on it, 3 the watcher stopped."""
    id = time.strftime("%Y%m%d-%H%M%S-", time.gmtime()) + uuid.uuid4().hex[:4]
    target = os.path.join(GAME, (file or command) + ".txt")
    first, first_watcher = (Bench() or {}).get("heartbeat"), (Watcher() or {}).get("heartbeat")
    start, last, seen, pid = now(), "Artemis is not loaded yet", None, None
    watched = start
    try:
        while now() - start < timeout:
            watcher = Watcher()
            if watcher:
                watched = now()
            elif now() - watched > 15:
                print(f"{command} FAIL: the game watcher stopped, so nothing says which MCC is running. Ask the user to open Tools\\game_watcher.bat.")
                return 3
            if watcher and watcher.get("heartbeat") != first_watcher:
                current = watcher.get("pid") if watcher.get("mccRunning") else None
                if pid and current != pid:
                    print(f"{command} FAIL: MCC was closed or restarted. Run this again if you want the {command}")
                    return 1
                pid = current
                if not pid and (not is_launched or now() - start > 60):
                    print(f"{command} FAIL: MCC is not running")
                    return 1
            state = Bench()
            if pid and state and state["_alive"] and state.get("heartbeat") != first:
                what, message = look(state, id)
                if what == "ready":
                    print(f"{command} ok after {round(now() - start)} s")
                    return 0
                if what == "unknown":
                    print(f"{command} FAIL: this wtsapi32.dll does not know how to open the {command} (deploy the current build)")
                    return 1
                if state.get("scenario"):
                    print(f"{command} FAIL: the scenario {state['scenario']} is running")
                    return 1
                if what == "working":
                    last, seen = message, now()
                elif what in ("failed", "other"):
                    print(f"{command} FAIL: {message}")
                    return 1
                elif seen is None:
                    seen = now()
                    with open(target + ".tmp", "w", encoding="utf-8", newline="\n") as handle:
                        handle.write(id + "\n" + text)
                    os.replace(target + ".tmp", target)
                elif now() - seen > 10:
                    print(f"{command} FAIL: Artemis does not show the request (was MCC restarted?). Run this again if you want the {command}")
                    return 1
            livechat.Interrupt(f"python Tools/game.py {command}")
            sleep(1)
    finally:
        # A request nobody took must not wait for the next MCC, which the user may open by hand.
        try:
            os.remove(target)
        except OSError:
            pass
    print(f"{command}: still working after {timeout:g} s ({last}). Run: python Tools/game.py {'status' if command == 'film' else command}")
    return 2


def Lobby(timeout=170.0, is_launched=False, sleep=time.sleep, now=time.time, target="lobby"):
    """Asks Artemis to open the custom games lobby of Reach and waits for lobbyReady (Ask), or the Theater ("theater") or the main menu ("menu"), and waits until
    it says so. A request for the same already being served is followed instead of making another."""
    followed = set()

    def Look(state, id):
        request = state.get("lobbyOpen")
        if (state.get("film") or {}).get("working"):
            return "other", "films are being opened. Wait for them (films) or cancel them (films --cancel)."
        # Before lobbyReady: it takes MCC out of the lobby as soon as it can.
        if request and request.get("state") == "Working" and request.get("target", "lobby") != target:
            return "other", f"a request for the {request['target']} is being served. Wait for it."
        if target == "lobby" and state.get("lobbyReady"):
            return "ready", ""
        # A build without targets would open the lobby for any request.
        if request is None or (target != "lobby" and "target" not in request):
            return "unknown", ""
        if request.get("state") == "Working":
            followed.add(request.get("id"))
            return "working", request.get("message")
        if request.get("id") == id or request.get("id") in followed:
            if target != "lobby" and request.get("state") == "Ready":
                return "ready", ""
            return "failed", f"{request.get('message')} MCC stays as it is: open the {target} by hand, or run this again."
        return None, ""

    return Ask(target, "" if target == "lobby" else target + "\n", Look, timeout, is_launched, sleep, now, "lobby")


def FilmPath(path):
    """return: the path of a film as the DLL reads it, None if it is not one."""
    if not re.match(r"[A-Za-z]:[\\/]", path or ""):
        path = os.path.abspath(path or "")
    return path if path.lower().endswith((".mov", ".film")) and "\n" not in path else None


def Film(path, timeout=170.0, sleep=time.sleep, now=time.time):
    """Asks Artemis to open a film of the Theater by its path and waits until it plays (BOT4, Ask). The path is one of Windows, read by the DLL."""
    film_path = FilmPath(path)
    if film_path is None:
        print(f"film FAIL: {path} is not a .mov or .film file")
        return 1

    def Look(state, id):
        film = state.get("film")
        if film is None:
            return "unknown", ""
        if film.get("id") != id:
            return ("other", "another film is being opened. Wait for it.") if film.get("working") else (None, "")
        if film.get("working"):
            return "working", film.get("message")
        return ("ready", "") if film.get("state") == "Playing" else ("failed", film.get("message"))

    return Ask("film", "open\n" + film_path + "\n", Look, timeout, False, sleep, now)


def ReadFilmList(names):
    """return: the paths of the films of the command line, where a .txt is a list with a path per line."""
    films = []
    for name in names:
        if name.lower().endswith(".txt"):
            with open(name, encoding="utf-8-sig") as handle:
                films += [line.strip().strip('"') for line in handle if line.strip()]
        else:
            films.append(name)
    return films


def PrintFilms(film):
    """Prints how each film of the last request went. return: 0 if all were saved, 1 if not."""
    jobs = film.get("jobs") or []
    for job in jobs:
        print(f"  {job.get('state'):<9} {ntpath.basename(job.get('film') or '')}: {job.get('message') or '-'}" + (f" -> {job['match']}" if job.get("match") else "") +
              (f" + {job['poses']}" if job.get("poses") else ""))
    saved = sum(job.get("state") == "Saved" for job in jobs)
    print(f"films {'ok' if jobs and saved == len(jobs) else 'FAIL'}: {saved} of {len(jobs)} saved")
    return 0 if jobs and saved == len(jobs) else 1


def Films(names, speed=0.0, limit=3600, timeout=170.0, sleep=time.sleep, now=time.time):
    """Asks Artemis to record a list of films (BOT4, Ask) and waits until the last one is over, or up to `timeout` s: Artemis goes on alone and FollowFilms
    waits again."""
    try:
        films = ReadFilmList(names)
    except (OSError, UnicodeDecodeError) as error:
        print(f"films FAIL: {error}")
        return 1
    bad = [film for film in films if FilmPath(film) is None]
    if bad or not 1 <= len(films) <= MAX_FILMS:
        print(f"films FAIL: {bad[0] + ' is not a .mov or .film file' if bad else f'from 1 to {MAX_FILMS} films, not {len(films)}'}")
        return 1
    if not (speed == 0 or MIN_FILM_SPEED <= speed <= MAX_FILM_SPEED) or not 1 <= limit <= MAX_FILM_LIMIT:
        print(f"films FAIL: the speed goes from {MIN_FILM_SPEED} to {MAX_FILM_SPEED} and the limit from 1 to {MAX_FILM_LIMIT} s")
        return 1

    def Look(state, id):
        film = state.get("film")
        if film is None or "jobs" not in film:
            return "unknown", ""
        if film.get("id") == id:
            return "ready", ""
        return ("other", "other films are being opened. Wait for them (films) or cancel them (films --cancel).") if film.get("working") else (None, "")

    start = now()
    code = Ask("film", f"queue {speed:g} {limit}\n" + "".join(FilmPath(film) + "\n" for film in films), Look, timeout, False, sleep, now)
    return code or FollowFilms(max(1, timeout - (now() - start)), sleep, now)


def FollowFilms(timeout=170.0, sleep=time.sleep, now=time.time):
    """Waits until the films of the last request are over and prints how they went."""
    start, last = now(), None
    alive = start
    while True:
        state = Bench()
        if not state or not state["_alive"]:
            # One reading may fail while Artemis writes the file.
            if now() - alive >= 15:
                print("films FAIL: the bench does not answer (was MCC closed?)")
                return 1
            sleep(1)
            continue
        alive = now()
        film = state.get("film") or {}
        if not film.get("jobs"):
            print("films FAIL: no films were asked for since MCC started")
            return 1
        if not film.get("working"):
            return PrintFilms(film)
        step = f"film {film['current'] + 1} of {len(film['jobs'])}: {film.get('message')}"
        if step != last:
            print(step)
            last = step
        if now() - start >= timeout:
            print(f"films: still working after {timeout:g} s. Run: python Tools/game.py films")
            return 2
        livechat.Interrupt("python Tools/game.py films")
        sleep(1)


def CancelFilms(timeout=90.0, sleep=time.sleep, now=time.time):
    """Asks Artemis to leave the film that is playing and to open no more, and waits for it."""
    state = Bench()
    if not state or not state["_alive"] or not (state.get("film") or {}).get("working"):
        print("films FAIL: no films are being opened")
        return 1
    target = os.path.join(GAME, "film_cancel.txt")
    with open(target + ".tmp", "w", encoding="utf-8", newline="\n") as handle:
        handle.write("cancel\n")
    os.replace(target + ".tmp", target)
    code = FollowFilms(timeout, sleep, now)
    # The films end as Cancelled, so only one that goes on is a failure.
    return 0 if code == 1 and not ((Bench() or {}).get("film") or {}).get("working") else code


def AssertArguments(path):
    """(script, args) that run the general invariants on the .tdump of a match through the python request of the watcher. The file is in the TickDumps
    folder of the Windows side, which this shell cannot read: tickdump.py resolves the file name alone in that folder, like show."""
    return "Tools\\tickdump.py", ["assert", ntpath.basename(path.replace("/", "\\")), "--json"]


def RunPython(script, args, timeout):
    """Runs a script with the Windows python of the watcher. return: (exit code, stdout, stderr), exit None when the request failed or the run is still
    going after the timeout (then stdout is the id to resume with game.py py --id ID --wait). The watcher keeps ID.out and ID.err in GAME/python."""
    id = time.strftime("%Y%m%d-%H%M%S-", time.gmtime()) + uuid.uuid4().hex[:4]
    ok, message = Send("python", id=id, script=script, args=args)
    if not ok:
        return None, f"the watcher refused the run ({message})", ""
    start = time.time()
    while time.time() - start < timeout:
        state = ReadJson(os.path.join("python", id + ".json"))
        if state and state.get("done"):
            texts = []
            for suffix in ("out", "err"):
                try:
                    with open(os.path.join(GAME, "python", f"{id}.{suffix}"), encoding="utf-8", errors="replace") as handle:
                        texts.append(handle.read())
                except OSError:
                    texts.append("")
            return state.get("exit"), texts[0], texts[1]
        time.sleep(2)
    return None, id, ""


def InterpretAssert(code, out, err=""):
    """(status, lines) of the exit code, stdout and stderr of tickdump.py assert --json. status: pass (0), fail (1, the failing rules as lines),
    error (2 or anything else) or pending (the run did not finish: out is its id). An error, or a fail whose rules cannot be read, shows the last lines
    of stderr (the traceback of the script), then the ones of stdout."""
    if code == 0:
        return "pass", []
    tail = (err.strip().splitlines()[-8:] + out.strip().splitlines()[-4:]) if err.strip() else out.strip().splitlines()[-8:]
    if code == 1:
        lines = []
        try:
            report = json.loads(next(line for line in out.splitlines() if line.startswith("{")))
            for rule in report.get("rules", []):
                lines.append(f"{rule['name']}: {rule['count']} case(s)")
                lines += [f"  tick {c['tick']} handle {c['handle']} {c['detail']}".rstrip() for c in rule.get("cases", [])[:3]]
        except (StopIteration, ValueError, KeyError, TypeError):
            lines = []
        return "fail", lines or ["no rule could be read from the output:"] + tail
    return "error", tail or [f"exit {code} without output"]


def AssertTickDump(path, timeout=60, runner=RunPython):
    """Runs tickdump.py assert on the .tdump of a match. return: (status, lines) of InterpretAssert, or pending when it did not finish."""
    script, args = AssertArguments(path)
    code, out, err = runner(script, args, timeout)
    if code is None and not out.startswith("the watcher"):
        return "pending", [f"still running: python Tools/game.py py --id {out} --wait"]
    if code is None:
        return "error", [out]
    return InterpretAssert(code, out, err)


def TickDumpSummary(path):
    """One line about the .tdump of a match: records, dropped (sum of the records / footer) and size. The file is in the TickDumps
    folder of the storage folder: when this shell cannot read it, the line says how to (game.py py Tools/tickdump.py show NAME)."""
    local = path.replace("\\", "/")
    try:
        import tickdump
        dump = tickdump.Dump(local)
    except Exception as error:
        return f"(not read here: {type(error).__name__}; run: game.py py Tools/tickdump.py show {os.path.basename(local)})"
    dropped = sum(record.dropped for record in dump.records)
    footer = int(dump.footer["DroppedTicks"]) if dump.footer is not None else "no footer"
    return f"ticks={len(dump.records)} dropped={dropped} (footer {footer}) size={dump.size / 1e6:.1f} MB"


def PerfLines(perf):
    """The two lines of the perf block of a match (Bench report): where the wall clock of the run went. return: [] without a block."""
    if not perf:
        return []
    sweep, lockstep = perf.get("sweep_ms", {}), perf.get("lockstep", {})
    lines = [f"    perf: wall {perf.get('wall_ms_per_tick', 0):.2f} ms/tick | engine {perf.get('engine_ms', 0):.2f} | "
             f"read wait {perf.get('read_wait_ms', 0):.2f} | sweep avg/p50/p99/max {sweep.get('avg', 0):.2f}/{sweep.get('p50', 0):.2f}/"
             f"{sweep.get('p99', 0):.2f}/{sweep.get('max', 0):.2f} ms | lockstep {lockstep.get('waits', 0)} "
             f"avg {lockstep.get('avg_ms', 0):.2f} max {lockstep.get('max_ms', 0):.2f} ms"]
    if "object_slots_max" in perf:
        lines[0] += f" | object slots max {perf['object_slots_max']} objects max {perf.get('objects_max', 0)}"
    queue = perf.get("queue_depth")
    if queue is not None:
        lines[0] += (f" | capture {perf.get('capture_ms', 0):.2f} queue wait {perf.get('queue_wait_ms', 0):.2f} ms "
                     f"depth avg/max {queue.get('avg', 0):.2f}/{queue.get('max', 0)}")
    light = perf.get("light", {})
    if light.get("ticks"):
        lines[0] += f" | light {light['ticks']} ticks avg {light.get('avg_us', 0):.0f} max {light.get('max_us', 0):.0f} us"
    heaviest = sorted(perf.get("stages", {}).items(), key=lambda item: -item[1])[:6]
    if heaviest:
        lines.append("    stages: " + ", ".join(f"{name} {ms:.2f} ms" for name, ms in heaviest))
    return lines


def PrintReport(report, asserter=AssertTickDump):
    """Prints a report. A match with a tickdump gets the general invariants run on its .tdump (asserter): a match that fails them, or whose assert
    cannot run, makes the scenario FAIL with the reason tickdump-assert. return: 0 ok, 1 failed, 2 an assert is still running."""
    asserts = {}
    for match in report.get("matches", []):
        path = match.get("files", {}).get("tickdump")
        if path:
            asserts[match.get("index")] = asserter(path)
    statuses = [status for status, _ in asserts.values()]
    is_failed = report.get("result") != "ok" or "fail" in statuses or "error" in statuses
    result = "fail" if is_failed and report.get("result") == "ok" else report.get("result", "?")
    message = report.get("message", "") + (" tickdump-assert" if "fail" in statuses or "error" in statuses else "")
    print(f"report {report.get('id')} ({report.get('scenario')}): {str(result).upper()}"
          f" | {report.get('seconds')} s | {message}")
    if report.get("cancelled"):
        print("  cancelled: the match in course was cut and the ones left were not played (end=cancelled)")
    for match in report.get("matches", []):
        timing = match.get("timing", {})
        print(f"  match {match.get('index')} {match.get('name')} [{match.get('config')}]: {str(match.get('result')).upper()}"
              f" end={match.get('end')} ticks={match.get('ticks')} "
              + " ".join(f"{k}={v}" for k, v in timing.items())
              + (f" ms/tick={1000 * timing['run'] / match['ticks']:.2f}" if match.get("ticks") and timing.get("run") else ""))
        for line in PerfLines(match.get("perf")):
            print(line)
        if match.get("end") == "launch-timeout":
            print("    hint: START was not taken. Is MCC on the Reach custom games screen, without a dialog open?"
                  " (any map and gametype, even none: Artemis skips the variants check, A15 2.19)")
        for check in match.get("checks", []):
            if not check.get("ok"):
                print(f"    FAIL {check.get('name')}: {check.get('detail')}")
        passed = sum(1 for c in match.get("checks", []) if c.get("ok"))
        if match.get("checks"):
            print(f"    checks: {passed}/{len(match['checks'])} ok")
        for line in match.get("log", [])[:8]:
            print(f"    log: {line[:180]}")
        if len(match.get("log", [])) > 8:
            print(f"    log: ... {len(match['log']) - 8} more lines")
        for name, path in match.get("files", {}).items():
            local = path.replace("\\", "/")
            index = local.lower().find("/build/game/")
            print(f"    {name}: {('build/game/' + local[index + len('/build/game/'):]) if index >= 0 else path}")
            if name == "tickdump":
                print(f"      {TickDumpSummary(path)}")
        if match.get("index") in asserts:
            status, lines = asserts[match.get("index")]
            print(f"    tickdump assert: {status.upper()}")
            for line in lines:
                print(f"      {line}")
    if is_failed:
        return 1
    return 2 if "pending" in statuses else 0


MATCH_KEYS = {"name", "config", "preset", "map", "locals", "bots", "roster", "rosters", "setups", "scale", "max_ticks", "max_seconds", "checks", "repeat", "actions", "requests",
              "probes", "tickdump", "events", "every_tick", "decodes", "inputs", "director", "local_spawn", "announcer", "poses", "match_data"}


MAX_TEAMS = 8

# Limits of Engine.Base.Film.Type.
MIN_FILM_SPEED = 0.1
MAX_FILM_SPEED = 10

# Limits of a request of films, as FilmQueueService reads them (BOT4).
MAX_FILMS = 500
MAX_FILM_LIMIT = 21600


def RosterLine(match_number, roster, what):
    """Words of a roster for BenchUIService (DA0284): the bots per team 0..7, then auto. roster = {"0": 7, "1": 8, "auto": 0}."""
    if not isinstance(roster, dict):
        raise ValueError(f"match {match_number}: {what} must be an object like " + '{"0": 7, "1": 8, "auto": 0}' + f", not {roster!r}")
    counts = [0] * MAX_TEAMS
    auto = 0
    for key, value in roster.items():
        if isinstance(value, bool) or not isinstance(value, int) or value < 0:
            raise ValueError(f"match {match_number}: {what} count of {key!r} must be an integer >= 0, not {value!r}")
        if str(key) == "auto":
            auto = value
        elif str(key).isdigit() and int(key) < MAX_TEAMS:
            counts[int(key)] = value
        else:
            raise ValueError(f"match {match_number}: {what} key {key!r} is not a team 0-{MAX_TEAMS - 1} or auto")
    return " ".join(str(count) for count in counts) + f" auto {auto}"


def RosterFromBots(match_number, bots):
    """The roster of the bots shortcut: how many bots on each team, and how many on the team of the local player (null or auto)."""
    roster = {}
    for team in bots:
        key = "auto" if team in (None, "auto") else str(team)
        if key != "auto" and (not key.isdigit() or int(key) >= MAX_TEAMS):
            raise ValueError(f"match {match_number}: bots takes auto or a team 0-{MAX_TEAMS - 1}, not {team!r}")
        roster[key] = roster.get(key, 0) + 1
    return roster


def PresetWord(match_number, value):
    """The preset of a setup as BenchUIService reads it: a name ([a-z0-9_], up to 31 characters) or none."""
    preset = "none" if value is None else value
    if not isinstance(preset, str) or not re.fullmatch(r"[a-z0-9_]{1,31}", preset):
        raise ValueError(f"match {match_number}: preset '{preset}' is not a preset name ([a-z0-9_], up to 31 characters) or none")
    return preset


def MapWord(match_number, value, configs):
    """The map of a setup: the name of a recorded config whose map variant it is (Q98, DA0266), or none."""
    variant = "none" if value is None else value
    if not isinstance(variant, str) or not re.fullmatch(r"[A-Za-z0-9 _.-]{1,64}", variant) or variant != variant.strip():
        raise ValueError(f"match {match_number}: map '{variant}' is not the name of a recorded config (letters, digits, spaces, _ - ., up to 64) or none")
    if configs is not None and variant != "none" and variant not in configs:
        raise ValueError(f"match {match_number}: map '{variant}' is not a recorded config (have: {', '.join(configs) or 'none'})")
    return variant


SETUP_KEYS = {"preset", "map", "roster"}


def SetupFields(match_number, setup, configs, what):
    """The fields of one setup (DA0286) as BenchUIService reads them, "preset=x; map=y; roster=7 8 0 0 0 0 0 0 auto 0". A field left out
    is not written: the setup does not change it."""
    if not isinstance(setup, dict):
        raise ValueError(f"match {match_number}: {what} must be an object with preset, map and roster, not {setup!r}")
    unknown = set(setup) - SETUP_KEYS
    if unknown:
        raise ValueError(f"match {match_number}: {what} has unknown keys {sorted(unknown)} (preset, map, roster)")
    fields = []
    if "preset" in setup:
        fields.append("preset=" + PresetWord(match_number, setup["preset"]))
    if "map" in setup:
        fields.append("map=" + MapWord(match_number, setup["map"], configs))
    if "roster" in setup:
        fields.append("roster=" + RosterLine(match_number, setup["roster"], what + " roster"))
    if not fields:
        raise ValueError(f"match {match_number}: {what} changes nothing (give preset, map or roster)")
    return "; ".join(fields)


def FilmSpeedLine(speed):
    """The key of the speed of the films as BenchUIService reads it (BOT4)."""
    if isinstance(speed, bool) or not isinstance(speed, (int, float)) or not (speed == 0 or MIN_FILM_SPEED <= speed <= MAX_FILM_SPEED):
        raise ValueError(f"film_speed must be 0 (the speed of the theater) or a number from {MIN_FILM_SPEED} to {MAX_FILM_SPEED}, not {speed!r}")
    return f"film_speed {speed}"


def Compile(scenario, configs):
    """Turns the JSON scenario (Diseno/11 sec. 9) into the line format BenchUIService reads. Raises ValueError when it is wrong."""
    defaults = scenario.get("defaults", {})
    lines = [f"name {scenario.get('name', '')}"]
    if "film_speed" in scenario:
        lines.append(FilmSpeedLine(scenario["film_speed"]))
    count = 0
    for index, raw in enumerate(scenario.get("matches", [])):
        match = dict(defaults, **raw)
        # One way to say the bots at load per match: the one of the match itself replaces the one of the defaults (DA0284).
        if "roster" in raw and "bots" in raw:
            raise ValueError(f"match {index + 1}: roster and bots cannot go together (bots is a shortcut of roster)")
        if "roster" in raw:
            match.pop("bots", None)
        if "bots" in raw:
            match.pop("roster", None)
        if match.get("roster") is not None and "bots" in match:
            raise ValueError(f"match {index + 1}: roster and bots cannot go together (bots is a shortcut of roster)")
        if match.get("setups") and match.get("rosters"):
            raise ValueError(f"match {index + 1}: setups and rosters cannot go together (rosters is a shortcut of setups)")
        unknown = set(match) - MATCH_KEYS
        if unknown:
            raise ValueError(f"match {index + 1}: unknown keys {sorted(unknown)}")
        if match.get("tickdump") not in (None, False, True, "full"):
            raise ValueError(f"match {index + 1}: tickdump must be true (the .tdump) or \"full\" (.tdump and .sdump), not {match['tickdump']!r}")
        if match.get("every_tick", True) not in (True, False):
            raise ValueError(f"match {index + 1}: every_tick must be true or false, not {match['every_tick']!r}")
        if match.get("every_tick") is False and (match.get("tickdump") or match.get("events")):
            raise ValueError(f"match {index + 1}: every_tick false (sparse allowed, Q101) cannot go with tickdump or events")
        if not isinstance(match.get("local_spawn", True), bool):
            raise ValueError(f"match {index + 1}: local_spawn must be true or false, not {match['local_spawn']!r}")
        if not isinstance(match.get("poses", True), bool):
            raise ValueError(f"match {index + 1}: poses must be true or false, not {match['poses']!r}")
        if not isinstance(match.get("match_data", True), bool):
            raise ValueError(f"match {index + 1}: match_data must be true or false, not {match['match_data']!r}")
        announcer = match.get("announcer")
        if "announcer" in match and (isinstance(announcer, bool) or not isinstance(announcer, int) or not 0 <= announcer <= 100):
            raise ValueError(f"match {index + 1}: announcer must be a whole number from 0 to 100 (percent), not {announcer!r}")
        director = match.get("director")
        if director is not None and (not isinstance(director, str) or not director.strip() or any(c in director for c in "|\r\n")):
            raise ValueError(f"match {index + 1}: director must be the name of a sequence of the map (a non-empty string without | or line breaks), not {director!r}")
        if not match.get("config"):
            raise ValueError(f"match {index + 1}: no config")
        created = {d.get("name") for d in match.get("decodes", []) if isinstance(d, dict) and d.get("template")}
        if configs is not None and match["config"] not in configs and match["config"] not in created:
            raise ValueError(f"match {index + 1}: config '{match['config']}' is not recorded (have: {', '.join(configs) or 'none'})")
        for repeat in range(int(match.get("repeat", 1))):
            count += 1
            name = match.get("name") or match["config"]
            lines.append(f"match {name}" + (f" #{repeat + 1}" if int(match.get("repeat", 1)) > 1 else ""))
            lines.append(f"config {match['config']}")
            if "preset" in match:
                lines.append("preset " + PresetWord(index + 1, match["preset"]))
            if "map" in match:
                lines.append("map " + MapWord(index + 1, match["map"], configs))
            if "locals" in match:
                lines.append(f"locals {int(match['locals'])}")
            at_load = match.get("roster")
            if at_load is None and "bots" in match:
                at_load = RosterFromBots(index + 1, match["bots"])
            if at_load is not None:
                lines.append("roster " + RosterLine(index + 1, at_load, "roster"))
            # One setup per next round (DA0286): the rosters shortcut is the setups that only change the roster.
            setups = match.get("setups")
            if setups is not None and not isinstance(setups, list):
                raise ValueError(f"match {index + 1}: setups must be a list of objects with preset, map and roster")
            rosters = match.get("rosters")
            if rosters is not None and not isinstance(rosters, list):
                raise ValueError(f"match {index + 1}: rosters must be a list of rosters")
            if rosters:
                if at_load is None:
                    raise ValueError(f"match {index + 1}: rosters need a roster (or bots) at load: round 0 is checked against it")
                setups = [{"roster": roster} for roster in rosters]
            for setup in setups or []:
                lines.append("round_setup " + SetupFields(index + 1, setup, configs, "setups" if match.get("setups") else "rosters"))
            # Decodes of .mvar files (Q106): {"when": "lobby"|"match", "path": file, "compare_config": recorded config}. The path is an absolute Windows path (read by the DLL).
            # A film (BOT3) also takes "template", "name" and "movable".
            for decode in match.get("decodes", []):
                if not isinstance(decode, dict) or decode.get("when") not in ("lobby", "match") or not decode.get("path"):
                    raise ValueError(f"match {index + 1}: decodes takes objects with when (lobby or match), path and optionally compare_config")
                compare = decode.get("compare_config", "")
                if compare and configs is not None and compare not in configs:
                    raise ValueError(f"match {index + 1}: decode compare_config '{compare}' is not recorded (have: {', '.join(configs) or 'none'})")
                path = decode["path"]
                if not re.match(r"^[A-Za-z]:[\\/]", path):
                    raise ValueError(f"match {index + 1}: decode path must be an absolute Windows path (the DLL reads it), got '{path}'")
                if path.lower().endswith((".film", ".mov")):
                    # A film (BOT3): its map variant becomes the config "name", without its movable objects unless "movable" is true.
                    if not decode.get("name") or not decode.get("template") or (configs is not None and decode["template"] not in configs):
                        raise ValueError(f"match {index + 1}: a film needs a recorded template and a name")
                    if decode["name"] == decode["template"]:
                        raise ValueError(f"match {index + 1}: the config of a film cannot replace its template")
                    if compare or not isinstance(decode.get("movable", False), bool):
                        raise ValueError(f"match {index + 1}: a film takes movable (true or false) and no compare_config")
                    lines.append(f"create_film {decode['when']} {path}|{decode['template']}|{decode['name']}|{'all' if decode.get('movable') else 'still'}")
                elif decode.get("template"):
                    # create_config (Q106): the decode also makes the config "name" from the config "template"; compare_config then compares the whole file.
                    if not decode.get("name") or (configs is not None and decode["template"] not in configs):
                        raise ValueError(f"match {index + 1}: create needs a recorded template and a name")
                    lines.append(f"create_config {decode['when']} {path}|{decode['template']}|{decode['name']}|{compare}")
                else:
                    lines.append(f"decode_mvar {decode['when']} {path}|{compare}")
            if "scale" in match:
                lines.append(f"scale {float(match['scale'])}")
            if match.get("max_ticks"):
                lines.append(f"max_ticks {int(match['max_ticks'])}")
            if match.get("max_seconds"):
                lines.append(f"max_seconds {float(match['max_seconds'])}")
            for key in ("actions", "requests", "probes", "checks"):
                for item in match.get(key, []):
                    words = [item] if isinstance(item, str) else list(item)
                    lines.append(f"{key[:-1]} " + " ".join(str(w) for w in words))
            # Agent inputs (VW.9c.3 C): [players, from_tick, to_tick, d, {"move": [f, l], "look": [yaw, pitch], "level": [names], "edge": [names], "turn": rad}]
            # becomes one "input" line the bench reads: input <players> <from> <to> <d> move=f,l look=y,p level=a,b edge=a,b turn=r ("-" for no names).
            # The C++ side (BenchUIService::Parse, ParseAgentInputWords) validates control names, ranges and counts.
            for item in match.get("inputs", []):
                if not isinstance(item, list) or len(item) != 5 or not isinstance(item[4], dict):
                    raise ValueError(f"match {index + 1}: inputs takes [players, from_tick, to_tick, d, {{AgentInput}}]")
                players, first, last, window, fields = item
                if players not in ("all", "bots", "locals"):
                    raise ValueError(f"match {index + 1}: inputs players must be all, bots or locals, not {players!r}")
                unknown = set(fields) - {"move", "look", "level", "edge", "turn"}
                if unknown:
                    raise ValueError(f"match {index + 1}: inputs AgentInput has unknown keys {sorted(unknown)}")
                words = [str(players), str(int(first)), str(int(last)), str(int(window))]
                for key in ("move", "look"):
                    if key in fields:
                        words.append(f"{key}=" + ",".join(repr(float(v)) for v in fields[key]))
                for key in ("level", "edge"):
                    if key in fields:
                        words.append(f"{key}=" + (",".join(fields[key]) or "-"))
                if "turn" in fields:
                    words.append(f"turn={float(fields['turn'])!r}")
                lines.append("input " + " ".join(words))
            if match.get("tickdump"):
                lines.append("tickdump" + (" full" if match["tickdump"] == "full" else ""))
            if match.get("events"):
                lines.append("events")
            if match.get("every_tick") is False:
                lines.append("every_tick off")
            # Q128: the local player never spawns in this match (the spawn hook refuses his biped).
            if match.get("local_spawn") is False:
                lines.append("local_spawn off")
            # DA0426: the pose recorder is off in this match only (the speed measurements with and without it).
            if match.get("poses") is False:
                lines.append("poses off")
            # BOT1: the .gmatch recorder is on or off in this match only. Without the key the Workbench options say it.
            if "match_data" in match:
                lines.append("match_data " + ("on" if match["match_data"] else "off"))
            # RE.1: the volume of the announcer in this match, in percent.
            if announcer is not None:
                lines.append(f"announcer {announcer}")
            # VW.16: the director of the Viewer plays this sequence of the map's shot library from the load of the match.
            if director is not None:
                lines.append(f"director {director.strip()}")
    if not count and "film_speed" not in scenario:
        raise ValueError("the scenario has no matches")
    return "\n".join(lines) + "\n", count


def Export():
    """Compiles every Tools/scenarios/*.json into build/game/scenarios/<name>.txt, the files the Simulation tab can queue."""
    folder = os.path.join(GAME, "scenarios")
    os.makedirs(folder, exist_ok=True)
    failed = 0
    for source in sorted(glob.glob(os.path.join(ROOT, "Tools", "scenarios", "*.json"))):
        name = os.path.splitext(os.path.basename(source))[0]
        try:
            with open(source, encoding="utf-8-sig") as handle:
                text, count = Compile(json.load(handle), None)
        except ValueError as error:
            print(f"{name}: {error}")
            failed += 1
            continue
        target = os.path.join(folder, name + ".txt")
        with open(target + ".tmp", "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        os.replace(target + ".tmp", target)
        print(f"{name}: {count} matches -> build/game/scenarios/{name}.txt")
    return 1 if failed else 0


def Run(path, wait, timeout):
    NeedWatcher()
    with open(path, encoding="utf-8-sig") as handle:
        scenario = json.load(handle)
    return Queue(scenario, path, wait, timeout)


def Queue(scenario, path, wait, timeout):
    """Leaves a scenario in the inbox of the bench. path: where it comes from, for the messages."""
    bench = Bench()
    configs = bench.get("configs") if bench and bench["_alive"] else None
    try:
        text, count = Compile(scenario, configs)
    except ValueError as error:
        print(f"scenario {path}: {error}")
        return 1
    id = time.strftime("%Y%m%d-%H%M%S-", time.gmtime()) + uuid.uuid4().hex[:4]
    target = os.path.join(GAME, "inbox", id + ".txt")
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target + ".tmp", "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)
    os.replace(target + ".tmp", target)
    print(f"queued {id} ({scenario.get('name', os.path.basename(path))}, {count} matches)"
          + ("" if bench and bench["_alive"] else " - the bench is not alive yet, it runs when Artemis loads"))
    if not wait:
        return 0
    return WaitReport(id, timeout)


def Skip(match=None, timeout=30.0, scenario=None, sleep=time.sleep, now=time.time):
    """Asks the bench to end match `match` (1-based, matchIndex of state.json; default the Running one) of `scenario` (default the current one)
    by writing skip.txt, and waits up to `timeout` s until the bench shows another match, another scenario or the match left Running.
    The bench drops a request that does not name the running match, so a skip during Loading applies when THAT match reaches Running.
    return: 0 done, 1 FAIL (nothing to skip, or the bench did not move on)."""
    state = Bench()
    if not state or not state["_alive"]:
        print("skip FAIL: the bench does not answer (no fresh state.json)")
        return 1
    scenario = scenario or state.get("scenario")
    number = match if match is not None else int(state.get("matchIndex") or 0)
    if not scenario or number < 1 or (match is None and state.get("phase") != "Running"):
        print(f"skip FAIL: no match is Running (phase {state.get('phase')})")
        return 1
    phase, current, running = state.get("phase"), int(state.get("matchIndex") or 0), state.get("scenario")
    if running == scenario and current > number:
        print(f"skip ok: {scenario} match {number} is already over (the bench is at match {current})")
        return 0
    target = os.path.join(GAME, "skip.txt")
    with open(target + ".tmp", "w", encoding="utf-8", newline="\n") as handle:
        handle.write(f"{scenario} {number}\n")
    os.replace(target + ".tmp", target)
    start = now()
    while now() - start < timeout:
        sleep(0.5)
        state = Bench()
        if not state or not state["_alive"]:
            continue
        index = int(state.get("matchIndex") or 0)
        left = state.get("phase") != phase and not (phase in ("Launching", "Loading") and state.get("phase") == "Running")
        if state.get("scenario") != running or index != current or left:
            print(f"skip ok: {scenario} match {number} -> match {index} phase {state.get('phase')}")
            return 0
    print(f"skip FAIL: {scenario} match {number} still {state.get('phase') if state else '?'} after {timeout:g} s (request in build/game/skip.txt)")
    return 1


def Cancel(scenario=None, timeout=60.0, sleep=time.sleep, now=time.time):
    """Asks the bench to cancel `scenario` (default the one of state.json) by writing cancel.txt, and waits up to `timeout` s until state.json
    shows another scenario or none. The bench ends the running match as "cancelled" and does not play the ones left.
    return: 0 done, 1 FAIL (no scenario runs, or the bench did not finish it)."""
    state = Bench()
    if not state or not state["_alive"]:
        print("cancel FAIL: the bench does not answer (no fresh state.json)")
        return 1
    running = state.get("scenario")
    scenario = scenario or running
    if not scenario or (scenario == running and state.get("phase") == "Waiting"):
        print(f"cancel FAIL: no scenario is running (phase {state.get('phase')})")
        return 1
    if scenario != running:
        print(f"cancel ok: {scenario} is not running (the bench shows {running or 'no scenario'}), nothing written")
        return 0
    target = os.path.join(GAME, "cancel.txt")
    with open(target + ".tmp", "w", encoding="utf-8", newline="\n") as handle:
        handle.write(f"{scenario}\n")
    os.replace(target + ".tmp", target)
    start = now()
    while now() - start < timeout:
        sleep(0.5)
        state = Bench()
        if not state or not state["_alive"]:
            continue
        if state.get("scenario") != scenario:
            print(f"cancel ok: {scenario} ended, the bench shows {state.get('scenario') or 'no scenario'}")
            return 0
    print(f"cancel FAIL: {scenario} still running after {timeout:g} s (request in build/game/cancel.txt)")
    return 1


def WaitReport(id, timeout):
    start = time.time()
    while time.time() - start < timeout:
        report = ReadJson(os.path.join("report", id + ".json"))
        if report and report.get("done"):
            return PrintReport(report)
        livechat.Interrupt(f"python Tools/game.py report {id} --wait")
        time.sleep(3)
    bench = Bench() or {}
    print(f"still running after {timeout} s: phase {bench.get('phase')} match {bench.get('matchIndex')}/{bench.get('matchCount')}"
          f" tick {bench.get('tick')}. Run: python Tools/game.py report {id} --wait")
    return 2


def Log(n, every, pattern):
    try:
        with open(os.path.join(GAME, "Artemis.txt"), encoding="utf-8", errors="replace") as handle:
            lines = handle.read().splitlines()
    except OSError:
        print("no Artemis.txt copied yet")
        return 1
    if pattern:
        lines = [l for l in lines if re.search(pattern, l)]
    elif not every:
        lines = [l for l in lines if "WARNING" in l or "ERROR" in l]
    for line in lines[-n:]:
        print(line[:220])
    print(f"({len(lines)} matching lines, last {min(n, len(lines))} shown)")
    return 0


def PrintPython(id, n):
    for suffix in ("out", "err"):
        path = os.path.join(GAME, "python", f"{id}.{suffix}")
        try:
            with open(path, encoding="utf-8", errors="replace") as handle:
                lines = handle.read().splitlines()
        except OSError:
            continue
        if lines:
            print(f"--- {suffix} ({len(lines)} lines{', last ' + str(n) if len(lines) > n else ''})")
            print("\n".join(lines[-n:]))


def WaitPython(id, timeout, n):
    start = time.time()
    while time.time() - start < timeout:
        state = ReadJson(os.path.join("python", id + ".json"))
        if state and state.get("done"):
            PrintPython(id, n)
            print(f"python {id}: exit {state.get('exit')}")
            return 0 if state.get("exit") == 0 else 1
        livechat.Interrupt(f"python Tools/game.py py --id {id} --wait")
        time.sleep(2)
    PrintPython(id, n)
    print(f"python {id}: still running after {timeout} s. Run: python Tools/game.py py --id {id} --wait")
    return 2


def Py(script, rest, wait, timeout, n):
    id = time.strftime("%Y%m%d-%H%M%S-", time.gmtime()) + uuid.uuid4().hex[:4]
    script = script.replace("/", "\\")
    if Request("python", id=id, script=script, args=rest) != 0:
        return 1
    print(f"python run id {id}")
    return WaitPython(id, timeout, n) if wait else 0


def Main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["status", "info", "deploy", "launch", "kill", "lobby", "theater", "menu", "wait", "run", "film", "films", "film_speed", "report", "skip", "cancel", "log", "crashes", "export", "py"])
    parser.add_argument("arg", nargs="?")
    parser.add_argument("--launch", action="store_true")
    parser.add_argument("--no-wait", action="store_true")
    parser.add_argument("--no-lobby", action="store_true", help="deploy --launch, launch: do not open the Reach custom games lobby")
    parser.add_argument("--wait", action="store_true", help="report: wait for it to finish")
    parser.add_argument("--timeout", type=int, default=170)
    parser.add_argument("-n", type=int, default=30)
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--grep")
    parser.add_argument("--id", help="py: an earlier run")
    parser.add_argument("--speed", type=float, default=0.0, help="films: speed of the films, 0.1 to 10, default the one that is set")
    parser.add_argument("--limit", type=int, default=3600, help="films: most seconds a film may take")
    parser.add_argument("--cancel", action="store_true", help="films: leave the film that is playing and open no more")
    parser.add_argument("--match", type=int, help="skip: the match number (1-based), default the Running one")
    args, rest = parser.parse_known_args()
    if rest and args.command != "py" and (args.command != "films" or any(name.startswith("-") for name in rest)):
        parser.error("unrecognized arguments: " + " ".join(rest))
    os.makedirs(GAME, exist_ok=True)
    if args.command == "status":
        return Status()
    if args.command in ("deploy", "launch", "kill", "info"):
        if args.command == "deploy" and presets.Export():
            return 1
        start = time.time()
        code = Request(args.command, launch=args.launch)
        is_launched = args.command == "launch" or (args.command == "deploy" and args.launch)
        return code if code or not is_launched or args.no_lobby else Lobby(max(10, args.timeout - (time.time() - start)), True)
    if args.command == "lobby":
        NeedWatcher()
        return Lobby(args.timeout)
    if args.command in ("theater", "menu"):
        NeedWatcher()
        return Lobby(args.timeout, target=args.command)
    if args.command == "wait":
        return Wait(args.arg or "loaded", args.timeout)
    if args.command == "run":
        if presets.Export() or Request("presets"):
            return 1
        return Run(args.arg, not args.no_wait, args.timeout)
    if args.command == "film":
        NeedWatcher()
        return Film(args.arg, args.timeout)
    if args.command == "films":
        NeedWatcher()
        if args.cancel:
            return CancelFilms()
        names = ([args.arg] if args.arg else []) + rest
        return Films(names, args.speed, args.limit, args.timeout) if names else FollowFilms(args.timeout)
    if args.command == "film_speed":
        try:
            speed = float(args.arg or "")
        except ValueError:
            parser.error("film_speed needs a number")
        NeedWatcher()
        bench = Bench()
        if not bench or not bench["_alive"]:
            print("film_speed FAIL: the bench does not answer (is MCC open with Artemis?)")
            return 1
        return Queue({"name": "film speed", "film_speed": speed}, "film_speed", not args.no_wait, args.timeout)
    if args.command == "report":
        id = args.arg
        if not id:
            reports = sorted(glob.glob(os.path.join(GAME, "report", "*.json")), key=os.path.getmtime)
            if not reports:
                print("no reports yet")
                return 1
            id = os.path.splitext(os.path.basename(reports[-1]))[0]
        if args.wait:
            return WaitReport(id, args.timeout)
        report = ReadJson(os.path.join("report", id + ".json"))
        if not report:
            print(f"no report {id}")
            return 1
        return PrintReport(report)
    if args.command == "skip":
        return Skip(args.match)
    if args.command == "cancel":
        return Cancel(args.arg)
    if args.command == "log":
        return Log(args.n, args.all, args.grep)
    if args.command == "export":
        return Export()
    if args.command == "py":
        if args.id:
            if args.wait:
                return WaitPython(args.id, args.timeout, args.n)
            PrintPython(args.id, args.n)
            return 0
        if not args.arg:
            parser.error("py needs a script (Agent/scripts/...)")
        return Py(args.arg, rest, not args.no_wait, args.timeout, args.n)
    if args.command == "crashes":
        dirs = sorted(glob.glob(os.path.join(GAME, "crashes", "*")))
        for d in dirs[-10:]:
            files = ReadJson(os.path.join(d, "files.json")) or {}
            print(f"{os.path.basename(d)}: {len(files.get('copied', []))} files, " + ", ".join(sorted(os.listdir(d)))[:200])
        print(f"({len(dirs)} crashes)")
        return 0


if __name__ == "__main__":
    sys.exit(Main())
