r"""
start_training.py
Starts a long training run by hand on the Windows side (no Claude needed): queues the bench scenario, waits until its first match is
Running, then opens two windows: train_stage0.py (PPO) and hw_monitor.py (heat / clocks). Run it with the venv of Agent\ (DA0137) from
Tools\start_training.bat, which passes its arguments here. The game watcher (Tools\game_watcher.bat) must be open and MCC must be in
the Reach custom games lobby with the config of the scenario (MCC in the green team for "Map M.1").

    Tools\start_training.bat                                    the night run: hitoa_noche, 2500 updates, from scratch
    Tools\start_training.bat --name prueba_2300 --scenario Ignore\Temporal\vw14_prueba.json --updates 60
    (--steps 1024 --max-seconds 150 --snapshot-every 50 by default; --init RUN\policy.pt to start from a policy)
    Tools\start_training.bat --name e0b_noche --scenario Ignore\Temporal\e0b_noche.json --list Ignore\Temporal\e0b_list.json ^
        --updates 3000 --max-seconds 300 --plateau-updates 0 --init Agent\runs\hitoa_noche\snapshots\policy_u02300.pt

A run name that already has a folder in Agent\runs is refused (the log would mix two runs). Closing the train window stops the
training; the scenario keeps the bots in the game (quiet) until its matches end. Afterwards:
    Agent\.venv\Scripts\python.exe Agent\scripts\hw_monitor.py --summary NAME --run NAME --bin 30
"""
import argparse, json, os, re, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATE = os.path.join(ROOT, "build", "game", "state.json")


def ReadState():
    try:
        with open(STATE, encoding="utf-8-sig") as handle:
            return json.load(handle)
    except (OSError, ValueError):
        return {}


def Window(title, command):
    """Opens command in a new console that stays open when it ends (cmd /k), so its last lines can be read in the morning."""
    flags = getattr(subprocess, "CREATE_NEW_CONSOLE", 0)
    return subprocess.Popen(["cmd", "/k", "title", title.replace(" ", "_"), "&"] + command, cwd=ROOT, creationflags=flags)


def TrainCommand(args, python):
    """The command of train_stage0.py with the arguments given here; one that was left out is left to its default there."""
    command = [python, os.path.join("Agent", "scripts", "train_stage0.py"), "--updates", str(args.updates), "--steps", str(args.steps),
               "--max-seconds", str(args.max_seconds), "--snapshot-every", str(args.snapshot_every), "--name", args.name]
    if args.init:
        command += ["--init", args.init]
    if args.list:
        command += ["--list", args.list]
    for option in ("plateau_updates", "stuck_seconds", "memory", "adv_norm", "gamma"):
        value = getattr(args, option)
        if value is not None:
            command += ["--" + option.replace("_", "-"), str(value)]
    return command


def Parser():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--name", default="hitoa_noche")
    parser.add_argument("--scenario", default=os.path.join("Ignore", "Temporal", "hitoa_noche.json"))
    parser.add_argument("--updates", type=int, default=2500)
    parser.add_argument("--steps", type=int, default=1024)
    parser.add_argument("--max-seconds", type=float, default=150.0)
    parser.add_argument("--snapshot-every", type=int, default=50)
    parser.add_argument("--init", help="policy.pt to start from (the night run starts from scratch: leave it out)")
    parser.add_argument("--list", help="training list passed to train_stage0 (Data/Training/<name>.json): map variants change between rounds")
    parser.add_argument("--plateau-updates", type=int, help="passed to train_stage0 (0 = off: runs that rotate maps, DA0391)")
    parser.add_argument("--stuck-seconds", type=float, help="passed to train_stage0: cuts a round whose agents are all stuck this long (DA0497)")
    parser.add_argument("--memory", type=int, help="passed to train_stage0: size of the memory of the policy (0 = without)")
    # The values of ADV_NORMS (artemis.train.ppo), repeated here so that starting a run does not load torch.
    parser.add_argument("--adv-norm", choices=("minibatch", "batch"), help="passed to train_stage0: what the advantages are normalized over")
    parser.add_argument("--gamma", type=float, help="passed to train_stage0: discount per decision")
    parser.add_argument("--start-timeout", type=float, default=300.0, help="seconds to wait for the first match to be Running")
    return parser


def Main():
    args = Parser().parse_args()
    python = sys.executable
    if os.path.exists(os.path.join(ROOT, "Agent", "runs", args.name)):
        print(f"FAIL Agent\\runs\\{args.name} already exists: use another --name.")
        return 1
    state = ReadState()
    print(f"bench now: phase {state.get('phase')} | lobbyReady {state.get('lobbyReady')} | {state.get('message', '')}")
    if state.get("phase") == "Running":
        print("FAIL the bench is already running a scenario: wait for it to end (or restart MCC) and try again.")
        return 1
    queued = subprocess.run([python, os.path.join("Tools", "game.py"), "run", args.scenario, "--no-wait"], cwd=ROOT,
                            capture_output=True, text=True)
    print((queued.stdout + queued.stderr).strip())
    found = re.search(r"queued (\S+)", queued.stdout)
    if queued.returncode != 0 or not found:
        print("FAIL the scenario was not queued (is Tools\\game_watcher.bat open?).")
        return 1
    scenario_id = found.group(1)
    print("waiting for the first match to start (MCC must be in the custom games lobby)...")
    start = time.time()
    while True:
        state = ReadState()
        if state.get("scenario") == scenario_id and state.get("phase") == "Running":
            break
        if time.time() - start > args.start_timeout:
            print(f"FAIL no match Running after {args.start_timeout:.0f} s: {state.get('phase')} | {state.get('message', '')}")
            return 1
        time.sleep(2)
    print(f"{time.strftime('%H:%M:%S')} Running: {state.get('message', '')}")
    hw = [python, os.path.join("Agent", "scripts", "hw_monitor.py"), "--name", args.name]
    Window("Artemis hw " + args.name, hw)
    Window("Artemis train " + args.name, TrainCommand(args, python))
    seconds = args.steps * 10 / 1024
    print(f"started: training '{args.name}' ({args.updates} updates, ~{args.updates * seconds / 3600:.1f} h at ~{seconds:.0f} s per update)")
    print(f"  log: Agent\\runs\\{args.name}\\log.txt | heat: Agent\\runs\\hw\\{args.name}.csv")
    return 0


if __name__ == "__main__":
    sys.exit(Main())
