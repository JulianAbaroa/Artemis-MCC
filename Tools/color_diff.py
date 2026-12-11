"""
color_diff.py
Finds where the team color of a spartan lives in the constant buffers the game binds to draw it (P6 of the theater, Diseno/27: "color por
equipo, CB del material, a ubicar"). Compares two dumps of "Capture draws: target vs hidden" of the Viewer (the Captures folder of the Artemis
folder), one with a bot of each team, and lists the floats of the constant buffers that change between them. No game, no numpy:

    python Tools/color_diff.py <dump of a red bot> <dump of a blue bot> [-n N]

The draws of the two dumps are paired by their pass and their signature (shaders, layout, buffers, counts), in their order. Only the constant
buffers the dump keeps are compared (classes OBJECT and DRAW, whole writes). Each line is one float of one slot: how many pairs of draws have it
different, the value in the first and in the second dump, and a mark when three floats in a row look like a color (0 to 2, not all equal).
Exit code 0 with a list, 1 when nothing differs or nothing pairs, 2 when a file cannot be read.
"""
import argparse
import collections
import re
import struct
import sys

DRAW = re.compile(r"^draw (\d+) pass (.+?): (.*)$")
SHADOW = re.compile(r"^\s+shadow (vs|ps) cb(\d+) (\S+) \((\w+), (\d+)")
HEX = re.compile(r"^\s+([0-9a-f]{5}):((?: [0-9a-f]{2})+)$")


def ReadDump(path):
    """return: [(pass, signature, {slot: bytes})] in the order of the file."""
    draws = []
    slot = None
    with open(path, encoding="utf-8", errors="replace") as stream:
        for line in stream:
            line = line.rstrip("\r\n")
            match = DRAW.match(line)
            if match:
                draws.append((match.group(2), match.group(3), {}))
                slot = None
                continue
            match = SHADOW.match(line)
            if match and draws:
                slot = "%s cb%s" % (match.group(1), match.group(2))
                draws[-1][2][slot] = bytearray()
                continue
            match = HEX.match(line)
            if match and draws and slot is not None:
                draws[-1][2][slot] += bytes(int(value, 16) for value in match.group(2).split())
                continue
            if not line.startswith("      "):
                slot = None
    return draws


def Pair(first, second):
    """return: the pairs of draws with the same pass and signature, the n-th of each key with the n-th."""
    by_key = collections.defaultdict(list)
    for draw in second:
        by_key[(draw[0], draw[1])].append(draw)
    used = collections.Counter()
    pairs = []
    for draw in first:
        key = (draw[0], draw[1])
        if used[key] < len(by_key[key]):
            pairs.append((draw, by_key[key][used[key]]))
            used[key] += 1
    return pairs


def Floats(data):
    return struct.unpack("<%df" % (len(data) // 4), bytes(data[:len(data) // 4 * 4]))


def LooksLikeColor(values):
    return all(0.0 <= value <= 2.0 for value in values) and len(set(round(value, 4) for value in values)) > 1


def Compare(pairs):
    """return: {(slot, offset): [count, value first, value second, color mark]}."""
    found = {}
    for first, second in pairs:
        for slot, data in first[2].items():
            other = second[2].get(slot)
            if other is None or len(other) != len(data) or other == data:
                continue
            a, b = Floats(data), Floats(other)
            for index in range(len(a)):
                if a[index] == b[index]:
                    continue
                window = [i for i in range(index - 2, index + 1) if 0 <= i and i + 2 < len(a)]
                color = any(LooksLikeColor(a[i:i + 3]) and LooksLikeColor(b[i:i + 3]) for i in window)
                entry = found.setdefault((slot, index * 4), [0, a[index], b[index], False])
                entry[0] += 1
                entry[3] = entry[3] or color
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(prog="python Tools/color_diff.py", description="Floats of the constant buffers that change between two bots.")
    parser.add_argument("first", help="dump of a bot of one team")
    parser.add_argument("second", help="dump of a bot of the other team")
    parser.add_argument("-n", type=int, default=40, help="most lines to print (0 = all)")
    args = parser.parse_args(argv)
    try:
        first, second = ReadDump(args.first), ReadDump(args.second)
    except OSError as error:
        print("cannot read a dump: %s" % error, file=sys.stderr)
        return 2
    pairs = Pair(first, second)
    print("draws: %d and %d, %d pairs" % (len(first), len(second), len(pairs)))
    found = Compare(pairs)
    if not found:
        print("no float of the kept constant buffers differs between the two dumps")
        return 1
    rows = sorted(found.items(), key=lambda item: (not item[1][3], -item[1][0], item[0]))
    for (slot, offset), (count, a, b, color) in rows[:args.n or len(rows)]:
        print("%-7s +0x%03x  %4d draws  %12.6g -> %-12.6g%s" % (slot, offset, count, a, b, "  color?" if color else ""))
    if args.n and len(rows) > args.n:
        print("... %d more" % (len(rows) - args.n))
    return 0


if __name__ == "__main__":
    sys.exit(main())