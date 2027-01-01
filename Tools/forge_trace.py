"""
forge_trace.py
Writes the flat drawings of the objects of Forge (STY1) out of their models: each side seen straight on, split by the material of its triangles, with a role
(dark, light or accent) for each material. Reads the dump of the test DISABLED_ForgeMinimal.Dump and writes the catalog of the scene. It needs numpy.

    python Tools/forge_trace.py build/sty1/dump CATALOG                     every object of the dump
    python Tools/forge_trace.py DUMP CATALOG --only ff_plat_5x5_flat        only some

CATALOG/roles.json is written by hand and says what a model does not:
    "shaders"  the role of each material, by the last part of its name: dark, light, accent, or panel = light, with the light pieces that touch it turned dark so
               that they still show.
    "faces"    the same for one side of an object ("ff_plat_1x1.top"), over "shaders". "ff_plat_1x1.*" is every side.
    "extra"    shapes drawn by hand over a side.
Writes CATALOG/blocks/<object>.json and CATALOG/faces/<object>.<side>.json (README.txt of the catalog has the format). Sides with the same drawing share it.
"""
import argparse, json, os, sys
import numpy as np
import forge_sheets

SCALE = 200                 # pixels per wu of the map of materials the outlines are read from
ROLES = {"dark": 0, "light": 1, "accent": 2, "panel": 3}
MIN_THICKNESS = 0.035       # wu: a thinner piece is a bevel or a line, and goes to the piece it shares most border with
MIN_AREA = 0.004            # wu2, the same
MAX_GAP = 0.02              # part of the side: a smaller hole in the outline of the object is a bevel
TOLERANCE = 0.016           # wu that an outline may move when it is made of straight lines: the bevels go away, the chamfers stay
SNAP = 3.0                  # pixels from which a corner goes to the vertex of the model it comes from
ALIGN = 0.012               # wu: corners closer than this along an axis are the same line
NARROW = 0.3                # wu: on a side narrower than this, the pieces keep away from the long border ...
MARGIN = 18                 # ... this much of its width at each side, and ...
END_MARGIN = 1              # ... this much of its length at each end


def components(labels):
    """Joins the pixels of the same label that touch by a side. return: the piece of each pixel (from 0) and the label of each piece."""
    height, width = labels.shape
    starts = np.ones(labels.shape, bool)
    starts[:, 1:] = labels[:, 1:] != labels[:, :-1]
    runs = np.cumsum(starts).reshape(labels.shape) - 1
    parent = np.arange(runs.max() + 1)

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    same = labels[1:] == labels[:-1]
    for a, b in np.unique(np.stack([runs[:-1][same], runs[1:][same]], axis=1), axis=0) if same.any() else ():
        a, b = find(a), find(b)
        parent[max(a, b)] = min(a, b)
    roots = np.array([find(a) for a in range(len(parent))])
    names, index = np.unique(roots, return_inverse=True)
    pieces = index.reshape(-1)[runs]
    return pieces, labels.reshape(-1)[np.unique(pieces, return_index=True)[1]]


def borders(pieces):
    """{(a, b): pixels of border between the pieces a and b}, both ways."""
    found = {}
    for a, b in ((pieces[:, 1:], pieces[:, :-1]), (pieces[1:], pieces[:-1])):
        differ = a != b
        pairs, counts = np.unique(np.stack([a[differ], b[differ]], axis=1), axis=0, return_counts=True)
        for (p, q), count in zip(pairs.tolist(), counts.tolist()):
            found[p, q] = found.get((p, q), 0) + count
            found[q, p] = found.get((q, p), 0) + count
    return found


def clean(labels, scale=SCALE):
    """Gives the pieces too small or too thin to draw to the neighbour they share most border with, from the smallest."""
    for _ in range(50):
        pieces, names = components(labels)
        edges, areas = borders(pieces), np.bincount(pieces.reshape(-1))
        around = np.zeros(len(names))
        for (a, _), count in edges.items():
            around[a] += count
        for side in (pieces[0], pieces[-1], pieces[:, 0], pieces[:, -1]):
            around += np.bincount(side, minlength=len(names))
        thickness = 2 * areas / around / scale
        drop = (areas / scale ** 2 < MIN_AREA) | (thickness < MIN_THICKNESS)
        drop = np.where(names < 0, areas < MAX_GAP * labels.size, drop)
        neighbours = {}
        for (a, b), count in edges.items():
            neighbours.setdefault(a, {})[b] = count
        order = [p for p in np.argsort(areas).tolist() if drop[p] and p in neighbours]
        if not order:
            return labels
        names, done = names.copy(), set()
        for piece in order:                                     # a neighbour that changed in this round waits for the next one
            near = {b: count for b, count in neighbours[piece].items() if names[b] >= 0}
            if near and not done & {piece, *near}:
                names[piece] = names[max(near, key=near.get)]
                done |= {piece, *near}
        if not done:
            return labels
        labels = names[pieces]
    return labels


def simplify(points, tolerance):
    """Douglas-Peucker between the two ends."""
    if len(points) < 3:
        return points
    p = np.array(points, float)
    along = p[-1] - p[0]
    length = np.hypot(*along)
    away = np.abs((p[:, 0] - p[0, 0]) * along[1] - (p[:, 1] - p[0, 1]) * along[0]) / length if length else np.hypot(*(p - p[0]).T)
    far = int(np.argmax(away))
    if away[far] <= tolerance:
        return [points[0], points[-1]]
    return simplify(points[:far + 1], tolerance)[:-1] + simplify(points[far:], tolerance)


def outlines(labels, vertices, scale=SCALE):
    """The pieces as polygons of pixel corners. Two pieces that touch share the same corners: a border is simplified once.
    param vertices: the vertices of the model in pixels, (n, 2).
    return: [(label, outline, holes)]"""
    pieces, names = components(labels)
    padded = np.pad(pieces, 1, constant_values=-1)
    step = {}                                                   # directed border of each piece, with the piece at the right of whoever walks it (y goes down)
    down = np.argwhere(padded[:, 1:] != padded[:, :-1])
    for y, x in down.tolist():
        left, right = padded[y, x], padded[y, x + 1]
        if left >= 0:
            step.setdefault(left, {}).setdefault((x, y - 1), []).append((x, y))
        if right >= 0:
            step.setdefault(right, {}).setdefault((x, y), []).append((x, y - 1))
    for y, x in np.argwhere(padded[1:] != padded[:-1]).tolist():
        above, under = padded[y, x], padded[y + 1, x]
        if above >= 0:
            step.setdefault(above, {}).setdefault((x, y), []).append((x - 1, y))
        if under >= 0:
            step.setdefault(under, {}).setdefault((x - 1, y), []).append((x, y))
    block = np.stack([padded[:-1, :-1], padded[:-1, 1:], padded[1:, :-1], padded[1:, 1:]], axis=2)
    ordered = np.sort(block, axis=2)
    nodes = {(x, y) for y, x in np.argwhere((ordered[:, :, 1:] != ordered[:, :, :-1]).sum(axis=2) >= 2).tolist()}
    height, width = labels.shape
    nodes |= {(0, 0), (width, 0), (0, height), (width, height)}
    arcs, moved = {}, {}

    def snap(point):
        if point not in moved:
            away = np.hypot(*(vertices - point).T) if len(vertices) else np.array([np.inf])
            best = int(np.argmin(away))
            x, y = vertices[best] if away[best] <= SNAP else point
            x = 0 if point[0] == 0 else width if point[0] == width else x
            y = 0 if point[1] == 0 else height if point[1] == height else y
            moved[point] = (float(x), float(y))
        return moved[point]

    def arc(points):
        """The same corners whichever of the two pieces asks."""
        forward = (points[0], points[1]) <= (points[-1], points[-2])
        key = tuple(points if forward else points[::-1])
        if key not in arcs:
            arcs[key] = [snap(p) for p in simplify(list(key), TOLERANCE * scale)]
        return arcs[key] if forward else arcs[key][::-1]

    found = []
    for piece, following in step.items():
        loops = []
        while following:
            start = next(iter(following))
            loop, at, heading = [start], start, None
            while True:
                options = following[at]
                if len(options) > 1 and heading:                # two corners of the piece touch here: turn towards it, to keep the loops apart
                    options.sort(key=lambda p: heading[0] * (p[1] - at[1]) - heading[1] * (p[0] - at[0]))
                then = options.pop()
                if not options:
                    del following[at]
                heading, at = (then[0] - at[0], then[1] - at[1]), then
                if at == start:
                    break
                loop.append(at)
            cuts = [i for i, p in enumerate(loop) if p in nodes]
            if not cuts:                                        # a whole loop between two pieces: two fixed corners, the same seen from both
                first = loop.index(min(loop))
                far = max(range(len(loop)), key=lambda i: ((loop[i][0] - loop[first][0]) ** 2 + (loop[i][1] - loop[first][1]) ** 2, loop[i]))
                cuts = sorted({first, far})
            points = []
            for i, cut in enumerate(cuts):
                end = cuts[(i + 1) % len(cuts)]
                points += arc(loop[cut:end + 1] if end > cut else loop[cut:] + loop[:end + 1])[:-1]
            loops.append(points)
        found.append((piece, loops))

    lines = [align([p[axis] for _, loops in found for loop in loops for p in loop], ALIGN * scale) for axis in (0, 1)]
    area = lambda l: abs(sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(l, l[1:] + l[:1]))) / 2
    shapes = []
    for piece, loops in found:
        loops = [tidy([(lines[0][x], lines[1][y]) for x, y in loop]) for loop in loops]
        loops = sorted((l for l in loops if len(l) > 2), key=area, reverse=True)
        if loops:
            shapes.append((int(names[piece]), loops[0], loops[1:]))
    return shapes


def align(values, reach):
    """{value: the one it stands for}: values closer than reach to the one before are the same, except for the two ends, which stay."""
    known = sorted(set(values))
    groups = [[known[0]]] if known else []
    for value in known[1:]:
        if value - groups[-1][-1] < reach:
            groups[-1].append(value)
        else:
            groups.append([value])
    return {v: known[0] if known[0] in g else known[-1] if known[-1] in g else (g[0] + g[-1]) / 2 for g in groups for v in g}


def tidy(points):
    """Without repeated corners, nor the ones in the middle of a straight line that no other piece needs (they cost nothing, but nobody can read them)."""
    points = [p for i, p in enumerate(points) if p != points[i - 1]]
    keep = []
    for i, p in enumerate(points):
        a, b = points[i - 1], points[(i + 1) % len(points)]
        if abs((p[0] - a[0]) * (b[1] - a[1]) - (p[1] - a[1]) * (b[0] - a[0])) > 1e-6 * max(1, np.hypot(b[0] - a[0], b[1] - a[1])):
            keep.append(p)
    return keep


def role_map(parts, shaders, roles, where, scale=SCALE):
    """The role of each pixel, from the material of each pixel. return: 0 dark, 1 light, 2 accent, -1 nothing there."""
    name, side = where
    table = {**roles["shaders"], **roles["faces"].get(f"{name}.*", {}), **roles["faces"].get(f"{name}.{side}", {})}
    missing = sorted({shaders[m] for m in np.unique(parts) if m >= 0} - set(table))
    if missing:
        raise SystemExit(f"{name}.{side}: no role in roles.json for {', '.join(missing)}")
    labels = clean(np.array([*(ROLES[table.get(s, "dark")] for s in shaders), -1])[parts], scale)
    pieces, names = components(labels)
    names = names.copy()
    touching = {a for a, b in borders(pieces) if names[a] == ROLES["light"] and names[b] == ROLES["panel"]}
    names[list(touching)] = ROLES["dark"]
    names[names == ROLES["panel"]] = ROLES["light"]
    return clean(names[pieces], scale)


def drawing_of(labels, vertices, size, scale=SCALE):
    """The shapes of the catalog, the whole side first. param size: of the side in wu, right and down."""
    height, width = labels.shape
    narrow = min(size) < NARROW
    across = [END_MARGIN if size[0] >= size[1] else MARGIN, MARGIN if size[0] >= size[1] else END_MARGIN] if narrow else [0, 0]

    def place(points):
        out = []
        for x, y in points:
            values = [100 * x / width, 100 * y / height]
            for k, margin in enumerate(across):                 # the long way is cut at the margin, the short one shrinks to keep the shape of the piece
                values[k] = margin + values[k] * (1 - margin / 50) if margin == MARGIN else min(max(values[k], margin), 100 - margin)
            out.append([round(v + 0.0, 2) for v in values])
        return out

    shapes = outlines(labels, vertices, scale)
    if (labels >= 0).all():
        drawing = [{"color": "dark", "points": [[0, 0], [100, 0], [100, 100], [0, 100]]}]
    else:                                                       # the outline of the object is the first shape
        drawing = [{"color": "dark", "points": [[round(100 * x / width, 2), round(100 * y / height, 2)] for x, y in outline]}
                   for label, outline, _ in outlines(np.where(labels >= 0, 0, -1), vertices, scale) if label == 0]
    for role in ("light", "accent"):
        for label, outline, holes in shapes:
            if label == ROLES[role]:
                drawing.append({"color": role, "points": place(outline), **({"holes": [place(h) for h in holes]} if holes else {})})
    return drawing


def trace(data, name, roles, scale=SCALE):
    """Every side of an object. return: the block of the catalog, with the drawing itself in the place of its name, and the role map of each side."""
    mesh = forge_sheets.load_mesh(data)
    shaders = [material["shader"].split("\\")[-1] for material in data["materials"]]
    points, faces, maps = mesh[0].reshape(-1, 3), [], {}
    for side, normal in forge_sheets.sides(mesh[3], mesh[4]).items():
        _, rect, parts, _ = forge_sheets.draw(mesh, normal, {}, scale)
        labels = role_map(parts, shaders, roles, (name, side), scale)
        origin, u, v = (np.array(r) for r in rect)
        size = np.linalg.norm(u), np.linalg.norm(v)
        seen = mesh[0][mesh[3] @ normal > forge_sheets.MIN_FACING].reshape(-1, 3)
        flat = np.stack([(seen - origin) @ u / size[0] ** 2 * labels.shape[1], (seen - origin) @ v / size[1] ** 2 * labels.shape[0]], axis=1)
        drawing = drawing_of(labels, np.unique(np.round(flat, 3), axis=0), size, scale) + roles["extra"].get(f"{name}.{side}", [])
        faces.append([side, rect, drawing])
        maps[side] = labels
    return {"tag": data["tag"], "box": [np.round(points.min(axis=0), 4).tolist(), np.round(points.max(axis=0), 4).tolist()], "faces": faces}, maps


def near(a, b):
    """Do two drawings have the same shapes? The corners come from the model, so equal sides differ by rounding only."""
    if len(a) != len(b):
        return False
    return all(s["color"] == t["color"] and len(s["points"]) == len(t["points"]) and len(s.get("holes", [])) == len(t.get("holes", []))
               and all(min(np.hypot(*(np.array(t["points"]) - p).T)) < 0.3 for p in s["points"]) for s, t in zip(a, b))


def dump_lines(items):
    return "[\n" + ",\n".join(" " + json.dumps(item) for item in items) + "\n]\n"


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("dump")
    parser.add_argument("catalog")
    parser.add_argument("--only", nargs="*", help="names of the objects")
    args = parser.parse_args(arguments)
    with open(os.path.join(args.catalog, "roles.json"), encoding="utf-8") as file:
        roles = json.load(file)
    names = sorted(f[:-5] for f in os.listdir(args.dump) if f.endswith(".json"))
    names = [n for n in names if not args.only or n in args.only]
    if not names:
        print(f"no object in {args.dump}")
        return 1
    for folder in ("blocks", "faces"):
        os.makedirs(os.path.join(args.catalog, folder), exist_ok=True)
    for name in names:
        with open(os.path.join(args.dump, name + ".json"), encoding="utf-8") as file:
            block, _ = trace(json.load(file), name, roles)
        known, faces = {}, []
        for side, rect, drawing in block["faces"]:
            same = next((k for k, d in known.items() if near(drawing, d)), None)
            if same is None:
                same = f"{name}.{side}"
                known[same] = drawing
                with open(os.path.join(args.catalog, "faces", same + ".json"), "w", encoding="utf-8", newline="\n") as file:
                    file.write(dump_lines(drawing))
            faces.append(rect + [same])
        text = ",\n".join("    " + json.dumps(face) for face in faces)
        with open(os.path.join(args.catalog, "blocks", name + ".json"), "w", encoding="utf-8", newline="\n") as file:
            file.write(f'{{\n  "tag": {json.dumps(block["tag"])},\n  "box": {json.dumps(block["box"])},\n  "faces": [\n{text}\n  ]\n}}\n')
        print(f"{name}: {len(faces)} sides, {len(known)} drawings, {sum(len(d) for d in known.values())} shapes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
