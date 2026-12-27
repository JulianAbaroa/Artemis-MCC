"""
test_game_lobby.py
Tests of "game.py lobby" (RE.LOBBY): the request it writes for Artemis (lobby.txt) from a fake state.json, what it does with the state.json of an MCC
that ended, how it follows a request, and that launch and deploy --launch go on to the lobby. Also "game.py film" and "films" (BOT4), which ask the same way.
"""
import importlib.util
import os
import sys

import pytest

from tdump_writer import Repo


def Load():
    spec = importlib.util.spec_from_file_location("artemis_game_lobby", os.path.join(Repo(), "Tools", "game.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


game = Load()


class Artemis:
    """A fake Artemis: `play(second, id)` gives the fields of state.json at each second, id being the request it took so far. It takes lobby.txt as
    the bench does."""

    def __init__(self, folder, play, takes=True):
        self.folder, self.play, self.takes = folder, play, takes
        self.clock, self.id, self.written = 0, None, []

    def Bench(self):
        fields = self.play(self.clock, self.id)
        return None if fields is None else dict({"_alive": True, "heartbeat": f"t{self.clock}", "lobbyReady": False, "scenario": "",
                                                 "lobbyOpen": {"id": "", "state": "Idle", "message": ""}}, **fields)

    def Sleep(self, seconds):
        self.clock += 1
        path = self.folder / "lobby.txt"
        if self.takes and path.exists():
            self.id = path.read_bytes().decode()
            self.written.append(self.id)
            assert self.id.endswith("\n") and self.id.split()[1:] in ([], ["theater"], ["menu"])
            self.id = self.id.split()[0]
            path.unlink()

    def Now(self):
        return float(self.clock)


def Call(monkeypatch, tmp_path, play, timeout=60, pid=lambda second: 100, is_launched=False, target="lobby", **kw):
    """pid gives the pid of MCC in watcher.json at each second, None when it does not run, "stopped" when the watcher does not."""
    artemis = Artemis(tmp_path, play, **kw)
    monkeypatch.setattr(game, "GAME", str(tmp_path))
    monkeypatch.setattr(game, "Bench", artemis.Bench)
    monkeypatch.setattr(game, "Watcher", lambda: None if pid(artemis.clock) == "stopped" else
                        {"heartbeat": f"w{artemis.clock}", "mccRunning": pid(artemis.clock) is not None, "pid": pid(artemis.clock)})
    monkeypatch.setattr(game.livechat, "Interrupt", lambda text: None)
    code = game.Lobby(timeout, is_launched, sleep=artemis.Sleep, now=artemis.Now, target=target)
    assert not (tmp_path / "lobby.txt").exists() and not (tmp_path / "lobby.txt.tmp").exists()
    return code, artemis


def Request(id, state, message="step"):
    return {"lobbyOpen": {"id": id, "state": state, "message": message}}


def test_lobby_asks_once_and_waits_until_it_is_ready(monkeypatch, tmp_path):
    def Play(second, id):
        if second < 10:
            return None
        return dict(Request(id, "Working") if id else {}, lobbyReady=second > 30)
    code, artemis = Call(monkeypatch, tmp_path, Play)
    assert code == 0 and len(artemis.written) == 1


@pytest.mark.parametrize("target", ["theater", "menu"])
def test_the_theater_and_the_menu_wait_for_their_own_request(monkeypatch, tmp_path, target):
    def Play(second, id):
        # The lobby is open: it is not what was asked for.
        shown = {"id": id or "old", "target": target, "state": "Ready" if not id or second > 20 else "Working", "message": "step"}
        return {"lobbyReady": True, "lobbyOpen": shown}
    code, artemis = Call(monkeypatch, tmp_path, Play, target=target)
    assert code == 0 and artemis.clock > 20
    assert [text.split("\n")[1] for text in artemis.written] == [target]


def test_the_theater_is_not_asked_of_a_build_without_targets_nor_during_another_request(monkeypatch, tmp_path, capsys):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: {}, target="theater")
    assert code == 1 and artemis.written == [] and "does not know" in capsys.readouterr().out
    # The lobby is open, but the request will take MCC out of it.
    busy = {"lobbyReady": True, "lobbyOpen": {"id": "a", "target": "menu", "state": "Working", "message": "step"}}
    for target in ("theater", "lobby"):
        code, artemis = Call(monkeypatch, tmp_path, lambda second, id: busy, target=target)
        assert code == 1 and artemis.written == [] and "the menu is being served" in capsys.readouterr().out


def test_lobby_prints_the_reason_of_a_failure(monkeypatch, tmp_path, capsys):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: Request(id, "Failed", "MCC is stuck.") if id else {})
    assert code == 1 and len(artemis.written) == 1
    assert "MCC is stuck." in capsys.readouterr().out


def test_lobby_does_not_believe_the_state_of_an_mcc_that_ended(monkeypatch, tmp_path):
    # The old process left lobbyReady True and its heartbeat does not move. The new one starts at second 5.
    def Play(second, id):
        if second < 5:
            return {"heartbeat": "old", "lobbyReady": True}
        return dict(Request(id, "Working") if id else {}, lobbyReady=second > 20)
    code, artemis = Call(monkeypatch, tmp_path, Play)
    assert code == 0 and artemis.clock > 20 and len(artemis.written) == 1


def test_lobby_ignores_the_failure_of_an_earlier_request(monkeypatch, tmp_path):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: Request("before", "Failed") if not id else {"lobbyReady": True})
    assert code == 0 and len(artemis.written) == 1


def test_lobby_follows_a_request_already_being_served(monkeypatch, tmp_path, capsys):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: Request("other", "Working" if second < 5 else "Failed", "its reason"))
    assert code == 1 and artemis.written == []
    assert "its reason" in capsys.readouterr().out


def test_lobby_never_asks_an_mcc_that_was_restarted(monkeypatch, tmp_path, capsys):
    # MCC ends at second 8 with the request taken, and the user opens it again by hand: its state.json knows no request.
    def Play(second, id):
        if second < 8:
            return Request(id, "Working") if id else {}
        return {"_alive": False, "heartbeat": "t7"} if second < 14 else {}
    code, artemis = Call(monkeypatch, tmp_path, Play)
    assert code == 1 and len(artemis.written) == 1
    assert "restarted" in capsys.readouterr().out


def test_lobby_never_asks_again_when_the_one_it_followed_is_gone(monkeypatch, tmp_path):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: Request("other", "Working") if second < 5 else {})
    assert code == 1 and artemis.written == []


def test_lobby_that_nobody_takes_leaves_no_request_behind(monkeypatch, tmp_path, capsys):
    code, _ = Call(monkeypatch, tmp_path, lambda second, id: {}, timeout=5, takes=False)
    assert code == 2
    assert "game.py lobby" in capsys.readouterr().out


def test_an_interruption_leaves_no_request_behind(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "GAME", str(tmp_path))
    artemis = Artemis(tmp_path, lambda second, id: {}, takes=False)
    monkeypatch.setattr(game, "Bench", artemis.Bench)
    monkeypatch.setattr(game, "Watcher", lambda: {"heartbeat": f"w{artemis.clock}", "mccRunning": True, "pid": 100})

    def Interrupt(text):
        if (tmp_path / "lobby.txt").exists():
            sys.exit(4)

    monkeypatch.setattr(game.livechat, "Interrupt", Interrupt)
    with pytest.raises(SystemExit):
        game.Lobby(60, sleep=artemis.Sleep, now=artemis.Now)
    assert not (tmp_path / "lobby.txt").exists()


@pytest.mark.parametrize("fields, text", [({"lobbyOpen": None}, "does not know"), ({"scenario": "s1"}, "s1 is running"),
                                          ({"film": {"id": "a", "working": True}}, "films are being opened")])
def test_lobby_fails_without_asking_when_it_cannot_be_served(monkeypatch, tmp_path, capsys, fields, text):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: fields)
    assert code == 1 and artemis.written == []
    assert text in capsys.readouterr().out


def test_lobby_fails_when_mcc_is_not_running(monkeypatch, tmp_path):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: None, pid=lambda second: None)
    assert code == 1 and artemis.clock < 5


def test_lobby_does_not_wait_for_an_mcc_opened_by_hand_later(monkeypatch, tmp_path):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: {}, pid=lambda second: 100 if second > 5 else None)
    assert code == 1 and artemis.written == []


def test_lobby_tells_that_the_watcher_stopped(monkeypatch, tmp_path, capsys):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: None, pid=lambda second: 100 if second < 5 else "stopped")
    assert code == 3 and artemis.clock < 25 and artemis.written == []
    assert "watcher" in capsys.readouterr().out


def test_lobby_survives_a_reading_of_the_watcher_that_fails(monkeypatch, tmp_path):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: {"lobbyReady": bool(id)}, pid=lambda second: "stopped" if 1 < second < 9 else 100)
    assert code == 0 and len(artemis.written) == 1


def test_a_launch_waits_for_the_process_of_mcc(monkeypatch, tmp_path):
    # Right after the launch watcher.json may still show the MCC that was closed: that first reading does not count.
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: None if second < 20 else {"lobbyReady": bool(id)}, is_launched=True,
                         pid=lambda second: 99 if second == 0 else None if second < 15 else 100)
    assert code == 0 and len(artemis.written) == 1


@pytest.mark.parametrize("pid", [lambda second: 100 if second < 5 else 200, lambda second: 100 if second < 5 else None])
def test_lobby_fails_when_mcc_is_restarted_before_artemis_loads(monkeypatch, tmp_path, pid):
    code, artemis = Call(monkeypatch, tmp_path, lambda second, id: None if second < 10 else {}, is_launched=True, pid=pid)
    assert code == 1 and artemis.written == []


@pytest.mark.parametrize("arguments, answer, expected, calls", [
    (["deploy", "--launch"], 0, 7, 1), (["launch"], 0, 7, 1), (["lobby"], 0, 7, 1), (["deploy"], 0, 0, 0), (["kill"], 0, 0, 0),
    (["deploy", "--launch", "--no-lobby"], 0, 0, 0), (["launch", "--no-lobby"], 0, 0, 0), (["deploy", "--launch"], 1, 1, 0)])
def test_only_a_launch_goes_on_to_the_lobby(monkeypatch, tmp_path, arguments, answer, expected, calls):
    asked = []
    monkeypatch.setattr(game, "GAME", str(tmp_path))
    monkeypatch.setattr(game.presets, "Export", lambda: 0)
    monkeypatch.setattr(game, "NeedWatcher", lambda: {})
    monkeypatch.setattr(game, "Request", lambda kind, **extra: answer)
    monkeypatch.setattr(game, "Lobby", lambda timeout, is_launched=False: asked.append((timeout, is_launched)) or 7)
    monkeypatch.setattr(game.time, "time", iter(range(0, 1000, 60)).__next__)
    monkeypatch.setattr(sys, "argv", ["game.py"] + arguments)
    assert game.Main() == expected and len(asked) == calls
    # The time of the launch counts in the limit, or the shell would cut the wait.
    assert asked in ([], [(170, False)] if arguments == ["lobby"] else [(110, True)])


FILM = "C:\\Films\\uno \u00e1.mov"


def CallFilm(monkeypatch, tmp_path, film, path=FILM, timeout=60, fields=None):
    """film(second, id) gives the "film" of state.json, id being the request Artemis took so far. return: the exit code and the texts of film.txt."""
    clock, taken = [0], []
    monkeypatch.setattr(game, "GAME", str(tmp_path))

    def Bench():
        shown = film(clock[0], taken[0].split("\n")[0] if taken else None)
        return dict({"_alive": True, "heartbeat": f"t{clock[0]}", "scenario": ""}, **({} if shown is None else {"film": shown}), **(fields or {}))

    def Sleep(seconds):
        clock[0] += 1
        if (tmp_path / "film.txt").exists():
            taken.append((tmp_path / "film.txt").read_bytes().decode("utf-8"))
            (tmp_path / "film.txt").unlink()

    monkeypatch.setattr(game, "Bench", Bench)
    monkeypatch.setattr(game, "Watcher", lambda: {"heartbeat": f"w{clock[0]}", "mccRunning": True, "pid": 100})
    monkeypatch.setattr(game.livechat, "Interrupt", lambda text: None)
    code = game.Film(path, timeout, sleep=Sleep, now=lambda: float(clock[0]))
    assert not (tmp_path / "film.txt").exists()
    return code, taken


def Shown(id, working, state, message="step"):
    return {"id": id, "working": working, "state": state, "message": message}


def test_film_asks_once_with_its_path_and_waits_until_it_plays(monkeypatch, tmp_path):
    code, taken = CallFilm(monkeypatch, tmp_path, lambda second, id: Shown(id or "", bool(id) and second < 20, "Opening" if second < 20 else "Playing" if id else "Idle"))
    assert code == 0 and len(taken) == 1
    id, what, path, end = taken[0].split("\n")
    assert id and " " not in id and what == "open" and path == FILM and end == ""


def test_film_prints_the_reason_of_a_failure(monkeypatch, tmp_path, capsys):
    code, taken = CallFilm(monkeypatch, tmp_path, lambda second, id: Shown(id, False, "Failed", "MCC does not list it.") if id else Shown("", False, "Idle"))
    assert code == 1 and len(taken) == 1
    assert "MCC does not list it." in capsys.readouterr().out


def test_film_ignores_how_an_earlier_one_ended(monkeypatch, tmp_path):
    code, taken = CallFilm(monkeypatch, tmp_path, lambda second, id: Shown(id, False, "Playing") if id else Shown("before", False, "Failed"))
    assert code == 0 and len(taken) == 1


@pytest.mark.parametrize("film, fields, text", [
    (None, {}, "does not know"), (Shown("other", True, "Opening"), {}, "another film"), (Shown("", False, "Idle"), {"scenario": "s1"}, "s1 is running")])
def test_film_fails_without_asking_when_it_cannot_be_served(monkeypatch, tmp_path, capsys, film, fields, text):
    code, taken = CallFilm(monkeypatch, tmp_path, lambda second, id: film, fields=fields)
    assert code == 1 and taken == []
    assert text in capsys.readouterr().out


@pytest.mark.parametrize("path", [None, "", "C:\\Films\\uno.gmatch", "C:\\Films\\uno.mov\nC:\\Films\\dos.mov"])
def test_film_refuses_what_is_not_the_path_of_a_film(monkeypatch, tmp_path, path):
    code, taken = CallFilm(monkeypatch, tmp_path, lambda second, id: Shown("", False, "Idle"), path=path)
    assert code == 1 and taken == []


class Queue:
    """A fake Artemis that records films: each one takes 5 s and ends as `states` says. It takes film.txt and film_cancel.txt as the bench does."""

    def __init__(self, monkeypatch, folder, states=(), shown=None):
        self.folder, self.states, self.film, self.clock, self.taken, self.start = folder, states, shown or {"id": "", "working": False, "state": "Idle", "jobs": []}, 0, [], None
        monkeypatch.setattr(game, "GAME", str(folder))
        monkeypatch.setattr(game, "Bench", self.Bench)
        monkeypatch.setattr(game, "Watcher", lambda: {"heartbeat": f"w{self.clock}", "mccRunning": True, "pid": 100})
        monkeypatch.setattr(game.livechat, "Interrupt", lambda text: None)

    def Bench(self):
        return {"_alive": True, "heartbeat": f"t{self.clock}", "scenario": "", "film": self.film}

    def Now(self):
        return float(self.clock)

    def Sleep(self, seconds):
        self.clock += 1
        if (self.folder / "film_cancel.txt").exists():
            (self.folder / "film_cancel.txt").unlink()
            self.film = dict(self.film, working=False, jobs=[dict(job, state="Cancelled") for job in self.film["jobs"]])
        if (self.folder / "film.txt").exists():
            lines = (self.folder / "film.txt").read_bytes().decode("utf-8").split("\n")
            (self.folder / "film.txt").unlink()
            self.taken.append(lines)
            self.start = self.clock
            self.film = {"id": lines[0], "working": True, "current": 0, "message": "step", "jobs": [{"film": path, "state": "Waiting", "message": "", "match": ""} for path in lines[2:-1]]}
        if self.start is not None and self.film["working"]:
            done = (self.clock - self.start) // 5
            for job, state in list(zip(self.film["jobs"], self.states))[:done]:
                job.update(state=state, message="how it went", match="C:\\m.gmatch" if state == "Saved" else "", poses="C:\\p.gpose" if state == "Saved" else "")
            self.film["current"] = min(done, len(self.film["jobs"]) - 1)
            self.film["working"] = done < len(self.film["jobs"])


def test_films_asks_for_the_list_once_and_tells_how_each_one_went(monkeypatch, tmp_path, capsys):
    (tmp_path / "list.txt").write_text('\ufeffC:\\Films\\a b.mov\n\n"D:\\\u00e1.mov"\n', encoding="utf-8")
    artemis = Queue(monkeypatch, tmp_path, ("Saved", "Saved", "Saved"))
    assert game.Films([str(tmp_path / "list.txt"), "C:\\c.film"], 7.5, 1800, 100, artemis.Sleep, artemis.Now) == 0
    assert len(artemis.taken) == 1 and artemis.taken[0][1:] == ["queue 7.5 1800", "C:\\Films\\a b.mov", "D:\\\u00e1.mov", "C:\\c.film", ""]
    out = capsys.readouterr().out
    assert "3 of 3 saved" in out and "a b.mov: how it went -> C:\\m.gmatch + C:\\p.gpose\n" in out


def test_films_fails_if_one_was_not_saved(monkeypatch, tmp_path, capsys):
    artemis = Queue(monkeypatch, tmp_path, ("Saved", "Closed"))
    assert game.Films(["C:\\a.mov", "C:\\b.mov"], 0.0, 3600, 100, artemis.Sleep, artemis.Now) == 1
    out = capsys.readouterr().out
    assert artemis.taken[0][1] == "queue 0 3600" and "1 of 2 saved" in out and "Closed" in out


def test_films_goes_on_alone_after_the_timeout_and_can_be_waited_again(monkeypatch, tmp_path):
    artemis = Queue(monkeypatch, tmp_path, ("Saved",) * 4)
    assert game.Films([f"C:\\{i}.mov" for i in range(4)], 0.0, 3600, 10, artemis.Sleep, artemis.Now) == 2
    assert artemis.film["working"] and not (tmp_path / "film.txt").exists()
    assert game.FollowFilms(100, artemis.Sleep, artemis.Now) == 0
    assert len(artemis.taken) == 1


@pytest.mark.parametrize("names, speed, limit", [
    (["C:\\a.gmatch"], 0.0, 3600), (["C:\\a.mov"], 11.0, 3600), (["C:\\a.mov"], -1.0, 3600), (["C:\\a.mov"], float("nan"), 3600), (["C:\\a.mov"], 0.0, 0),
    (["C:\\a.mov"], 0.0, 99999), (["no_such_list.txt"], 0.0, 3600), (["C:\\a.mov"] * 501, 0.0, 3600)])
def test_films_refuses_a_bad_request(monkeypatch, tmp_path, names, speed, limit):
    artemis = Queue(monkeypatch, tmp_path)
    assert game.Films(names, speed, limit, 100, artemis.Sleep, artemis.Now) == 1
    assert artemis.taken == []


def test_films_does_not_cross_other_films(monkeypatch, tmp_path, capsys):
    artemis = Queue(monkeypatch, tmp_path, shown={"id": "other", "working": True, "current": 0, "message": "", "jobs": [{"film": "x.mov", "state": "Playing"}]})
    assert game.Films(["C:\\a.mov"], 0.0, 3600, 100, artemis.Sleep, artemis.Now) == 1
    assert artemis.taken == [] and "other films" in capsys.readouterr().out


def test_films_cancel_waits_until_the_film_is_left(monkeypatch, tmp_path):
    artemis = Queue(monkeypatch, tmp_path, shown={"id": "other", "working": True, "current": 0, "message": "", "jobs": [{"film": "x.mov", "state": "Playing"}]})
    assert game.CancelFilms(100, artemis.Sleep, artemis.Now) == 0
    assert not (tmp_path / "film_cancel.txt").exists()
    assert game.CancelFilms(100, artemis.Sleep, artemis.Now) == 1


def test_films_without_a_request_says_it(monkeypatch, tmp_path, capsys):
    artemis = Queue(monkeypatch, tmp_path)
    assert game.FollowFilms(100, artemis.Sleep, artemis.Now) == 1
    assert "no films" in capsys.readouterr().out


@pytest.mark.parametrize("arguments, call", [
    (["films", "a.mov", "b.mov", "--speed", "8"], ("Films", (["a.mov", "b.mov"], 8.0, 3600, 170))), (["films"], ("FollowFilms", (170,))),
    (["films", "--cancel"], ("CancelFilms", ())), (["film", "a.mov"], ("Film", ("a.mov", 170)))])
def test_the_command_line_of_the_films(monkeypatch, tmp_path, arguments, call):
    asked = []
    monkeypatch.setattr(game, "GAME", str(tmp_path))
    monkeypatch.setattr(game, "NeedWatcher", lambda: {})
    for name in ("Film", "Films", "FollowFilms", "CancelFilms"):
        monkeypatch.setattr(game, name, lambda *values, name=name: asked.append((name, values)) or 7)
    monkeypatch.setattr(sys, "argv", ["game.py"] + arguments)
    assert game.Main() == 7 and asked == [call]


def test_films_survives_a_reading_that_fails_but_not_an_mcc_that_ended(monkeypatch, tmp_path, capsys):
    artemis = Queue(monkeypatch, tmp_path, ("Saved",) * 4)
    monkeypatch.setattr(game, "Bench", lambda: None if 8 < artemis.clock < 14 else artemis.Bench())
    assert game.Films([f"C:\\{i}.mov" for i in range(4)], 0.0, 3600, 100, artemis.Sleep, artemis.Now) == 0
    monkeypatch.setattr(game, "Bench", lambda: dict(artemis.Bench(), _alive=False))
    assert game.FollowFilms(100, artemis.Sleep, artemis.Now) == 1
    assert "does not answer" in capsys.readouterr().out
