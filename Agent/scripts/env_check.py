"""
env_check.py
Checks the stage 0 environment against a running CTF match (Diseno/14 sec. 9.2): plays --episodes rounds with a policy and prints,
per episode, steps, return, how it ended, the events of the agents and the time and score left of the observation (from the Match, P.6)
at its start and its end, and how many decisions had the engine's interaction on GrabObjective (the selection reaches the observation).
Policies: random, or seek (steer toward the enemy flag, or the own stand while carrying it, with the vectors of the observation; walk
forward; F5.1 B: while the interaction is GrabObjective and it carries no flag, stop and hold Use: press and hold the first decision,
still held after; otherwise Use on nothing and Jump taps now and then).
python Tools/game.py py Agent/scripts/env_check.py [--policy seek|random|PATH.pt] [--policy2 ...] [--greedy] [--hidden 256] [--episodes 3] [--max-seconds 90] [--scale 5] [--list FILE [--seed 0]] [--timing] [--summary-json PATH] [--events-jsonl PATH]
--events-jsonl PATH (REC.3): one JSON line per important moment, written and flushed as it happens (a cut keeps what is done), for Tools/record.py to put
markers in the EDL. Keys: "wall" (time.time() when the step received it), "kind" (grab = FlagTaken, capture = FlagCaptured, round_end), "team" (RED or BLUE:
the team of the player that caused it; RED is the lowest Team id of the agents, the same rule as --policy), "episode" (1-based), "score" [red, blue] of the
round at that moment (the captures counted per team since the round started; a capture line already has the new score) and, on round_end, "game_seconds"
(RoundClockTicks / 60), "truncated" and "winner" (RED, BLUE or null; from the last observation, RoundWinner). The events are those of the whole match
(env.events, any player), each one once: repeated (kind, cause, Sequence) are dropped. Without the option nothing changes.
--summary-json PATH (REC.1): at the end (also after Ctrl+C or CTRL_BREAK) writes the dict of Summarize plus the basic arguments, result and failures as JSON (Tools/record.py reads it).
--timing (F4.9): at the end, per phase of a decision (wait for the tick, copy of read_tick, new_events, observe, answer, and the policy, measured here),
p50 / p95 / max in ms and its share of the Python side (copy + events + observe + answer + policy; the wait is not Python's); the slack of the
Lockstep (publish -> answer against the budget of d ticks at the effective scale, scale 0 taken as 1x) and what the counters of Artemis did
per decision (waits, wait per wait, longest wait, flatten per tick).
--timing ends with the timeline of P.3 C (artemis.timeline: per decision, p50 / p95 / max in ms of each stretch from the QPC marks: ai_queue capture -> AI thread,
ai, bridge_queue, flatten, wake = Python wakes and copies, python = decides and answers, game_to_need = the game up to t + d, slack = need - answered
(negative: the game waited), wait = wait of the game thread; and how many decisions made the game wait) and a first line "sparse: granted / not requested".
Since P.3 B the environment reads the Views in place from the shared buffer (copy = only the small blocks) and
validates them with the seqlock; "reread N" counts the ticks read again (0 in Lockstep). --sparse is only a request: when Artemis keeps every tick
(a match with "events" or "tickdump", or a bench scenario without "every_tick": false) take_control raises and this script prints FAIL with the
reason and exits 1, so a measurement never goes on without the sparse pipeline unnoticed.
Exit code 0 when every episode ended (terminated or truncated) and the observations were finite.
Play mode (PL.1): --policy (and --policy2 for the second team) also accept the path of a state_dict of Policy (policy.pt or snapshots/policy_uNNNNN.pt of
train_stage0); nothing is learned. The team with the lowest Team id of the round plays --policy and the other --policy2 (the Team is stable
when the sides swap between rounds); without --policy2 everybody plays --policy. --greedy takes the argmax of each branch instead of sampling (only for
.pt). --episodes 0 plays until Ctrl+C, then prints the summary and releases the control (exit 0). --hidden is the width of the network (PpoConfig.hidden).
A .pt with memory (train_stage0 --memory) says so by itself and needs no argument: each agent plays with its own memory, new in every round.
A .pt whose observation or action sizes differ from the environment's (other profile or observation) is FAIL, exit 1, with both sizes.
The observation version (RT1b, ctf.OBS_V1 / OBS_V2) is chosen from the input size of the .pt (v1 or v2 for the profile; FAIL if it is neither, or if the
two policies disagree) and can be forced with --obs-version; seek and random play v2 unless forced. u2300 (hitoa_noche) is a v1 policy.
--cover-rays (v2 only) hides the rays from the policies, to see whether they are used: "open" says that nothing is around (the rays parallel to the floor and
the two probes at 1.0, what an open field gives; the down and up rays stay real), "shuffled" gives the 16 rays of a random earlier decision (real values,
that say nothing of now). Only what the policy reads changes, not the game or the summary.
Defaults match train_stage0 (CtfConfig defaults): period 5, latency 5, turn limit 0.1, profile stage0; they differ in --max-seconds (90 here, 60 there),
scale (0 here, 10 there) and --sparse (off here, on there unless --no-sparse).
Example, the video at x1 of the policy of hour 0 against the one of update 2300, greedy, until stopped:
python Tools/game.py py Agent/scripts/env_check.py --policy Agent/runs/hitoa_noche/snapshots/policy_u00000.pt --policy2 Agent/runs/hitoa_noche/snapshots/policy_u02300.pt --greedy --episodes 0 --scale 1
The final summary has: rounds played, terminated / cut, mean and p50 of the seconds of play per round (RoundClockTicks of the Match) and of wall seconds, captures
per agent, rounds won per team and per policy (own vs enemy score left of the last observation; a tie is a draw) and the policy of each agent.
"""
import argparse
import itertools
import json
import math
import os
import signal
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import numpy as np  # noqa: E402

from artemis.bridge import CONTROL_STATES, Bridge, BridgeError, select_region  # noqa: E402
from artemis.env import PROFILES, ActionNvec, CtfConfig, CtfEnv  # noqa: E402
from artemis.env.ctf import (ACTION_AT, CARRIES_AT, ENEMY_FLAG_AT, GRAB_OBJECTIVE_AT, MOVE_NVEC, OBS_V2, OBS_VERSIONS, OWN_STAND_AT,  # noqa: E402
                             RAYS_OFFSET, RAYS_SIZE, YAW_STEPS, ObsSize)
from artemis.timeline import join_decisions, timeline_lines  # noqa: E402
from artemis.training import load_list  # noqa: E402


def Seek(obs, config, rng):
    is_carrying = obs[CARRIES_AT] > 0.5
    vector = obs[OWN_STAND_AT] if is_carrying else obs[ENEMY_FLAG_AT]
    error = math.atan2(float(vector[1]), float(vector[0]))
    per_decision = min(config.period, config.latency) * config.turn_limit
    yaw_bin = int(np.argmin([abs(step * per_decision - error) for step in YAW_STEPS]))
    names = PROFILES[config.profile]
    is_grabbing = obs[GRAB_OBJECTIVE_AT] > 0.5 and not is_carrying
    # Every control of the profile on "nothing" (state 0) but Jump, which taps now and then (state 1), and Use while grabbing (below).
    states = [1 if name == "Jump" and rng.random() < 0.05 else 0 for name in names]
    forward = 2
    if is_grabbing and "Use" in names:
        # Stand still and hold Use: 2 (press and hold) if the last action had it up, 3 (still held) if it had it down. The last action is
        # read from its one-hot in the observation, so Seek stays a function of the observation.
        use = names.index("Use")
        start = ACTION_AT + sum(MOVE_NVEC) + len(CONTROL_STATES) * use
        last = int(np.argmax(obs[start:start + len(CONTROL_STATES)]))
        states[use] = 3 if last in (2, 3) else 2
        forward = 1
    return np.array([forward, 1, yaw_bin, 2, *states])


def ObsVersionOf(path, nvec):
    """The observation version (ctf.OBS_VERSIONS) a policy.pt was trained with, from the input size of its first layer. ValueError when the size is
    none of the versions for these action branches, naming them."""
    import torch
    state = torch.load(path, map_location="cpu")
    weight = state.get("body.0.weight") if isinstance(state, dict) else None
    if weight is None:
        raise ValueError(f"{path}: not a policy state_dict (no body.0.weight)")
    size = int(weight.shape[1])
    for version in OBS_VERSIONS:
        if ObsSize(nvec, version) == size:
            return version
    raise ValueError(f"{path}: the policy takes an observation of {size}, which is neither v1 ({ObsSize(nvec, 1)}) nor v2 ({ObsSize(nvec, 2)}) "
                     f"for this profile: other profile or observation?")


def ResolveObsVersion(names, forced, profile):
    """The observation version to play: the forced one, else the one of the .pt files among names (all must agree), else None (the default)."""
    if forced is not None:
        return forced
    nvec = ActionNvec(profile)
    versions = {name: ObsVersionOf(name, nvec) for name in names if name not in (None, "seek", "random") and os.path.isfile(name)}
    if len(set(versions.values())) > 1:
        raise ValueError(f"the policies need different observations: {versions}; play them one at a time or force --obs-version")
    return next(iter(versions.values()), None)


def Random(obs, config, rng):
    return np.array([rng.integers(n) for n in ActionNvec(config.profile)])


def LoadPolicy(path, obs_size, nvec, hidden):
    """Policy(obs_size, nvec, hidden) with the state_dict of path (policy.pt format), and the memory the file says it has. A file made for other
    sizes raises ValueError that says both: the sizes of the file (from its tensors) and those of the environment."""
    import torch
    from artemis.train.ppo import MemoryOf, Policy
    state = torch.load(path, map_location="cpu")
    policy = Policy(obs_size, nvec, hidden, MemoryOf(state) if isinstance(state, dict) else 0)
    try:
        policy.load_state_dict(state)
    except RuntimeError as error:
        have = {k: tuple(v.shape) for k, v in state.items()} if isinstance(state, dict) else {}
        body, actor = have.get("body.0.weight"), have.get("actor.weight")
        found = f"observation {body[1]}, hidden {body[0]}, actions {actor[0]}" if body and actor else "unknown"
        raise ValueError(f"{path}: the policy was saved for {found}, but the environment needs observation {obs_size}, hidden {hidden}, "
                         f"actions {sum(nvec)} (nvec {list(nvec)}): other profile or observation? ({str(error).splitlines()[0]})") from error
    policy.eval()
    return policy


class Learned:
    """A policy of the (obs, config, rng) form from a Policy: sampled, or the argmax with greedy. It plays one agent for one round: with memory each
    call moves it, so PlayersOf makes another one per agent and round."""

    def __init__(self, policy, greedy):
        self.policy, self.greedy = policy, greedy
        self.state = policy.initial_state(1)

    def __call__(self, obs, config, rng):
        import torch
        with torch.no_grad():
            features, self.state = self.policy.features(torch.as_tensor(obs, dtype=torch.float32)[None], self.state)
            actions = self.policy.best(features) if self.greedy else self.policy.choose(features)[0]
        return actions[0].numpy()


def PlayersOf(names, policy_set):
    """{handle: policy of the (obs, config, rng) form} for one round from {handle: name} and {name: (policy, label)}: every agent with a learned
    policy gets its own memory, at zero, also when two play the same file."""
    players = {}
    for h, name in names.items():
        policy = policy_set[name][0]
        players[h] = Learned(policy.policy, policy.greedy) if isinstance(policy, Learned) else policy
    return players


LEVEL_RAYS = (0, 1, 2, 3, 4, 5, 6, 7, 14, 15)  # The rows of Rays.xml parallel to the floor: 8 horizontal rays and the 2 probes.
COVER_MODES = ("none", "open", "shuffled")


class RayCover:
    """--cover-rays: gives the policy an observation whose rays say nothing of where it is. Keeps up to size earlier rows for "shuffled"."""
    def __init__(self, mode, nvec, seed=0, size=4096):
        self.mode, self.size, self.rows = mode, size, []
        self.start = ACTION_AT + int(sum(nvec)) + RAYS_OFFSET
        self.rng = np.random.default_rng(seed)

    def __call__(self, obs):
        """The observation to play: the same array with "none", else a copy (the environment owns the original)."""
        if self.mode == "none":
            return obs
        covered = np.array(obs, copy=True)
        rays = covered[self.start:self.start + RAYS_SIZE]
        if self.mode == "open":
            rays[list(LEVEL_RAYS)] = 1.0
            return covered
        real = rays.copy()
        if self.rows:
            rays[:] = self.rows[self.rng.integers(len(self.rows))]
        if len(self.rows) < self.size:
            self.rows.append(real)
        else:
            self.rows[self.rng.integers(self.size)] = real
        return covered


def MakePolicy(name, config, hidden, greedy):
    """(callable, label) of a --policy value: seek, random or the path of a .pt (loaded with the sizes of the environment of config)."""
    if name == "seek":
        return Seek, "seek"
    if name == "random":
        return Random, "random"
    if not os.path.isfile(name):
        raise ValueError(f"--policy {name}: not seek, random or an existing file")
    nvec = ActionNvec(config.profile)
    return Learned(LoadPolicy(name, ObsSize(nvec, config.obs_version), nvec, hidden), greedy), name


def AssignPolicies(teams, first, second):
    """{handle: name} from {handle: team}: the lowest team plays first and the others second (first for everybody when second is None)."""
    low = min(teams.values()) if teams else None
    return {h: (first if second is None or t == low else second) for h, t in teams.items()}


def RoundWinner(finals, teams):
    """Team that won the round from the last observation of each agent (own / enemy score left in 20 and 21, the same for both teams of a tick):
    the team of an agent that needs less than its enemy. None for a draw, or a variant without a score."""
    for h, obs in finals.items():
        if obs[20] < obs[21] - 1e-9:
            return teams[h]
        if obs[21] < obs[20] - 1e-9:
            return next((t for k, t in teams.items() if t != teams[h]), None)
    return None


def TeamName(team, low):
    """RED for the lowest team id of the agents, BLUE for any other (None stays None): the --policy rule."""
    if team is None:
        return None
    return "RED" if team == low else "BLUE"


EVENT_KINDS = {14: "grab", 18: "capture"}  # Event.FlagTaken, Event.FlagCaptured (artemis.semantic)


def EventLines(events, teams, low, scores, episode, wall, seen):
    """Lines (dicts) of --events-jsonl for the events of one step. events: records with Kind, CausePlayer and Sequence (env.events);
    teams: {handle: team} of every player; low: the RED team; scores: [red, blue] of the round, updated here for each capture; seen: set of
    (kind, cause, sequence) already written, so an event that shows up twice goes out once. Events of a player with no known team are skipped."""
    lines = []
    for event in events:
        kind = EVENT_KINDS.get(int(event["Kind"]))
        cause = int(event["CausePlayer"])
        if kind is None or cause not in teams:
            continue
        key = (kind, cause, int(event["Sequence"]))
        if key in seen:
            continue
        seen.add(key)
        team = TeamName(teams[cause], low)
        if kind == "capture":
            scores[0 if team == "RED" else 1] += 1
        lines.append({"wall": wall, "kind": kind, "team": team, "episode": episode, "score": list(scores)})
    return lines


def RoundEndLine(episode, wall, scores, game_seconds, ending, winner_team, low):
    """The round_end line of --events-jsonl: score counted in the round, seconds of play, truncated (the cap cut it) and the winner."""
    return {"wall": wall, "kind": "round_end", "team": None, "episode": episode, "score": list(scores), "game_seconds": game_seconds,
            "truncated": ending == "truncated", "winner": TeamName(winner_team, low)}


def WriteLines(handle, lines):
    """One JSON line each, flushed."""
    for line in lines:
        handle.write(json.dumps(line) + "\n")
    handle.flush()


def Summarize(rows):
    """Numbers of the final summary from the rows of the rounds. A row: ending, game_seconds, wall_seconds, captures {handle: n},
    winner (a team or None), teams {handle: team}, policies {handle: name}."""
    game = [r["game_seconds"] for r in rows]
    wall = [r["wall_seconds"] for r in rows]
    captures, policies, by_team, by_policy = {}, {}, {}, {}
    for r in rows:
        for h, n in r["captures"].items():
            captures[h] = captures.get(h, 0) + n
        policies.update(r["policies"])
        if r["winner"] is not None:
            by_team[r["winner"]] = by_team.get(r["winner"], 0) + 1
            for h, t in r["teams"].items():
                if t == r["winner"]:
                    by_policy[r["policies"][h]] = by_policy.get(r["policies"][h], 0) + 1
                    break
    return {"rounds": len(rows), "terminated": sum(r["ending"] == "terminated" for r in rows),
            "truncated": sum(r["ending"] == "truncated" for r in rows),
            "game_mean": float(np.mean(game)) if game else float("nan"), "game_p50": Percentile(game, 50),
            "wall_mean": float(np.mean(wall)) if wall else float("nan"), "wall_p50": Percentile(wall, 50),
            "captures": captures, "wins_by_team": by_team, "wins_by_policy": by_policy,
            "draws": sum(r["winner"] is None for r in rows), "policies": policies}


def SummaryLines(summary):
    s = summary
    lines = [f"summary: {s['rounds']} rounds ({s['terminated']} terminated, {s['truncated']} cut, {s['draws']} without a winner)",
             f"  seconds of play per round: mean {s['game_mean']:.1f}, p50 {s['game_p50']:.1f}; wall seconds: mean {s['wall_mean']:.1f}, p50 {s['wall_p50']:.1f}",
             f"  rounds won per team: {dict(sorted(s['wins_by_team'].items()))}; per policy: {s['wins_by_policy']}"]
    for h in sorted(s["policies"]):
        lines.append(f"  agent {h:#010x}: policy {s['policies'][h]}, captures {s['captures'].get(h, 0)}")
    return lines


def SummaryJson(summary, args, result, interrupted, failures):
    """JSON-safe dict of the --summary-json file: the Summarize dict (int keys as text, NaN as null) and the basic arguments."""
    def Safe(value):
        if isinstance(value, dict):
            return {str(k): Safe(v) for k, v in value.items()}
        if isinstance(value, (list, tuple)):
            return [Safe(v) for v in value]
        if isinstance(value, (np.floating, float)):
            return None if math.isnan(float(value)) else float(value)
        if isinstance(value, np.integer):
            return int(value)
        return value
    return Safe({"summary": summary, "result": result, "interrupted": interrupted, "failures": failures[:5],
                 "args": {"policy": args.policy, "policy2": args.policy2, "episodes": args.episodes, "scale": args.scale,
                          "max_seconds": args.max_seconds, "greedy": args.greedy, "sparse": args.sparse,
                          "cover_rays": getattr(args, "cover_rays", "none")}})


def Percentile(values, p):
    return float(np.percentile(values, p)) if len(values) else float("nan")


def TimingReport(env, policy_ns, before, after, config):
    """The lines of --timing from the measurements of the environment (CtfConfig.timing), the time of the policy and the counters of the interval."""
    decisions = len(env.timings["wait"])
    if not decisions:
        return ["timing: no decision measured"]
    python = {phase: env.timings[phase] for phase in ("copy", "events", "observe", "answer")}
    python["policy"] = policy_ns
    total = sum(sum(values) for values in python.values()) or 1
    lines = [f"sparse: {'granted' if getattr(env, 'is_sparse', False) else 'not requested'}   reread: {getattr(env, 'reread', 0)}",
             f"timing over {decisions} decisions (ms per decision: p50 / p95 / max, share of the Python side):"]

    def Line(name, values, share):
        ms = [v / 1e6 for v in values]
        text = f"  {name:8s} {Percentile(ms, 50):8.3f} {Percentile(ms, 95):8.3f} {max(ms) if ms else float('nan'):8.3f}"
        return text + (f"  {100 * sum(values) / total:5.1f}%" if share else "  (blocked in wait_tick)")
    lines.append(Line("wait", env.timings["wait"], False))
    for name, values in python.items():
        lines.append(Line(name, values, True))
    budget = config.latency / 60.0 / (config.scale if config.scale > 0 else 1.0) * 1000.0
    slack = env.slack_ms
    over = 100.0 * sum(1 for v in slack if v > budget) / len(slack) if slack else float("nan")
    lines.append(f"  slack publish->answer ms p50 {Percentile(slack, 50):.3f} p95 {Percentile(slack, 95):.3f} max {max(slack) if slack else float('nan'):.3f}; "
                 f"budget d = {config.latency} ticks at scale {config.scale or 1:g} = {budget:.3f} ms; {over:.1f}% of the decisions pass it")
    delta = {k: after[k] - before[k] for k in after}
    waits, published = delta["LockstepWaits"], delta["PublishedTicks"]
    lines.append(f"  counters: waits/decision {waits / decisions:.3f}, wait per wait {(delta['LockstepWaitNs'] / waits / 1e6) if waits else 0:.3f} ms, "
                 f"longest wait {after['LockstepWaitMaxNs'] / 1e6:.3f} ms (since load), flatten per tick {(delta['FlattenNs'] / published / 1e6) if published else 0:.3f} ms")
    lines += timeline_lines(join_decisions(env.decisions, env.needs), getattr(env.bridge, "qpc_frequency", 0))
    return lines


def Main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--policy", default="seek", help="seek, random or the path of a Policy state_dict (.pt)")
    parser.add_argument("--policy2", help="policy of the second team (same values); without it everybody plays --policy")
    parser.add_argument("--greedy", action="store_true", help="argmax of each branch instead of sampling (.pt only)")
    parser.add_argument("--hidden", type=int, help="width of the network of a .pt (default PpoConfig.hidden, 256)")
    parser.add_argument("--episodes", type=int, default=3, help="rounds to play; 0 = until Ctrl+C")
    parser.add_argument("--max-seconds", type=float, default=90.0)
    parser.add_argument("--scale", type=float, default=0.0)
    parser.add_argument("--turn-limit", type=float, default=0.1)
    parser.add_argument("--profile", choices=sorted(PROFILES), default="stage0", help="input profile of the policy (Diseno/22 5.3)")
    parser.add_argument("--obs-version", type=int, choices=OBS_VERSIONS, help="observation version (default: the one of the .pt, else the newest)")
    parser.add_argument("--cover-rays", choices=COVER_MODES, default="none", help="hide the rays from the policies (v2): open field or shuffled in time")
    parser.add_argument("--sparse", action="store_true", help="ask Artemis for its pipeline only on decisions (default: every tick)")
    parser.add_argument("--list", help="training list (Data/Training/<name>.json): every episode starts with its next setup")
    parser.add_argument("--period", type=int, default=5, help="ticks between decisions (N)")
    parser.add_argument("--latency", type=int, default=5, help="ticks from a decision to its action (d); Artemis clamps it to 2..N (DA0139)")
    parser.add_argument("--timing", action="store_true", help="measure the phases of each decision and the slack of the Lockstep (F4.9)")
    parser.add_argument("--seed", type=int, default=0, help="seed of a weighted list")
    parser.add_argument("--events-jsonl", help="write one JSON line per grab / capture / round end here as it happens (REC.3)")
    parser.add_argument("--summary-json", help="write the summary and the basic arguments as JSON here at the end (also after Ctrl+C)")
    parser.add_argument("--pid", type=int, help="pid of the MCC to use (default: ARTEMIS_MCC_PID, else the only open region)")
    args = parser.parse_args()
    if hasattr(signal, "SIGBREAK"):
        # Tools/record.py ends a take with CTRL_BREAK (its own process group): same clean end as Ctrl+C, summary included.
        signal.signal(signal.SIGBREAK, signal.default_int_handler)
    setups = load_list(args.list, seed=args.seed) if args.list else None
    try:
        pid = select_region(args.pid)
    except BridgeError as error:
        print(f"FAIL {error}")
        return 2
    try:
        version = ResolveObsVersion((args.policy, args.policy2), args.obs_version, args.profile)
    except (ValueError, OSError, ImportError) as error:
        print(f"FAIL {error}")
        return 1
    options = {} if version is None else {"obs_version": version}
    config = CtfConfig(scale=args.scale, max_seconds=args.max_seconds, turn_limit=args.turn_limit, sparse=args.sparse,
                       profile=args.profile, timing=args.timing,
                       period=args.period, latency=args.latency, **options)
    try:
        hidden = args.hidden
        if hidden is None:
            from artemis.train.ppo import PpoConfig
            hidden = PpoConfig().hidden
        policy_set = {}
        for name in (args.policy, args.policy2):
            if name is not None:
                policy_set[name] = MakePolicy(name, config, hidden, args.greedy)
    except (ValueError, OSError, ImportError) as error:
        print(f"FAIL {error}")
        return 1
    if args.cover_rays != "none" and config.obs_version != OBS_V2:
        print("FAIL --cover-rays needs the observation v2: v1 has no rays")
        return 1
    cover = RayCover(args.cover_rays, ActionNvec(args.profile))
    rng = np.random.default_rng(0)
    is_interrupted = False
    failures = []
    policy_ns = []
    rows = []
    events_file = open(args.events_jsonl, "w", encoding="utf-8") if args.events_jsonl else None
    with Bridge(pid) as bridge:
        env = CtfEnv(bridge, config)
        try:
            is_taken = env.take_control()
        except RuntimeError as error:
            print(f"FAIL {error}")
            return 1
        if not is_taken:
            print("FAIL Artemis did not hand the instance over")
            return 1
        before = bridge.counters()
        try:
            for episode in (itertools.count() if args.episodes == 0 else range(args.episodes)):
                started = time.time()
                observations, _ = env.reset(setup=setups.next_setup() if setups else None)
                teams = {int(p["Handle"]): int(p["Team"]) for p in env.published.players if int(p["Handle"]) in env.agents}
                names = AssignPolicies(teams, args.policy, args.policy2)
                players = PlayersOf(names, policy_set)
                low = min(teams.values()) if teams else None
                everyone = {int(p["Handle"]): int(p["Team"]) for p in env.published.players}
                scores, seen = [0, 0], set()
                clock_start = clock_last = int(env.published.match["RoundClockTicks"])
                captures = {h: 0 for h in env.agents}
                returns = {h: 0.0 for h in env.agents}
                events = {h: [] for h in env.agents}
                steps, ending = 0, None
                first = {h: float(o[10]) * 50 for h, o in observations.items()}
                clock = {h: o[19:22].copy() for h, o in observations.items()}
                closest = dict(first)
                grabbing = {h: 0 for h in env.agents}
                while ending is None:
                    decided = time.perf_counter_ns()
                    actions = {h: players[h](cover(o), config, rng) for h, o in observations.items()}
                    if args.timing:
                        policy_ns.append(time.perf_counter_ns() - decided)
                    observations, rewards, terminated, truncated, infos = env.step(actions)
                    steps += 1
                    if events_file:
                        WriteLines(events_file, EventLines(env.events, everyone, low, scores, episode + 1, time.time(), seen))
                    for h in env.agents:
                        grabbing[h] += int(observations[h][GRAB_OBJECTIVE_AT] > 0.5)
                        returns[h] += rewards[h]
                        if observations[h][4] > 0.5 and observations[h][6] < 0.5:
                            closest[h] = min(closest[h], float(observations[h][10]) * 50)
                        events[h] += infos[h]["events"]
                        captures[h] += infos[h]["events"].count("FlagCaptured")
                        if not np.all(np.isfinite(observations[h])):
                            failures.append(f"episode {episode}: observation not finite")
                    clock_last = max(clock_last, int(env.published.match["RoundClockTicks"]))
                    if any(terminated.values()):
                        ending = "terminated"
                    elif any(truncated.values()):
                        ending = "truncated"
                if events_file:
                    winner = RoundWinner(observations, teams)
                    WriteLines(events_file, [RoundEndLine(episode + 1, time.time(), scores, (clock_last - clock_start) / 60.0, ending, winner, low)])
                for h in env.agents:
                    print(f"episode {episode} agent {h:#010x}: {steps} steps, return {returns[h]:+.3f}, {ending}, "
                          f"events {events[h]}, flag at {first[h]:.0f} m, closest {closest[h]:.0f} m, GrabObjective in {grabbing[h]} decisions, "
                          f"{time.time() - started:.1f} s")
                    start, end = clock[h], observations[h][19:22]
                    print(f"  policy {names[h]}, team {teams[h]}")
                    print(f"  time left {start[0]:.3f} -> {end[0]:.3f}, score left own/enemy {start[1]:.2f}/{start[2]:.2f} -> "
                          f"{end[1]:.2f}/{end[2]:.2f}")
                rows.append({"ending": ending, "game_seconds": (clock_last - clock_start) / 60.0, "wall_seconds": time.time() - started,
                             "captures": captures, "winner": RoundWinner(observations, teams), "teams": teams,
                             "policies": {h: policy_set[names[h]][1] for h in names}})
        except KeyboardInterrupt:
            print("interrupted: summary and release")
            is_interrupted = True
        except (RuntimeError, TimeoutError) as error:
            # The match ended (a team left empty ends it) or the environment gave up waiting: say so and fail, never wait on.
            print(f"FAIL {error}")
            failures.append(str(error))
        finally:
            env.release()
            if events_file:
                events_file.close()
        after = bridge.counters()
    print(f"lost events {bridge.event_gaps}")
    if rows:
        print("\n".join(SummaryLines(Summarize(rows))))
    if args.timing:
        print("\n".join(TimingReport(env, policy_ns, before, after, config)))
    for line in failures[:5]:
        print("  bad:", line)
    print("PASS" if not failures else "FAIL")
    if args.summary_json:
        with open(args.summary_json, "w", encoding="utf-8") as handle:
            json.dump(SummaryJson(Summarize(rows) if rows else None, args, "PASS" if not failures else "FAIL", is_interrupted, failures),
                      handle, indent=1)
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(Main())
