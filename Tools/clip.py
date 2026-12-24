"""
clip.py
The animation clips of the Animator (.gclip, Data/README.md "Animations") without MCC: imports a .bvh, draws a clip with the armor of the
spartan and says where one part of the body goes into another.

    python Tools/clip.py convert walk.bvh -o Data/Animations/walk.gclip --loop
                                          Writes the clip and says the convention of the names, the scale and what was not mapped. With --loop, what the
                                          end lacks to go on in the beginning is shared out along the clip, and it says what is left.
        --name NAME                       Name of the clip (default: the name of the output).
        --rest N                          Frame where the performer stands in a T pose or an A pose, for a file whose offsets are not one. The files of
                                          CMU have it in the first frame, and it is taken without asking.
        --first N, --last N               Part of the file to take, both included.
        --fps N                           Cap on the frames per second (default 30).
        --feet                            Holds each foot still while it stands and keeps it over the floor. For a file whose feet slide.
        --in-place                        Takes the steady travel out of the hips, so a walk can loop, and says the speed the actor has to move at. A loop
                                          needs a whole cycle: choose it with --first and --last.
        --up y|z                          Up axis of the file (default: from the feet to the hips).
    python Tools/clip.py draw Data/Animations/idle.gclip
                                          build/clips/idle.png: moments of the clip from the front, from its right side and from its front and left. The
                                          left side of the body is blue, the right side like sand, what goes more than 1 cm into another part red, and the
                                          seconds are on top.
        --moments N                       How many moments (default 8).
        --video                           Also build/clips/idle.mp4 (needs ffmpeg). A loop is repeated three times, so a jump is seen.
        --under CLIP                      Draws a gesture over another clip, as the actors play it: from the waist up, coming in and going out. The image is
                                          build/clips/gesture_over_clip.png.
        --near head|chest|left_hand|right_hand
                                          Only what is around that place, near. The image is build/clips/idle_right_hand.png.
        -o PATH                           Other image. The video goes next to it.
    python Tools/clip.py check Data/Animations/idle.gclip
                                          When a part of the body goes into another that is not next to it, which ones and how many centimeters, over what
                                          they already are at rest. It is a warning: nothing is corrected. --under as in draw.
        --least CM                        The least depth to say (default 1).
    python Tools/clip.py seat Data/Animations/sit_chair.gclip --raise 0.02
                                          Writes the clip again for a seat that is higher (or lower, --raise=-0.02), in world units (0.01 is 3 cm). The body
                                          goes up as it is, and the legs turn at the hips so the feet stay at their height on the floor. A gesture over the
                                          loop has to be raised as much. It is for a few centimeters: the hand on the thigh does not follow the leg.
        -o PATH                           Other file.

The skeleton work is done by the C++ of the player (Artemis.Tests.exe, DISABLED_ClipTool), so what is drawn is what the game shows. It needs that exe
(python Tools/test.py builds it) and forge_halo.map, where the rest pose and the mesh of the spartan are (with shared.map).
Exit code: 0 done, 1 the file has a problem (printed), 2 the exe is missing or failed.
"""
import argparse, json, math, os, re, shutil, struct, subprocess, sys, tempfile, zlib

import numpy

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "x64", "Release", "Artemis.Tests.exe")
OUTPUT = os.path.join(ROOT, "build", "clips")
TIMEOUT = 120

FPS = 30
LOOPS = 3
VIEWS = ("front", "side", "quarter")
VIDEO_VIEWS = ("front", "quarter")
PANEL = (230, 300)              # Width and height in pixels of one view of one moment.
VIDEO_PANEL = (420, 548)
SHOWN = 0.9                     # World units from the bottom to the top of a panel. The spartan is 0.7 tall.
NEAR = {"head": ("b_head", 0.3), "chest": ("b_spine3", 0.4), "left_hand": ("b_l_hand", 0.2), "right_hand": ("b_r_hand", 0.2)}   # Node in the middle, SHOWN.
CENTIMETERS = 304.8             # In a world unit.
INK = (60, 60, 64)

FINGER_ENDS = ("_proximal", "_intermediate", "_distal")

# Each digit as five rows of three pixels.
GLYPHS = {"0": (7, 5, 5, 5, 7), "1": (2, 6, 2, 2, 7), "2": (7, 1, 7, 4, 7), "3": (7, 1, 7, 1, 7), "4": (5, 5, 7, 1, 1), "5": (7, 4, 7, 1, 7),
          "6": (7, 4, 7, 5, 7), "7": (7, 1, 1, 1, 1), "8": (7, 5, 7, 5, 7), "9": (7, 5, 7, 1, 7), ".": (0, 0, 0, 0, 2)}


def Write(image, text, left, top, size):
    for glyph in text:
        for row, bits in enumerate(GLYPHS[glyph]):
            for column in range(3):
                if bits & (4 >> column):
                    image[top + row * size:top + (row + 1) * size, left + column * size:left + (column + 1) * size] = INK
        left += 4 * size


def Sheet(pose, images):
    """The moments side by side, one row per view. images: moment, view, row, column, channel."""
    columns = []
    for frame, views in zip(pose["frames"], images):
        column = numpy.concatenate(list(views)).copy()
        Write(column, f"{frame['time']:.2f}", 8, 8, 3)
        columns.append(column)
    return numpy.concatenate(columns, axis=1)


def WritePng(path, image):
    pixels = image.astype(numpy.uint8)
    height, width = pixels.shape[:2]

    def Chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = b"".join(b"\0" + row.tobytes() for row in pixels)
    with open(path, "wb") as handle:
        handle.write(b"\x89PNG\r\n\x1a\n" + Chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) + Chunk(b"IDAT", zlib.compress(rows, 6))
                     + Chunk(b"IEND", b""))


def WriteVideo(path, pose, images):
    """The views side by side at the speed of the clip. False without ffmpeg."""
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg is None:
        return False
    frames = []
    for frame, views in zip(pose["frames"], images):
        image = numpy.concatenate(list(views), axis=1).copy()
        Write(image, f"{frame['time']:.2f}", 8, 8, 4)
        frames.append(image.tobytes())
    size = f"{VIDEO_PANEL[0] * images.shape[1]}x{VIDEO_PANEL[1]}"
    subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", size, "-r", str(FPS), "-i", "-", "-pix_fmt", "yuv420p", path],
                   input=b"".join(frames) * (LOOPS if pose["loop"] else 1), check=True)
    return True


def Ask(request, size=None):
    """Runs the C++ half with a request and gives its answer. Leaves the program when there is none. With the size of an image, also the images it draws:
    (answer, moment x view x row x column x channel)."""
    if not os.path.exists(EXE):
        print("No " + os.path.relpath(EXE, ROOT) + ": build it with python Tools/test.py --filter \"AnimationClipTests.*\"")
        sys.exit(2)
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "request.json")
        if size:
            request = dict(request, width=size[0], height=size[1], pixels=os.path.join(folder, "pixels.raw"))
        with open(path, "w", encoding="utf-8") as handle:
            json.dump({name: value for name, value in request.items() if value is not None}, handle, ensure_ascii=False)
        done = subprocess.run([EXE, "--gtest_also_run_disabled_tests", "--gtest_filter=DISABLED_ClipTool.Run"], env=dict(os.environ, ARTEMIS_CLIP_REQUEST=path),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", timeout=TIMEOUT)
        try:
            with open(os.path.join(folder, "answer.json"), encoding="utf-8") as handle:
                answer = json.load(handle)
        except (OSError, ValueError):
            answer = None
        images = None
        if size and answer and not answer["problem"]:
            images = numpy.fromfile(request["pixels"], numpy.uint8).reshape(len(answer["frames"]), len(request["views"]), size[1], size[0], 3)
    if done.returncode != 0 or answer is None:
        print("\n".join(done.stdout.splitlines()[-20:]))
        sys.exit(2)
    if answer["problem"]:
        print(answer["problem"])
        sys.exit(1)
    return (answer, images) if size else answer


def Convert(args):
    output = os.path.abspath(args.o or os.path.join(OUTPUT, os.path.splitext(os.path.basename(args.file))[0] + ".gclip"))
    os.makedirs(os.path.dirname(output), exist_ok=True)
    name = args.name or os.path.splitext(os.path.basename(output))[0]
    answer = Ask({"mode": "convert", "in": os.path.abspath(args.file), "out": output, "name": name, "loop": args.loop, "rest": args.rest, "first": args.first,
                  "last": args.last, "fps": args.fps, "up": args.up, "feet": args.feet, "in_place": args.in_place})
    print(f"{output}: {answer['frames']} frames at {answer['fps']:g} per second, names of {answer['convention']}, scale {answer['scale']:.6g}")
    if args.feet:
        print(f"  feet: {answer['stands']} stands held, {answer['lifted']} times lifted out of the floor")
    if args.in_place:
        print("  travel taken out, in world units per second: {:.3f} forward, {:.3f} left".format(*answer["travel"]))
    if answer["loop"]:
        seam, fastest = answer["loop"]["seam"], answer["loop"]["fastest"]
        print(f"  from the last frame to the first: {seam['turn']:.1f} degrees ({seam['bone']}) and {seam['move']:.4f} world units ({seam['node']}). The fastest of the "
              f"other steps: {fastest['turn']:.1f} ({fastest['bone']}) and {fastest['move']:.4f} ({fastest['node']})")
    if answer["ignored"]:
        print("  joints of the file that move nothing: " + ", ".join(answer["ignored"]))
    fingers = [slot for slot in answer["empty"] if slot.endswith(FINGER_ENDS)]
    empty = [slot for slot in answer["empty"] if slot not in fingers] + ([f"{len(fingers)} finger bones"] if fingers else [])
    if empty:
        print("  parts of the body the file does not move: " + ", ".join(empty))


def PoseRequest(args):
    return {"mode": "pose", "in": os.path.abspath(args.file), "under": os.path.abspath(args.under) if args.under else None, "fps": FPS}


def Draw(args):
    name = "_over_".join(os.path.splitext(os.path.basename(path))[0] for path in (args.file, args.under) if path) + (f"_{args.near}" if args.near else "")
    output = os.path.abspath(args.o or os.path.join(OUTPUT, name + ".png"))
    os.makedirs(os.path.dirname(output), exist_ok=True)
    node, shown = NEAR[args.near] if args.near else (None, SHOWN)
    request = dict(PoseRequest(args), near=node, shown=shown)
    pose, images = Ask(dict(request, views=VIEWS, moments=args.moments), PANEL)
    WritePng(output, Sheet(pose, images))
    print(f"{output}: {pose['duration']:g} s{', a loop' if pose['loop'] else ''}")
    if pose["missing"]:
        print("  bones the model does not have: " + ", ".join(pose["missing"]))
    if args.video:
        video = os.path.splitext(output)[0] + ".mp4"
        print(video if WriteVideo(video, *Ask(dict(request, views=VIDEO_VIEWS), VIDEO_PANEL)) else "  no video: ffmpeg is not on the PATH")


def Spans(frames, least):
    """The contacts deeper than some world units, one per pair of parts and stretch of time: (first second, last second, parts, depth, second of the deepest)."""
    spans, still = [], {}
    for frame in frames:
        now = {(contact["first"], contact["second"]): contact["depth"] for contact in frame["contacts"] if contact["depth"] > least}
        for parts in [parts for parts in still if parts not in now]:
            spans.append(still.pop(parts))
        for parts, depth in now.items():
            first, _, _, deepest, when = still.get(parts, (frame["time"], None, None, 0.0, None))
            still[parts] = (first, frame["time"], parts, *((depth, frame["time"]) if depth > deepest else (deepest, when)))
    return sorted(spans + list(still.values()))


def Check(args):
    pose = Ask(dict(PoseRequest(args), check=True))
    spans = Spans(pose["frames"], args.least / CENTIMETERS)
    name = " over ".join(os.path.basename(path) for path in (args.file, args.under) if path)
    print(f"{name}: " + (f"{len(spans)} contacts of more than {args.least:g} cm" if spans else f"no part goes more than {args.least:g} cm into another"))
    for first, last, parts, depth, when in spans:
        print(f"  {first:5.2f} to {last:5.2f} s  {parts[0]} and {parts[1]}: {depth * CENTIMETERS:.1f} cm at {when:.2f}")


def Turn(euler):
    """The turn of a key of a .gclip: x, then y, then z, in degrees."""
    (a, b, c), (d, e, f) = ([function(math.radians(angle)) for angle in euler] for function in (math.cos, math.sin))
    return numpy.array([[c, -f, 0], [f, c, 0], [0, 0, 1]]) @ numpy.array([[b, 0, e], [0, 1, 0], [-e, 0, b]]) @ numpy.array([[1, 0, 0], [0, a, -d], [0, d, a]])


def Angles(turn):
    """The key of a .gclip that gives a turn."""
    return [round(math.degrees(angle), 2) + 0.0 for angle in
            (math.atan2(turn[2, 1], turn[2, 2]), math.asin(max(-1.0, min(1.0, -turn[2, 0]))), math.atan2(turn[1, 0], turn[0, 0]))]


def OnlyKey(clip, bone):
    """The turn of a bone that stays still all along the clip."""
    keys = clip["bones"].get(bone, {}).get("keys", [])
    if len(keys) != 1:
        raise ValueError(f"{bone} has to have one key: only the legs of somebody who stays seated can be raised")
    return Turn(keys[0]["r"])


def RaiseSeat(text, places, by):
    """The text of a seated clip with the hips higher by some world units and the feet where they were in height and turn. places: node -> where it is."""
    clip = json.loads(text)
    pelvis = OnlyKey(clip, "b_pelvis")
    keys = {}
    for side in "lr":
        thigh, calf, foot = (OnlyKey(clip, f"b_{side}_{part}") for part in ("thigh", "calf", "foot"))
        x, _, z = numpy.array(places[f"b_{side}_foot"]) - numpy.array(places[f"b_{side}_thigh"])
        reach = math.hypot(x, z)
        if abs(z - by) >= reach or x <= 0:
            raise ValueError("the feet do not reach the floor from that seat")
        swing = Turn((0, math.degrees(math.acos((z - by) / reach) - math.atan2(x, z)), 0))
        raised = pelvis.T @ swing @ pelvis @ thigh
        keys[f"b_{side}_thigh"] = raised
        keys[f"b_{side}_foot"] = (raised @ calf).T @ thigh @ calf @ foot

    for bone, turn in keys.items():
        text = re.sub(rf'("{bone}": .*?"r": )\[[^\]]*\]', lambda found: found.group(1) + json.dumps(Angles(turn)), text, count=1, flags=re.S)
    if len(clip.get("hips", {}).get("keys", [])) != 1:
        raise ValueError("the hips have to have one key")
    x, y, z = clip["hips"]["keys"][0]["p"]
    text = re.sub(r'("hips": .*?"p": )\[[^\]]*\]', lambda found: found.group(1) + json.dumps([x, y, round(z + by, 4)]), text, count=1, flags=re.S)
    return re.sub(r"(\d+\.\d+)(?= world units high)", lambda found: f"{float(found.group(1)) + by:.2f}", text)


def Seat(args):
    pose = Ask({"mode": "pose", "in": os.path.abspath(args.file), "under": None, "fps": FPS})
    with open(args.file, encoding="utf-8", newline="") as file:
        text = file.read()
    try:
        text = RaiseSeat(text, dict(zip(pose["names"], pose["frames"][0]["nodes"])), args.by)
    except ValueError as problem:
        print(f"{args.file}: {problem}")
        sys.exit(1)
    output = os.path.abspath(args.o or args.file)
    with open(output, "w", encoding="utf-8", newline="") as file:
        file.write(text)
    print(f"{output}: the seat is {abs(args.by):g} world units {'higher' if args.by > 0 else 'lower'}")


def Main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    convert = commands.add_parser("convert")
    convert.add_argument("file")
    convert.add_argument("-o")
    convert.add_argument("--name")
    convert.add_argument("--loop", action="store_true")
    convert.add_argument("--feet", action="store_true")
    convert.add_argument("--in-place", action="store_true")
    for option in ("--rest", "--first", "--last"):
        convert.add_argument(option, type=int)
    convert.add_argument("--fps", type=float)
    convert.add_argument("--up", choices=["y", "z"])
    draw = commands.add_parser("draw")
    draw.add_argument("file")
    draw.add_argument("-o")
    draw.add_argument("--under")
    draw.add_argument("--near", choices=list(NEAR))
    draw.add_argument("--moments", type=int, default=8)
    draw.add_argument("--video", action="store_true")
    check = commands.add_parser("check")
    check.add_argument("file")
    check.add_argument("--under")
    check.add_argument("--least", type=float, default=1.0)
    seat = commands.add_parser("seat")
    seat.add_argument("file")
    seat.add_argument("--raise", dest="by", type=float, required=True)
    seat.add_argument("-o")
    args = parser.parse_args()
    if not os.path.isfile(args.file):
        parser.error("no file " + args.file)
    if args.command in ("draw", "check") and args.under and not os.path.isfile(args.under):
        parser.error("no file " + args.under)
    {"convert": Convert, "draw": Draw, "check": Check, "seat": Seat}[args.command](args)
    return 0


if __name__ == "__main__":
    sys.exit(Main())
