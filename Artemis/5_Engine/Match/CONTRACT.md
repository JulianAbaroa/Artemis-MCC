# Artemis.Engine.Match

Group `5_Engine` - static library inside the game process - the cycle of matches and their recorded configurations.

## Responsibility
Sees and drives the match cycle of MCC: copies the vtable of the engine interface (`EngineInterfaceDetour`) to know when an engine
starts and is destroyed, keeps a library of recorded match configurations (`<storage>/MatchConfigs/<name>.bin`) and transplants
the pending one into the next start, writes the match setup into that copy (`Engine.Base.MatchSetup`, DA0286: preset and map variant, restored whole if either fails; `BeginStart` runs on every start and the start also consumes a setup request no round break served), and presses START on the custom games lobby from the MCC lifecycle update
(`LifecycleUpdateDetour`). It also has the lobby probe (`LobbyProbeDetour`, RE.LOBBY), a development tool that is off by default.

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

`LobbyOpenService` (RE.LOBBY) takes MCC from its first screen to the custom games lobby of Reach, only for a request in the `LobbyOpenStore`, which the
bench makes for `Tools/game.py`. Without one it calls nothing of MCC: MCC opened by hand is never navigated. `LifecycleUpdateDetour` drives it on the MCC
thread, and it makes the two calls a hand makes: the sign in of "press start" (0x38c928, user -1, twice at most) and the click on Reach (0x32b7e4 with a
controller that only holds the title 6, once per request). Each one waits until MCC has been quiet for 1 s in its screen (`Decide`, pure): UI state in phase
2 with nothing pending, its screen open and no `DialogBox`, and for the click the lifecycle in PreGame, the squad 8, 10 or 11 and lobby mode 0. Before the
click it asks MCC whether Reach is installed (0x3c34fc), or the click shows a dialog, and whether its maps are loaded (0x210a50), because the click reads the
first one without looking. Until both are so it waits. It ends as Ready when the lobby
is open (`MatchCycleStore::IsLobbyOpen`) or as Failed with the reason (150 s in all, 20 s after the click), and leaves MCC as it is.
`Resolve` checks the build (timestamp, start of the functions, prologues) before the probe hooks go in: with another one, ERROR and every request fails.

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
| `Engine.Match.Layer` | The facade: config and cycle stores, `MatchConfigService`, the two detours and the lobby probe. Owner only. |
| `Engine.Match.Type` | Engine interface vtable entries and the `LoadGameEngine` signature. The partition `LobbyProbe` holds the rvas, offsets and snapshot of the lobby probe. |
| `Engine.Match.State` | `MatchConfigStore`, `MatchCycleStore`, `LobbyOpenStore` (the request to open the lobby and how it goes, thread-safe) and `MapVariantDecodeStore` (Q106: one request to decode a `.mvar`, with the bytes of the file read by the one that asks, a ticket, and the result of that ticket given once; a newer request replaces the waiting one and the stale result is dropped; thread-safe). |
| `Engine.Match.System` | `MatchConfigService`: list, record, load and transplant configurations, `RequestLaunch` (gives the time that names the request) and `CancelLaunch` (any request, or only the one of that time), `GetNameProblem` (why a name is not valid, the rule `ArmRecord` uses), `RenameConfig` and `DeleteConfig` (U.1, DA0289: both validate names with that rule, never overwrite another configuration, refuse the pending one and return the reason, empty on success; Delete moves the file to `MatchConfigs/_deleted/`, numbering a repeated name, so the listing, which does not enter subfolders, no longer shows it), and `ReadMapVariant` (the map variant block of a recorded configuration, without making it pending; Q98, DA0266), `ReadConfigBytes` (the whole file) and `CreateFromMvar` (Q106, DA0290: the template configuration with its map variant block replaced by a decoded one and saved as `<name>.bin`; the name goes through the rule of Record and Rename and nothing is overwritten; it refuses, with the reason, a map variant or a template that is not a Forge World one (map id 3006), a version the engine does not accept, a template that cannot be read or a name that exists), and `SuggestName` (a valid name from free text such as the name of a map variant: the characters the rule rejects are dropped). `MapVariantCatalogService` (Q106, DA0291) lists the `.mvar` files of every `<LocalAppDataLow>/MCC/LocalFiles/<xuid>/HaloReach/Map/` folder as `MapVariantEntry` (path, the name inside the file or the file name when the header has none, description, account folder, date), sorted by name, reading only the first bytes of each file and skipping, with a WARNING, what is not a map variant file; `ListIn` takes the LocalFiles folder (tests). It touches the disk: a user action, never every frame. The start hook calls `Engine.Base` `MatchSetupService` after the transplant: `BeginStart` and, when there is something to apply, `ApplyToStart`, which writes the preset and the map variant (at +0x1D308, only if it fits the one the copy carries). A setup that does not fit is Rejected with a WARNING, the copy is left as it was and the start gets the setup the engine held before. `MatchConfigService::GetStartConfigName` (VW.22) is the name of the recorded configuration the CURRENT engine start transplanted, empty when the start used none: `Transplant` clears it at every start and sets it on success (`MatchConfigStore::GetStartConfigName`), before the start is counted, so it never goes stale like `GetLastApplied` (history, kept). The Viewer uses it as the name of the map for the director file when the map variant service has none. |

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
`MatchConfigTests` (configurations on disk), `LobbyProbeTests` (what the probe reads over a fake image, and that off or without MCC it installs nothing), `LobbyOpenTests` (when each call is made, the limits, the store, and the service over a fake image and fake functions of MCC), `MapVariantCatalogTests` (the listing of `.mvar` files over a temporary copy of the layout of MCC) and `MapVariantDecodeStoreTests` in `Artemis.Tests`; the cycle in game with the bench's rotation scenarios.
