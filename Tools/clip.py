"""
clip.py
The animation clips of the Animator (.gclip, Data/README.md "Animations") without MCC: imports a .bvh and draws a clip as a stick figure.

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
                                          build/clips/idle.png: moments of the clip from the front, the side and above. The rest pose is behind in gray,
                                          the left side of the body is blue and the right side red, and the seconds are on top.
        --moments N                       How many moments (default 8).
        --video                           Also build/clips/idle.mp4 (needs ffmpeg). A loop is repeated three times, so a jump is seen.
        --under CLIP                      Draws a gesture over another clip, as the actors play it: from the waist up, coming in and going out. The image is
                                          build/clips/gesture_over_clip.png.
        --hand left|right                 Only that hand, near: to see the fingers. The image is build/clips/idle_right_hand.png.
        -o PATH                           Other image. The video goes next to it.
    python Tools/clip.py seat Data/Animations/sit_chair.gclip --raise 0.02
                                          Writes the clip again for a seat that is higher (or lower, --raise=-0.02), in world units (0.01 is 3 cm). The body
                                          goes up as it is, and the legs turn at the hips so the feet stay at their height on the floor. A gesture over the
                                          loop has to be raised as much. It is for a few centimeters: the hand on the thigh does not follow the leg.
        -o PATH                           Other file.

The skeleton work is done by the C++ of the player (Artemis.Tests.exe, DISABLED_ClipTool), so what is drawn is what the game shows. It needs that exe
(python Tools/test.py builds it) and forge_halo.map, where the rest pose of the spartan is.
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
VIEWS = ("front", "side", "top")
PANEL = (230, 300)              # Width and height in pixels of one view of one moment.
VIDEO_PANEL = (420, 548)
SHOWN = 0.9                     # World units from the bottom to the top of a panel. The spartan is 0.7 tall.
HAND_SHOWN = 0.2                # The same with a hand near.
MIDDLE_HEIGHT = 0.36            # The height in the middle of the front and side views.
TRAVEL = 0.2                    # A clip whose hips go farther than this is followed by the camera.
MARK = 0.25                     # World units between the marks of the floor.

BACKGROUND = (250, 250, 248)
REST = (214, 214, 210)
MIDDLE = (60, 60, 64)
LEFT = (36, 104, 196)
RIGHT = (200, 62, 48)
HEAD = (110, 110, 116)
FLOOR = (170, 170, 164)

FINGER_ENDS = ("_proximal", "_intermediate", "_distal")

HEAD_RADIUS = 0.04
HEAD_LIFT = 0.03                # From the joint of the head to the middle of the circle.
BONE_RADIUS = 0.008
FINGER_RADIUS = 0.003

# Each digit as five rows of three pixels.
GLYPHS = {"0": (7, 5, 5, 5, 7), "1": (2, 6, 2, 2, 7), "2": (7, 1, 7, 4, 7), "3": (7, 1, 7, 1, 7), "4": (5, 5, 7, 1, 1), "5": (7, 4, 7, 1, 7),
          "6": (7, 4, 7, 5, 7), "7": (7, 1, 1, 1, 1), "8": (7, 5, 7, 5, 7), "9": (7, 5, 7, 1, 7), ".": (0, 0, 0, 0, 2)}


def Project(point, view):
    """A place of the model (x forward, y left, z up) -> right and up in the view. From the front the left of the body is on the right."""
    x, y, z = point
    if view == "front":
        return y, z - MIDDLE_HEIGHT
    if view == "side":
        return x, z - MIDDLE_HEIGHT
    return y, -x


def Capsule(image, a, b, radius, color):
    """A thick line with round ends, in pixels, with soft edges."""
    height, width = image.shape[:2]
    left, right = max(int(min(a[0], b[0]) - radius - 1), 0), min(int(max(a[0], b[0]) + radius + 2), width)
    top, bottom = max(int(min(a[1], b[1]) - radius - 1), 0), min(int(max(a[1], b[1]) + radius + 2), height)
    if left >= right or top >= bottom:
        return
    y, x = numpy.mgrid[top:bottom, left:right]
    dx, dy = b[0] - a[0], b[1] - a[1]
    along = numpy.clip(((x - a[0]) * dx + (y - a[1]) * dy) / max(dx * dx + dy * dy, 1e-9), 0.0, 1.0)
    distance = numpy.hypot(x - a[0] - along * dx, y - a[1] - along * dy)
    cover = numpy.clip(radius + 0.5 - distance, 0.0, 1.0)[..., None]
    image[top:bottom, left:right] = image[top:bottom, left:right] * (1.0 - cover) + numpy.array(color, numpy.float32) * cover


def Bones(pose):
    """(node, the node its bone comes from) of the nodes a clip can move: the armor and the helpers follow them."""
    names, parents = pose["names"], pose["parents"]
    drawn = set(pose["deform"])
    bones = []
    for node in pose["deform"]:
        parent = parents[node]
        while parent >= 0 and parent not in drawn:
            parent = parents[parent]
        if parent >= 0 and names[node] != "b_head":
            bones.append((node, parent))
    return bones


def Color(name):
    return LEFT if name.startswith("b_l_") else RIGHT if name.startswith("b_r_") else MIDDLE


def DrawBody(image, frame, pose, bones, view, color=None, shown=SHOWN):
    height, width = image.shape[:2]
    scale = height / shown

    def Pixel(point):
        right, up = Project(point, view)
        return width / 2 + right * scale, height / 2 - up * scale

    # What is nearer goes over what is farther.
    nodes = frame["nodes"]
    depth = {"front": 0, "side": 1, "top": 2}[view]
    sign = -1.0 if view == "side" else 1.0
    for node, parent in sorted(bones, key=lambda bone: sign * (nodes[bone[0]][depth] + nodes[bone[1]][depth])):
        name = pose["names"][node]
        isFinger = any(part in name for part in ("thumb", "index", "middle", "ring", "pinky"))
        Capsule(image, Pixel(nodes[parent]), Pixel(nodes[node]), (FINGER_RADIUS if isFinger else BONE_RADIUS) * scale, color or Color(name))

    if shown != SHOWN:
        return
    head = numpy.array(nodes[pose["names"].index("b_head")]) + (0.0, 0.0, HEAD_LIFT)
    look = head + numpy.array(frame["look"]) * HEAD_RADIUS * 1.7
    Capsule(image, Pixel(head), Pixel(look), 0.011 * scale, color or MIDDLE)
    Capsule(image, Pixel(head), Pixel(head), HEAD_RADIUS * scale, color or HEAD)
    if view == "front" and frame["look"][0] > 0.0:
        Capsule(image, Pixel(look), Pixel(look), 0.011 * scale, color or MIDDLE)


def Follow(pose):
    """The frames of the clip and how far the camera has gone in each one. Without it a walk leaves the panel: the marks of the floor show how it goes."""
    hips = pose["names"].index("b_pelvis")
    start = numpy.array(pose["rest"]["nodes"][hips])
    gone = [(numpy.array(frame["nodes"][hips]) - start) * (1.0, 1.0, 0.0) for frame in pose["frames"]]
    if max(float(numpy.hypot(*offset[:2])) for offset in gone) < TRAVEL:
        gone = [numpy.zeros(3)] * len(gone)
    return [(dict(frame, nodes=(numpy.array(frame["nodes"]) - offset).tolist()), offset) for frame, offset in zip(pose["frames"], gone)]


def Panel(moment, pose, bones, view, size):
    frame, gone = moment
    width, height = size
    image = numpy.empty((height, width, 3), numpy.float32)
    image[:] = BACKGROUND
    if view != "top":
        line = int(height / 2 + MIDDLE_HEIGHT * height / SHOWN)
        image[line:line + 1] = FLOOR
        offset = Project(gone, view)[0]
        for mark in range(math.ceil((offset - SHOWN) / MARK), math.floor((offset + SHOWN) / MARK) + 1):
            column = int(width / 2 + (mark * MARK - offset) * height / SHOWN)
            if 0 <= column < width:
                image[line:line + 6, column] = FLOOR
    DrawBody(image, pose["rest"], pose, bones, view, REST)
    DrawBody(image, frame, pose, bones, view)
    return image


def Near(pose, side):
    """The pose with only a hand and its forearm, the hand always in the middle of the panel. The rest pose is not drawn: its hand is turned in another way."""
    hand = pose["names"].index(f"b_{side[0]}_hand")
    frames = [dict(frame, nodes=(numpy.array(frame["nodes"]) - frame["nodes"][hand] + (0.0, 0.0, MIDDLE_HEIGHT)).tolist()) for frame in pose["frames"]]
    return [(frame, numpy.zeros(3)) for frame in frames], [(node, parent) for node, parent in Bones(pose) if hand in (node, parent) or InHand(pose, node, hand)]


def InHand(pose, node, hand):
    while node >= 0 and node != hand:
        node = pose["parents"][node]
    return node == hand


def NearPanel(moment, pose, bones, view, size):
    """The middle of the hand goes to the middle of the panel in the three views."""
    image = numpy.empty((size[1], size[0], 3), numpy.float32)
    image[:] = BACKGROUND
    DrawBody(image, moment[0], pose, bones, view, shown=HAND_SHOWN)
    return image


def Write(image, text, left, top, size):
    for glyph in text:
        for row, bits in enumerate(GLYPHS[glyph]):
            for column in range(3):
                if bits & (4 >> column):
                    image[top + row * size:top + (row + 1) * size, left + column * size:left + (column + 1) * size] = MIDDLE
        left += 4 * size


def Sheet(pose, moments, hand=None):
    """The moments side by side, one row per view."""
    frames, bones = Near(pose, hand) if hand else (Follow(pose), Bones(pose))
    draw = NearPanel if hand else Panel
    last = len(frames) if pose["loop"] else len(frames) - 1
    picks = sorted({min(round(last * i / (moments if pose["loop"] else max(moments - 1, 1))), len(frames) - 1) for i in range(moments)})
    columns = []
    for pick in picks:
        column = numpy.concatenate([draw(frames[pick], pose, bones, view, PANEL) for view in VIEWS])
        Write(column, f"{pick / FPS:.2f}", 8, 8, 3)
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


def WriteVideo(path, pose, hand=None):
    """The front and the side at the speed of the clip. False without ffmpeg."""
    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg is None:
        return False
    frames, bones = Near(pose, hand) if hand else (Follow(pose), Bones(pose))
    draw = NearPanel if hand else Panel
    images = []
    for index, frame in enumerate(frames):
        image = numpy.concatenate([draw(frame, pose, bones, view, VIDEO_PANEL) for view in VIEWS[:2]], axis=1)
        Write(image, f"{index / FPS:.2f}", 8, 8, 4)
        images.append(image.astype(numpy.uint8).tobytes())
    size = f"{VIDEO_PANEL[0] * 2}x{VIDEO_PANEL[1]}"
    subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", size, "-r", str(FPS), "-i", "-", "-pix_fmt", "yuv420p", path],
                   input=b"".join(images) * (LOOPS if pose["loop"] else 1), check=True)
    return True


def Ask(request):
    """Runs the C++ half with a request and gives its answer. Leaves the program when there is none."""
    if not os.path.exists(EXE):
        print("No " + os.path.relpath(EXE, ROOT) + ": build it with python Tools/test.py --filter \"AnimationClipTests.*\"")
        sys.exit(2)
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "request.json")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump({name: value for name, value in request.items() if value is not None}, handle, ensure_ascii=False)
        done = subprocess.run([EXE, "--gtest_also_run_disabled_tests", "--gtest_filter=DISABLED_ClipTool.Run"], env=dict(os.environ, ARTEMIS_CLIP_REQUEST=path),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", timeout=TIMEOUT)
        try:
            with open(os.path.join(folder, "answer.json"), encoding="utf-8") as handle:
                answer = json.load(handle)
        except (OSError, ValueError):
            answer = None
    if done.returncode != 0 or answer is None:
        print("\n".join(done.stdout.splitlines()[-20:]))
        sys.exit(2)
    if answer["problem"]:
        print(answer["problem"])
        sys.exit(1)
    return answer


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


def Draw(args):
    pose = Ask({"mode": "pose", "in": os.path.abspath(args.file), "under": os.path.abspath(args.under) if args.under else None, "fps": FPS})
    name = "_over_".join(os.path.splitext(os.path.basename(path))[0] for path in (args.file, args.under) if path) + (f"_{args.hand}_hand" if args.hand else "")
    output = os.path.abspath(args.o or os.path.join(OUTPUT, name + ".png"))
    os.makedirs(os.path.dirname(output), exist_ok=True)
    WritePng(output, Sheet(pose, args.moments, args.hand))
    print(f"{output}: {pose['duration']:g} s{', a loop' if pose['loop'] else ''}")
    if pose["missing"]:
        print("  bones the model does not have: " + ", ".join(pose["missing"]))
    if args.video:
        video = os.path.splitext(output)[0] + ".mp4"
        print(video if WriteVideo(video, pose, args.hand) else "  no video: ffmpeg is not on the PATH")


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
    draw.add_argument("--hand", choices=["left", "right"])
    draw.add_argument("--moments", type=int, default=8)
    draw.add_argument("--video", action="store_true")
    seat = commands.add_parser("seat")
    seat.add_argument("file")
    seat.add_argument("--raise", dest="by", type=float, required=True)
    seat.add_argument("-o")
    args = parser.parse_args()
    if not os.path.isfile(args.file):
        parser.error("no file " + args.file)
    if args.command == "draw" and args.under and not os.path.isfile(args.under):
        parser.error("no file " + args.under)
    {"convert": Convert, "draw": Draw, "seat": Seat}[args.command](args)
    return 0


if __name__ == "__main__":
    sys.exit(Main())
