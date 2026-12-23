"""
Client of the Artemis bridge (DA0135-DA0138): opens the shared memory of one MCC instance, reads the tick of each decision tick and
writes the action of each player Python controls. Windows only (named shared memory and events of the same session).

    from artemis.bridge import Bridge, select_region
    bridge = Bridge(select_region())
    bridge.set_control(owner=BridgeOwner.Python, mode=BridgeMode.Lockstep, agents=mask)
    tick = bridge.wait_tick()
    bridge.write_actions(tick.action_tick, {index: Action(handle=..., forward=1.0, yaw_delta=0.1)})

The layout comes from bridge_layout.py, generated from Data/Bridge/Bridge.xml: a region with another LayoutHash is refused.
"""
import contextlib
import ctypes
import glob
import json
import mmap
import os
import threading
import time
from ctypes import wintypes
from dataclasses import dataclass

import numpy as np

from . import bridge_layout as L
from .bridge_layout import BridgeMode, BridgeOwner, BridgePhase, BridgeSetupResult
from .match_setup import MatchSetup, SetupStatus, roster_to_array, roster_to_dict  # noqa: F401
from .semantic import RoundState

_kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
_kernel32.OpenEventW.restype = wintypes.HANDLE
_kernel32.OpenEventW.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR]
_kernel32.SetEvent.argtypes = [wintypes.HANDLE]
_kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
_kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
_kernel32.OpenFileMappingW.restype = wintypes.HANDLE
_kernel32.OpenFileMappingW.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR]
_kernel32.OpenProcess.restype = wintypes.HANDLE
_kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
_kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]

_FILE_MAP_READ = 0x0004
_SYNCHRONIZE = 0x00100000
_EVENT_MODIFY_STATE = 0x0002
_PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
_STILL_ACTIVE = 259

# How often the client heartbeat is raised (Artemis drops a client after 2 s without it).
HEARTBEAT_INTERVAL = 0.2

# Copies of a tick tried before giving up on it (each failed copy means Artemis was writing that buffer).
READ_RETRIES = 8
# read_tick_view (P.3 B, DA0374): the blocks it copies, with the Count field of the header that cuts each one (Match has none), and the blocks of
# the omniscient world (DA0370) it leaves in the shared buffer: published.entities and the like come back empty, never torn.
COPIED_BLOCKS = (("Players", "PlayerCount"), ("Objectives", "ObjectiveCount"), ("Stands", "StandCount"), ("Events", "EventCount"))
OMNISCIENT_BLOCKS = ("Entities", "Weapons", "Projectiles", "Explosives", "Lifts")


class BridgeError(Exception):
    """The region does not exist, is not an Artemis bridge, or has another layout."""


def qpc() -> int:
    """QueryPerformanceCounter, the clock of PublishQpc."""
    value = ctypes.c_int64()
    _kernel32.QueryPerformanceCounter(ctypes.byref(value))
    return value.value


def _is_alive(pid: int) -> bool:
    handle = _kernel32.OpenProcess(_PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    if not handle:
        return False
    try:
        code = wintypes.DWORD()
        return bool(_kernel32.GetExitCodeProcess(handle, ctypes.byref(code))) and code.value == _STILL_ACTIVE
    finally:
        _kernel32.CloseHandle(handle)


def region_exists(pid: int) -> bool:
    """Whether the shared memory of that pid exists. It only opens it: mmap with a tagname would create an empty one."""
    handle = _kernel32.OpenFileMappingW(_FILE_MAP_READ, False, L.REGION_PREFIX + str(pid))
    if not handle:
        return False
    _kernel32.CloseHandle(handle)
    return True


def discover() -> list:
    """
    Open regions (DA0136): the discovery files of %LOCALAPPDATA%\\Artemis\\Bridge whose MCC process is alive and whose mapping exists
    (a dead MCC leaves its file and Windows reuses pids), newest first.
    """
    folder = os.path.join(os.environ.get("LOCALAPPDATA", ""), "Artemis", L.DISCOVERY_FOLDER)
    found = []
    for path in sorted(glob.glob(os.path.join(folder, "*.json")), key=os.path.getmtime, reverse=True):
        try:
            with open(path, encoding="utf-8") as handle:
                entry = json.load(handle)
        except (OSError, ValueError):
            continue
        pid = int(entry.get("pid", 0))
        if _is_alive(pid) and region_exists(pid):
            found.append(entry)
    return found


def select_region(pid: int = None) -> int:
    """
    Pid of the region to open: the argument, else ARTEMIS_MCC_PID, else the only open one. Raises BridgeError instead of guessing between
    several MCC. A given pid needs no discovery file (the game may run without AppData), only its mapping.
    """
    source = "--pid"
    if pid is None:
        source = "ARTEMIS_MCC_PID"
        text = os.environ.get(source, "")
        if text:
            try:
                pid = int(text)
            except ValueError:
                raise BridgeError(f"{source} is not a number: {text!r}") from None
    if pid == 0:
        raise BridgeError("no open region: the MCC of the game watcher is not running (ARTEMIS_MCC_PID is 0)")
    if pid is not None:
        if not region_exists(pid):
            raise BridgeError(f"no open region of pid {pid} (from {source})")
        return pid
    pids = [int(entry["pid"]) for entry in discover()]
    if not pids:
        raise BridgeError("no open region (is MCC running with Artemis?)")
    if len(pids) > 1:
        raise BridgeError(f"several open regions (pids {', '.join(map(str, pids))}): use --pid")
    return pids[0]


# The controls of an AgentInput, bit 0 to 12 of Level and Edge (Diseno/22 sec. 2). Bits 13 to 31 are 0.
CONTROLS = ("Jump", "Crouch", "Fire", "Zoom", "ZoomIn", "ZoomOut", "Melee", "Ability", "ThrowGrenade", "Use", "SwitchWeapon",
            "SwitchGrenade", "Reload")
# The four states of a control in one window as (Level, Edge): nothing, tap, press and hold, still held.
CONTROL_STATES = ((0, 0), (0, 1), (1, 1), (1, 0))


@dataclass
class Action:
    """AgentInput of one player for one decision (DA0362, DA0365): what it does during the d ticks of the window. The axes go from -1 to 1;
    yaw_delta and pitch_delta are radians for the whole window. level and edge have one bit per control (CONTROLS)."""
    handle: int
    forward: float = 0.0
    left: float = 0.0
    yaw_delta: float = 0.0
    pitch_delta: float = 0.0
    level: int = 0
    edge: int = 0


def PackControls(states: dict):
    """({control name: state 0-3 of CONTROL_STATES}) -> (level, edge). A control left out is nothing."""
    level = edge = 0
    for name, state in states.items():
        bit = 1 << CONTROLS.index(name)
        is_level, is_edge = CONTROL_STATES[int(state)]
        level |= bit if is_level else 0
        edge |= bit if is_edge else 0
    return level, edge


class PublishedTick:
    """A copy of one published tick: the header and the rows in use."""

    def __init__(self, data: np.ndarray, received_qpc: int):
        self.data = data
        self.header = data["Header"]
        self.players = data["Players"][: int(self.header["PlayerCount"])]
        self.entities = data["Entities"][: int(self.header["EntityCount"])]
        self.match = data["Match"]
        # Flags and stands of a capture game, sorted by BaseTeam then Handle. The engine recreates a flag on reset, return and
        # capture, so its Handle changes and BaseTeam is what identifies it.
        self.objectives = data["Objectives"][: int(self.header["ObjectiveCount"])]
        self.stands = data["Stands"][: int(self.header["StandCount"])]
        # Live weapons (in a hand, on the floor or mounted) and live projectiles, sorted by Handle. The pose and the team are in the
        # entity of the same Handle. ChargeFraction and Energy are NaN when the weapon has no charge or no energy.
        self.weapons = data["Weapons"][: int(self.header["WeaponCount"])]
        self.projectiles = data["Projectiles"][: int(self.header["ProjectileCount"])]
        # Live explosives (fusion coils, land mines...) with the radius and damage of their explosion, sorted by Handle (DA0259).
        self.explosives = data["Explosives"][: int(self.header["ExplosiveCount"])]
        # Live lifts with the stages of their tag and the measured exit of the last biped they pushed, sorted by Handle (DA0261).
        self.lifts = data["Lifts"][: int(self.header["LiftCount"])]
        # The View of each row of Players (same order, DA0369). Views are computed only for the AgentSet (a bit of ViewMask, Head.IsComputed):
        # a row that is not computed is all zero.
        self.views = data["Views"][: int(self.header["ViewCount"])]
        self.view_mask = int(self.header["ViewMask"])
        # The newest events of the match up to this tick, oldest first. Bridge.new_events keeps only the unseen ones (DA0141).
        self.events = data["Events"][: int(self.header["EventCount"])]
        self.last_event_sequence = int(self.header["LastEventSequence"])
        self.action_tick = int(self.header["ActionTick"])
        # The player the user possesses (NO_HANDLE when none) and what it did in the last closed window of d ticks (DA0364): imitation data.
        self.possessed_player = int(self.header["PossessedPlayer"])
        self.possessed_input = self.header["PossessedInput"]
        self.match_id = int(self.header["MatchId"])
        self.received_qpc = received_qpc
        # Set by Bridge.read_tick_view only: the buffer the views still live in and the Sequence it had when they were read.
        # Bridge.is_unchanged tells whether they are still good. None in a whole copy (read_tick), which is never torn.
        self.buffer_index = None
        self.sequence = None
        self.publish_qpc = int(self.header["PublishQpc"])
        # The QPC marks of the tick on its way (game thread capture, AI thread in and out, bridge thread flatten start, all 0 when not set) and
        # the last decision the game thread needed in Lockstep with when it arrived at its tick plus d and when the decision was available
        # (NeedFlags: bit 0 waited, 1 timed out, 2 pause seen, 3 cut). Same clock as publish_qpc and qpc() (P.3 C, DA0373).
        self.capture_qpc = int(self.header["CaptureQpc"])
        self.ai_start_qpc = int(self.header["AiStartQpc"])
        self.ai_end_qpc = int(self.header["AiEndQpc"])
        self.flatten_start_qpc = int(self.header["FlattenStartQpc"])
        self.need_decision = int(self.header["NeedDecision"])
        self.need_qpc = int(self.header["NeedQpc"])
        self.need_end_qpc = int(self.header["NeedEndQpc"])
        self.need_flags = int(self.header["NeedFlags"])


    @property
    def round_index(self) -> int:
        """Round of the match, from 0."""
        return int(self.match["RoundIndex"])

    @property
    def round_state(self) -> RoundState:
        return RoundState(int(self.match["RoundState"]))

    @property
    def team_round_scores(self) -> np.ndarray:
        """Score of each team in the current round, indexed by team."""
        return self.match["TeamRoundScores"]

    @property
    def team_total_scores(self) -> np.ndarray:
        """Score of each team over the match, indexed by team."""
        return self.match["TeamTotalScores"]


class Bridge:
    """One open region. Raises BridgeError when it is not a live Artemis bridge with this layout."""

    def __init__(self, pid: int):
        self.pid = pid
        self.name = L.REGION_PREFIX + str(pid)
        # note: mmap with a tagname opens the region if Artemis created it, or creates an empty one: Magic tells them apart.
        self._mm = mmap.mmap(-1, L.REGION_SIZE, tagname=self.name)
        self.region = np.ndarray((), dtype=L.BridgeRegion, buffer=self._mm)
        self.artemis = self.region["Control"]["Artemis"]
        self.client = self.region["Control"]["Client"]
        self.buffers = self.region["Ticks"]
        self.actions = self.region["Actions"]
        self._action_sequence = ctypes.c_uint64.from_buffer(self._mm, L.OFFSETS["Control.Client.ActionSequence"])
        self._heartbeat = ctypes.c_uint64.from_buffer(self._mm, L.OFFSETS["Control.Client.ClientHeartbeat"])
        self._events = []
        self._stop = threading.Event()
        self._thread = None
        try:
            self._check()
            self._tick_event = self._open_event(L.TICK_EVENT_SUFFIX)
            self._action_event = self._open_event(L.ACTION_EVENT_SUFFIX)
        except BridgeError:
            self.close()
            raise
        self.qpc_frequency = int(self.artemis["QpcFrequency"]) or 1
        self.last_published_ticks = int(self.artemis["PublishedTicks"])
        self.tears = 0
        # Cost in ns of the copy of the last read_tick (the measurement of F4.9: CtfConfig.timing).
        self.last_copy_ns = 0
        # Cursor of new_events: last event sequence returned, the match it belongs to, and events lost from the window.
        self.event_cursor = 0
        self.event_gaps = 0
        self._event_match = None
        # A new client starts clean: requests left by a client that died must not be taken as this one's.
        self.client["AgentMask"] = 0
        self.client["RequestPause"] = 0
        self.client["RequestSparse"] = 0
        self.client["RequestTurnLimit"] = 0.0
        self.client["RequestEndRound"] = int(self.artemis["EndRoundSequence"])
        self.client["RequestSetup"] = int(self.artemis["SetupSequence"])
        self.client["RequestSetupFields"] = 0
        self.client["RequestSetupPreset"][:] = 0
        self.client["RequestSetupMap"][:] = 0
        self.client["RequestSetupRoster"]["Teams"][:] = 0
        self.client["RequestSetupRoster"]["Auto"] = 0
        self.client["RequestMode"] = BridgeMode.Free
        self.client["RequestOwner"] = BridgeOwner.UI
        self.client["ClientPid"] = os.getpid()
        self._thread = threading.Thread(target=self._beat, name="ArtemisBridgeHeartbeat", daemon=True)
        self._thread.start()

    def _check(self):
        if int(self.artemis["Magic"]) != L.MAGIC:
            raise BridgeError(f"{self.name}: no Artemis bridge (Magic {int(self.artemis['Magic']):#x})")
        if int(self.artemis["LayoutHash"]) != L.LAYOUT_HASH:
            raise BridgeError(f"{self.name}: layout {int(self.artemis['LayoutHash']):#018x}, this client has {L.LAYOUT_HASH:#018x}: "
                              "regenerate (GenerateBridge.py) or deploy the matching DLL")

    def _open_event(self, suffix):
        handle = _kernel32.OpenEventW(_SYNCHRONIZE | _EVENT_MODIFY_STATE, False, self.name + suffix)
        if not handle:
            raise BridgeError(f"{self.name}{suffix}: event not found (error {ctypes.get_last_error()})")
        self._events.append(handle)
        return handle

    def _beat(self):
        while not self._stop.wait(HEARTBEAT_INTERVAL):
            self._heartbeat.value += 1

    @property
    def phase(self):
        """State of the engine as Artemis publishes it: a BridgePhase (Idle when there is no match)."""
        value = int(self.artemis["Phase"])
        return BridgePhase(value) if value in BridgePhase._value2member_map_ else None

    @property
    def is_alive(self) -> bool:
        """Artemis still has the region open with this layout."""
        return int(self.artemis["Magic"]) == L.MAGIC

    def set_control(self, owner=None, mode=None, period=None, latency=None, scale=None, agents=None, turn_limit=None,
                    sparse=None):
        """Asks for the owner, the mode, N, d, the time scale and the players (mask of player table indices) Python controls.
        Artemis applies them in its next control update (50 ms) and reports what is in effect in the Artemis part of the control.
        turn_limit: most radians per tick and per axis the look of each agent may ask (DA0363), 0 = no limit. What it cuts is lost, so a
        YawDelta above turn_limit * d does not arrive whole. Artemis reads it when it applies each decision.
        sparse: True asks Artemis to run its pipeline only on decision ticks (Q101), False on every tick. It is only a request: the
        effective one is is_sparse. Artemis keeps every tick while a recorder or a tool needs them, and while no client is connected."""
        if sparse is not None:
            self.client["RequestSparse"] = 1 if sparse else 0
        if turn_limit is not None:
            self.client["RequestTurnLimit"] = turn_limit
        if period is not None:
            self.client["RequestPeriod"] = period
        if latency is not None:
            self.client["RequestLatency"] = latency
        if scale is not None:
            self.client["RequestScale"] = scale
        if agents is not None:
            self.client["AgentMask"] = agents
        if mode is not None:
            self.client["RequestMode"] = mode
        if owner is not None:
            self.client["RequestOwner"] = owner

    @property
    def is_sparse(self) -> bool:
        """Whether Artemis runs its pipeline only on decision ticks right now (Q101), the effective value of set_control(sparse=...)."""
        return int(self.artemis["IsSparse"]) != 0

    def pause(self, wait=True, timeout=2.0) -> bool:
        """Holds the logic ticks of the instance while Python owns it (DA0143): frames run without ticks and, in Lockstep, the wait
        for a decision has no cap, so a long step (a PPO update) never times out and no action is ever applied stale. Safe at any
        point, answered or not. The heartbeat keeps running on its own thread. With wait, returns once Artemis reports IsPaused."""
        self.client["RequestPause"] = 1
        return self.wait_control(timeout, IsPaused=1) if wait else True

    def resume(self, wait=True, timeout=2.0) -> bool:
        """Lets the ticks run again. The cap of the Lockstep wait starts over from now."""
        self.client["RequestPause"] = 0
        return self.wait_control(timeout, IsPaused=0) if wait else True

    def end_round(self, wait=True, timeout=2.0) -> bool:
        """Ends the round once while Python owns the instance (DA0144), as the end_round action of Megalo: the team or player with the
        highest score wins, and the last round ends the match. With wait, returns once Artemis saw the request, which is not proof:
        it is dropped without ownership or outside a match. The proof, and the end of the episode, is the RoundEnd or GameOver event
        of a later tick (after the pause, inside bridge.paused(): the engine posts it in a tick)."""
        sequence = (int(self.client["RequestEndRound"]) + 1) & 0xFFFFFFFF
        self.client["RequestEndRound"] = sequence
        return self.wait_control(timeout, EndRoundSequence=sequence) if wait else True

    def request_setup(self, preset=None, map=None, roster=None, wait=True, timeout=2.0):
        """Asks for one match setup while Python owns the instance: the gametype preset, the map variant and the bots, whole or not at all.
        A field that is None is not asked for (no change). preset is the name of a preset (Data/Presets, compiled to the storage folder by
        Tools/presets.py), and "" asks for the base values of the gametype. map is the name of a match config recorded from the lobby (its
        map variant is used, Q98) and has to be one of the loaded .map, and "" asks for the map variant the match loaded with. roster is
        the bots (see roster_to_array). In the lobby Artemis writes it at the next start (AtLoad). In a match it waits for the next round
        break: Pending now, then Applied when the round has ended, or Rejected when nothing could be applied (a preset that changes what
        only a load can change, a trait set the script lacks, a map that does not fit, a roster that does not fit, an unknown name): the
        reason says why. The break comes with end_round(), or with the end of the round of the game.
        With wait, returns the SetupStatus once Artemis echoed the request, or None if it did not within the timeout. It is stale when the
        request was dropped without ownership. Without wait, returns None at once."""
        fields = 0
        preset_raw = map_raw = b""
        if preset is not None:
            preset_raw = str(preset).encode("ascii")
            if len(preset_raw) >= L.PRESET_NAME_SIZE:
                raise ValueError(f"preset name longer than {L.PRESET_NAME_SIZE - 1} characters: {preset!r}")
            fields |= L.SETUP_PRESET
        if map is not None:
            map_raw = str(map).encode("ascii")
            if len(map_raw) > L.MAP_NAME_SIZE:
                raise ValueError(f"map name longer than {L.MAP_NAME_SIZE} characters: {map!r}")
            fields |= L.SETUP_MAP
        roster_bytes = None
        if roster is not None:
            roster_bytes = roster_to_array(roster)
            fields |= L.SETUP_ROSTER
        # The fields and the mask first and the counter after them: Artemis reads them when it sees the counter change.
        self.client["RequestSetupPreset"][:] = np.frombuffer(preset_raw.ljust(L.PRESET_NAME_SIZE, b"\0"), dtype=np.uint8)
        self.client["RequestSetupMap"][:] = np.frombuffer(map_raw.ljust(L.MAP_NAME_SIZE, b"\0"), dtype=np.uint8)
        if roster_bytes is not None:
            self.client["RequestSetupRoster"]["Teams"][:] = roster_bytes[:L.MAX_TEAMS]
            self.client["RequestSetupRoster"]["Auto"] = roster_bytes[L.MAX_TEAMS]
        self.client["RequestSetupFields"] = fields
        sequence = (int(self.client["RequestSetup"]) + 1) & 0xFFFFFFFF
        self.client["RequestSetup"] = sequence
        if not wait or not self.wait_control(timeout, SetupSequence=sequence):
            return None
        return self.setup_status

    def request_preset(self, name, wait=True, timeout=2.0):
        """Shortcut of request_setup(preset=name): returns its result (a BridgeSetupResult) or None."""
        status = self.request_setup(preset=name, wait=wait, timeout=timeout)
        return status.result if status else None

    def request_map(self, name, wait=True, timeout=2.0):
        """Shortcut of request_setup(map=name): returns its result (a BridgeSetupResult) or None."""
        status = self.request_setup(map=name, wait=wait, timeout=timeout)
        return status.result if status else None

    @property
    def setup_result(self):
        """What became of the last request_setup, as a BridgeSetupResult."""
        value = int(self.artemis["SetupResult"])
        return BridgeSetupResult(value) if value in BridgeSetupResult._value2member_map_ else BridgeSetupResult.Unknown

    @property
    def setup_status(self) -> SetupStatus:
        """The result, the round and the reason of the last request_setup."""
        raw = bytes(np.asarray(self.artemis["SetupReason"], dtype=np.uint8))
        reason = raw.split(b"\0", 1)[0].decode("ascii", "replace")
        return SetupStatus(self.setup_result, int(self.artemis["SetupRound"]), reason)

    @property
    def active_preset(self) -> str:
        """Name of the active gametype preset, empty when there is none."""
        raw = bytes(np.asarray(self.artemis["ActivePreset"], dtype=np.uint8))
        return raw.split(b"\0", 1)[0].decode("ascii", "replace")

    @property
    def active_map(self) -> str:
        """Name of the active map variant, empty when there is none (the one the match loaded with)."""
        raw = bytes(np.asarray(self.artemis["ActiveMap"], dtype=np.uint8))
        return raw.split(b"\0", 1)[0].decode("ascii", "replace")

    @property
    def active_roster(self):
        """The bots of the active setup as a dict (see roster_to_dict), or None when it has no roster."""
        if not int(self.artemis["ActiveHasRoster"]):
            return None
        roster = self.artemis["ActiveRoster"]
        return roster_to_dict(np.asarray(roster["Teams"]), roster["Auto"])

    def wait_setup(self, timeout=10.0):
        """Waits until the last request is no longer Pending and returns its SetupStatus (still Pending after the timeout)."""
        end = time.time() + timeout
        while self.setup_result == BridgeSetupResult.Pending and time.time() < end:
            time.sleep(0.02)
        return self.setup_status

    @contextlib.contextmanager
    def paused(self):
        """with bridge.paused(): train() -- pauses for the block and resumes after it, also on an exception."""
        self.pause()
        try:
            yield self
        finally:
            self.resume()

    def wait_control(self, timeout=2.0, **expected) -> bool:
        """Waits until the Artemis part of the control has the expected values (e.g. Owner=1, Mode=1, IsClientConnected=1)."""
        end = time.time() + timeout
        while time.time() < end:
            if all(int(self.artemis[k]) == int(v) for k, v in expected.items()):
                return True
            time.sleep(0.02)
        return False

    def read_tick(self):
        """The last published tick, copied, or None if Artemis was writing it every time it was copied."""
        for _ in range(READ_RETRIES):
            index = int(self.artemis["ActiveBuffer"])
            before = int(self.buffers["Sequence"][index])
            if before & 1:
                self.tears += 1
                continue
            started = time.perf_counter_ns()
            data = self.buffers[index:index + 1].copy()[0]
            self.last_copy_ns = time.perf_counter_ns() - started
            after = int(self.buffers["Sequence"][index])
            if after == before and int(data["Sequence"]) == before and int(data["SequenceEnd"]) == before:
                return PublishedTick(data, qpc())
            self.tears += 1
        return None

    def read_tick_view(self):
        """The last published tick WITHOUT copying the Views (P.3 B, DA0374), or None if Artemis was writing it every time.
        Header, Players, Match, Objectives, Stands and Events are copies (small: they are kept and used after deciding); views is a numpy view
        on the shared buffer, so it can change under the reader: whoever reads it calls is_unchanged(published) afterwards and, if it is False,
        reread_tick(). The omniscient blocks (entities, weapons, projectiles, explosives, lifts) are not copied and not read: they come back
        empty. last_copy_ns is the cost of the small copies. published.buffer_index and published.sequence say where the views are and which
        tick they were read from."""
        for _ in range(READ_RETRIES):
            index = int(self.artemis["ActiveBuffer"])
            before = int(self.buffers["Sequence"][index])
            if before & 1:
                self.tears += 1
                continue
            tick = self.buffers[index]
            started = time.perf_counter_ns()
            header = tick["Header"].copy()
            blocks = {"Header": header, "Match": tick["Match"].copy(), "Views": tick["Views"]}
            for name, count in COPIED_BLOCKS:
                blocks[name] = tick[name][: int(header[count])].copy()
            for name in OMNISCIENT_BLOCKS:
                blocks[name] = tick[name][:0]
            self.last_copy_ns = time.perf_counter_ns() - started
            # The copies are one snapshot only if the tick did not change while they were made.
            if self._has_sequence(index, before):
                published = PublishedTick(blocks, qpc())
                published.buffer_index, published.sequence = index, before
                return published
            self.tears += 1
        return None

    def _has_sequence(self, index, sequence) -> bool:
        return int(self.buffers["Sequence"][index]) == sequence and int(self.buffers["SequenceEnd"][index]) == sequence

    def is_unchanged(self, published) -> bool:
        """Whether the views of a read_tick_view are still the tick they were read from: Sequence and SequenceEnd of its buffer equal the
        (even) Sequence read at the start. A copy of read_tick is always True. Call it after the last read of the views."""
        if published.buffer_index is None:
            return True
        return self._has_sequence(published.buffer_index, published.sequence)

    def reread_tick(self):
        """After is_unchanged said False: the newest published tick, read again without copy (None if it could not be read). The next
        wait_tick goes on after it."""
        published = self.read_tick_view()
        if published is not None:
            published.skipped = 0
            self.last_published_ticks = int(self.artemis["PublishedTicks"])
        return published

    def wait_tick(self, timeout=2.0, copy=True):
        """The next tick after the last one returned, or None after the timeout (no match running, or no client connected yet).
        In Free mode ticks may be skipped if this client is slower than the decisions (PublishedTick.skipped tells how many).
        copy=False reads it with read_tick_view (CtfEnv): the views stay in the shared buffer, see is_unchanged."""
        end = time.time() + timeout
        while True:
            count = int(self.artemis["PublishedTicks"])
            if count != self.last_published_ticks:
                published = self.read_tick() if copy else self.read_tick_view()
                if published is not None:
                    published.skipped = max(0, count - self.last_published_ticks - 1)
                    self.last_published_ticks = count
                    return published
            left = end - time.time()
            if left <= 0 or not self.is_alive:
                return None
            _kernel32.WaitForSingleObject(self._tick_event, int(min(left, 0.05) * 1000) + 1)

    def new_events(self, published):
        """The events of the tick this client has not seen yet (by Sequence), oldest first. Starts over with each match.
        Events that left the window of MaxTickEvents before a tick was read are counted in event_gaps."""
        if published.match_id != self._event_match or published.last_event_sequence < self.event_cursor:
            self._event_match = published.match_id
            self.event_cursor = 0
        fresh = published.events[published.events["Sequence"] > self.event_cursor]
        if len(fresh):
            oldest = int(fresh["Sequence"][0])
            if self.event_cursor and oldest > self.event_cursor + 1:
                self.event_gaps += oldest - self.event_cursor - 1
            self.event_cursor = int(fresh["Sequence"][-1])
        return fresh

    def write_actions(self, decision_tick: int, actions: dict):
        """Writes the actions of one decision ({player table index: Action}) and publishes it. Players left out keep what Artemis has:
        it repeats the held controls without look or taps (DA0363). Must be called for every tick in Lockstep, even with no actions, or the game waits for it."""
        for index, action in actions.items():
            # The slot is marked as being written (DecisionTick 0) until its fields are complete, so Artemis never copies it half done.
            self.actions["DecisionTick"][index] = 0
            self.actions["PlayerHandle"][index] = action.handle
            for field, value in (("MoveForward", action.forward), ("MoveLeft", action.left), ("YawDelta", action.yaw_delta),
                                 ("PitchDelta", action.pitch_delta), ("Level", action.level), ("Edge", action.edge)):
                self.actions["Input"][field][index] = value
            self.actions["DecisionTick"][index] = decision_tick
        # note: x64 keeps the order of stores, so Artemis sees the actions once it sees the sequence.
        self._action_sequence.value = decision_tick
        _kernel32.SetEvent(self._action_event)

    def counters(self) -> dict:
        """The counters of the Artemis part of the control."""
        names = ["PublishedTicks", "LateActions", "LockstepWaits", "LockstepWaitNs", "LockstepTimeouts", "HandleMismatches",
                 "RejectedActions", "ClockSkips", "ActionTick", "MatchId", "LockstepWaitMaxNs", "FlattenNs", "FlattenMaxNs",
                 "PausedFrames", "IsPaused"]
        return {name: int(self.artemis[name]) for name in names}

    def close(self):
        """Gives the instance back to the UI and leaves: heartbeat 0 tells Artemis at once (a client that dies is noticed in 2 s)."""
        if self._thread is not None:
            self.client["AgentMask"] = 0
            self.client["RequestPause"] = 0
            self.client["RequestSparse"] = 0
            self.client["RequestMode"] = BridgeMode.Free
            self.client["RequestOwner"] = BridgeOwner.UI
            self._stop.set()
            self._thread.join()
            self._thread = None
            self._heartbeat.value = 0
        for handle in self._events:
            _kernel32.CloseHandle(handle)
        self._events = []
        self.artemis = self.client = self.buffers = self.actions = self.region = None
        self._action_sequence = self._heartbeat = None
        self._mm.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()
