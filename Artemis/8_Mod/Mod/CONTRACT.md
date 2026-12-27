# Artemis.Mod

Group `8_Mod` - the DLL (`wtsapi32.dll` proxy) - composes every project and runs the threads.

## Responsibility
The composition root. `Mod::Layer` owns every Layer in dependency order, connects the engine lifecycle callbacks and the ports
(`BridgeEngineAdapter` implements `Bridge.Transport`'s `BridgeEngine` (the `AgentInput` of the players goes to the `PlayerActionStore`, the window of the imitation of the possessed bot is closed by the `PossessionService` and read from the `PossessionStore`), reading the map variant of a named configuration with `MatchConfigService` and resolving the preset and the map by name before it asks `Engine.Base` `MatchSetupService` for the one setup of a bridge request (`RequestSetup` carries the preset, the map and the roster, so there is no merge; a name that cannot be resolved is `Reject`ed; `Cancel` drops only a request of the bridge; the result, the round and the reason of the setup go to the bridge as one `BridgeSetupInfo`, the reason as ASCII); it connects `BotService` as the `RosterPort` of the setup service (`WireEngine`) and disconnects it at shutdown; its cleanup calls `MatchSetupStore::Cleanup` (the active setup stays for the next match); `BridgeActionSource` implements `Engine.Control`'s
`ActionSource` over `BridgeService`), builds `EngineAccess` for the development tools, registers the tick observers, installs the
hooks and runs the threads:
- Main: installs and supervises the hooks, reinstalls them when the engine is recreated, drives the shutdown.
- AI: loads the map data, then takes the queued ticks in order (the game thread copied each Snapshot, DA0305), runs the pipeline over them with the `AgentSet` it builds each tick (DA0307: the players of the `AgentMask` of the bridge when a client owns the instance, plus the local player 0, which is the one of the last published player table, and the player the Viewer watches (the one of the selected biped), which the Viewer writes in the `ObservedPlayerStore` of `Services`, F4.2. Without a Python client that owns the instance, the set is every player while the Viewer asks for them in that store (`IsAllViewsWanted`, DA0385: Viewer active, no focus, View or Obs layer on; the choice is the pure `Views.View.System::AgentSetOf`, and with a client the flag is ignored). Cost with 16 players about 0.3-1.9 ms per tick, F4.4),
  hands decision ticks to the bridge and the `ObservedTick` to the observers; times every stage. It never reads game memory.
- Bridge, Dump, Bench: the bridge transport, the TickDump writer and the in-game bench.
- Pose: the writer of the pose recording (GRAB.2, DA0426), its own thread (the Dump thread serves a tool the user starts from the UI and blocks on its requests, the recording runs through a whole training and drains its queue by itself). `Mod.Pose.System` `PoseRecorderService`: the AI thread quantizes each pose sample (at the end of its tick, after the decision went to the FlatStore and the observers ran; a light tick before its `EndTick`, which the Cleanup waits for) (a full tick with an even game tick, DA0431, or a light capture that is a pose sample, DA0432) and queues it in the `PoseQueueStore` (`Mod.Pose.State`, bounded in bytes, `k_DefaultQueueBytes` = 32 MB). Each frame carries the map variant of the match (DA0426): the name (`ChooseMapVariantName`: the map variant of the active setup, `BridgeService::GetActiveMapName`, else the recorded configuration the start transplanted, `MatchConfigStore::GetStartConfigName`, read when the match changes or a setup writes another map variant between rounds, DA0486, else, once the hash is known, the name of the last match that had one on the same hash, for the matches the training starts again with no configuration), and the hash of the block in the game globals (`HashMapVariant`), taken from the first full tick of the match or after that write (0 until then, `ChooseMapVariantHash`; the block of the `.gpose` closes when it changes). The option is `IsPoseRecordingActive` (the bench key `poses` turns it off per match). A sample that does not fit is dropped and counted (telemetry, one WARNING per match), the AI thread never waits. The writer thread writes it to `%LOCALAPPDATA%\Artemis\Poses\<yyyyMMdd_HHmmss>_<pid>.gpose` (a name that exists gets `_2` to `_999`; with all taken it logs one WARNING and writes no file until the next match), closes the block at the end of every match (`MatchId` changes or the teardown) and flushes, starts another file past `k_DefaultMaxFileBytes` = 2 GB (between blocks), gives each film a file of its own (BOT7: never cut by its size, closed with its footer when the film is over, and told to `FilmQueueStore::SetPoses` when it starts), deletes the oldest `.gpose` files of that folder past `PoseKeepGB` (at least one file, `k_DefaultMaxFileBytes`) when a file opens, before it is kept as the open one and in its own try (never the films of the session nor its last two files of matches; a listing error loses nothing; a file whose size is unknown is left alone), and writes the footer when the lifecycle stops. A disk failure logs an ERROR and loses the samples of the match. `TickProducerAdapter` asks `CaptureLight` for a pose sample every `k_SampleEveryTicks` while the setting `PoseRecording` is on and never when it is off (zero cost, no file).
- Match: the writer of the match recording (BOT1), its own thread too, so a slow disk of the poses does not hold it. `Mod.Match.System` `MatchRecorderService`: at the end of each full tick, before the pose sample, the AI thread takes the rows of the Tick (`Bridge.Codec.Match`, microseconds) and queues them in the `MatchQueue` (`Mod.Match.Type`, `k_DefaultQueueItems` = 16384 ticks); it never waits, and a tick that does not fit counts as lost, with where, in the END block. Light ticks have no Tick and give nothing: a match never makes the recorder ask for a capture, and while a film is recorded the AI thread holds an every-tick demand, so a client in sparse mode leaves no holes in it. The file is `Matches\<yyyyMMdd_HHmmss>_<pid>.gmatch.part` in the storage folder (format in `Blam.Layout.MatchFile`), flushed after every block, and becomes `.gmatch` when its END block is written. What is recorded is `IsMatchRecordingActive`: only the films of the theater by default (`DescribeMatch` says whether it is one, once per load), the matches too with the option, and the bench key `match_data` decides its match. END says why it ended: `film_end`, `game_over` (complete if the recording has the start and no jumps), `unload`, `off` or `shutdown`. The engine does not end the match of a film at its last frame (DA0548): once a film stood still for 500 ms the writer thread reads its progress (`FilmProbeService::ReadCurrentProgress`, safe reads, another build of Reach gives nothing and the file ends at the unload) and marks it, and the AI thread ends the recording. Nothing else is recorded until the next load.
- Film (BOT4): serves the requests to open a film of the theater or to record a list of them (`FilmQueueService` of `Engine.Match`) every 200 ms. Its own thread because it copies files of hundreds of MB.
- `MatchRecorderOptions::OnSaved` tells each `.gmatch` that got its END and its name: `MatchThread` gives it to the `FilmQueueStore`, so the queue of films knows when to leave one.
- The poses of a film follow `IsPoseRecordingInFilmsEnabled` too (on by default); the ones of a match do not look at it. In a film the frame also has the objects without a player (`BuildPoseFrame` with `isFilm`), and the samples that lack them are not recorded (`IsFilmSample`: the light ones, and in multiplayer the ones without the placements): the AI thread holds an every-tick demand while the poses of a film are recorded, apart from the one of the match recording.
`DllMain` and `Proxy/` forward the real `wtsapi32` exports.

`WireEngine` also connects the `PlayerActionStore` of `Engine.Control` to `CaptureService::SetAppliedActionsPort` (DA0371), and the unhook disconnects it, next to the roster port.

The constructor of the Layer gives `EntryInjectionService` of `Engine.Render` the names of the nodes for `Log skeleton` (`SetNodeNameSource` with `StringIdService::Resolve` of `Blam.Map`, AN.1) and the player of the clips of the actors (`SetClipPlayer` with `ClipPlayerService::Play` of `DevTools.Viewer`, AN.2b).

## Does not
- Contain domain logic: it only builds, orders, connects and measures.

## Input and output
- Input: `DllMain` when MCC loads the proxy.
- Output: the whole system running inside the game.

## Public interface
None: it is the root, nothing imports it.

## Depends on
Every other project of the solution except `Tests` and `GoogleTest`.

## State between ticks
Owns every component: built in member order, destroyed in reverse; the threads are the last members, so they are joined first.

## Threads
Creates and stops every thread. The AI thread imports no development tool: the tools are tick observers registered from outside. Each thread that hands a tick on stamps its QPC mark on the `BridgeClock` that travels with it (P.3 C, DA0373): the AI thread `AiStartQpc` after taking the tick out of the queue and `AiEndQpc` before queueing it for the bridge thread, the bridge thread `FlattenStartQpc` after taking it out of its queue (all with `BridgeService::ReadQpc`).
Observers must not block.

Tick gate (TG.1, DA0380): `TickGateAdapter` (a port, the `TickGate` of `Engine.Capture`) runs `BridgeService::HoldTick` on the game thread before each tick. `Mod.Layer` connects it before the hooks and installs `TickGateDetour` after `SimulationTicksDetour` (it gets that hook's address and whether `ExecuteGameFrameDetour` is installed), and removes it before.

Ticks (DA0305): `TickProducerAdapter` (a port, the `TickProducer` of `Engine.Capture`) runs on the game thread from the tick hooks. It reads the bridge
clock (`CaptureClock`: the action tick of the state about to be copied), decides a light or a full capture and copies with `CaptureService`, then
pushes a `CapturedTick` (Snapshot, clock, generation, epoch, light, ticks lost before, first after load) into the `TickQueue` (one producer,
one consumer, FIFO, `k_TickQueueDepth` = 4). It queues only while the AI thread has the queue open (it is consuming: `Running` with the map
resources loaded) and `GetLoadedEpoch` equals the teardown epoch. A queue full for `k_ReadTimeout` loses the tick (counted in the next one as
DroppedBefore, which the AI thread logs; the hook adds it to the dropped ticks of the telemetry when it happens, so a discard never loses it). A decision tick that was queued is marked for the bridge right there (queued for the AI thread, not delivered to the client, RV.1), so
Lockstep waits at the tick of the decision plus the latency for the answer of the client even when the AI thread is behind. The first tick of a
teardown epoch restarts the numbering, the sparse state and the clock of the bridge. Ticks that go by without a clock read (the queue shut or the
map not loaded) make the next read not consecutive, so the jump is not counted as a clock skip (RV.1). The AI thread waits for a queued tick up to 10 ms, then looks
at the lifecycle again.

Sparse mode (Q101): when the bridge clock says IsSparse (the client asked for it, is connected and nobody needs every tick: the
every-tick demand of `SettingsStore` is 0), the game thread captures a tick that is not a decision with `CaptureLight` (DA0305) and the AI thread runs
`PipelineService::RunLight` over it. No full pipeline, no Tick, no push to the bridge, no
observer. The first tick after a map load and the first after the mode turned on run the whole pipeline, and so does every decision
tick. A light tick that the teardown cuts is discarded like a full one. Telemetry counts light ticks apart from the sweeps.

## Errors
A pipeline that cannot start (signature not found, hook not installed) is logged with the reason and the UI and the bridge show the
phase. A sweep slow enough to stall the game logs the time of every stage. A tick still running when the engine starts tearing down
(the game thread waits for it up to 1 s, C.9, and then runs the Cleanup) reads the state again between pipeline stages and before it
publishes: with the engine TearingDown or Destroyed it stops, publishes no Tick, no bridge frame and runs no observer, and is
counted (`LifecycleStore` discarded ticks, logged in the teardown INFO). When the teardown epoch changed (even if the AI thread never saw
TearingDown) it resets its per-map state, closes the queue and discards the ticks still in it (counted as discarded, one INFO line), and a tick
it takes from the queue with an epoch other than the current one is discarded, never processed against the stores of the new map. The game thread
waits at teardown only for the tick in progress, not for the queued ones. With the stage-boundary cut the stages end within a few milliseconds and
the observers after them must too (they are not cut), so the Cleanup does not overlap the tick unless the AI thread hangs past 1 s.
The check and the push are two steps, so observers must stay well under the 1 s cap (as well as not block).

## Requirements
- Order of the engine callbacks: engine first, then the tools (Gui, Viewer, Workbench), then the pipeline.
- The action source is connected before the action hook is installed.
- The announcer volume (RE.1): `Engine.Base` owns `AnnouncerStore` and `AnnouncerService`, `Engine.Capture` calls the service from `SimulationTicksDetour` and `Mod` only gives the Viewer the store in `EngineAccess` (`m_AnnouncerStore`). The service installs nothing, so there is nothing to unhook.
- The speed of the films (BOT4): `Mod` finds it (`FilmSpeedService::Install`) before the hook of `SimulationTicksDetour` goes in and forgets it (`Uninstall`) after it goes out, and gives the Workbench the store in `EngineAccess` (`m_FilmSpeedStore`).
- Object hide (TEMPORAL RE-G2a, what is left of the PuppetProbe of RE-G1a): `Engine.Base` owns `PuppetRequestStore` and `PuppetService`, `Engine.Capture` calls `Update` from `SimulationTicksDetour`, and `Mod` connects the rest: `WireEngine` installs the service with the engine (`OnEngineInitialized`), the unhook shows a hidden object (`ReleaseHide`, after `DrawCaptureService::Stop`) and uninstalls it, `OnCleanup` drops the hide and the source of the store, and the Viewer gets the store in `EngineAccess`.
- The POV (VW.9a): `PovService::Install` goes in with the engine and `Release(250 ms)` then `Uninstall` run first in the unhook, before the hook of `SimulationTicksDetour` is removed (it goes last): on the game thread `Release` gives the view back at once, on the main thread it waits (up to 250 ms, then a WARNING and it goes on; more than the 100 ms the tick producer waits in `k_ReadTimeout` plus one frame, so a frame held by a full queue still gets to serve the return) for `Update`, which runs in the tick hook, to put the view of user 0 back on the local player.
- The own camera (VW.24 B1, DA0399): `OwnCameraService::Install` goes in with the engine, after the POV, and the unhook runs `OwnCameraService::Release(250 ms)` and `Uninstall` right after the POV (the director type goes back in the same frames). `Mod` gives the Viewer the `OwnCameraStore` in `EngineAccess` (`m_OwnCameraStore`). It installs no hook.

## Tests
`TickProducerTests` in `Artemis.Tests` (RV.1) run `TickProducerAdapter` over the real `CaptureService` (fake memory), `BridgeService` (store with a fake region),
queue and `LifecycleStore`: the test executable compiles its two sources. In game, with the bench (`Tools/game.py`: perf and bots stress scenarios, golden film), `Agent/scripts/bridge_check.py` and the
stage-0 smoke test (`Agent/scripts/env_check.py`).
