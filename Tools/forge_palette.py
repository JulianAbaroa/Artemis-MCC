"""
forge_palette.py
The colors of the flat drawings of the objects of Forge (STY1), read from their textures: for each object, the color of its three roles (dark, light, accent).
Objects with the same textures are a family and share the colors. Reads the dump of the test DISABLED_ForgeMinimal.Dump and CATALOG/roles.json. It needs numpy.

    python Tools/forge_palette.py build/sty1/dump CATALOG         writes CATALOG/palette_auto.json and prints each family

How a color comes out: 1. Each material has one color, the mean of its texture by the tint of its shader, and weighs what it takes of the sides of the object.
2. The materials that are not the accent make two groups, the darker and the lighter one: dark and light. 3. One exposure for every object brings them to the
brightness of palette.json, and the limits below keep the style. What is wrong is corrected in CATALOG/palette_hand.json ({object: {role: "#rrggbb"}}), which
this script never writes.
note: The roles of the drawing do not decide which grey is the dark one: a panel drawn light can be the darkest material of the game.
"""
import argparse, json, os, sys
import numpy as np
import forge_sheets, forge_trace

FAMILY_SHARE = 0.08         # part of an object that a texture needs to count for its family
# OKLab. Brightness from 0 to 1, and how much color (0 = grey).
LIMITS = {"dark": (0.36, 0.47), "light": (0.57, 0.68), "accent": (0.62, 0.74)}
MIN_CONTRAST = 0.17         # of brightness, between dark and light
GREY_CHROMA = 0.03          # at most, for dark and light
ACCENT_CHROMA = (0.07, 0.11)
TINT = 2                    # the constant of the shaders that holds the tint, when it is not the scale of a detail texture
GLASS_COLOR = 7             # the only constant of the shader of glass that has a color. Its texture is black and white lines

TO_LMS = np.array([[0.4122214708, 0.5363325363, 0.0514459929], [0.2119034982, 0.6806995451, 0.1073969566], [0.0883024619, 0.2817188376, 0.6299787005]])
TO_LAB = np.array([[0.2104542553, 0.7936177850, -0.0040720468], [1.9779984951, -2.4285922050, 0.4505937099], [0.0259040371, 0.7827717662, -0.8086757660]])


def to_linear(value):
    value = np.asarray(value, float)
    return np.where(value <= 0.04045, value / 12.92, ((value + 0.055) / 1.055) ** 2.4)


def to_srgb(value):
    value = np.clip(value, 0, 1)
    return np.where(value <= 0.0031308, value * 12.92, 1.055 * value ** (1 / 2.4) - 0.055)


def to_oklab(linear):
    return TO_LAB @ np.cbrt(TO_LMS @ np.maximum(linear, 0))


def to_hex(lab):
    linear = np.linalg.inv(TO_LMS) @ (np.linalg.inv(TO_LAB) @ lab) ** 3
    return "#" + bytes(np.rint(to_srgb(linear) * 255).astype(np.uint8)).hex()


def tint_of(material):
    """The color that the shader multiplies its texture by, and whether it has one. A constant that ends in two zeros is the scale of a texture."""
    constants = material["constants"]
    if len(constants) <= TINT or constants[TINT][2:] == [0, 0]:
        return np.ones(3), False
    return np.array(constants[TINT][:3], float), True


def material_color(material, folder, accent):
    """Linear color of a material, or None with the reason."""
    if accent and len(material["constants"]) > GLASS_COLOR:
        return to_linear(material["constants"][GLASS_COLOR][:3]), ""
    if not material["textures"] or "error" in material["textures"][0]:
        return None, (material["textures"] or [material])[0].get("error", "no texture")
    texture = material["textures"][0]
    pixels = np.fromfile(os.path.join(folder, texture["file"]), np.uint8).reshape(-1, 4)[:, :3]
    return to_linear(pixels / 255).mean(axis=0) * tint_of(material)[0], ""


def two_groups(colors, weights):
    """Splits greys in the two groups that are least alike inside (by brightness). return: the mean color of the darker and of the lighter one."""
    order = np.argsort([to_oklab(c)[0] for c in colors])
    colors, weights = np.array(colors)[order], np.array(weights, float)[order]
    bright = np.array([to_oklab(c)[0] for c in colors])
    mean = lambda part: (colors[part] * weights[part, None]).sum(axis=0) / weights[part].sum()
    if len(colors) == 1:
        return colors[0], colors[0]

    def spread(k):
        return sum((weights[p] * (bright[p] - np.average(bright[p], weights=weights[p])) ** 2).sum() for p in (slice(0, k), slice(k, None)))
    cut = min(range(1, len(colors)), key=spread)
    return mean(slice(0, cut)), mean(slice(cut, None))


def limit(lab, role):
    """Keeps a color inside the style."""
    chroma = np.hypot(lab[1], lab[2])
    low, high = ACCENT_CHROMA if role == "accent" else (0, GREY_CHROMA)
    turned = lab[1:] / chroma if chroma > 1e-6 else np.zeros(2)
    return np.array([np.clip(lab[0], *LIMITS[role]), *(turned * np.clip(chroma, low, high))])


def style(dark, light, accent, exposure):
    """The three colors as #rrggbb. accent: None where the object has none."""
    dark, light = limit(to_oklab(dark * exposure), "dark"), limit(to_oklab(light * exposure), "light")
    missing = MIN_CONTRAST - (light[0] - dark[0])
    if missing > 0:
        light[0] = min(light[0] + missing / 2, LIMITS["light"][1])
        dark[0] = light[0] - MIN_CONTRAST
    out = {"dark": to_hex(dark), "light": to_hex(light)}
    if accent is not None:
        out["accent"] = to_hex(limit(to_oklab(accent), "accent"))
    return out


def measure(data, name, folder, roles):
    """What an object gives: its textures, and the color and the surface of each material."""
    mesh = forge_sheets.load_mesh(data)
    surface = np.zeros(len(data["materials"]))
    for _, normal in forge_sheets.sides(mesh[3], mesh[4]).items():
        _, _, parts, _ = forge_sheets.draw(mesh, normal, {}, 50)
        surface += np.bincount(parts[parts >= 0], minlength=len(surface))
    share, out, notes = surface / surface.sum(), [], []
    for material, part in zip(data["materials"], share):
        shader = material["shader"].split("\\")[-1]
        accent = roles["shaders"].get(shader) == "accent"
        color, why = material_color(material, folder, accent)
        if part < 0.005:
            continue
        if color is None:
            notes.append(f"{name}: {shader} has no color ({why})")
            continue
        out.append({"texture": material["textures"][0]["bitmap"].split("\\")[-1], "color": color, "share": part, "accent": accent})
        if not accent and not tint_of(material)[1]:
            notes.append(f"{name}: {shader} has no tint of its own, its texture is used as it is")
    return out, notes


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("dump")
    parser.add_argument("catalog")
    args = parser.parse_args(arguments)
    read = lambda path: json.load(open(path, encoding="utf-8"))
    roles, fixed = read(os.path.join(args.catalog, "roles.json")), read(os.path.join(args.catalog, "palette.json"))["colors"]
    families = {}
    for file in sorted(f for f in os.listdir(args.dump) if f.endswith(".json")):
        name = file[:-5]
        materials, notes = measure(read(os.path.join(args.dump, file)), name, args.dump, roles)
        for note in notes:
            print(note)
        share = {}
        for m in materials:
            share[m["texture"]] = share.get(m["texture"], 0) + m["share"]
        key = tuple(sorted(t for t, s in share.items() if s >= FAMILY_SHARE))
        family = families.setdefault(key, {"names": [], "materials": []})
        family["names"].append(name)
        family["materials"] += materials
    if not families:
        print(f"no object in {args.dump}")
        return 1
    greys = [(m["color"], m["share"]) for f in families.values() for m in f["materials"] if not m["accent"]]
    target = np.mean([to_linear([int(fixed[r][i:i + 2], 16) / 255 for i in (1, 3, 5)]).mean() for r in ("dark", "light")])
    exposure = target / (sum(c.mean() * s for c, s in greys) / sum(s for _, s in greys))
    out = {}
    for number, (key, family) in enumerate(sorted(families.items(), key=lambda f: -len(f[1]["names"])), 1):
        plain = [m for m in family["materials"] if not m["accent"]]
        accents = [m for m in family["materials"] if m["accent"]]
        accent = sum(m["color"] * m["share"] for m in accents) / sum(m["share"] for m in accents) if accents else None
        colors = style(*two_groups([m["color"] for m in plain], [m["share"] for m in plain]), accent, exposure)
        print(f"family {number}: {colors} {', '.join(family['names'])}\n    textures: {', '.join(key)}")
        for name in family["names"]:
            out[name] = {"family": str(number), **colors}
    with open(os.path.join(args.catalog, "palette_auto.json"), "w", encoding="utf-8", newline="\n") as file:
        file.write("{\n" + ",\n".join(f"  {json.dumps(n)}: {json.dumps(c)}" for n, c in sorted(out.items())) + "\n}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
