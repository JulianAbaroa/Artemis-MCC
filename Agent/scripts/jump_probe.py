"""jump_probe.py JMP.1 (DA0395): maximum height of the jump of the Spartan, standing and crouching, per gravity / jump traits. Runs on Windows against
a running MCC (bridge, Lockstep, ONE agent: the first live bot, like `bridge_check.py controls`):

    start the match (Map M.1, flat floor, one bot):  python Tools/game.py run Ignore/Regresion/Banco/mv1_salto.json --no-wait
    when the scenario is Running:                    python Tools/game.py py Agent/scripts/jump_probe.py [options]
    (game.py takes --help and --wait itself: for this text write  game.py py Agent/scripts/jump_probe.py -- --help)

    --jumps N           jumps of each type per traits (default 5)
    --types a,b,c       stand (jump standing), crouch_air (jump, crouch 0.2 s after take-off), crouch_first (crouch until crouched, then
                        jump holding it); default all three
    --traits G:J,...    list of gravity code : jump height % to measure, written to the base traits of the running game variant with
                        variant_poke (V+0x304 +0x19 gravity enum, +0x1C jump i32 %, -1 = unchanged) and restored at the end, for example
                        --traits 2:100,3:100,3:150. The effective traits of the agent are read back (player +0x328) and a pair that did
                        not apply (a team or respawn trait overrides it) is skipped with a note. Without it: the traits as they are.
                        Gravity codes (A19_Traits.txt): 0 unchanged, 2 = 75% (measured, 3.128 wu/s^2); 1 = 50, 3 = 100, 4 = 150, 5 = 200
                        by the name of the enum, unmeasured (the g estimate of the table tells).
    --crouch-after S    crouch_air: seconds after take-off before crouching (default 0.2)
    --period N          Lockstep decision every N ticks (default 2; the apex error is at most g (N / 60)^2 / 8, < 0.001 wu)
    --scale X           game speed (default 1)
    --player N          table index of the agent (default: the first live bot)
    --match-wait S      seconds to wait for a running match (default 120; not --wait: game.py py takes that one itself)
    --pid PID           MCC process
Prints a table (feet = origin of the biped, eye = view Eye of the Tick when the agent has a view; height over the floor in wu), the DA0395
comparison and writes it to Ignore/Temporal/mv1/jump_probe_<time>.txt. Exit 0 when every jump type of every traits has valid jumps.
Offline part (pure, tested in Tools/Tests/test_jump_probe.py): JumpsOf, Stats, Table, CompareDA0395.
"""
import argparse
import os
import statistics
import struct
import sys
import time
from dataclasses import dataclass

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

FLOOR_FRAMES = 3         # grounded frames before the take-off that give the floor (median)
LAND_TOL = 0.15          # a landing this far from the floor is another surface (head against a ceiling, a ledge): not a valid jump
TICKS_PER_SECOND = 60.0
PROBE_JUMP = 0.9         # DA0395: Rays.xml, jump probe (height over the feet)
PROBE_CROUCH = 0.5       # DA0395: Rays.xml, crouch probe
TYPES = ("stand", "crouch_air", "crouch_first")
GRAVITY_PERCENT = {0: None, 1: 50, 2: 75, 3: 100, 4: 150, 5: 200}
TRAITS_BASE = 0x304
TRAIT_GRAVITY = 0x19
TRAIT_JUMP = 0x1C
TRAITS_PLAYER = 0x328
PLAYER_SIZE = 0x490
CROUCHED = 0.9           # CrouchFraction from which the agent counts as crouched (control_check.CROUCH_FRACTION)


@dataclass
class Reading:
    """What one decision saw: the tick, the z of the feet (origin of the biped), of the eye (None without view), grounded, crouch."""
    tick: int
    feet: float
    eye: float = None
    grounded: bool = True
    crouch: float = 0.0


@dataclass
class Jump:
    floor: float
    apex: float
    height: float
    eye_apex: float
    air_ticks: int
    complete: bool          # the series saw the landing, and the apex was before the last frame in the air
    landed: float
    note: str = ""

    @property
    def valid(self):
        return self.complete and abs(self.landed - self.floor) <= LAND_TOL

    @property
    def gravity(self):
        """g of a symmetric flight: 8 h / T^2 in wu/s^2 (None for a cut jump)."""
        seconds = self.air_ticks / TICKS_PER_SECOND
        return 8.0 * self.height / (seconds * seconds) if self.valid and seconds > 0 else None


def JumpsOf(series):
    """The jumps of a series of Readings (one per decision). Take-off = a grounded frame followed by one in the air; floor = median z of the
    grounded frames before it (up to FLOOR_FRAMES); apex = highest feet z in the air; landing = the next grounded frame. A series that ends in
    the air gives a jump with complete False (cut). Height = apex - floor."""
    jumps, i, n = [], 0, len(series)
    while i < n - 1:
        if not (series[i].grounded and not series[i + 1].grounded):
            i += 1
            continue
        before = []
        j = i
        while j >= 0 and series[j].grounded and len(before) < FLOOR_FRAMES:
            before.append(series[j].feet)
            j -= 1
        floor = statistics.median(before)
        k = i + 1
        while k < n and not series[k].grounded:
            k += 1
        air = series[i + 1:k]
        apex_frame = max(air, key=lambda r: r.feet)
        eyes = [r.eye for r in air if r.eye is not None]
        complete = k < n and apex_frame is not air[-1]
        landed = series[k].feet if k < n else air[-1].feet
        note = "" if complete else ("cut: the series ends in the air" if k >= n else "apex at the last frame in the air")
        jumps.append(Jump(floor, apex_frame.feet, apex_frame.feet - floor, (max(eyes) - floor) if eyes else None,
                          (series[k].tick - series[i].tick) if k < n else 0, complete, landed, note))
        i = k
    return jumps


def Stats(values):
    """(n, mean, min, max) or None."""
    values = list(values)
    return (len(values), statistics.fmean(values), min(values), max(values)) if values else None


def EyeHeights(series):
    """Eye height over the feet of the grounded frames (stand: crouch < 0.1, crouched: crouch >= CROUCHED): (stand, crouched), None if none."""
    rows = [(r.eye - r.feet, r.crouch) for r in series if r.grounded and r.eye is not None]
    stand = [h for h, c in rows if c < 0.1]
    low = [h for h, c in rows if c >= CROUCHED]
    return (statistics.median(stand) if stand else None, statistics.median(low) if low else None)


def Cell(stats):
    return "      -               " if stats is None else f"{stats[1]:5.3f} {stats[2]:5.3f} {stats[3]:5.3f} n{stats[0]:<2}"


def Table(results):
    """results: [(label, {type: [Jump]})]. ASCII table, mean min max (wu) of the feet apex per type, plus the eye apex and the g estimate."""
    types = [t for t in TYPES if any(t in r for _, r in results)]
    head = f"{'traits':26}" + "".join(f"{t:^25}" for t in types) + "  eye apex stand  g est"
    out = [head, f"{'':26}" + "".join(f"{'mean  min   max   n':^25}" for _ in types)]
    for label, by_type in results:
        row = f"{label:26}"
        for t in types:
            row += f"{Cell(Stats(j.height for j in by_type.get(t, []) if j.valid)):^25}"
        eye = Stats(j.eye_apex for j in by_type.get("stand", []) if j.valid and j.eye_apex is not None)
        gs = [j.gravity for js in by_type.values() for j in js if j.gravity is not None]
        out.append(row + f"  {('%5.3f' % eye[1]) if eye else '    -':>14}  {('%5.2f' % statistics.fmean(gs)) if gs else '   -'}")
    return out


def CompareDA0395(stand_max, crouch_max, eye_stand=None, eye_crouch=None):
    """One line against the provisional probes of DA0395 (jump 0.9, crouch 0.5 wu over the feet)."""
    parts = []
    if stand_max is not None:
        parts.append(f"jump probe {PROBE_JUMP:.2f} wu vs measured max standing {stand_max:.3f}: " + (
            f"the probe is {PROBE_JUMP - stand_max:.3f} ABOVE the jump (a wall the probe sees free is not jumpable)" if PROBE_JUMP > stand_max + 0.005
            else f"the probe is {stand_max - PROBE_JUMP:.3f} below the jump (it sees as jumpable what is)"))
    if crouch_max is not None:
        parts.append(f"max jump crouching {crouch_max:.3f}")
    if eye_stand is not None and eye_crouch is not None:
        parts.append(f"eye over the feet {eye_stand:.3f} standing, {eye_crouch:.3f} crouched; crouch probe {PROBE_CROUCH:.2f}")
    return "DA0395: " + ("; ".join(parts) if parts else "no valid jumps to compare")


def ParseTraits(text):
    """'2:100,3:150' -> [(2, 100), (3, 150)]."""
    pairs = []
    for item in text.split(","):
        grav, _, jump = item.strip().partition(":")
        pairs.append((int(grav), int(jump)))
    return pairs


def TraitsLabel(grav, jump):
    pct = GRAVITY_PERCENT.get(grav)
    return f"grav {grav}" + (f" ({pct}%)" if pct else "") + (f" jump {jump}%" if jump >= 0 else " jump unch.")


# ---- the part that needs MCC (Windows) -------------------------------------------------------------------------------------------

def ReadingOf(published, handle, sample):
    eye = None
    rows = [i for i, p in enumerate(published.players) if int(p["Handle"]) == handle]
    if rows and rows[0] < len(published.views):
        view = published.views[rows[0]]
        try:
            if int(view["Head"]["IsComputed"]):
                eye = float(view["Self"]["Eye"]["Z"])
        except (KeyError, ValueError, IndexError):
            eye = None
    return Reading(sample.tick, sample.pos[2], eye, sample.grounded, sample.crouch_fraction)


def RunJump(driver, kind, args, bc, cc):
    """One jump of `kind`; returns the Readings of its decisions (from before the take-off to after the landing)."""
    series, jumped, took_off, landed_at, crouching = [], False, None, None, False
    end = time.time() + 6.0
    while time.time() < end:
        published = driver.Wait()
        sample = cc.SampleOf(published, driver.handle)
        if sample is None or not sample.alive or not sample.has_body:
            driver.Answer(None)
            continue
        reading = ReadingOf(published, driver.handle, sample)
        series.append(reading)
        held = []
        if kind == "crouch_first":
            held.append(("Crouch", "level"))
            if not jumped and len(series) > 2 and reading.grounded and reading.crouch >= CROUCHED:
                held.append(("Jump", "edge"))
                jumped = True
        else:
            if not jumped:
                held.append(("Jump", "edge"))
                jumped = True
            elif kind == "crouch_air" and took_off is not None and (reading.tick - took_off) / TICKS_PER_SECOND >= args.crouch_after:
                held.append(("Crouch", "level"))
        first = kind == "crouch_first" and len(series) == 1 or kind == "crouch_air" and not crouching and ("Crouch", "level") in held
        crouching = crouching or ("Crouch", "level") in held
        phase = cc.Phase("probe", "", controls=tuple(held))
        driver.Answer(cc.PhaseInput(phase, first, bc.CONTROLS))
        if jumped and took_off is None and not reading.grounded:
            took_off = reading.tick
        if took_off is not None and reading.grounded:
            landed_at = landed_at if landed_at is not None else len(series)
            if len(series) - landed_at >= 2:
                break
    return series


def Apply(state, grav, jump):
    """Writes gravity and jump to the base traits of the game variant (Effective reads what the agent has afterwards)."""
    p, V, pl, index = state
    p.write(V + TRAITS_BASE + TRAIT_GRAVITY, bytes([grav]))
    p.write(V + TRAITS_BASE + TRAIT_JUMP, struct.pack("<i", jump))


def Effective(state):
    p, V, pl, index = state
    block = p.read(pl + index * PLAYER_SIZE + TRAITS_PLAYER, 0x2C)
    return block[TRAIT_GRAVITY], struct.unpack_from("<i", block, TRAIT_JUMP)[0]


def Main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--jumps", type=int, default=5)
    parser.add_argument("--types", default=",".join(TYPES))
    parser.add_argument("--traits", default="")
    parser.add_argument("--crouch-after", type=float, default=0.2)
    parser.add_argument("--period", type=int, default=2)
    parser.add_argument("--scale", type=float, default=1.0)
    parser.add_argument("--player", type=int, default=None)
    parser.add_argument("--match-wait", type=int, default=120)
    parser.add_argument("--pid", type=int, default=None)
    args = parser.parse_args(argv)
    kinds = [t for t in args.types.split(",") if t]
    if any(t not in TYPES for t in kinds) or args.jumps < 1 or args.period < 1:
        print(f"usage: --types from {', '.join(TYPES)}, --jumps >= 1, --period >= 1")
        return 2
    try:
        wanted = ParseTraits(args.traits) if args.traits else [None]
    except ValueError:
        print("usage: --traits G:J,G:J (integers, for example 2:100,3:150)")
        return 2
    import bridge_check as bc
    import variant_poke as vp
    from artemis import control_check as cc
    from artemis.bridge import BridgeError, BridgeMode, BridgeOwner
    from artemis.bridge import CONTROLS
    bc.CONTROLS = CONTROLS
    lines = []

    def Say(text):
        print(text)
        sys.stdout.flush()
        lines.append(text)

    try:
        with bc.Open(argparse.Namespace(pid=args.pid)) as bridge:
            if not bc.WaitRunning(bridge, args.match_wait):
                print(f"FAIL no match running after {args.match_wait} s")
                return 1
            bridge.set_control(owner=BridgeOwner.Python, mode=BridgeMode.Lockstep, period=args.period, latency=args.period, scale=args.scale,
                               agents=0, turn_limit=0.0)
            if not bridge.wait_control(Owner=BridgeOwner.Python, IsClientConnected=1):
                print("FAIL Artemis did not hand the instance over")
                return 1
            driver = bc.Driver(bridge)
            driver.Wait()
            driver.handle = bc.PickAgent(driver.published, args.player)
            driver.Answer()
            if driver.handle == cc.NO_HANDLE:
                print("FAIL no bot (or no player with that index) to play")
                return 1
            state = None
            if args.traits:
                p, V, pl, tid, mode = vp.resolve(bridge.pid)
                state = (p, V, pl, driver.handle & 0xFFFF)
                original = (p.read(V + TRAITS_BASE + TRAIT_GRAVITY, 1)[0], struct.unpack("<i", p.read(V + TRAITS_BASE + TRAIT_JUMP, 4))[0])
                Say(f"base traits of the variant before: gravity {original[0]} jump {original[1]}")
            Say(f"agent handle {driver.handle:#x}; {args.jumps} jumps of {', '.join(kinds)} per traits; Lockstep every {args.period} ticks")
            driver.Agents(True)
            results, ok, eyes = [], True, (None, None)
            try:
                for pair in wanted:
                    label = "as they are"
                    if pair is not None:
                        label = TraitsLabel(*pair)
                        Apply(state, *pair)
                        driver.Quiet(0.5, 3)
                        got = Effective(state)
                        if got != (pair[0], pair[1]):
                            Say(f"SKIP {label}: in effect the agent has gravity {got[0]} jump {got[1]} (another trait overrides it)")
                            ok = False
                            continue
                    by_type = {}
                    for kind in kinds:
                        by_type[kind] = []
                        for n in range(args.jumps):
                            driver.Quiet(1.0, 3)
                            series = RunJump(driver, kind, args, bc, cc)
                            js = JumpsOf(series)
                            by_type[kind] += js
                            if kind == "crouch_first" and eyes == (None, None):
                                eyes = EyeHeights(series)
                            Say(f"  {label} {kind} #{n + 1}: " + (", ".join(f"h {j.height:.3f} floor {j.floor:.3f} apex {j.apex:.3f}" + ("" if j.valid else f" INVALID {j.note}") for j in js) or "no jump seen"))
                        ok = ok and any(j.valid for j in by_type[kind])
                    results.append((label, by_type))
            finally:
                if state is not None:
                    Apply(state, *original)
                    Say(f"base traits restored: gravity {original[0]} jump {original[1]}")
                driver.Agents(False)
    except BridgeError as error:
        print(f"FAIL {error}")
        return 2
    Say("")
    for row in Table(results):
        Say(row)
    stand = Stats(j.height for _, r in results for j in r.get("stand", []) if j.valid)
    crouch = Stats(j.height for _, r in results for k in ("crouch_air", "crouch_first") for j in r.get(k, []) if j.valid)
    Say(CompareDA0395(stand[3] if stand else None, crouch[3] if crouch else None, *eyes))
    folder = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "Ignore", "Temporal", "mv1")
    try:
        os.makedirs(folder, exist_ok=True)
        path = os.path.join(folder, f"jump_probe_{time.strftime('%H%M%S')}.txt")
        with open(path, "w", encoding="ascii", errors="replace", newline="\r\n") as out:
            out.write("\n".join(lines))
        print(f"written {path}")
    except OSError as error:
        print(f"could not write the report: {error}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(Main())
