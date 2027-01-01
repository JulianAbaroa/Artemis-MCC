"""
forge_sheets.py
Draws the sheets that the flat drawings of the objects of Forge are traced from (STY1): each side of an object seen straight on, without perspective or
light, with its texture on and at a fixed scale. Reads the dump of the test DISABLED_ForgeMinimal.Dump. It needs numpy.

    python Tools/forge_sheets.py build/sty1/dump build/sty1/sheets              every object of the dump
    python Tools/forge_sheets.py DUMP OUT --only ff_plat_5x5_flat --texture 1   one object with the second texture of its shaders
    python Tools/forge_sheets.py DUMP OUT --list                                the textures of each material, without drawing

Writes OUT/<object>.<side>.png, the same side with one flat color per material (<side>.parts.png, colors in parts.txt), OUT/<object>.json with the sides as [origin, u, v, drawing] (the format of the catalog, in the axes of the object: x forward,
y left, z up, wu) and OUT/groups.txt, with the sides that share a drawing. Sheets come out of the textures of the game: they stay in build/.
"""
import argparse, json, os, struct, sys, zlib
import numpy as np

SCALE = 200                 # pixels per wu
AXES = {"top": (0, 0, 1), "bottom": (0, 0, -1), "front": (1, 0, 0), "back": (-1, 0, 0), "left": (0, 1, 0), "right": (0, -1, 0)}
AXIS_COSINE = 0.85          # a triangle within ~30 degrees of an axis belongs to the side of that axis
MIN_SHARE = 0.03            # part of the surface of the object that a slanted side needs to have a sheet of its own: a bevel is a relief, not a side
MIN_FACING = 0.05           # cosine under which a triangle is seen edge-on and is not drawn
SAME_DRAWING = 6.0          # mean difference of a channel, from 0 to 255, under which two sheets are the same drawing
EMPTY = (255, 0, 255)       # nothing of the object there
MISSING = (255, 128, 0)     # the material has no such texture


def write_png(path, image):
    """image: rows of red, green and blue, uint8."""
    height, width = image.shape[:2]
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = np.concatenate([np.zeros((height, 1), np.uint8), image.reshape(height, -1)], axis=1).tobytes()
    with open(path, "wb") as file:
        file.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def basis(normal):
    """The right and down directions of whoever looks straight at a side. Matches the catalog: down x right = the normal."""
    n = np.asarray(normal, float)
    up = np.array([0.0, 1.0 if n[2] > 0 else -1.0, 0.0]) if abs(n[2]) > 0.9 else np.array([0.0, 0.0, 1.0])
    right = np.cross(up, n)
    right /= np.linalg.norm(right)
    return right, -np.cross(n, right)


def load_mesh(data):
    """Every mesh of the object as triangles: positions (n, 3, 3), texcoords (n, 3, 2), materials (n) and unit normals (n, 3)."""
    points, coords, materials = [], [], []
    for mesh in data["meshes"]:
        if not mesh["triangles"]:
            continue
        vertices, triangles = np.array(mesh["vertices"], float), np.array(mesh["triangles"], int)
        points.append(vertices[triangles[:, :3]][:, :, :3])
        coords.append(vertices[triangles[:, :3]][:, :, 3:5])
        materials.append(triangles[:, 3])
    points, coords, materials = np.concatenate(points), np.concatenate(coords), np.concatenate(materials)
    cross = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
    length = np.linalg.norm(cross, axis=1)
    keep = length > 1e-9
    return points[keep], coords[keep], materials[keep], cross[keep] / length[keep, None], length[keep] / 2


def sides(normals, areas):
    """The directions that need a sheet: the axes that have something, then the slanted groups from the largest."""
    found, left = {}, np.ones(len(normals), bool)
    for name, axis in AXES.items():
        mine = normals @ np.array(axis, float) > AXIS_COSINE
        if areas[mine].sum() > 0:
            found[name] = np.array(axis, float)
        left &= ~mine
    while left.any():
        first = np.flatnonzero(left)[np.argmax(areas[left])]
        mine = left & (normals @ normals[first] > 0.985)
        if areas[mine].sum() >= MIN_SHARE * areas.sum():
            mean = (normals[mine] * areas[mine, None]).sum(axis=0)
            found[f"slant{len(found)}"] = mean / np.linalg.norm(mean)
        left &= ~mine
    return found


def sample(texture, coords):
    """Bilinear, repeating outside 0 to 1, with the first row at v = 0."""
    height, width = texture.shape[:2]
    x, y = coords[:, 0] * width - 0.5, coords[:, 1] * height - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    at = lambda i, j: texture[j % height, i % width, :3].astype(float)
    return (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) + (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy


def part_color(name):
    """A color of its own for a material, the same in every object."""
    return np.array([80 + byte % 176 for byte in zlib.crc32(name.encode()).to_bytes(4, "big")[:3]], np.uint8)


def draw(mesh, normal, textures, scale=SCALE):
    """One side seen straight on. return: the image, its [origin, u, v], and the material (-1 where there is none) and the height over the side of each pixel."""
    points, coords, materials, normals, _ = mesh
    right, down = basis(normal)
    seen = np.flatnonzero(normals @ normal > MIN_FACING)
    flat = np.stack([points[seen] @ right, points[seen] @ down], axis=2)
    depth = points[seen] @ normal
    low, high = flat.reshape(-1, 2).min(axis=0), flat.reshape(-1, 2).max(axis=0)
    width, height = np.maximum(np.rint((high - low) * scale).astype(int), 1)
    image, nearest = np.full((height, width, 3), EMPTY, float), np.full((height, width), -np.inf)
    parts = np.full((height, width), -1)
    for k, triangle in enumerate(seen):
        a, b, c = (flat[k] - low) * scale
        area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(area) < 1e-9:
            continue
        x0, y0 = np.maximum(np.floor(np.min([a, b, c], axis=0)).astype(int), 0)
        x1, y1 = np.minimum(np.ceil(np.max([a, b, c], axis=0)).astype(int), (width, height))
        if x0 >= x1 or y0 >= y1:
            continue
        x, y = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        wb = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / area
        wc = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / area
        weights = np.stack([1 - wb - wc, wb, wc], axis=2)
        place = weights @ depth[k]
        window = nearest[y0:y1, x0:x1]
        hit = (weights >= -1e-6).all(axis=2) & (place > window + 1e-6)
        if not hit.any():
            continue
        window[hit] = place[hit]
        parts[y0:y1, x0:x1][hit] = materials[triangle]
        texture = textures.get(int(materials[triangle]))
        image[y0:y1, x0:x1][hit] = MISSING if texture is None else sample(texture, weights[hit] @ coords[triangle])
    origin = low[0] * right + low[1] * down + points[seen].reshape(-1, 3).dot(normal).max() * np.asarray(normal)
    rect = [np.round(v, 4).tolist() for v in (origin, right * (high - low)[0], down * (high - low)[1])]
    return np.clip(np.rint(image), 0, 255).astype(np.uint8), rect, parts, nearest - depth.max()


def load_textures(data, folder, slot, use_transform):
    """The chosen texture of each material, and what could not be read."""
    textures, notes = {}, []
    for index, material in enumerate(data["materials"]):
        entry = material["textures"][slot] if slot < len(material["textures"]) else {"error": material.get("error", f"no texture {slot}")}
        if "error" in entry:
            notes.append(f"material {index} {material['shader']}: {entry.get('bitmap', '')} {entry['error']}")
            continue
        pixels = np.fromfile(os.path.join(folder, entry["file"]), np.uint8).reshape(entry["height"], entry["width"], 4)
        textures[index] = pixels
        if use_transform and entry["transform"] and entry["transform"][:2] != [1, 1]:
            notes.append(f"material {index}: transform {entry['transform']} is not applied")
    return textures, notes


def same_drawing(a, b):
    """return: how b has to be turned to be a (same, half turn, mirrored, upside down), or None."""
    if a.shape != b.shape:
        return None
    for name, turned in (("same", b), ("half turn", b[::-1, ::-1]), ("mirrored", b[:, ::-1]), ("upside down", b[::-1])):
        if np.abs(a.astype(float) - turned).mean() < SAME_DRAWING:
            return name
    return None


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("dump")
    parser.add_argument("out")
    parser.add_argument("--only", nargs="*", help="names of the objects")
    parser.add_argument("--texture", type=int, default=0, help="which texture of the shaders (see --list)")
    parser.add_argument("--list", action="store_true", help="print the textures of each material and stop")
    args = parser.parse_args(arguments)

    names = sorted(f[:-5] for f in os.listdir(args.dump) if f.endswith(".json"))
    names = [n for n in names if not args.only or n in args.only]
    if not names:
        print(f"no object in {args.dump}")
        return 1
    os.makedirs(args.out, exist_ok=True)
    groups, shaders = [], set()
    for name in names:
        with open(os.path.join(args.dump, name + ".json"), encoding="utf-8") as file:
            data = json.load(file)
        if args.list:
            print(name)
            for index, material in enumerate(data["materials"]):
                print(f"  material {index}: {material['shader']} {material.get('error', '')}")
                for slot, t in enumerate(material["textures"]):
                    print(f"    {slot}: {t['bitmap']} [{t['index']}] {t['width']}x{t['height']} transform {t['transform']} {t.get('error', '')}")
            continue
        textures, notes = load_textures(data, args.dump, args.texture, True)
        for note in notes:
            print(f"{name}: {note}")
        mesh = load_mesh(data)
        points, faces = mesh[0].reshape(-1, 3), []
        for side, normal in sides(mesh[3], mesh[4]).items():
            image, rect, parts, _ = draw(mesh, normal, textures)
            write_png(os.path.join(args.out, f"{name}.{side}.png"), image)
            legend = [material["shader"] for material in data["materials"]]
            shaders.update(legend)
            write_png(os.path.join(args.out, f"{name}.{side}.parts.png"), np.array([*map(part_color, legend), EMPTY], np.uint8)[parts])
            for group in groups:
                turn = same_drawing(group["image"], image)
                if turn:
                    group["members"].append(f"{name}.{side} ({turn})")
                    break
            else:
                group = {"name": f"{name}.{side}", "image": image, "members": []}
                groups.append(group)
            faces.append(rect + [group["name"]])
        block = {"tag": data["tag"], "box": [np.round(points.min(axis=0), 4).tolist(), np.round(points.max(axis=0), 4).tolist()], "faces": faces}
        with open(os.path.join(args.out, name + ".json"), "w", encoding="utf-8", newline="\n") as file:
            json.dump(block, file, indent=1)
        print(f"{name}: {len(faces)} sides")
    if not args.list:
        with open(os.path.join(args.out, "groups.txt"), "w", encoding="utf-8", newline="\n") as file:
            for group in groups:
                file.write(f"{group['name']} {group['image'].shape[1]}x{group['image'].shape[0]}: {', '.join(group['members']) or 'only here'}\n")
        with open(os.path.join(args.out, "parts.txt"), "w", encoding="utf-8", newline="\n") as file:
            file.writelines(f"#{bytes(part_color(s)).hex()} {s}\n" for s in sorted(shaders))
        print(f"{len(groups)} drawings to trace (groups.txt)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
