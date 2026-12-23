"""
train_stage0.py
Trains the stage 0 agent (DA0115, DA0146, DA0147): PPO on CtfEnv over the running MCC, in Lockstep at a high time scale, with the ticks
paused during each update. Writes Agent/runs/<run>/log.txt, policy.pt (the last policy), snapshots/policy_uNNNNN.pt (before the
first update and every --snapshot-every updates, to replay them later) and metrics.jsonl (one row per update and per episode).
python Tools/game.py py Agent/scripts/train_stage0.py [--updates 20] [--steps 1024] [--scale 10] [--max-seconds 60] [--list Data/Training/ctf_curriculo_inicial.json [--seed 0]]
    [--init Agent/runs/<run>/policy.pt] [--plateau-updates 200] [--plateau-pct 5] [--idle-exit-seconds 300]
    [--memory 128 --adv-norm batch] [--gamma 0.99] --no-wait
It ends cleanly (exit 0, policy.pt and a snapshot saved, the reason in log.txt and as a "stop" row of metrics.jsonl) when the moving mean of
the time per round stops improving (DA0391, artemis.train.plateau) or when the bench has no running match any more (the scenario ended, RT.1).
--init also starts from a policy trained on a shorter observation (DA0388): the new entries, added at the end, enter with weight 0.
With --memory it also starts from a policy without memory: the memory is new and silent, so the first update plays exactly like that policy.
"""
import argparse
import os
import sys
import time

import torch

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from artemis.bridge import Bridge, BridgeError, select_region  # noqa: E402
from artemis.env import PROFILES, CtfConfig, CtfEnv, MatchEnded  # noqa: E402
from artemis.env.ctf import OBS_V2  # noqa: E402
from artemis.train.plateau import PlateauReason  # noqa: E402
from artemis.train.ppo import ADV_NORMS, Ppo, PpoConfig  # noqa: E402
from artemis.theater import index  # noqa: E402
from artemis.training import load_list  # noqa: E402

RUNS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "runs")


def Main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--updates", type=int, default=20)
    parser.add_argument("--steps", type=int, default=1024, help="decisions per agent per update")
    parser.add_argument("--scale", type=float, default=10.0)
    parser.add_argument("--max-seconds", type=float, default=60.0, help="game seconds before an episode is cut")
    parser.add_argument("--stuck-seconds", type=float, default=0.0, help="game seconds every agent has to stay in the same place for the round to be "
                        "cut (0 = off, DA0497)")
    parser.add_argument("--stuck-radius", type=float, default=3.0, help="diagonal in wu of that place")
    parser.add_argument("--turn-limit", type=float, default=0.1)
    parser.add_argument("--profile", choices=sorted(PROFILES), default="stage0", help="input profile of the policy (Diseno/22 5.3)")
    parser.add_argument("--no-sparse", action="store_true", help="ask Artemis for its pipeline on every tick (default: only on decisions)")
    parser.add_argument("--list", help="training list (Data/Training/<name>.json): the setup of every episode comes from it")
    parser.add_argument("--seed", type=int, default=0, help="seed of a weighted list")
    parser.add_argument("--name", default=time.strftime("stage0_%Y%m%d_%H%M%S"))
    parser.add_argument("--snapshot-every", type=int, default=50, help="updates between kept policies (snapshots/)")
    parser.add_argument("--init", help="policy.pt of an earlier run to start from (same action space; the obs may be longer, with the new "
                        "entries at the end; the optimizer starts fresh)")
    parser.add_argument("--plateau-updates", type=int, default=200, help="stop when the moving mean of the time per round did not improve "
                        "more than --plateau-pct in this many updates (0 = off, DA0391)")
    parser.add_argument("--plateau-pct", type=float, default=5.0)
    parser.add_argument("--idle-exit-seconds", type=float, default=CtfConfig.match_gap_timeout,
                        help="seconds without a running match (the bench scenario is over) before the training saves and ends")
    parser.add_argument("--memory", type=int, default=PpoConfig.memory, help="size of the memory of the policy (a GRU; 0 = without memory)")
    parser.add_argument("--adv-norm", choices=ADV_NORMS, default=PpoConfig.adv_norm, help="normalize the advantages in each minibatch or once "
                        "over the whole batch of the update (with --memory a minibatch is a few sequences: batch is the steady one)")
    parser.add_argument("--gamma", type=float, default=PpoConfig.gamma, help="discount per decision (0.99 = ~8 s of game at period 5)")
    parser.add_argument("--pid", type=int, help="pid of the MCC to use (default: ARTEMIS_MCC_PID, else the only open region)")
    args = parser.parse_args()
    if args.memory < 0 or not 0.0 <= args.gamma <= 1.0:
        parser.error("--memory is 0 or more and --gamma goes from 0 to 1")
    try:
        pid = select_region(args.pid)
    except BridgeError as error:
        print(f"FAIL {error}")
        return 2
    folder = os.path.join(RUNS, args.name)
    os.makedirs(folder, exist_ok=True)
    log_file = open(os.path.join(folder, "log.txt"), "a", encoding="ascii", errors="replace")

    def Log(line):
        line = f"{time.strftime('%H:%M:%S')} {line}"
        print(line, flush=True)
        log_file.write(line + "\n")
        log_file.flush()

    Log(f"run {args.name}: {vars(args)}")
    setups = load_list(args.list, seed=args.seed) if args.list else None
    with Bridge(pid) as bridge:
        env = CtfEnv(bridge, CtfConfig(scale=args.scale, max_seconds=args.max_seconds, stuck_seconds=args.stuck_seconds,
                                          stuck_radius=args.stuck_radius, turn_limit=args.turn_limit,
                                          sparse=not args.no_sparse, profile=args.profile, obs_version=OBS_V2,
                                          match_gap_timeout=args.idle_exit_seconds), setups)
        reset = env.reset

        def LoggedReset(*arguments, **keywords):
            # P.3 E: a scenario of several matches goes on across the change; one line says it happened.
            old = env.match_id
            result = reset(*arguments, **keywords)
            if old is not None and env.match_id != old:
                Log(f"match changed: {old} -> {env.match_id}")
            return result

        env.reset = LoggedReset
        try:
            is_taken = env.take_control()
        except RuntimeError as error:
            Log(f"FAIL {error}")
            return 1
        if not is_taken:
            Log("FAIL Artemis did not hand the instance over")
            return 1
        try:
            ppo = Ppo(env, bridge, env.obs_size, env.nvec, PpoConfig(steps=args.steps, gamma=args.gamma, memory=args.memory,
                                                                    adv_norm=args.adv_norm), log=Log)
            if args.init:
                try:
                    old, new = ppo.policy.load_compatible(torch.load(args.init, map_location="cpu"))
                except ValueError as error:
                    Log(f"FAIL --init {args.init}: {error}")
                    return 1
                Log(f"init: {args.init} (obs {old} -> {new}{': ' + str(new - old) + ' new entries at 0' if new > old else ''})")

            def Stop(update):
                return PlateauReason(ppo.episode_rows, update, args.plateau_updates, args.plateau_pct)

            ppo.train(args.updates, checkpoint=os.path.join(folder, "policy.pt"), snapshots=os.path.join(folder, "snapshots"),
                      snapshot_every=args.snapshot_every, metrics=os.path.join(folder, "metrics.jsonl"), stop=Stop, graceful=(MatchEnded,))
        finally:
            env.release()
            Log(f"end: lost events {bridge.event_gaps}, counters {bridge.counters()}")
            Log(index.IndexAfterTraining(folder))
    return 0


if __name__ == "__main__":
    sys.exit(Main())
