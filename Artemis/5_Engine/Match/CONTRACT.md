# Artemis.Engine.Match

Group `5_Engine` - static library inside the game process - the cycle of matches and their recorded configurations.

## Responsibility
Sees and drives the match cycle of MCC: copies the vtable of the engine interface (`EngineInterfaceDetour`) to know when an engine
starts and is destroyed, keeps a library of recorded match configurations (`<storage>/MatchConfigs/<name>.bin`) and transplants
the pending one into the next start, writes the match setup into that copy (`Engine.Base.MatchSetup`, DA0286: preset and map variant, restored whole if either fails; `BeginStart` runs on every start and the start also consumes a setup request no round break served), and presses START on the custom games lobby from the MCC lifecycle update
(`LifecycleUpdateDetour`). It also has the lobby probe (`LobbyProbeDetour`, RE.LOBBY) and the film probe (`FilmProbeDetour`, DA0548), two development tools that are off by default. `FilmProbeService::ReadCurrentProgress` needs no hook: the match recorder reads with it whether a film is at its end (BOT1).

The lobby probe measures how MCC goes from the main menu to the custom games lobby while the user walks it by hand. It is on only if the file
`<storage>/lobby_probe.on` exists when Artemis starts (any content; the storage folder is `%LOCALAPPDATA%\Artemis`, and Artemis only has one with `useAppData=1` in its `config.ini`:
without it the file is ignored), and only if `LifecycleUpdateDetour` was installed (its own ERROR says when it was not). Off, `Install` returns
before anything: no hook, no scan, no log line, and `LifecycleUpdateDetour` only reads one atomic flag per frame.
On, it hooks two functions of MCC that only log and pass their arguments on (the click of a game of Custom Games, 0x32b7e4, with its three
arguments and the game chosen; the sign in of "press start", 0x38c928), and `LifecycleUpdateDetour` calls `Observe`, which logs what changed: UI
state and phase, lobby mode, game and map of both sessions, lifecycle, squad, sign in, online layer, and the open screens and overlays. Each line
has the milliseconds since the install and the thread. Observe stops at 2000 changes; the lines of the two hooks have no limit. The rvas are those of MCC 1.3528.0.0: with another build
(timestamp of the image, start of the function or prologue) it logs an ERROR and nothing is installed.
It never writes memory of MCC, and the only function of MCC it calls on its own is a getter without side effects (0x34d3b0).

The film probe measures how MCC opens a film of Reach from the Theater screen, how the film ends and where MCC goes after it, while the user does it by
hand. It has its own switch, `<storage>/film_probe.on`, with the rules of the lobby probe: read once when Artemis starts, and off it installs nothing and
logs nothing. The two are independent and may be on together.
On, it hooks six functions of MCC that only log and pass their arguments on: the Theater button (0x32c42c), the START of a film (0x35b3ec, with the id of
the film, the path MCC will launch and whether its thread is the one of the lifecycle update), the leave of the game (0x1edbe4), the move of the new films,
which also deletes the oldest ones (0x47b300), and the two calls Reach makes to tell an event (0x1e65b4) and its end (0x1e6424, code and reason).
`LifecycleUpdateDetour` calls `Observe`, which logs what changed: UI state, open screens, lifecycle, squad, loader, end code, steps of the Theater screen,
and in Reach the reader, the speed, the jumps and the error of the film. It logs the list of films when the screen has it, the frame of the film every 2 s,
and one line that starts with `RETURN from the film` when MCC has been in one screen for 1 s after it. The changes stop at 4000 lines and
the leaves and the events at 500 each. The `RETURN` line has no limit. `haloreach.dll` is only read while MCC has a game loaded and its timestamp is the known one.
It never writes memory of MCC or Reach, calls none of their functions and takes none of their locks.

`LobbyOpenService` (RE.LOBBY) takes MCC from its first screen to the custom games lobby of Reach, only for a request in the `LobbyOpenStore`, which the
bench makes for `Tools/game.py`. Without one it calls nothing of MCC: MCC opened by hand is never navigated. `LifecycleUpdateDetour` drives it on the MCC
thread, and it makes the two calls a hand makes: the sign in of "press start" (0x38c928, user -1, twice at most) and the click on Reach (0x32b7e4 with a
controller that only holds the title 6, once per request). Each one waits until MCC has been quiet for 1 s in its screen (`Decide`, pure): UI state in phase
2 with nothing pending, its screen open and no `DialogBox`, and for the click the lifecycle in PreGame, the squad 8, 10 or 11 and lobby mode 0. Before the
click it asks MCC whether Reach is installed (0x3c34fc), or the click shows a dialog, and whether its maps are loaded (0x210a50), because the click reads the
first one without looking. Until both are so it waits. It ends as Ready when the lobby
is open (`MatchCycleStore::IsLobbyOpen`) or as Failed with the reason (150 s in all, 20 s after the click), and leaves MCC as it is.
`Resolve` checks the build (timestamp, start of the functions, prologues) before the probe hooks go in: with another one, ERROR and every request fails.

The same service opens the Theater (0x32c42c) instead of the lobby when the request says so (`LobbyOpenTarget::Theatre`): the same way to the main menu and the same checks before the button.
`LobbyOpenTarget::MainMenu` (BOT5) takes it to the main menu and presses nothing there.
From the lobby to the Theater, from the Theater to the lobby and from any of the two to the main menu it goes back first (BOT5), once per request and with 20 s to get there: it writes the lobby mode 0 (0x34ee9c), as the back buttons do, in the session of this PC (0x34cef8 with 0) from the Theater and
in the one of the squad (1) from the lobby. Only the screen that is not the one asked for, quiet for 1 s, with no dialog, no game in the loader, the squad as host, the lobby mode of that screen (6 or 12, so Forge is never left) and
its button free: in the Theater the list ready and the byte +0x241 clear, in the lobby the state 2 (+0x1700), its content loaded (+0x17b7), not blocked (+0x17b8), in any step of its setup. The report of the last match may be open over the lobby: MCC closes it with it. Right before the write it asks MCC
whether the countdown of the squad runs (0x34d1e4) and how many players it has (0x3a0fcc): with one of the two it waits, because MCC would ask whether to take the others along, and also while a launch is pending in the lobby. A request made with a game running fails at once. Without one of these functions the screens are left by hand.

A film of the Theater by its path (BOT4), only for a request in the `FilmQueueStore`. Three pieces, so the thread of MCC never touches the disk:
- `FilmFolderService` (film thread). MCC lists only its `Movie` folder, and when the Theater opens or a game closes it keeps the 12 newest films and deletes the rest (0x47b300). `Prepare` first keeps every film of the user in danger
  in `%LOCALAPPDATA%/ArtemisFilmBackup` (next to the storage and not in it, because Settings can delete the storage whole), and then copies the film there as `artemis_<name>_<hash>.mov` with the date of now, unless it is already there and safe. The film may be a `.mov` or a `.film`, the name it has in `autosave`: they are the same bytes, but the Theater lists only the first one. In danger are the ones that are not among the 11 newest by the date of writing
  or by the one of creation, counting the ones of `autosave`. Each copy is compared byte by byte and gets its name only when it is whole. If anything fails the Theater is not opened. It deletes only the copies of its own list
  (`<storage>/film_copies.txt`, with their size), and never changes a file of the user. A film of `Movie` that MCC deleted meanwhile is taken from its backup, and one of `autosave` that MCC moved to `Movie` from there.
- `FilmOpenService` (MCC thread, `LifecycleUpdateDetour`, after `LobbyOpenService`). `Decide` (pure) asks for the Theater, waits until it is quiet for 1 s with its list ready and no dialog, finds the film by its file name among the
  ones of Reach, writes its id in the screen (`+0xff4`), calls START (0x35b3ec) and checks that the path MCC took is the one of the film. If the film is not listed it goes back to the main menu once (0x34ee9c with the session of
  0x34cef8 and mode 0, what the back button does) and in again, so MCC lists again. Ready when the film is in the game, Failed with the reason (240 s to START, 30 s to begin to load, 180 s to be in the game). A running game is never touched. `FilmOpenStore::AskCancel` gives it up before START, and the way to the Theater ends with it.
  A request `LeaveFilm` takes MCC out of the film (`DecideLeave`, pure): it calls 0x1edbe4 once, the function of the pause menu, and is Ready when MCC is quiet for 1 s in the Theater or in the main menu, Failed after 60 s, which count from the first frame of MCC and not from the request, because MCC may not draw meanwhile. A game
  that is not a film is never left, nor a film with another path than the one of the request.
- `FilmQueueService` (film thread) joins both. A request opens one film and leaves it playing, or records a list: for each film it prepares the folder, opens it, waits until its `.gmatch` is closed (`FilmQueueStore::AddSavedMatch`, which
  `Mod` calls from the writer of the matches), copies the next film, so MCC lists it when it comes back, and leaves. Each film ends as Saved, Closed (MCC closed it at its first second), NotListed, Failed (the reason is in the message: a
  time limit, a film that stands still for 60 s, one MCC closed before its end) or Cancelled, and none of them stops the rest. One that stood still is tried once more after all the others (`FilmQueueStore::Retry`, `FindNext`; BOT5): meanwhile it is Waiting, the result is the one of the second try and its message says so with how the first one went, and the `.gmatch` of the first try stays in its folder but not in the result. A film that closed by itself, or that failed before START, is not left: whatever runs then is of the user. The speed of the request goes back to the one before at the end, and the copies are
  deleted as soon as there is no request and no game (also the ones of a process that ended).
- `FilmStallService` (film thread, BOT5) tells why a film of the queue stands still, from its frame and the count of `PresentBeatStore`: Paused (Present goes on) or NotDrawing (no Present for 5 s either). It logs when that starts, when it
  changes, before the film is left and when it goes on or is closed, with the window of MCC (foreground, minimized, whether it answers), the threads of Present and of the game with their last frame, and, only when MCC does not draw, the calls those
  threads and the one of the window are in. `HostLookService` reads that: `ReadCalls` suspends the thread for some microseconds while it copies its registers and up to 64 KB of its stack, with nothing but calls of the system in between, and
  names the return addresses as `module+rva` (also of calls that are over: it does not unwind). It repairs nothing. `Beat` is not called while the back buffer is being resized, so a resize that never ends counts as NotDrawing too.
  Known limit: a dialog of MCC that stays open after a bad film is not closed by Artemis, and the next films wait for it until their time ends.
`Resolve` checks the build and each function, the two of the back button through the calls of 0x32c42c. With anything else, ERROR and every request fails.

## Does not
- Decide which match comes next: the bench or the Python client ask through `Mod`.
- Read the state of the tick.

## Input and output
- Input: a request to launch a recorded configuration, or to leave.
- Output: a launched match; the cycle state (lobby open, engines started and destroyed).

## Public interface
Other projects may import only these modules; everything else in the project is internal.

| Module | What it gives |
|---|---|
| `Engine.Match.Layer` | The facade: config and cycle stores, `MatchConfigService`, the two detours, the lobby probe and the film probe. Owner only. |
| `Engine.Match.Type` | Engine interface vtable entries and the `LoadGameEngine` signature. The partition `LobbyProbe` holds the rvas, offsets and snapshot of the lobby probe, and `FilmProbe` the ones of the film probe. |
| `Engine.Match.State` | `MatchConfigStore`, `MatchCycleStore`, `LobbyOpenStore` (the request to open the lobby or the Theater and how it goes, thread-safe), `FilmOpenStore` (the same for a film that is already in the folder of MCC), `FilmQueueStore` (BOT4: the request of a tool to open a film by its path or to record a list, and how each one goes, thread-safe) and `MapVariantDecodeStore` (Q106: one request to decode a `.mvar`, with the bytes of the file read by the one that asks, a ticket, and the result of that ticket given once; a newer request replaces the waiting one and the stale result is dropped; thread-safe). |
| `Engine.Match.System` | `MatchConfigService`: list, record, load and transplant configurations, `RequestLaunch` (gives the time that names the request) and `CancelLaunch` (any request, or only the one of that time, and then it says whether it was still there), `GetNameProblem` (why a name is not valid, the rule `ArmRecord` uses), `RenameConfig` and `DeleteConfig` (U.1, DA0289: both validate names with that rule, never overwrite another configuration, refuse the pending one and return the reason, empty on success; Delete moves the file to `MatchConfigs/_deleted/`, numbering a repeated name, so the listing, which does not enter subfolders, no longer shows it), and `ReadMapVariant` (the map variant block of a recorded configuration, without making it pending; Q98, DA0266), `ListConfigMaps` (BOT3 A2: the map variant name and the placements of every configuration, a `ConfigMap` each), `ReadConfigBytes` (the whole file) and `CreateFromMvar` (Q106, DA0290: the template configuration with its map variant block replaced by a decoded one and saved as `<name>.bin`; the name goes through the rule of Record and Rename and nothing is overwritten; it refuses, with the reason, a map variant or a template that is not a Forge World one (map id 3006), a version the engine does not accept, a template that cannot be read or a name that exists), `CreateFromFilm` (BOT3: the same from the map variant a film carries, read from the first bytes of the film without the engine, whole or without the objects a match moves, and then with the flag stands of no gametype (`FreeFlagStands`), so the template makes no flag; it also refuses a film without a map variant and one that does not fit the template by `CheckCompatible`), and `SuggestName` (a valid name from free text such as the name of a map variant: the characters the rule rejects are dropped). `MapVariantCatalogService` (Q106, DA0291) also lists, after them, the films that carry a map variant (`ListFilmsIn`: `Movie/` of each account and the downloads of MCC in `Temporary/UserContent/HaloReach/Movie/`, BOT3) and lists the `.mvar` files of every `<LocalAppDataLow>/MCC/LocalFiles/<xuid>/HaloReach/Map/` folder as `MapVariantEntry` (path, the name inside the file or the file name when the header has none, description, account folder, date), sorted by name, reading only the first bytes of each file and skipping, with a WARNING, what is not a map variant file; `ListIn` takes the LocalFiles folder (tests). It touches the disk: a user action, never every frame. The start hook calls `Engine.Base` `MatchSetupService` after the transplant: `BeginStart` and, when there is something to apply, `ApplyToStart`, which writes the preset and the map variant (at +0x1D308, only if it fits the one the copy carries). A setup that does not fit is Rejected with a WARNING, the copy is left as it was and the start gets the setup the engine held before. `MatchConfigService::GetStartConfigName` (VW.22) is the name of the recorded configuration the CURRENT engine start transplanted, empty when the start used none: `Transplant` clears it at every start and sets it on success (`MatchConfigStore::GetStartConfigName`), before the start is counted, so it never goes stale like `GetLastApplied` (history, kept). The Viewer uses it as the name of the map for the director file when the map variant service has none. |

## Depends on
`Common`, `Services`, `Engine.Base` (and `Blam.Layout` through its presets and the map variant constants).

## State between ticks
The recorded configurations on disk (they hold the user's XUID: never in the repo) and the pending one; the counts of the cycle.

## Threads
The detours run on the MCC thread that updates the lifecycle. Stores are thread-safe for the bench and the UI. Listing the folder
happens on a user action, never every frame. The same hook (`LifecycleUpdateDetour`) serves the request of the `MapVariantDecodeStore` before anything else, in the lobby and in a match alike, calling `MapVariantDecodeService` of `Engine.Base`: the file was read by the requester, so the MCC thread never touches the disk.

## Errors
An incompatible configuration or the wrong screen does not launch; the reason is logged and visible in the cycle state.

## Requirements
The format of the recorded configurations stays readable.

## Tests
`MatchConfigTests` (configurations on disk), `LobbyProbeTests` (what the probe reads over a fake image, and that off or without MCC it installs nothing), `FilmProbeTests` (the same for the film probe, with a fake image of Reach too, and when it says that MCC came back), `LobbyOpenTests` (when each call is made, the limits, the store, and the service over a fake image and fake functions of MCC), `FilmOpenTests` (the same for the films), `FilmFolderTests` (the copies and the backups over temporary folders, and that no film of the user is lost, and the queue with MCC played by the test), `FilmStallTests` (when a film counts as paused or as not drawn, what is logged, and that a thread that is read goes on), `MapVariantCatalogTests` (the listing of `.mvar` files over a temporary copy of the layout of MCC) and `MapVariantDecodeStoreTests` in `Artemis.Tests`; the cycle in game with the bench's rotation scenarios.
